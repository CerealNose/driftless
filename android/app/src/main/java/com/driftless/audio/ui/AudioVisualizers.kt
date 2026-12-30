package com.driftless.audio.ui

import androidx.compose.animation.animateColorAsState
import androidx.compose.animation.core.FastOutSlowInEasing
import androidx.compose.animation.core.LinearEasing
import androidx.compose.animation.core.RepeatMode
import androidx.compose.animation.core.Spring
import androidx.compose.animation.core.animateFloat
import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.animation.core.infiniteRepeatable
import androidx.compose.animation.core.rememberInfiniteTransition
import androidx.compose.animation.core.spring
import androidx.compose.animation.core.tween
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsPressedAsState
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.BasicTextField
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.composed
import androidx.compose.ui.focus.onFocusChanged
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import kotlin.math.PI
import kotlin.math.abs
import kotlin.math.sin

/**
 * 4-bar fluid audio equalizer rendered in a circular well.
 * Smoothly animates when streaming and settles cleanly to an idle crest when stopped.
 */
@Composable
fun AnimatedEqualizerBadge(
    active: Boolean,
    poorSignal: Boolean,
    modifier: Modifier = Modifier,
) {
    val envelope by animateFloatAsState(
        targetValue = if (active) 1f else 0f,
        animationSpec = spring(stiffness = Spring.StiffnessMediumLow),
        label = "eqEnvelope",
    )
    val phaseTransition = rememberInfiniteTransition(label = "eqWave")
    val phase by phaseTransition.animateFloat(
        initialValue = 0f,
        targetValue = (2f * PI).toFloat(),
        animationSpec = infiniteRepeatable(
            animation = tween(durationMillis = 1200, easing = LinearEasing),
            repeatMode = RepeatMode.Restart,
        ),
        label = "eqPhase",
    )
    val barColor by animateColorAsState(
        targetValue = when {
            active && poorSignal -> DriftlessColors.Crimson
            active -> DriftlessColors.Emerald
            else -> DriftlessColors.Periwinkle
        },
        animationSpec = tween(260),
        label = "eqBarColor",
    )

    Surface(
        modifier = modifier.size(40.dp),
        shape = CircleShape,
        color = DriftlessColors.SurfaceAlt,
        border = BorderStroke(1.dp, DriftlessColors.BorderSubtle),
    ) {
        Box(contentAlignment = Alignment.Center) {
            Canvas(modifier = Modifier.size(18.dp)) {
                val barCount = 4
                val gap = size.width * 0.14f
                val barW = (size.width - gap * (barCount - 1)) / barCount
                val idleRatios = floatArrayOf(0.42f, 0.85f, 0.60f, 0.35f)
                val phaseOffsets = floatArrayOf(0.0f, 1.3f, 2.5f, 3.8f)

                for (i in 0 until barCount) {
                    val dynamicRatio = 0.25f + 0.72f * (0.5f + 0.5f * sin(phase + phaseOffsets[i]))
                    val ratio = idleRatios[i] * (1f - envelope) + dynamicRatio * envelope
                    val barH = (size.height * ratio).coerceAtLeast(barW)
                    val top = (size.height - barH) * 0.5f
                    val left = i * (barW + gap)
                    drawRoundRect(
                        color = if (i == 2 && active && !poorSignal) DriftlessColors.Emerald else barColor,
                        topLeft = Offset(left, top),
                        size = Size(barW, barH),
                        cornerRadius = CornerRadius(barW / 2f, barW / 2f),
                    )
                }
            }
        }
    }
}

/**
 * 16-bar reactive microphone VU meter with smooth decay and muted indicator tint.
 */
