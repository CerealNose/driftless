package com.driftless.audio.service

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.content.pm.ServiceInfo
import android.media.AudioAttributes
import android.media.AudioFocusRequest
import android.media.AudioManager
import android.net.wifi.WifiManager
import android.os.Build
import android.os.IBinder
import android.os.PowerManager
import android.support.v4.media.session.MediaSessionCompat
import android.support.v4.media.session.PlaybackStateCompat
import androidx.core.app.NotificationCompat
import androidx.core.content.ContextCompat
import androidx.media.app.NotificationCompat.MediaStyle
import com.driftless.audio.MainActivity
import com.driftless.audio.nativeengine.NativeAudioBridge
import com.driftless.audio.nativeengine.TelemetrySnapshot
import com.driftless.audio.permissions.HeadsetStatus
import com.driftless.audio.permissions.ReadinessManager
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.cancel
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch

data class BridgeUiState(
    val running: Boolean = false,
    val hostIp: String = "",
    val port: Int = 48500,
    val targetBufferMs: Int = 15,
    val micEnabled: Boolean = false,
    val micMuted: Boolean = false,
    val micBoostMode: Int = 1,
    val statusMessage: String = "Idle",
    val errorMessage: String? = null,
    val telemetry: TelemetrySnapshot = TelemetrySnapshot(),
    val headset: HeadsetStatus = HeadsetStatus(false, "Checking...", "Speaker"),
)

class AudioBridgeService : Service() {

    companion object {
        const val ACTION_START = "com.driftless.audio.START"
        const val ACTION_STOP = "com.driftless.audio.STOP"
        const val ACTION_UPDATE_BUFFER = "com.driftless.audio.UPDATE_BUFFER"
        const val ACTION_SET_MIC = "com.driftless.audio.SET_MIC"
        const val ACTION_TOGGLE_MIC_MUTE = "com.driftless.audio.TOGGLE_MIC_MUTE"
        const val ACTION_SET_MIC_BOOST = "com.driftless.audio.SET_MIC_BOOST"

        const val EXTRA_HOST = "host"
        const val EXTRA_PORT = "port"
        const val EXTRA_TOKEN = "token"
        const val EXTRA_BUFFER_MS = "buffer_ms"
        const val EXTRA_MIC_ENABLED = "mic_enabled"
        const val EXTRA_MIC_MUTED = "mic_muted"
        const val EXTRA_MIC_BOOST = "mic_boost"

        private const val CHANNEL_ID = "driftless_audio_bridge"
        private const val NOTIFICATION_ID = 4850

        private val _uiState = MutableStateFlow(BridgeUiState())
        val uiState: StateFlow<BridgeUiState> = _uiState.asStateFlow()
    }

    private val serviceScope = CoroutineScope(SupervisorJob() + Dispatchers.Main)
    private var telemetryJob: Job? = null

    private var wakeLock: PowerManager.WakeLock? = null
    private var wifiLock: WifiManager.WifiLock? = null
    private var mediaSession: MediaSessionCompat? = null
    private var audioFocusRequest: AudioFocusRequest? = null
    private var noisyRegistered = false

    private val becomingNoisyReceiver = object : BroadcastReceiver() {
        override fun onReceive(context: Context?, intent: Intent?) {
            if (intent?.action == AudioManager.ACTION_AUDIO_BECOMING_NOISY) {
                stopBridge(
                    status = "Paused — Headphones disconnected",
                    error = "Bluetooth/wired headset disconnected. Audio paused so sound doesn't play on phone speaker.",
                )
            }
        }
    }

