package com.driftless.audio.ui

import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.imePadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Computer
import androidx.compose.material.icons.filled.GraphicEq
import androidx.compose.material.icons.filled.Mic
import androidx.compose.material.icons.filled.MicOff
import androidx.compose.material.icons.filled.PlayArrow
import androidx.compose.material.icons.filled.QrCodeScanner
import androidx.compose.material.icons.filled.SignalWifiBad
import androidx.compose.material.icons.filled.Stop
import androidx.compose.material3.AssistChip
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.Card
import androidx.compose.material3.CardDefaults
import androidx.compose.material3.FilterChip
import androidx.compose.material3.Icon
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Scaffold
import androidx.compose.material3.Switch
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.driftless.audio.network.DiscoveredPc
import com.driftless.audio.network.SavedHost
import com.driftless.audio.permissions.ReadinessState
import com.driftless.audio.service.BridgeUiState

@Composable
fun HomeScreen(
    uiState: BridgeUiState,
    readiness: ReadinessState,
    discoveredPcs: List<DiscoveredPc>,
    discoveryError: String?,
    savedHosts: List<SavedHost>,
    hostIp: String,
    portText: String,
    tokenHex: String,
    targetBufferMs: Int,
    micEnabled: Boolean,
    micMuted: Boolean,
    micBoostMode: Int,
    onHostIpChange: (String) -> Unit,
    onPortChange: (String) -> Unit,
    onTokenChange: (String) -> Unit,
    onBufferMsChange: (Int) -> Unit,
    onMicToggle: (Boolean) -> Unit,
    onMicMuteToggle: () -> Unit,
    onMicBoostChange: (Int) -> Unit,
    onConnectToggle: () -> Unit,
    onScanQr: () -> Unit,
    onSelectHostPreset: (ip: String, port: Int, token: String) -> Unit,
    onRequestBatteryUnrestricted: () -> Unit,
    onRequestNotifications: () -> Unit,
    onOpenBluetoothSettings: () -> Unit,
) {
    Scaffold(
        containerColor = DriftlessColors.Background,
    ) { padding ->
        Column(
            modifier = Modifier
                .fillMaxSize()
                .padding(padding)
                .imePadding()
                .padding(horizontal = 16.dp, vertical = 12.dp)
                .verticalScroll(rememberScrollState()),
            verticalArrangement = Arrangement.spacedBy(14.dp),
        ) {
            // Header
            Row(
                modifier = Modifier.fillMaxWidth(),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.SpaceBetween,
            ) {
                Row(verticalAlignment = Alignment.CenterVertically) {
                    Icon(
                        imageVector = Icons.Default.GraphicEq,
                        contentDescription = null,
                        tint = DriftlessColors.Cyan,
                        modifier = Modifier.size(28.dp),
                    )
                    Spacer(Modifier.width(10.dp))
                    Column {
                        Text(
                            text = "Driftless",
                            fontSize = 22.sp,
                            fontWeight = FontWeight.Bold,
                            color = DriftlessColors.TextPrimary,
                        )
                        Text(
                            text = "Zero-Lag Wi-Fi & Tailscale Audio Bridge",
                            fontSize = 12.sp,
                            color = DriftlessColors.TextMuted,
                        )
                    }
                }
            }

            // Battery Optimization & Permission Readiness Flow
            OnboardingChecklist(
                readiness = readiness,
                onRequestBatteryUnrestricted = onRequestBatteryUnrestricted,
                onRequestNotifications = onRequestNotifications,
                onOpenBluetoothSettings = onOpenBluetoothSettings,
            )

            // Explicit Poor-Signal Warning Banner (Never hide lag!)
            if (uiState.running && uiState.telemetry.poorSignal) {
                Card(
                    modifier = Modifier.fillMaxWidth(),
                    shape = RoundedCornerShape(14.dp),
                    colors = CardDefaults.cardColors(
                        containerColor = DriftlessColors.Crimson.copy(alpha = 0.16f),
                    ),
                    border = BorderStroke(1.dp, DriftlessColors.Crimson),
                ) {
                    Row(
                        modifier = Modifier.padding(14.dp),
                        verticalAlignment = Alignment.CenterVertically,
                    ) {
                        Icon(
                            imageVector = Icons.Default.SignalWifiBad,
                            contentDescription = null,
                            tint = DriftlessColors.Crimson,
                            modifier = Modifier.size(26.dp),
                        )
                        Spacer(Modifier.width(10.dp))
                        Column {
                            Text(
                                text = "Weak Connection — Auto-Compensating",
                                color = DriftlessColors.Crimson,
                                fontWeight = FontWeight.Bold,
                                fontSize = 14.sp,
                            )
                            Text(
                                text = "Loss ${"%.1f".format(uiState.telemetry.lossPct)}% • Jitter ${"%.1f".format(uiState.telemetry.jitterMs)} ms. Adaptive buffer (${uiState.telemetry.targetBufferMs} ms) & Opus FEC active. Move closer to 5 GHz Wi-Fi if dropouts persist.",
                                color = DriftlessColors.TextPrimary,
                                fontSize = 12.sp,
                            )
                        }
                    }
                }
            }

            // Error notice (e.g., BecomingNoisy pause or invalid host)
            if (!uiState.errorMessage.isNullOrBlank()) {
                Card(
                    modifier = Modifier.fillMaxWidth(),
                    shape = RoundedCornerShape(12.dp),
                    colors = CardDefaults.cardColors(
                        containerColor = DriftlessColors.Amber.copy(alpha = 0.14f),
                    ),
                    border = BorderStroke(1.dp, DriftlessColors.Amber),
                ) {
                    Text(
                        text = uiState.errorMessage,
                        color = DriftlessColors.TextPrimary,
                        fontSize = 13.sp,
                        modifier = Modifier.padding(12.dp),
                    )
                }
            }

            // Live Telemetry Card
            Card(
                modifier = Modifier.fillMaxWidth(),
                shape = RoundedCornerShape(16.dp),
                colors = CardDefaults.cardColors(containerColor = DriftlessColors.Surface),
            ) {
                Column(modifier = Modifier.padding(14.dp)) {
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.SpaceBetween,
                        verticalAlignment = Alignment.CenterVertically,
                    ) {
                        Text(
                            text = if (uiState.running) uiState.statusMessage else "Disconnected",
                            fontWeight = FontWeight.SemiBold,
                            fontSize = 14.sp,
                            color = when {
                                !uiState.running -> DriftlessColors.TextMuted
                                uiState.telemetry.poorSignal -> DriftlessColors.Crimson
                                uiState.telemetry.connected -> DriftlessColors.Emerald
                                else -> DriftlessColors.Cyan
                            },
                        )
                    }

                    Spacer(Modifier.height(10.dp))
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.spacedBy(8.dp),
                    ) {
                        MetricTile(
                            label = "RTT",
                            value = "${"%.1f".format(uiState.telemetry.rttMs)} ms",
                            modifier = Modifier.weight(1f),
                        )
                        MetricTile(
                            label = "Jitter",
                            value = "${"%.1f".format(uiState.telemetry.jitterMs)} ms",
                            modifier = Modifier.weight(1f),
                        )
                        MetricTile(
                            label = "Loss",
                            value = "${"%.1f".format(uiState.telemetry.lossPct)}%",
                            modifier = Modifier.weight(1f),
                        )
                        val effBuf = if (uiState.telemetry.connected) uiState.telemetry.targetBufferMs else targetBufferMs
                        val bufLabel = if (effBuf > targetBufferMs) {
                            "${uiState.telemetry.bufferFillMs}/${effBuf}ms*"
                        } else {
                            "${uiState.telemetry.bufferFillMs}/${targetBufferMs}ms"
                        }
                        MetricTile(
                            label = "Buffer",
                            value = bufLabel,
                            modifier = Modifier.weight(1f),
                        )
                    }
                    if (uiState.running) {
                        Spacer(Modifier.height(6.dp))
                        Text(
                            text = "Dropped stale: ${uiState.telemetry.lateDrops} frames • Audio out est: ${"%.1f".format(uiState.telemetry.outputLatencyMs)} ms",
                            fontSize = 11.sp,
                            color = DriftlessColors.TextMuted,
                        )
                    }
                }
            }

            // Discovered PCs on Wi-Fi
            if (!discoveryError.isNullOrBlank()) {
                Text(
                    text = "LAN discovery inactive ($discoveryError) — enter IP or scan QR.",
                    fontSize = 11.sp,
                    color = DriftlessColors.TextMuted,
                )
            }
            if (discoveredPcs.isNotEmpty()) {
                Text(
                    text = "Discovered on Same Wi-Fi",
                    fontWeight = FontWeight.SemiBold,
                    fontSize = 13.sp,
                    color = DriftlessColors.TextMuted,
                )
                for (pc in discoveredPcs) {
                    Card(
                        modifier = Modifier.fillMaxWidth(),
                        shape = RoundedCornerShape(14.dp),
                        colors = CardDefaults.cardColors(containerColor = DriftlessColors.SurfaceAlt),
                    ) {
                        Column(modifier = Modifier.padding(12.dp)) {
                            Row(verticalAlignment = Alignment.CenterVertically) {
                                Icon(Icons.Default.Computer, null, tint = DriftlessColors.Cyan, modifier = Modifier.size(18.dp))
                                Spacer(Modifier.width(8.dp))
                                Text(pc.hostname, fontWeight = FontWeight.SemiBold, color = DriftlessColors.TextPrimary)
                            }
                            Spacer(Modifier.height(6.dp))
                            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                                AssistChip(
                                    onClick = { onSelectHostPreset(pc.lanIp, pc.port, pc.tokenHex) },
                                    label = { Text("LAN: ${pc.lanIp}") },
                                )
                                if (pc.tailscaleIp.isNotBlank()) {
                                    AssistChip(
                                        onClick = { onSelectHostPreset(pc.tailscaleIp, pc.port, pc.tokenHex) },
                                        label = { Text("Tailscale: ${pc.tailscaleIp}") },
                                    )
                                }
                            }
                        }
                    }
                }
            }

            // Saved Hosts (Tailscale / Recent)
            if (savedHosts.isNotEmpty()) {
                Text(
                    text = "Saved PCs (LAN & Tailscale)",
                    fontWeight = FontWeight.SemiBold,
                    fontSize = 13.sp,
                    color = DriftlessColors.TextMuted,
                )
                Row(
                    modifier = Modifier
                        .fillMaxWidth()
                        .horizontalScroll(rememberScrollState()),
                    horizontalArrangement = Arrangement.spacedBy(8.dp),
                ) {
                    for (h in savedHosts) {
                        if (h.lanIp.isNotBlank()) {
                            AssistChip(
                                onClick = { onSelectHostPreset(h.lanIp, h.port, h.tokenHex) },
                                label = { Text("${h.name} (${h.lanIp})") },
                            )
                        }
                        if (h.tailscaleIp.isNotBlank()) {
                            AssistChip(
                                onClick = { onSelectHostPreset(h.tailscaleIp, h.port, h.tokenHex) },
                                label = { Text("${h.name} TS (${h.tailscaleIp})") },
                            )
                        }
                    }
                }
            }

            // Connection & Tailscale IP Form
            Card(
                modifier = Modifier.fillMaxWidth(),
                shape = RoundedCornerShape(16.dp),
                colors = CardDefaults.cardColors(containerColor = DriftlessColors.Surface),
            ) {
                Column(
                    modifier = Modifier.padding(14.dp),
                    verticalArrangement = Arrangement.spacedBy(10.dp),
                ) {
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.SpaceBetween,
                        verticalAlignment = Alignment.CenterVertically,
                    ) {
                        Text(
                            text = "PC Address (LAN or Tailscale IP)",
                            fontWeight = FontWeight.SemiBold,
                            fontSize = 14.sp,
                            color = DriftlessColors.TextPrimary,
                        )
                        OutlinedButton(onClick = onScanQr) {
                            Icon(Icons.Default.QrCodeScanner, null, modifier = Modifier.size(16.dp))
                            Spacer(Modifier.width(6.dp))
                            Text("Scan QR", fontSize = 12.sp)
                        }
                    }

                    OutlinedTextField(
                        value = hostIp,
                        onValueChange = onHostIpChange,
                        label = { Text("IP or Tailscale MagicDNS (e.g. 100.90.11.42)") },
                        singleLine = true,
                        enabled = !uiState.running,
                        modifier = Modifier.fillMaxWidth(),
                    )

                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.spacedBy(8.dp),
                    ) {
                        OutlinedTextField(
                            value = portText,
                            onValueChange = onPortChange,
                            label = { Text("Port") },
                            singleLine = true,
                            enabled = !uiState.running,
                            keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Number),
                            modifier = Modifier.weight(0.35f),
                        )
                        OutlinedTextField(
                            value = tokenHex,
                            onValueChange = onTokenChange,
                            label = { Text("Session Token (hex)") },
                            singleLine = true,
                            enabled = !uiState.running,
                            modifier = Modifier.weight(0.65f),
                        )
                    }

                    Text(
                        text = "Hard Latency Cap (Drop-Over-Delay)",
                        fontSize = 12.sp,
                        color = DriftlessColors.TextMuted,
                    )
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.spacedBy(8.dp),
                    ) {
                        listOf(10 to "10ms Ultra", 15 to "15ms Strict", 20 to "20ms", 30 to "30ms").forEach { (ms, lbl) ->
                            FilterChip(
                                selected = targetBufferMs == ms,
                                onClick = { onBufferMsChange(ms) },
                                label = { Text(lbl, fontSize = 11.sp) },
                            )
                        }
                    }
                }
            }

            // Built-in Phone Mic -> PC Virtual Mic Card (Preserves A2DP Stereo)
            Card(
                modifier = Modifier.fillMaxWidth(),
                shape = RoundedCornerShape(16.dp),
                colors = CardDefaults.cardColors(containerColor = DriftlessColors.Surface),
            ) {
                Column(
                    modifier = Modifier.padding(14.dp),
                    verticalArrangement = Arrangement.spacedBy(8.dp),
                ) {
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.SpaceBetween,
                    ) {
                        Row(
                            verticalAlignment = Alignment.CenterVertically,
                            modifier = Modifier.weight(1f),
                        ) {
                            Icon(
                                imageVector = if (micEnabled && !micMuted) Icons.Default.Mic else Icons.Default.MicOff,
                                contentDescription = null,
                                tint = if (micEnabled && !micMuted) DriftlessColors.Emerald else DriftlessColors.TextMuted,
                                modifier = Modifier.size(22.dp),
                            )
                            Spacer(Modifier.width(10.dp))
                            Column {
                                Text(
                                    text = "Phone Mic → PC (Driftless_Phone_Mic)",
                                    fontWeight = FontWeight.SemiBold,
                                    fontSize = 14.sp,
                                    color = DriftlessColors.TextPrimary,
                                )
                                Text(
                                    text = "Uses phone built-in mic so headset stays in A2DP stereo.",
                                    fontSize = 11.sp,
                                    color = DriftlessColors.TextMuted,
                                )
                            }
                        }
                        Switch(
                            checked = micEnabled,
                            onCheckedChange = onMicToggle,
                        )
                    }

                    if (micEnabled) {
                        Row(
                            modifier = Modifier.fillMaxWidth(),
                            verticalAlignment = Alignment.CenterVertically,
                            horizontalArrangement = Arrangement.spacedBy(10.dp),
                        ) {
                            LinearProgressIndicator(
                                progress = {
                                    if (micMuted) 0f else (uiState.telemetry.micLevelPct / 100f).coerceIn(0f, 1f)
                                },
                                modifier = Modifier
                                    .weight(1f)
                                    .height(8.dp),
                                color = if (micMuted) DriftlessColors.Amber else DriftlessColors.Emerald,
                                trackColor = DriftlessColors.SurfaceAlt,
                            )
                            OutlinedButton(onClick = onMicMuteToggle) {
                                Text(if (micMuted) "Unmute" else "Mute", fontSize = 12.sp)
                            }
                        }
                        Text(
                            text = "Vocal Boost (HPF + Presence + AGC + Limiter)",
                            fontSize = 11.sp,
                            color = DriftlessColors.TextMuted,
                        )
                        Row(
                            modifier = Modifier.fillMaxWidth(),
                            horizontalArrangement = Arrangement.spacedBy(8.dp),
                        ) {
                            listOf(0 to "Natural", 1 to "Clear", 2 to "Far-Field").forEach { (mode, lbl) ->
                                FilterChip(
                                    selected = micBoostMode == mode,
                                    onClick = { onMicBoostChange(mode) },
                                    label = { Text(lbl, fontSize = 11.sp) },
                                )
                            }
                        }
                    }
                }
            }

            // Primary Connect / Stop Button
            Button(
                onClick = onConnectToggle,
                enabled = uiState.running || hostIp.isNotBlank(),
                modifier = Modifier
                    .fillMaxWidth()
                    .height(54.dp),
                shape = RoundedCornerShape(14.dp),
                colors = ButtonDefaults.buttonColors(
                    containerColor = if (uiState.running) DriftlessColors.Crimson else DriftlessColors.Cyan,
                    contentColor = if (uiState.running) Color.White else DriftlessColors.Background,
                ),
            ) {
                Icon(
                    imageVector = if (uiState.running) Icons.Default.Stop else Icons.Default.PlayArrow,
                    contentDescription = null,
                )
                Spacer(Modifier.width(8.dp))
                Text(
                    text = if (uiState.running) "Disconnect Bridge" else "Connect Audio Bridge",
                    fontSize = 16.sp,
                    fontWeight = FontWeight.Bold,
                )
            }
            Spacer(Modifier.height(12.dp))
        }
    }
}

@Composable
private fun MetricTile(label: String, value: String, modifier: Modifier = Modifier) {
    Card(
        modifier = modifier,
        shape = RoundedCornerShape(10.dp),
        colors = CardDefaults.cardColors(containerColor = DriftlessColors.SurfaceAlt),
    ) {
        Column(
            modifier = Modifier.padding(vertical = 8.dp, horizontal = 6.dp),
            horizontalAlignment = Alignment.CenterHorizontally,
        ) {
            Text(label, fontSize = 10.sp, color = DriftlessColors.TextMuted)
            Text(value, fontSize = 13.sp, fontWeight = FontWeight.Bold, color = DriftlessColors.TextPrimary)
        }
    }
}
