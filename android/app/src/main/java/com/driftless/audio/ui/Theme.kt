package com.driftless.audio.ui

import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.darkColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.ui.graphics.Color

object DriftlessColors {
    val Background = Color(0xFF0B101B)
    val Surface = Color(0xFF131B2E)
    val SurfaceAlt = Color(0xFF1A243B)
    val Cyan = Color(0xFF22D3EE)
    val Emerald = Color(0xFF10B981)
    val Amber = Color(0xFFF59E0B)
    val Crimson = Color(0xFFEF4444)
    val TextPrimary = Color(0xFFF8FAFC)
    val TextMuted = Color(0xFF94A3B8)
}

private val DarkScheme = darkColorScheme(
    primary = DriftlessColors.Cyan,
    onPrimary = DriftlessColors.Background,
    secondary = DriftlessColors.Emerald,
    background = DriftlessColors.Background,
    surface = DriftlessColors.Surface,
    surfaceVariant = DriftlessColors.SurfaceAlt,
    onBackground = DriftlessColors.TextPrimary,
    onSurface = DriftlessColors.TextPrimary,
    error = DriftlessColors.Crimson,
)

@Composable
fun DriftlessTheme(content: @Composable () -> Unit) {
    MaterialTheme(
        colorScheme = DarkScheme,
        content = content,
    )
}