    private val audioFocusListener = AudioManager.OnAudioFocusChangeListener { focusChange ->
        when (focusChange) {
            AudioManager.AUDIOFOCUS_LOSS -> {
                stopBridge(status = "Stopped (another app took audio)", error = null)
            }
            AudioManager.AUDIOFOCUS_LOSS_TRANSIENT -> {
                pausedByAudioFocus = true
                NativeAudioBridge.nativeStop()
                _uiState.value = _uiState.value.copy(
                    statusMessage = "Paused for phone call",
                    telemetry = TelemetrySnapshot(),
                )
                updateNotification("Paused for phone call", false)
            }
            AudioManager.AUDIOFOCUS_GAIN -> {
                val st = _uiState.value
                if (st.running && pausedByAudioFocus) {
                    pausedByAudioFocus = false
                    val ok = NativeAudioBridge.nativeStart(
                        st.hostIp, st.port, lastTokenHex, st.targetBufferMs
                    )
                    if (!ok) {
                        val err = NativeAudioBridge.nativeLastError().ifBlank {
                            "Failed to resume after call"
                        }
                        stopBridge("Resume failed", err)
                    } else {
                        if (st.micEnabled && ReadinessManager.isRecordAudioGranted(this)) {
                            val micId = ReadinessManager.getBuiltinMicDeviceId(this)
                            NativeAudioBridge.nativeSetMicBoostMode(st.micBoostMode)
                            NativeAudioBridge.nativeSetMicEnabled(true, micId)
                            NativeAudioBridge.nativeSetMicMuted(st.micMuted)
                        }
                        updateNotification("Resuming audio...", false)
                    }
                }
            }
        }
    }

    private var lastTokenHex: String = ""
    private var pausedByAudioFocus: Boolean = false
    private var lastNotifUpdateMs: Long = 0L
    private var lastNotifConnected: Boolean = false
    private var lastNotifPoor: Boolean = false

    override fun onCreate() {
        super.onCreate()
        createNotificationChannel()
        initMediaSession()
    }

