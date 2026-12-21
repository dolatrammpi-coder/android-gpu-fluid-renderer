package com.shivakashyap.prismrender

import kotlin.math.round

/** Pure precision rules shared by touch handles and their JVM tests. */
object EditorPrecision {
    data class Snap(val metres: Double,val degrees: Double,val scale: Double) {
        fun validate() {
            require(metres.isFinite() && metres in .001..1000.0)
            require(degrees.isFinite() && degrees in .1..180.0)
            require(scale.isFinite() && scale in .001..10.0)
        }
    }
    val presets=listOf(
        Snap(.1,5.0,.05),
        Snap(.5,15.0,.1),
        Snap(1.0,45.0,.25)
    )
    fun snap(values: List<Double>,mode: String,preset: Snap,axis: Int?=null): List<Double> {
        require(values.size==9);preset.validate()
        require(axis==null || axis in 0..2)
        val result=values.toMutableList()
        val (offset,step)=when(mode) {
            "Move" -> 0 to preset.metres
            "Rotate" -> 3 to preset.degrees
            "Scale" -> 6 to preset.scale
            else -> return values
        }
        for(i in if(axis==null)(offset until offset+3) else (offset+axis..offset+axis)) {
            result[i]=round(result[i]/step)*step
            if(result[i]==0.0)result[i]=0.0 // normalize -0.0 for fields and JSON
            if(offset==6)result[i]=result[i].coerceIn(.001,1000.0)
        }
        return result
    }
}
