package com.shivakashyap.prismrender

import kotlin.math.floor
import kotlin.math.roundToInt

/** Matches the export's rounded frame count and stabilizes exact n/fps seeks. */
class EditorFrameTime(val duration: Double,val fps: Int) {
    init {require(duration.isFinite() && duration>0 && duration<=7200 && fps in 1..120)}
    val count=(duration*fps).roundToInt().coerceAtLeast(1)
    fun frame(seconds: Double): Int {
        require(seconds.isFinite()) {"Enter finite preview seconds"}
        return floor(seconds.coerceIn(0.0,duration)*fps+1e-7).toInt().coerceIn(0,count-1)
    }
    fun seconds(frame: Int)=frame.coerceIn(0,count-1).toDouble()/fps
    fun step(seconds: Double,delta: Int)=seconds((frame(seconds).toLong()+delta).coerceIn(0L,(count-1).toLong()).toInt())
    fun adjacentKey(times: List<Double>,seconds: Double,direction: Int): Int? {
        require(direction== -1 || direction==1)
        require(times.all {it.isFinite() && it in 0.0..duration})
        val current=frame(seconds)
        val candidates=times.indices.filter {if(direction>0)frame(times[it])>current else frame(times[it])<current}
        return if(direction>0)candidates.minByOrNull {times[it]} else candidates.maxByOrNull {times[it]}
    }
}
