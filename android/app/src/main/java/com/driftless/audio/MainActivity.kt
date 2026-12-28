package com.driftless.audio

import android.Manifest
import android.content.Intent
import android.content.pm.PackageManager
import android.graphics.Color
import android.os.Build
import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.SystemBarStyle
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.core.content.ContextCompat
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.LifecycleEventObserver
import androidx.lifecycle.compose.LocalLifecycleOwner
import com.driftless.audio.network.HostStore
import com.driftless.audio.network.LanDiscovery
import com.driftless.audio.network.SavedHost
import com.driftless.audio.permissions.ReadinessManager
import com.driftless.audio.service.AudioBridgeService
import com.driftless.audio.ui.DriftlessTheme
import com.driftless.audio.ui.HomeScreen
import com.journeyapps.barcodescanner.ScanContract
import com.journeyapps.barcodescanner.ScanOptions

class MainActivity : ComponentActivity() {

    private var refreshTrigger by mutableIntStateOf(0)

    private val notificationPermLauncher = registerForActivityResult(
        ActivityResultContracts.RequestPermission()
    ) {
        refreshTrigger++
    }

    private val batterySettingsLauncher = registerForActivityResult(
        ActivityResultContracts.StartActivityForResult()
    ) {
        refreshTrigger++
    }

    private val bluetoothPermLauncher = registerForActivityResult(
        ActivityResultContracts.RequestPermission()
    ) {
        refreshTrigger++
    }

    private var onQrParsed: ((SavedHost) -> Unit)? = null

    private val qrLauncher = registerForActivityResult(ScanContract()) { result ->
        val raw = result.contents ?: return@registerForActivityResult
        val parsed = HostStore.parsePairingUri(raw) ?: return@registerForActivityResult
        HostStore.upsertHost(this, parsed)
        onQrParsed?.invoke(parsed)
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        enableEdgeToEdge(
            statusBarStyle = SystemBarStyle.dark(Color.TRANSPARENT),
            navigationBarStyle = SystemBarStyle.dark(Color.TRANSPARENT),
        )
        super.onCreate(savedInstanceState)

        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S &&
            ContextCompat.checkSelfPermission(this, Manifest.permission.BLUETOOTH_CONNECT) !=
            PackageManager.PERMISSION_GRANTED
        ) {
            bluetoothPermLauncher.launch(Manifest.permission.BLUETOOTH_CONNECT)
        }

        setContent {
            DriftlessTheme {
                val scope = rememberCoroutineScope()
                val uiState by AudioBridgeService.uiState.collectAsState()
                val discovery = remember { LanDiscovery() }
                val discoveredPcs by discovery.discovered.collectAsState()
                val discoveryError by discovery.discoveryError.collectAsState()

                val (initIp, initPort, initToken) = remember { HostStore.loadLastConfig(this) }
                var hostIp by remember { mutableStateOf(initIp) }
                var portText by remember { mutableStateOf(initPort.toString()) }
                var tokenHex by remember { mutableStateOf(initToken) }
                var targetBufferMs by remember { mutableIntStateOf(HostStore.loadTargetBufferMs(this)) }
                var savedHosts by remember { mutableStateOf(HostStore.loadHosts(this)) }

                onQrParsed = { parsed ->
                    hostIp = parsed.lanIp
                    portText = parsed.port.toString()
                    tokenHex = parsed.tokenHex
                    savedHosts = HostStore.loadHosts(this)
                    HostStore.saveLastConfig(this, hostIp, parsed.port, tokenHex)
                }

                val lifecycleOwner = LocalLifecycleOwner.current
                DisposableEffect(lifecycleOwner) {
                    discovery.start(scope)
                    val obs = LifecycleEventObserver { _, event ->
                        if (event == Lifecycle.Event.ON_RESUME) {
                            refreshTrigger++
                        }
                    }
                    lifecycleOwner.lifecycle.addObserver(obs)
                    onDispose {
                        lifecycleOwner.lifecycle.removeObserver(obs)
                        discovery.stop()
                    }
                }

                val readiness = remember(refreshTrigger, uiState.headset) {
                    ReadinessManager.evaluate(this)
                }

                HomeScreen(
                    uiState = uiState,
                    readiness = readiness,
                    discoveredPcs = discoveredPcs,
                    discoveryError = discoveryError,
                    savedHosts = savedHosts,
                    hostIp = hostIp,
                    portText = portText,
                    tokenHex = tokenHex,
                    targetBufferMs = targetBufferMs,
                    onHostIpChange = { hostIp = it },
                    onPortChange = { portText = it.filter(Char::isDigit) },
                    onTokenChange = { raw ->
                        tokenHex = raw.filter { it.isDigit() || it.lowercaseChar() in 'a'..'f' }.take(16)
                    },
                    onBufferMsChange = { ms ->
                        targetBufferMs = ms
                        HostStore.saveTargetBufferMs(this, ms)
                        if (uiState.running) {
                            startService(
                                Intent(this, AudioBridgeService::class.java).apply {
                                    action = AudioBridgeService.ACTION_UPDATE_BUFFER
                                    putExtra(AudioBridgeService.EXTRA_BUFFER_MS, ms)
                                }
                            )
                        }
                    },
                    onConnectToggle = {
                        if (uiState.running) {
                            startService(
                                Intent(this, AudioBridgeService::class.java).apply {
                                    action = AudioBridgeService.ACTION_STOP
                                }
                            )
                        } else {
                            val port = portText.toIntOrNull() ?: 48500
                            HostStore.saveLastConfig(this, hostIp, port, tokenHex)
                            val intent = Intent(this, AudioBridgeService::class.java).apply {
                                action = AudioBridgeService.ACTION_START
                                putExtra(AudioBridgeService.EXTRA_HOST, hostIp.trim())
                                putExtra(AudioBridgeService.EXTRA_PORT, port)
                                putExtra(AudioBridgeService.EXTRA_TOKEN, tokenHex.trim())
                                putExtra(AudioBridgeService.EXTRA_BUFFER_MS, targetBufferMs)
                            }
                            ContextCompat.startForegroundService(this, intent)
                        }
                    },
                    onScanQr = {
                        val opts = ScanOptions().apply {
                            setDesiredBarcodeFormats(ScanOptions.QR_CODE)
                            setPrompt("Scan Driftless QR code on your PC")
                            setBeepEnabled(false)
                            setOrientationLocked(true)
                        }
                        qrLauncher.launch(opts)
                    },
                    onSelectHostPreset = { ip, port, tok ->
                        hostIp = ip
                        portText = port.toString()
                        if (tok.isNotBlank()) tokenHex = tok
                        HostStore.saveLastConfig(this, ip, port, tokenHex)
                    },
                    onRequestBatteryUnrestricted = {
                        batterySettingsLauncher.launch(
                            ReadinessManager.createBatteryOptimizationIntent(this)
                        )
                    },
                    onRequestNotifications = {
                        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
                            notificationPermLauncher.launch(Manifest.permission.POST_NOTIFICATIONS)
                        }
                    },
                    onOpenBluetoothSettings = {
                        startActivity(ReadinessManager.createBluetoothSettingsIntent())
                    },
                )
            }
        }
    }
}
