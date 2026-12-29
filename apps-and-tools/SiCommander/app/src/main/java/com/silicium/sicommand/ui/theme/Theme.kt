package com.silicium.sicommand.ui.theme

import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Typography
import androidx.compose.material3.darkColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.sp

object SiColors {
    val Obsidian = Color(0xFF0B0F14)
    val Surface = Color(0xFF121821)
    val Card = Color(0xFF161E29)
    val CardElevated = Color(0xFF1C2634)
    val Border = Color(0xFF263345)
    val Cyan = Color(0xFF38BDF8)
    val CyanDark = Color(0xFF0C2A3E)
    val Emerald = Color(0xFF22C55E)
    val EmeraldDark = Color(0xFF0E2B1A)
    val Amber = Color(0xFFF59E0B)
    val AmberDark = Color(0xFF30220A)
    val Coral = Color(0xFFEF4444)
    val CoralDark = Color(0xFF321214)
    val TextPrimary = Color(0xFFE6EDF5)
    val TextSecondary = Color(0xFF91A3B8)
    val TextMuted = Color(0xFF64748B)
}

private val SiDarkColorScheme = darkColorScheme(
    primary = SiColors.Cyan,
    onPrimary = Color(0xFF04131E),
    primaryContainer = SiColors.CyanDark,
    onPrimaryContainer = SiColors.Cyan,
    secondary = SiColors.Emerald,
    onSecondary = Color(0xFF04180C),
    secondaryContainer = SiColors.EmeraldDark,
    onSecondaryContainer = SiColors.Emerald,
    tertiary = SiColors.Amber,
    onTertiary = Color(0xFF1E1302),
    error = SiColors.Coral,
    onError = Color(0xFFFFFFFF),
    errorContainer = SiColors.CoralDark,
    onErrorContainer = SiColors.Coral,
    background = SiColors.Obsidian,
    onBackground = SiColors.TextPrimary,
    surface = SiColors.Surface,
    onSurface = SiColors.TextPrimary,
    surfaceVariant = SiColors.Card,
    onSurfaceVariant = SiColors.TextSecondary,
    outline = SiColors.Border
)

private val SiTypography = Typography(
    headlineSmall = TextStyle(
        fontWeight = FontWeight.Bold,
        fontSize = 22.sp,
        lineHeight = 28.sp,
        color = SiColors.TextPrimary
    ),
    titleMedium = TextStyle(
        fontWeight = FontWeight.SemiBold,
        fontSize = 16.sp,
        lineHeight = 22.sp,
        color = SiColors.TextPrimary
    ),
    titleSmall = TextStyle(
        fontWeight = FontWeight.SemiBold,
        fontSize = 14.sp,
        lineHeight = 20.sp,
        color = SiColors.TextPrimary
    ),
    bodyMedium = TextStyle(
        fontWeight = FontWeight.Normal,
        fontSize = 14.sp,
        lineHeight = 20.sp,
        color = SiColors.TextPrimary
    ),
    bodySmall = TextStyle(
        fontWeight = FontWeight.Normal,
        fontSize = 12.sp,
        lineHeight = 16.sp,
        color = SiColors.TextSecondary
    ),
    labelMedium = TextStyle(
        fontWeight = FontWeight.Medium,
        fontSize = 12.sp,
        lineHeight = 16.sp,
        fontFamily = FontFamily.SansSerif
    ),
    labelSmall = TextStyle(
        fontWeight = FontWeight.SemiBold,
        fontSize = 10.sp,
        lineHeight = 14.sp,
        letterSpacing = 0.5.sp
    )
)

@Composable
fun SiCommanderTheme(content: @Composable () -> Unit) {
    MaterialTheme(
        colorScheme = SiDarkColorScheme,
        typography = SiTypography,
        content = content
    )
}
