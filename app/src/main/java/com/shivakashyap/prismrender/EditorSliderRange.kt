package com.shivakashyap.prismrender

import kotlin.math.round

/** A local drag window around a typed value. Typing never changes the value. */
data class EditorSliderRange(val minimum: Double, val maximum: Double) {
    fun value(progress: Int): Double = minimum+(maximum-minimum)*progress.coerceIn(0,1000)/1000.0
    fun progress(value: Double): Int = if(maximum==minimum) 0 else
        round((value-minimum)/(maximum-minimum)*1000).toInt().coerceIn(0,1000)
    data class Spec(val minimum: Double, val maximum: Double, val span: Double, val minimumPositive: Double=0.0) {
        fun around(value: Double): EditorSliderRange {
            require(value.isFinite() && value in minimum..maximum) { "Enter a valid number before dragging" }
            return EditorSliderRange((value-span).coerceAtLeast(minimum),(value+span).coerceAtMost(maximum))
        }
        fun quantize(value: Double): Double {
            val rounded=(round(value*1000)/1000).coerceIn(minimum,maximum)
            return if(rounded>0 && rounded<minimumPositive)minimumPositive else rounded
        }
    }
}