@Composable
fun MicVuSpectrum(
    levelPct: Int,
    muted: Boolean,
    modifier: Modifier = Modifier,
) {
    val normalizedTarget = if (muted) 0f else (levelPct / 100f).coerceIn(0f, 1f)
    val smoothLevel by animateFloatAsState(
        targetValue = normalizedTarget,
        animationSpec = tween(durationMillis = 90, easing = FastOutSlowInEasing),
        label = "micVuLevel",
    )
    val activeColor by animateColorAsState(
        targetValue = if (muted) DriftlessColors.Amber else DriftlessColors.Emerald,
        animationSpec = tween(220),
        label = "micVuColor",
    )

    Surface(
        modifier = modifier.height(34.dp),
        shape = RoundedCornerShape(12.dp),
        color = DriftlessColors.SurfaceAlt,
    ) {
        Canvas(
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = 10.dp, vertical = 7.dp),
        ) {
            val barCount = 16
            val gap = 4.dp.toPx()
            val barW = ((size.width - gap * (barCount - 1)) / barCount).coerceAtLeast(2f)
            val center = (barCount - 1) / 2f

            for (i in 0 until barCount) {
                val distNorm = abs(i - center) / center
                val bellWeight = 1f - 0.55f * distNorm
                val threshold = (i + 1) / barCount.toFloat()
                val lit = !muted && smoothLevel >= threshold * 0.65f
                val heightFrac = if (muted) {
                    0.18f
                } else {
                    (0.18f + smoothLevel * bellWeight * 0.82f).coerceIn(0.18f, 1f)
                }
                val barH = size.height * heightFrac
                val top = (size.height - barH) * 0.5f
                val left = i * (barW + gap)

                drawRoundRect(
                    color = if (lit) activeColor else DriftlessColors.SurfaceElevated,
                    topLeft = Offset(left, top),
                    size = Size(barW, barH),
                    cornerRadius = CornerRadius(barW / 2f, barW / 2f),
                )
            }
        }
    }
}

/**
 * Borderless tonal input field matching the obsidian-violet card language.
 */
@Composable
fun TonalInputWell(
    label: String,
    value: String,
    onValueChange: (String) -> Unit,
    placeholder: String,
    modifier: Modifier = Modifier,
    enabled: Boolean = true,
    monospace: Boolean = false,
    keyboardOptions: KeyboardOptions = KeyboardOptions.Default,
    keyboardActions: KeyboardActions = KeyboardActions.Default,
) {
    var focused by remember { mutableStateOf(false) }
    val borderColor by animateColorAsState(
        targetValue = when {
            !enabled -> Color.Transparent
            focused -> DriftlessColors.Periwinkle.copy(alpha = 0.6f)
            else -> DriftlessColors.BorderSubtle
        },
        animationSpec = tween(180),
        label = "inputBorder",
    )

    Column(modifier = modifier) {
        Text(
            text = label,
            fontSize = 12.sp,
            color = DriftlessColors.TextMuted,
        )
        Spacer(Modifier.height(5.dp))
        Surface(
            shape = RoundedCornerShape(14.dp),
            color = DriftlessColors.SurfaceAlt,
            border = BorderStroke(1.dp, borderColor),
            modifier = Modifier.fillMaxWidth(),
        ) {
            Box(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(horizontal = 14.dp, vertical = 12.dp),
                contentAlignment = Alignment.CenterStart,
            ) {
                if (value.isEmpty()) {
                    Text(
                        text = placeholder,
                        fontSize = 14.sp,
                        fontFamily = if (monospace) FontFamily.Monospace else FontFamily.Default,
                        color = DriftlessColors.TextMuted.copy(alpha = 0.65f),
                    )
                }
                BasicTextField(
                    value = value,
                    onValueChange = onValueChange,
                    enabled = enabled,
                    singleLine = true,
                    textStyle = TextStyle(
                        fontSize = 14.sp,
                        fontWeight = FontWeight.Medium,
                        fontFamily = if (monospace) FontFamily.Monospace else FontFamily.Default,
                        fontFeatureSettings = "tnum",
                        color = if (enabled) DriftlessColors.TextPrimary else DriftlessColors.TextMuted,
                    ),
                    cursorBrush = SolidColor(DriftlessColors.Periwinkle),
                    keyboardOptions = keyboardOptions,
                    keyboardActions = keyboardActions,
                    modifier = Modifier
                        .fillMaxWidth()
                        .onFocusChanged { focused = it.isFocused },
                )
            }
        }
    }
}

/**
 * Tactile spring scale feedback on press without interfering with clickables.
 */
fun Modifier.springPressScale(
    interactionSource: MutableInteractionSource,
    pressedScale: Float = 0.97f,
): Modifier = composed {
    val pressed by interactionSource.collectIsPressedAsState()
    val scale by animateFloatAsState(
        targetValue = if (pressed) pressedScale else 1f,
        animationSpec = spring(
            dampingRatio = Spring.DampingRatioMediumBouncy,
            stiffness = Spring.StiffnessMedium,
        ),
        label = "pressScale",
    )
    graphicsLayer {
        scaleX = scale
        scaleY = scale
    }
}