    override fun onBind(intent: Intent?): IBinder? = null

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        when (intent?.action) {
            ACTION_STOP -> {
                stopBridge("Disconnected", null)
            }
            ACTION_UPDATE_BUFFER -> {
                val ms = intent.getIntExtra(EXTRA_BUFFER_MS, 15).coerceIn(10, 30)
                NativeAudioBridge.nativeSetTargetBufferMs(ms)
                _uiState.value = _uiState.value.copy(targetBufferMs = ms)
            }
            ACTION_SET_MIC -> {
                val enabled = intent.getBooleanExtra(EXTRA_MIC_ENABLED, false)
                val muted = intent.getBooleanExtra(EXTRA_MIC_MUTED, _uiState.value.micMuted)
                applyMicState(enabled, muted)
            }
            ACTION_TOGGLE_MIC_MUTE -> {
                val st = _uiState.value
                if (st.running && st.micEnabled) {
                    applyMicState(true, !st.micMuted)
                }
            }
            ACTION_SET_MIC_BOOST -> {
                val mode = intent.getIntExtra(EXTRA_MIC_BOOST, 1).coerceIn(0, 2)
                NativeAudioBridge.nativeSetMicBoostMode(mode)
                _uiState.value = _uiState.value.copy(micBoostMode = mode)
            }
            ACTION_START -> {
                val host = intent.getStringExtra(EXTRA_HOST)?.trim().orEmpty()
                val port = intent.getIntExtra(EXTRA_PORT, 48500)
                val token = intent.getStringExtra(EXTRA_TOKEN)?.trim().orEmpty()
                val bufferMs = intent.getIntExtra(EXTRA_BUFFER_MS, 15).coerceIn(10, 30)
                val micEnabled = intent.getBooleanExtra(EXTRA_MIC_ENABLED, false)
                val micMuted = intent.getBooleanExtra(EXTRA_MIC_MUTED, false)
                val micBoost = intent.getIntExtra(EXTRA_MIC_BOOST, 1).coerceIn(0, 2)
                if (host.isNotBlank()) {
                    startBridge(host, port, token, bufferMs, micEnabled, micMuted, micBoost)
                }
            }
        }
        return START_NOT_STICKY
    }

    private fun startForegroundCompat(notification: Notification, includeMic: Boolean) {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            var types = ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PLAYBACK
            if (includeMic && ReadinessManager.isRecordAudioGranted(this)) {
                types = types or ServiceInfo.FOREGROUND_SERVICE_TYPE_MICROPHONE
            }
            startForeground(NOTIFICATION_ID, notification, types)
        } else if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
            startForeground(
                NOTIFICATION_ID,
                notification,
                ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PLAYBACK,
            )
        } else {
            startForeground(NOTIFICATION_ID, notification)
        }
    }

    private fun startBridge(
        host: String,
        port: Int,
        tokenHex: String,
        bufferMs: Int,
        wantMic: Boolean,
        micMuted: Boolean,
        micBoost: Int,
    ) {
        lastTokenHex = tokenHex
        val headset = ReadinessManager.getHeadsetStatus(this)
        val canStartMic = wantMic &&
            ReadinessManager.isRecordAudioGranted(this) &&
            headset.isWirelessHeadset

        val initialNotif = buildNotification("Connecting to $host...", isPoor = false)
        startForegroundCompat(initialNotif, includeMic = canStartMic)

        acquireLocks()
        requestAudioFocus()
        registerNoisyReceiver()

        NativeAudioBridge.nativeSetMicBoostMode(micBoost)
        val started = NativeAudioBridge.nativeStart(host, port, tokenHex, bufferMs)
        if (!started) {
            val err = NativeAudioBridge.nativeLastError().ifBlank { "Failed to start audio engine" }
            stopBridge("Connection failed", err)
            return
        }

        var micActive = false
        var micNotice: String? = null
        if (wantMic) {
            if (!headset.isWirelessHeadset) {
                micNotice = "Phone Mic paused: connect Bluetooth/wired headphones first to prevent speaker echo."
            } else if (!ReadinessManager.isRecordAudioGranted(this)) {
                micNotice = "Microphone permission not granted — streaming output only."
            } else {
                val micId = ReadinessManager.getBuiltinMicDeviceId(this)
                micActive = NativeAudioBridge.nativeSetMicEnabled(true, micId)
                if (micActive) {
                    NativeAudioBridge.nativeSetMicMuted(micMuted)
                } else {
                    micNotice = NativeAudioBridge.nativeLastError().ifBlank { "Could not start built-in mic" }
                }
            }
        }

        updateMediaSessionPlayback(true)
        _uiState.value = BridgeUiState(
            running = true,
            hostIp = host,
            port = port,
            targetBufferMs = bufferMs,
            micEnabled = micActive,
            micMuted = micMuted,
            micBoostMode = micBoost,
            statusMessage = "Waiting for PC audio ($host)...",
            errorMessage = micNotice,
            headset = headset,
        )

        telemetryJob?.cancel()
        lastNotifUpdateMs = System.currentTimeMillis()
        lastNotifConnected = false
        lastNotifPoor = false
        pausedByAudioFocus = false

        telemetryJob = serviceScope.launch {
            while (isActive) {
                if (pausedByAudioFocus) {
                    delay(500)
                    continue
                }
                val snap = NativeAudioBridge.getTelemetry()
                val curHeadset = ReadinessManager.getHeadsetStatus(this@AudioBridgeService)
                val st = _uiState.value
                val effBufMs = if (snap.connected) snap.targetBufferMs else st.targetBufferMs
                val micTag = when {
                    !st.micEnabled -> ""
                    st.micMuted -> " • Mic Muted"
                    else -> " • Mic On"
                }
                val msg = when {
                    !snap.connected -> "Connecting to $host..."
                    snap.poorSignal -> "Weak link (${"%.1f".format(snap.lossPct)}% loss) — Auto-buffer ${effBufMs}ms & FEC active$micTag"
                    else -> "Live • RTT ${"%.0f".format(snap.rttMs)} ms • Jitter ${"%.1f".format(snap.jitterMs)} ms$micTag"
                }
                _uiState.value = st.copy(
                    telemetry = snap,
                    headset = curHeadset,
                    statusMessage = msg,
                )

                val nowMs = System.currentTimeMillis()
                val stateChanged = (snap.connected != lastNotifConnected) ||
                    (snap.poorSignal != lastNotifPoor)
                if (stateChanged || (nowMs - lastNotifUpdateMs >= 2500L)) {
                    lastNotifUpdateMs = nowMs
                    lastNotifConnected = snap.connected
                    lastNotifPoor = snap.poorSignal
                    updateNotification(msg, snap.poorSignal)
                }
                delay(500)
            }
        }
    }

    private fun applyMicState(enabled: Boolean, muted: Boolean) {
        val st = _uiState.value
        if (!st.running) {
            _uiState.value = st.copy(micEnabled = enabled, micMuted = muted)
            return
        }
        if (!enabled) {
            NativeAudioBridge.nativeSetMicEnabled(false, 0)
            _uiState.value = st.copy(micEnabled = false, micMuted = muted, errorMessage = null)
            startForegroundCompat(buildNotification(st.statusMessage, st.telemetry.poorSignal), includeMic = false)
            return
        }
        val headset = ReadinessManager.getHeadsetStatus(this)
        if (!headset.isWirelessHeadset) {
            _uiState.value = st.copy(
                micEnabled = false,
                errorMessage = "Connect a Bluetooth/wired headset before enabling Phone Mic (prevents speaker echo).",
            )
            return
        }
        if (!ReadinessManager.isRecordAudioGranted(this)) {
            _uiState.value = st.copy(
                micEnabled = false,
                errorMessage = "Microphone permission is required for Phone Mic.",
            )
            return
        }
        startForegroundCompat(buildNotification(st.statusMessage, st.telemetry.poorSignal), includeMic = true)
        val micId = ReadinessManager.getBuiltinMicDeviceId(this)
        val ok = NativeAudioBridge.nativeSetMicEnabled(true, micId)
        if (ok) {
            NativeAudioBridge.nativeSetMicMuted(muted)
            _uiState.value = st.copy(micEnabled = true, micMuted = muted, errorMessage = null)
        } else {
            val err = NativeAudioBridge.nativeLastError().ifBlank { "Failed to start built-in mic" }
            _uiState.value = st.copy(micEnabled = false, errorMessage = err)
        }
    }

    private fun stopBridge(status: String, error: String?) {
        pausedByAudioFocus = false
        telemetryJob?.cancel()
        telemetryJob = null
        NativeAudioBridge.nativeStop()
        updateMediaSessionPlayback(false)
        unregisterNoisyReceiver()
        abandonAudioFocus()
        releaseLocks()

        _uiState.value = _uiState.value.copy(
            running = false,
            statusMessage = status,
            errorMessage = error,
            telemetry = TelemetrySnapshot(),
            headset = ReadinessManager.getHeadsetStatus(this),
        )
        stopForeground(STOP_FOREGROUND_REMOVE)
        stopSelf()
    }

    private fun acquireLocks() {
        if (wakeLock == null) {
            val pm = getSystemService(Context.POWER_SERVICE) as PowerManager
            wakeLock = pm.newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "Driftless::AudioBridgeWakeLock")
                .apply { acquire() }
        }
        if (wifiLock == null) {
            val wm = applicationContext.getSystemService(Context.WIFI_SERVICE) as WifiManager
            val mode = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
                WifiManager.WIFI_MODE_FULL_LOW_LATENCY
            } else {
                @Suppress("DEPRECATION")
                WifiManager.WIFI_MODE_FULL_HIGH_PERF
            }
            wifiLock = wm.createWifiLock(mode, "Driftless::LowLatencyWifiLock")
                .apply { acquire() }
        }
    }

    private fun releaseLocks() {
        try {
            wakeLock?.let { if (it.isHeld) it.release() }
        } catch (_: Exception) {
        }
        wakeLock = null

        try {
            wifiLock?.let { if (it.isHeld) it.release() }
        } catch (_: Exception) {
        }
        wifiLock = null
    }

    private fun requestAudioFocus() {
        val am = getSystemService(Context.AUDIO_SERVICE) as AudioManager
        val attrs = AudioAttributes.Builder()
            .setUsage(AudioAttributes.USAGE_MEDIA)
            .setContentType(AudioAttributes.CONTENT_TYPE_MUSIC)
            .build()
        val req = AudioFocusRequest.Builder(AudioManager.AUDIOFOCUS_GAIN)
            .setAudioAttributes(attrs)
            .setOnAudioFocusChangeListener(audioFocusListener)
            .build()
        audioFocusRequest = req
        am.requestAudioFocus(req)
    }

    private fun abandonAudioFocus() {
        val am = getSystemService(Context.AUDIO_SERVICE) as AudioManager
        audioFocusRequest?.let { am.abandonAudioFocusRequest(it) }
        audioFocusRequest = null
    }

    private fun registerNoisyReceiver() {
        if (!noisyRegistered) {
            ContextCompat.registerReceiver(
                this,
                becomingNoisyReceiver,
                IntentFilter(AudioManager.ACTION_AUDIO_BECOMING_NOISY),
                ContextCompat.RECEIVER_NOT_EXPORTED,
            )
            noisyRegistered = true
        }
    }

    private fun unregisterNoisyReceiver() {
        if (noisyRegistered) {
            try {
                unregisterReceiver(becomingNoisyReceiver)
            } catch (_: Exception) {
            }
            noisyRegistered = false
        }
    }

    private fun initMediaSession() {
        mediaSession = MediaSessionCompat(this, "DriftlessAudioBridge").apply {
            setCallback(object : MediaSessionCompat.Callback() {
                override fun onStop() = stopBridge("Stopped from media controls", null)
                override fun onPause() = stopBridge("Paused from media controls", null)
            })
            isActive = true
        }
    }

    private fun updateMediaSessionPlayback(playing: Boolean) {
        val state = if (playing) PlaybackStateCompat.STATE_PLAYING else PlaybackStateCompat.STATE_STOPPED
        mediaSession?.setPlaybackState(
            PlaybackStateCompat.Builder()
                .setActions(PlaybackStateCompat.ACTION_STOP or PlaybackStateCompat.ACTION_PAUSE)
                .setState(state, PlaybackStateCompat.PLAYBACK_POSITION_UNKNOWN, 1f)
                .build()
        )
    }

    private fun createNotificationChannel() {
        val nm = getSystemService(Context.NOTIFICATION_SERVICE) as NotificationManager
        val ch = NotificationChannel(
            CHANNEL_ID,
            "Driftless Audio Bridge",
            NotificationManager.IMPORTANCE_LOW,
        ).apply {
            description = "Keeps zero-lag PC audio streaming active in the background"
            setShowBadge(false)
        }
        nm.createNotificationChannel(ch)
    }

    private fun buildNotification(statusText: String, isPoor: Boolean): Notification {
        val openIntent = PendingIntent.getActivity(
            this,
            0,
            Intent(this, MainActivity::class.java),
            PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE,
        )
        val stopIntent = PendingIntent.getService(
            this,
            1,
            Intent(this, AudioBridgeService::class.java).apply { action = ACTION_STOP },
            PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE,
        )

        val st = _uiState.value
        val builder = NotificationCompat.Builder(this, CHANNEL_ID)
            .setSmallIcon(android.R.drawable.stat_sys_headset)
            .setContentTitle(if (isPoor) "Driftless • Weak Link (Compensating)" else "Driftless Audio Bridge")
            .setContentText(statusText)
            .setContentIntent(openIntent)
            .setOngoing(true)
            .setOnlyAlertOnce(true)
            .addAction(android.R.drawable.ic_media_pause, "Disconnect", stopIntent)

        if (st.running && st.micEnabled) {
            val muteIntent = PendingIntent.getService(
                this,
                2,
                Intent(this, AudioBridgeService::class.java).apply { action = ACTION_TOGGLE_MIC_MUTE },
                PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE,
            )
            builder.addAction(
                android.R.drawable.ic_btn_speak_now,
                if (st.micMuted) "Unmute Mic" else "Mute Mic",
                muteIntent,
            )
        }

        mediaSession?.sessionToken?.let { token ->
            builder.setStyle(
                MediaStyle()
                    .setMediaSession(token)
                    .setShowActionsInCompactView(0)
            )
        }
        return builder.build()
    }

    private fun updateNotification(statusText: String, isPoor: Boolean) {
        val nm = getSystemService(Context.NOTIFICATION_SERVICE) as NotificationManager
        nm.notify(NOTIFICATION_ID, buildNotification(statusText, isPoor))
    }

    override fun onDestroy() {
        telemetryJob?.cancel()
        NativeAudioBridge.nativeStop()
        unregisterNoisyReceiver()
        abandonAudioFocus()
        releaseLocks()
        mediaSession?.release()
        serviceScope.cancel()
        super.onDestroy()
    }
}
