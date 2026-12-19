package com.shivakashyap.prismrender

import android.app.ActivityManager
import android.content.Context
import android.os.Build
import android.os.PowerManager

data class DeviceTelemetry(
    val usedRamMb: Long,
    val totalRamMb: Long,
    val thermalLabel: String,
    val thermalSevere: Boolean
)

class TelemetryMonitor(private val context: Context) {
    fun sample(): DeviceTelemetry {
        val am = context.getSystemService(Context.ACTIVITY_SERVICE) as ActivityManager
        val mi = ActivityManager.MemoryInfo()
        am.getMemoryInfo(mi)
        val totalMb = mi.totalMem / (1024 * 1024)
        val usedMb = (mi.totalMem - mi.availMem) / (1024 * 1024)

        var thermalLabel = "Nominal"
        var severe = false
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
            val pm = context.getSystemService(Context.POWER_SERVICE) as PowerManager
            when (pm.currentThermalStatus) {
                PowerManager.THERMAL_STATUS_NONE -> thermalLabel = "Cool"
                PowerManager.THERMAL_STATUS_LIGHT -> thermalLabel = "Warm"
                PowerManager.THERMAL_STATUS_MODERATE -> thermalLabel = "Moderate"
                PowerManager.THERMAL_STATUS_SEVERE -> { thermalLabel = "Severe"; severe = true }
                PowerManager.THERMAL_STATUS_CRITICAL, PowerManager.THERMAL_STATUS_EMERGENCY -> {
                    thermalLabel = "Critical"; severe = true
                }
            }
        }
        return DeviceTelemetry(usedMb, totalMb, thermalLabel, severe)
    }
}
