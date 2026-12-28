package com.driftless.audio.ui

import androidx.compose.animation.AnimatedVisibility
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.BatteryChargingFull
import androidx.compose.material.icons.filled.BluetoothAudio
import androidx.compose.material.icons.filled.CheckCircle
import androidx.compose.material.icons.filled.ExpandLess
import androidx.compose.material.icons.filled.ExpandMore
import androidx.compose.material.icons.filled.NotificationsActive
import androidx.compose.material.icons.filled.WarningAmber
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.Card
import androidx.compose.material3.CardDefaults
import androidx.compose.material3.Icon
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.driftless.audio.permissions.ReadinessState

@Composable
fun OnboardingChecklist(
    readiness: ReadinessState,
    onRequestBatteryUnrestricted: () -> Unit,
    onRequestNotifications: () -> Unit,
    onOpenBluetoothSettings: () -> Unit,
) {
    var expanded by rememberSaveable(readiness.backgroundReady) {
        mutableStateOf(!readiness.backgroundReady)
    }

    val borderColor = if (readiness.backgroundReady) {
        DriftlessColors.Emerald.copy(alpha = 0.45f)
    } else {
        DriftlessColors.Amber.copy(alpha = 0.7f)
    }

    Card(
        modifier = Modifier.fillMaxWidth(),
        shape = RoundedCornerShape(16.dp),
        colors = CardDefaults.cardColors(containerColor = DriftlessColors.Surface),
        border = BorderStroke(1.dp, borderColor),
    ) {
        Column(modifier = Modifier.padding(14.dp)) {
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .clickable { expanded = !expanded },
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.SpaceBetween,
            ) {
                Row(verticalAlignment = Alignment.CenterVertically) {
                    Icon(
                        imageVector = if (readiness.backgroundReady) {
                            Icons.Default.CheckCircle
                        } else {
                            Icons.Default.WarningAmber
                        },
                        contentDescription = null,
                        tint = if (readiness.backgroundReady) DriftlessColors.Emerald else DriftlessColors.Amber,
                        modifier = Modifier.size(22.dp),
                    )
                    Spacer(Modifier.width(10.dp))
                    Column {
                        Text(
                            text = if (readiness.backgroundReady) {
                                "Background Play Ready"
                            } else {
                                "Background Setup Needed"
                            },
                            fontWeight = FontWeight.SemiBold,
                            fontSize = 15.sp,
                            color = DriftlessColors.TextPrimary,
                        )
                        Text(
                            text = "${readiness.headset.routeType}: ${readiness.headset.deviceName}",
                            fontSize = 12.sp,
                            color = if (readiness.headset.isWirelessHeadset) {
                                DriftlessColors.Cyan
                            } else {
                                DriftlessColors.Amber
                            },
                        )
                    }
                }
                Icon(
                    imageVector = if (expanded) Icons.Default.ExpandLess else Icons.Default.ExpandMore,
                    contentDescription = "Toggle checklist",
                    tint = DriftlessColors.TextMuted,
                )
            }

            AnimatedVisibility(visible = expanded) {
                Column(modifier = Modifier.padding(top = 12.dp)) {
                    ChecklistRow(
                        icon = Icons.Default.BatteryChargingFull,
                        title = "Unrestricted Battery Usage",
                        subtitle = "Stops Android Doze from cutting Wi-Fi audio when your screen locks.",
                        done = readiness.batteryUnrestricted,
                        actionLabel = "Allow Unrestricted",
                        onAction = onRequestBatteryUnrestricted,
                    )
                    Spacer(Modifier.height(10.dp))
                    ChecklistRow(
                        icon = Icons.Default.NotificationsActive,
                        title = "Background Media Controls",
                        subtitle = "Required on Android 13+ to keep the foreground audio bridge alive.",
                        done = readiness.notificationsGranted,
                        actionLabel = "Enable",
                        onAction = onRequestNotifications,
                    )
                    Spacer(Modifier.height(10.dp))
                    ChecklistRow(
                        icon = Icons.Default.BluetoothAudio,
                        title = if (readiness.headset.isWirelessHeadset) {
                            "Headset: ${readiness.headset.deviceName}"
                        } else {
                            "Connect Bluetooth / BLE Headset"
                        },
                        subtitle = if (readiness.headset.isWirelessHeadset) {
                            "Audio will route automatically to your headset."
                        } else {
                            "Currently set to Phone Speaker. Pair your headphones before streaming."
                        },
                        done = readiness.headset.isWirelessHeadset,
                        actionLabel = "Bluetooth",
                        onAction = onOpenBluetoothSettings,
                        isOptional = true,
                    )
                    Spacer(Modifier.height(10.dp))
                    Text(
                        text = "Tip: If streaming via Tailscale with the screen off, also set the Tailscale app's Battery usage to Unrestricted in Android Settings.",
                        fontSize = 11.sp,
                        lineHeight = 15.sp,
                        color = DriftlessColors.TextMuted,
                    )
                }
            }
        }
    }
}

@Composable
private fun ChecklistRow(
    icon: ImageVector,
    title: String,
    subtitle: String,
    done: Boolean,
    actionLabel: String,
    onAction: () -> Unit,
    isOptional: Boolean = false,
) {
    Surface(
        shape = RoundedCornerShape(12.dp),
        color = DriftlessColors.SurfaceAlt,
        modifier = Modifier.fillMaxWidth(),
    ) {
        Row(
            modifier = Modifier.padding(12.dp),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Icon(
                imageVector = icon,
                contentDescription = null,
                tint = when {
                    done -> DriftlessColors.Emerald
                    isOptional -> DriftlessColors.Cyan
                    else -> DriftlessColors.Amber
                },
                modifier = Modifier.size(22.dp),
            )
            Spacer(Modifier.width(10.dp))
            Column(modifier = Modifier.weight(1f)) {
                Text(
                    text = title,
                    fontWeight = FontWeight.Medium,
                    fontSize = 13.sp,
                    color = DriftlessColors.TextPrimary,
                )
                Text(
                    text = subtitle,
                    fontSize = 11.sp,
                    lineHeight = 15.sp,
                    color = DriftlessColors.TextMuted,
                )
            }
            Spacer(Modifier.width(8.dp))
            if (done) {
                Text(
                    text = "OK",
                    color = DriftlessColors.Emerald,
                    fontWeight = FontWeight.Bold,
                    fontSize = 12.sp,
                )
            } else if (isOptional) {
                OutlinedButton(onClick = onAction) {
                    Text(actionLabel, fontSize = 12.sp)
                }
            } else {
                Button(
                    onClick = onAction,
                    colors = ButtonDefaults.buttonColors(
                        containerColor = DriftlessColors.Amber,
                        contentColor = Color.Black,
                    ),
                ) {
                    Text(actionLabel, fontSize = 12.sp, fontWeight = FontWeight.SemiBold)
                }
            }
        }
    }
}
