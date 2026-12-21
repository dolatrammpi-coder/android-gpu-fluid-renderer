package com.shivakashyap.prismrender

import android.content.Context
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.graphics.Path
import android.view.MotionEvent
import android.view.View
import org.json.JSONArray
import org.json.JSONObject
import kotlin.math.*

/** Preview-only world-axis handles. Picking uses projected mesh bounds, not GPU pixel IDs. */
class EditorHandlesView(context: Context,private val selected: ()->Pair<Int,Int>,private val mode: ()->String,
    private val pick: (JSONObject)->Unit,private val start: ()->List<Double>,
    private val drag: (List<Double>,Boolean)->Unit,private val cancel: ()->Unit) : View(context) {
    private var nodes=JSONArray()
    private val paint=Paint(Paint.ANTI_ALIAS_FLAG)
    private var origin=Pair(0f,0f)
    private var axes=List(3){Pair(0f,0f)}
    private var units=List(3){1f}
    private var rawAxes=List(3){Pair(0f,0f)}
    private var rings=List(3){emptyList<Pair<Float,Float>>()}
    private var angleTracking=false;private var lastAngle=0.0;private var totalAngle=0.0
    private var rotationCenter=Pair(0f,0f);private var rotationA=Pair(0f,0f);private var rotationB=Pair(0f,0f)
    private fun rotationAngle(x:Float,y:Float):Double {
        val dx=x-rotationCenter.first;val dy=y-rotationCenter.second
        val determinant=rotationA.first*rotationB.second-rotationA.second*rotationB.first
        val a=(dx*rotationB.second-dy*rotationB.first)/determinant
        val b=(dy*rotationA.first-dx*rotationA.second)/determinant
        return atan2(b.toDouble(),a.toDouble())
    }
    private var hasHandles=false
    private var axis=-1
    private var downX=0f;private var downY=0f
    private var gestureAxis=Pair(0f,0f);private var gestureUnits=1f
    private var before=emptyList<Double>();private var latest=emptyList<Double>()
    private val density=resources.displayMetrics.density
    fun update(snapshot: JSONObject) {nodes=snapshot.optJSONArray("nodes") ?: JSONArray();invalidate()}
    private fun x(n: Double)=((n+1)*width*.5).toFloat()
    private fun y(n: Double)=((1-n)*height*.5).toFloat()
    override fun onDraw(canvas: Canvas) {
        super.onDraw(canvas)
        hasHandles=false
        val s=selected()
        val node=(0 until nodes.length()).map {nodes.getJSONObject(it)}.firstOrNull {it.getInt("model")==s.first && (s.second<0 || it.getInt("node")==s.second) && it.optBoolean("visible",true)} ?: return
        hasHandles=true
        val screen=node.getJSONArray(if(s.second<0)"model_screen" else "handle_screen");origin=Pair(x(screen.getDouble(0)),y(screen.getDouble(1)))
        val a=node.getJSONArray(if(s.second<0)"model_axes" else "handle_axes")
        val projected=(0..2).map {i -> val p=a.getJSONArray(i);Pair(x(p.getDouble(0))-origin.first,y(p.getDouble(1))-origin.second)}
        rawAxes=projected
        units=projected.map {hypot(it.first,it.second)}
        axes=projected.map {val length=hypot(it.first,it.second);if(length<2)Pair(0f,0f)else Pair(it.first/length,it.second/length)}
        paint.strokeWidth=3*density;paint.textSize=15*density
        rings=(0..2).map {i ->
            val a=projected[(i+1)%3];val b=projected[(i+2)%3]
            if(mode()!="Rotate" || abs(a.first*b.second-a.second*b.first)<.5f)emptyList()
            else {
                val scale=70*density/max(hypot(a.first,a.second),hypot(b.first,b.second)).coerceAtLeast(1f)
                (0..60).map {step ->val angle=step*2*Math.PI/60;Pair(origin.first+scale*(a.first*cos(angle)+b.first*sin(angle)).toFloat(),origin.second+scale*(a.second*cos(angle)+b.second*sin(angle)).toFloat())}
            }
        }
        for(i in 0..2) {
            if(units[i]<2)continue
            paint.color=listOf(Color.rgb(255,80,80),Color.rgb(80,230,100),Color.rgb(80,150,255))[i]
            if(rings[i].isNotEmpty()) {
                val path=Path();rings[i].forEachIndexed {n,p ->if(n==0)path.moveTo(p.first,p.second)else path.lineTo(p.first,p.second)}
                paint.style=Paint.Style.STROKE;canvas.drawPath(path,paint);paint.style=Paint.Style.FILL
            }
            val end=Pair(origin.first+axes[i].first*70*density,origin.second+axes[i].second*70*density)
            canvas.drawLine(origin.first,origin.second,end.first,end.second,paint)
            canvas.drawCircle(end.first,end.second,7*density,paint);canvas.drawText(listOf("X","Y","Z")[i],end.first+8*density,end.second,paint)
        }
    }
    override fun onTouchEvent(event: MotionEvent): Boolean {
        when(event.actionMasked) {
            MotionEvent.ACTION_DOWN -> {
                downX=event.x;downY=event.y;axis=-1
                val tool=mode();if(tool=="Camera")return false
                var best=22*density
                if(hasHandles)for(i in 0..2) {
                    val a=axes[i];if(units[i]<2)continue
                    val along=((downX-origin.first)*a.first+(downY-origin.second)*a.second).coerceIn(20*density,70*density)
                    val distance=hypot(downX-origin.first-a.first*along,downY-origin.second-a.second*along)
                    if(distance<best){best=distance;axis=i}
                }
                if(mode()=="Rotate")for(i in 0..2) {
                    val distance=rings[i].minOfOrNull {hypot(downX-it.first,downY-it.second)} ?: Float.MAX_VALUE
                    if(distance<best){best=distance;axis=i}
                }
                angleTracking=false;totalAngle=0.0
                if(axis>=0 && mode()=="Rotate" && rings[axis].isNotEmpty()) {
                    rotationCenter=origin;rotationA=rawAxes[(axis+1)%3];rotationB=rawAxes[(axis+2)%3]
                    lastAngle=rotationAngle(downX,downY);angleTracking=true
                }
                if(axis>=0) {
                    try {before=start();latest=before;gestureAxis=axes[axis];gestureUnits=units[axis]}catch(e:Exception){axis=-1}
                }
                parent?.requestDisallowInterceptTouchEvent(true);return true
            }
            MotionEvent.ACTION_MOVE -> {
                if(axis>=0 && before.size==9) {
                    val delta=(event.x-downX)*gestureAxis.first+(event.y-downY)*gestureAxis.second
                    if(angleTracking) {
                        val angle=rotationAngle(event.x,event.y);var difference=angle-lastAngle
                        while(difference>Math.PI)difference-=2*Math.PI
                        while(difference< -Math.PI)difference+=2*Math.PI
                        totalAngle+=difference;lastAngle=angle
                    }
                    latest=before.toMutableList().also {
                        when(mode()) {
                            "Rotate" -> it[3+axis]=before[3+axis]+if(angleTracking)Math.toDegrees(totalAngle)else delta*.5
                            "Scale" -> it[6+axis]=(before[6+axis]*exp((delta/(100*density)).toDouble())).coerceIn(.001,1000.0)
                            else -> it[axis]=before[axis]+(delta/gestureUnits.coerceAtLeast(2f)).coerceIn(-1000f,1000f)
                        }
                    }
                    drag(latest,false)
                };return true
            }
            MotionEvent.ACTION_UP -> {
                if(axis>=0 && latest.isNotEmpty())drag(latest,true)
                else if(hypot(event.x-downX,event.y-downY)<12*density) {
                    val nx=event.x/width*2-1;val ny=1-event.y/height*2
                    val candidates=(0 until nodes.length()).map {nodes.getJSONObject(it)}.filter {
                        val b=it.getJSONArray("bounds")
                        it.optBoolean("visible",true) && nx>=b.getDouble(0) && nx<=b.getDouble(2) && ny>=b.getDouble(1) && ny<=b.getDouble(3)
                    }
                    candidates.minByOrNull {it.getJSONArray("screen").getDouble(2)}?.let(pick)
                    performClick()
                }
                axis=-1;parent?.requestDisallowInterceptTouchEvent(false);return true
            }
            MotionEvent.ACTION_CANCEL -> {axis=-1;cancel();parent?.requestDisallowInterceptTouchEvent(false);return true}
        }
        return super.onTouchEvent(event)
    }
    override fun performClick(): Boolean {super.performClick();return true}
}
