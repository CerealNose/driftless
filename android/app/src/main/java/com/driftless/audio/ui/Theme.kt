package com.driftless.audio.ui

import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Shapes
import androidx.compose.material3.Typography
import androidx.compose.material3.darkColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp

object DriftlessColors {
    val Background = Color(0xFF0E0D15)
    val HeaderScrim = Color(0xF00E0D15)
    val Surface = Color(0xFF181622)
    val SurfaceAlt = Color(0xFF232032)
    val SurfaceElevated = Color(0xFF2B2740)
    val BorderSubtle = Color(0xFF262336)
    val BorderActive = Color(0xFF423B63)

    val Periwinkle = Color(0xFFBEB5FF)
    val PeriwinkleSoft = Color(0xFFDAD4FF)
    val AccentInk = Color(0xFF12101B)

    val Cyan = Color(0xFF38BDF8)
    val Emerald = Color(0xFF34D399)
    val Amber = Color(0xFFFBBF24)
    val Crimson = Color(0xFFF87171)

    val TextPrimary = Color(0xFFF4F3FA)
    val TextSecondary = Color(0xFFC5C1D8)
    val TextMuted = Color(0xFF928EAD)
}

private val DarkScheme = darkColorScheme(
    primary = DriftlessColors.Periwinkle,
    onPrimary = DriftlessColors.AccentInk,
    secondary = DriftlessColors.Emerald,
    onSecondary = Color(0xFF071A12),
    tertiary = DriftlessColors.Cyan,
    background = DriftlessColors.Background,
    surface = DriftlessColors.Surface,
    surfaceVariant = DriftlessColors.SurfaceAlt,
    onBackground = DriftlessColors.TextPrimary,
    onSurface = DriftlessColors.TextPrimary,
    onSurfaceVariant = DriftlessColors.TextMuted,
    outline = DriftlessColors.BorderSubtle,
    error = DriftlessColors.Crimson,
)

private val DriftlessShapes = Shapes(
    small = RoundedCornerShape(12.dp),
    medium = RoundedCornerShape(18.dp),
    large = RoundedCornerShape(24.dp),
)

private val DriftlessTypography = Typography(
    titleLarge = TextStyle(
        fontSize = 20.sp,
        fontWeight = FontWeight.Bold,
        letterSpacing = (-0.3).sp,
        color = DriftlessColors.TextPrimary,
    ),
    titleMedium = TextStyle(
        fontSize = 15.sp,
        fontWeight = FontWeight.SemiBold,
        color = DriftlessColors.TextPrimary,
    ),
    bodyMedium = TextStyle(
        fontSize = 13.sp,
        color = DriftlessColors.TextPrimary,
    ),
    labelMedium = TextStyle(
        fontSize = 12.sp,
        fontWeight = FontWeight.Medium,
        color = DriftlessColors.TextMuted,
    ),
)

val TabularMetricStyle = TextStyle(
    fontSize = 14.sp,
    fontWeight = FontWeight.Bold,
    fontFeatureSettings = "tnum",
    color = DriftlessColors.TextPrimary,
)

@Composable
fun DriftlessTheme(content: @Composable () -> Unit) {
    MaterialTheme(
        colorScheme = DarkScheme,
        shapes = DriftlessShapes,
        typography = DriftlessTypography,
        content = content,
    )
}
