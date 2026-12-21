package com.shivakashyap.prismrender

import kotlin.math.*

/** Y-up navigation for a fixed editor shot. All returned poses pass native camera limits. */
object CameraNavigation {
    private fun distance(c: SceneEditorSession.Camera) = sqrt((0..2).sumOf {(c.position[it]-c.target[it]).pow(2)})
    private fun checked(c: SceneEditorSession.Camera) = c.also {it.validate()}
    fun orbit(c: SceneEditorSession.Camera, yawDegrees: Double, pitchDegrees: Double): SceneEditorSession.Camera {
        c.validate()
        require(yawDegrees.isFinite() && abs(yawDegrees)<=180 && pitchDegrees.isFinite() && abs(pitchDegrees)<=180)
        val d=(0..2).map {c.position[it]-c.target[it]};val radius=distance(c)
        val yaw=atan2(d[0],d[2])+Math.toRadians(yawDegrees)
        val pitch=(asin((d[1]/radius).coerceIn(-1.0,1.0))+Math.toRadians(pitchDegrees))
            .coerceIn(Math.toRadians(-85.0),Math.toRadians(85.0))
        val offset=listOf(radius*cos(pitch)*sin(yaw),radius*sin(pitch),radius*cos(pitch)*cos(yaw))
        return checked(c.copy(position=(0..2).map {c.target[it]+offset[it]}))
    }
    fun pan(c: SceneEditorSession.Camera, horizontal: Double, vertical: Double): SceneEditorSession.Camera {
        c.validate()
        require(horizontal.isFinite() && abs(horizontal)<=1 && vertical.isFinite() && abs(vertical)<=1)
        val d=(0..2).map {c.position[it]-c.target[it]};val radius=distance(c)
        val ground=hypot(d[0],d[2])
        val right=listOf(d[2]/ground,0.0,-d[0]/ground)
        val up=listOf(-d[1]*d[0]/(radius*ground),ground/radius,-d[1]*d[2]/(radius*ground))
        val step=if(c.orthoHeight>0)c.orthoHeight else radius
        val shift=(0..2).map {step*(horizontal*right[it]+vertical*up[it])}
        return checked(c.copy(position=(0..2).map {c.position[it]+shift[it]},target=(0..2).map {c.target[it]+shift[it]}))
    }
    fun zoom(c: SceneEditorSession.Camera, factor: Double): SceneEditorSession.Camera {
        c.validate();require(factor.isFinite() && factor in .5..2.0)
        if(c.orthoHeight>0)return checked(c.copy(orthoHeight=(c.orthoHeight*factor).coerceIn(.01,1000.0)))
        val radius=distance(c)
        val next=(radius*factor).coerceIn(.02,1000.0)
        return checked(c.copy(position=(0..2).map {c.target[it]+(c.position[it]-c.target[it])*next/radius}))
    }
}
