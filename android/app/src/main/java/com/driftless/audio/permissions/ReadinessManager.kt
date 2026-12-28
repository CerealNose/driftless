package com.driftless.audio.permissions

import android.Manifest
import android.annotation.SuppressLint
import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.media.AudioDeviceInfo
import android.media.AudioManager
import android.net.Uri
import android.os.Build
import android.os.PowerManager
import android.provider.Settings
import androidx.core.content.ContextCompat

data class HeadsetStatus(
    val isWirelessHeadset: Boolean,
    val deviceName: String,
    val routeType: String,
)

data class ReadinessState(
    val batteryUnrestricted: Boolean,
    val notificationsGranted: Boolean,
    val headset: HeadsetStatus,
) {
    val backgroundReady: Boolean
        get() = batteryUnrestricted && notificationsGranted
}

object ReadinessManager {

    fun isBatteryOptimizationIgnored(context: Context): Boolean {
        val pm = context.getSystemService(Context.POWER_SERVICE) as PowerManager
        return pm.isIgnoringBatteryOptimizations(context.packageName)
    }

    fun isNotificationPermissionGranted(context: Context): Boolean {
        return if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
            ContextCompat.checkSelfPermission(
                context,
                Manifest.permission.POST_NOTIFICATIONS
            ) == PackageManager.PERMISSION_GRANTED
        } else {
            true
        }
    }

    fun isRecordAudioGranted(context: Context): Boolean {
        return ContextCompat.checkSelfPermission(
            context,
            Manifest.permission.RECORD_AUDIO
        ) == PackageManager.PERMISSION_GRANTED
    }

    fun getBuiltinMicDeviceId(context: Context): Int {
        val am = context.getSystemService(Context.AUDIO_SERVICE) as AudioManager
        val inputs = am.getDevices(AudioManager.GET_DEVICES_INPUTS)
        return inputs.firstOrNull { it.type == AudioDeviceInfo.TYPE_BUILTIN_MIC }?.id ?: 0
    }

    fun getHeadsetStatus(context: Context): HeadsetStatus {
        val am = context.getSystemService(Context.AUDIO_SERVICE) as AudioManager
        val outputs = am.getDevices(AudioManager.GET_DEVICES_OUTPUTS)

        for (dev in outputs) {
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
                if (dev.type == AudioDeviceInfo.TYPE_BLE_HEADSET ||
                    dev.type == AudioDeviceInfo.TYPE_BLE_SPEAKER
                ) {
                    val name = dev.productName?.toString()?.takeIf { it.isNotBlank() } ?: "BLE Audio Headset"
                    return HeadsetStatus(true, name, "BLE Audio")
                }
            }
            if (dev.type == AudioDeviceInfo.TYPE_BLUETOOTH_A2DP ||
                dev.type == AudioDeviceInfo.TYPE_BLUETOOTH_SCO
            ) {
                val name = dev.productName?.toString()?.takeIf { it.isNotBlank() } ?: "Bluetooth Headset"
                return HeadsetStatus(true, name, "Bluetooth")
            }
        }

        for (dev in outputs) {
            if (dev.type == AudioDeviceInfo.TYPE_WIRED_HEADSET ||
                dev.type == AudioDeviceInfo.TYPE_WIRED_HEADPHONES ||
                dev.type == AudioDeviceInfo.TYPE_USB_HEADSET
            ) {
                val name = dev.productName?.toString()?.takeIf { it.isNotBlank() } ?: "Wired / USB Headset"
                return HeadsetStatus(true, name, "Wired")
            }
        }

        return HeadsetStatus(false, "Phone Speaker", "Speaker")
    }

    fun evaluate(context: Context): ReadinessState {
        return ReadinessState(
            batteryUnrestricted = isBatteryOptimizationIgnored(context),
            notificationsGranted = isNotificationPermissionGranted(context),
            headset = getHeadsetStatus(context),
        )
    }

    @SuppressLint("BatteryLife")
    fun createBatteryOptimizationIntent(context: Context): Intent {
        val direct = Intent(Settings.ACTION_REQUEST_IGNORE_BATTERY_OPTIMIZATIONS).apply {
            data = Uri.parse("package:${context.packageName}")
        }
        return if (direct.resolveActivity(context.packageManager) != null) {
            direct
        } else {
            Intent(Settings.ACTION_IGNORE_BATTERY_OPTIMIZATION_SETTINGS)
        }
    }

    fun createBluetoothSettingsIntent(): Intent {
        return Intent(Settings.ACTION_BLUETOOTH_SETTINGS)
    }
}
