package com.driftless.audio.ui

import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.animateColorAsState
import androidx.compose.animation.core.Spring
import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.animation.core.spring
import androidx.compose.animation.core.tween
import androidx.compose.animation.expandVertically
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.shrinkVertically
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.BatteryChargingFull
import androidx.compose.material.icons.rounded.BluetoothAudio
import androidx.compose.material.icons.rounded.ExpandMore
import androidx.compose.material.icons.rounded.NotificationsActive
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.hapticfeedback.HapticFeedbackType
import androidx.compose.ui.platform.LocalHapticFeedback
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.driftless.audio.permissions.ReadinessState

/**
 * Fixed top app header with live equalizer badge, audio route readout,
 * and expandable readiness checklist drawer.
 */
@Composable
fun DriftlessTopHeader(
    isStreaming: Boolean,
    isConnected: Boolean,
    poorSignal: Boolean,
    readiness: ReadinessState,
    onRequestBatteryUnrestricted: () -> Unit,
    onRequestNotifications: () -> Unit,
    onOpenBluetoothSettings: () -> Unit,
) {
    var expanded by rememberSaveable(readiness.backgroundReady) {
        mutableStateOf(!readiness.backgroundReady)
    }
    val haptics = LocalHapticFeedback.current
    val pillInteraction = remember { MutableInteractionSource() }

    val chevRotation by animateFloatAsState(
        targetValue = if (expanded) 180f else 0f,
        animationSpec = spring(stiffness = Spring.StiffnessMediumLow),
        label = "chevRotation",
    )
    val pillBorderColor by animateColorAsState(
        targetValue = if (readiness.backgroundReady) {
            DriftlessColors.BorderSubtle
        } else {
            DriftlessColors.Amber.copy(alpha = 0.65f)
        },
        animationSpec = tween(220),
        label = "pillBorder",
    )

    Surface(
        color = DriftlessColors.HeaderScrim,
        modifier = Modifier.fillMaxWidth(),
    ) {
        Column(modifier = Modifier.statusBarsPadding()) {
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(horizontal = 16.dp, vertical = 12.dp),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.SpaceBetween,
            ) {
                Row(
                    verticalAlignment = Alignment.CenterVertically,
                    modifier = Modifier.weight(1f),
                ) {
                    AnimatedEqualizerBadge(
                        active = isStreaming && isConnected,
                        poorSignal = poorSignal,
                    )
                    Spacer(Modifier.width(12.dp))
                    Column(modifier = Modifier.weight(1f)) {
                        Text(
                            text = "Driftless",
                            fontSize = 19.sp,
                            fontWeight = FontWeight.Bold,
                            letterSpacing = (-0.3).sp,
                            color = DriftlessColors.TextPrimary,
                            maxLines = 1,
                        )
                        val routeColor = if (readiness.headset.isWirelessHeadset) {
                            DriftlessColors.Emerald
                        } else {
                            DriftlessColors.Amber
                        }
                        Text(
                            text = "${readiness.headset.routeType} · ${readiness.headset.deviceName}",
                            fontSize = 12.sp,
                            color = routeColor,
                            maxLines = 1,
                            overflow = TextOverflow.Ellipsis,
                        )
                    }
                }

                Spacer(Modifier.width(10.dp))

                Surface(
                    shape = CircleShape,
                    color = DriftlessColors.SurfaceAlt,
                    border = BorderStroke(1.dp, pillBorderColor),
                    modifier = Modifier
                        .springPressScale(pillInteraction, pressedScale = 0.95f)
                        .clip(CircleShape)
                        .clickable(
                            interactionSource = pillInteraction,
                            indication = null,
                        ) {
                            haptics.performHapticFeedback(HapticFeedbackType.TextHandleMove)
                            expanded = !expanded
                        },
                ) {
                    Row(
                        modifier = Modifier.padding(horizontal = 12.dp, vertical = 7.dp),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(6.dp),
                    ) {
                        Box(
                            modifier = Modifier
                                .size(7.dp)
                                .clip(CircleShape)
                                .background(
                                    if (readiness.backgroundReady) {
                                        DriftlessColors.Emerald
                                    } else {
                                        DriftlessColors.Amber
                                    }
                                ),
                        )
                        Text(
                            text = if (readiness.backgroundReady) "Ready" else "Setup",
                            fontSize = 12.sp,
                            fontWeight = FontWeight.SemiBold,
                            color = if (readiness.backgroundReady) {
                                DriftlessColors.Periwinkle
                            } else {
                                DriftlessColors.Amber
                            },
                        )
                        Icon(
                            imageVector = Icons.Rounded.ExpandMore,
                            contentDescription = "Toggle background readiness checklist",
                            tint = DriftlessColors.TextMuted,
                            modifier = Modifier
                                .size(16.dp)
                                .graphicsLayer { rotationZ = chevRotation },
                        )
                    }
                }
            }

            AnimatedVisibility(
                visible = expanded,
                enter = fadeIn(tween(180)) + expandVertically(spring(stiffness = Spring.StiffnessMediumLow)),
                exit = fadeOut(tween(150)) + shrinkVertically(spring(stiffness = Spring.StiffnessMediumLow)),
            ) {
                Column(
                    modifier = Modifier
                        .fillMaxWidth()
                        .background(DriftlessColors.Surface.copy(alpha = 0.65f))
                        .padding(horizontal = 16.dp, vertical = 12.dp),
                    verticalArrangement = Arrangement.spacedBy(8.dp),
                ) {
                    ChecklistRow(
                        icon = Icons.Rounded.BatteryChargingFull,
                        title = "Unrestricted Battery Usage",
                        subtitle = "Stops Android Doze from cutting Wi-Fi audio when screen locks.",
                        done = readiness.batteryUnrestricted,
                        actionLabel = "Allow",
                        onAction = onRequestBatteryUnrestricted,
                    )
                    ChecklistRow(
                        icon = Icons.Rounded.NotificationsActive,
                        title = "Background Media Controls",
                        subtitle = "Required on Android 13+ to keep the audio bridge alive.",
                        done = readiness.notificationsGranted,
                        actionLabel = "Enable",
                        onAction = onRequestNotifications,
                    )
                    ChecklistRow(
                        icon = Icons.Rounded.BluetoothAudio,
                        title = if (readiness.headset.isWirelessHeadset) {
                            "Headset: ${readiness.headset.deviceName}"
                        } else {
                            "Connect Bluetooth / BLE Headset"
                        },
                        subtitle = if (readiness.headset.isWirelessHeadset) {
                            "Audio will route automatically to your headset."
                        } else {
                            "Currently on Phone Speaker. Pair headphones before streaming."
                        },
                        done = readiness.headset.isWirelessHeadset,
                        actionLabel = "Bluetooth",
                        onAction = onOpenBluetoothSettings,
                        isOptional = true,
                    )
                    Text(
                        text = "Tip: When streaming over Tailscale with screen off, also set Tailscale Battery usage to Unrestricted.",
                        fontSize = 11.sp,
                        lineHeight = 15.sp,
                        color = DriftlessColors.TextMuted,
                        modifier = Modifier.padding(top = 2.dp),
                    )
                }
            }

            HorizontalDivider(thickness = 1.dp, color = DriftlessColors.BorderSubtle)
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
        shape = RoundedCornerShape(14.dp),
        color = DriftlessColors.SurfaceAlt,
        modifier = Modifier.fillMaxWidth(),
    ) {
        Row(
            modifier = Modifier.padding(horizontal = 12.dp, vertical = 10.dp),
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
                modifier = Modifier.size(20.dp),
            )
            Spacer(Modifier.width(10.dp))
            Column(modifier = Modifier.weight(1f)) {
                Text(
                    text = title,
                    fontWeight = FontWeight.SemiBold,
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
                Surface(
                    shape = RoundedCornerShape(8.dp),
                    color = DriftlessColors.Emerald.copy(alpha = 0.14f),
                ) {
                    Text(
                        text = "OK",
                        color = DriftlessColors.Emerald,
                        fontWeight = FontWeight.Bold,
                        fontSize = 11.sp,
                        modifier = Modifier.padding(horizontal = 10.dp, vertical = 5.dp),
                    )
                }
            } else if (isOptional) {
                OutlinedButton(
                    onClick = onAction,
                    shape = RoundedCornerShape(10.dp),
                    border = BorderStroke(1.dp, DriftlessColors.BorderActive),
                    contentPadding = PaddingValues(horizontal = 12.dp, vertical = 6.dp),
                ) {
                    Text(actionLabel, fontSize = 12.sp, color = DriftlessColors.PeriwinkleSoft)
                }
            } else {
                Button(
                    onClick = onAction,
                    shape = RoundedCornerShape(10.dp),
                    contentPadding = PaddingValues(horizontal = 12.dp, vertical = 6.dp),
                    colors = ButtonDefaults.buttonColors(
                        containerColor = DriftlessColors.Amber,
                        contentColor = Color(0xFF1A1200),
                    ),
                ) {
                    Text(actionLabel, fontSize = 12.sp, fontWeight = FontWeight.Bold)
                }
            }
        }
    }
}
