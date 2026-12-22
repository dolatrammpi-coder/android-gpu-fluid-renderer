package com.shivakashyap.prismrender

import android.content.Context
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.graphics.Path
import android.view.MotionEvent
import android.view.View
import android.widget.Toast
import org.json.JSONArray
import org.json.JSONObject
import kotlin.math.*

/** Preview handles and on-demand GPU surface selection, with explicit bounds fallback. */
class EditorHandlesView(context: Context,private val selected: ()->Pair<Int,Int>,private val mode: ()->String,
    private val moveLight: (Int,List<Double>)->Unit,
    private val pick: (JSONObject)->Unit,private val start: ()->List<Double>,
    private val drag: (List<Double>,Boolean,Int,Double)->Unit,private val cancel: ()->Unit,
    private val cameraStart: ()->SceneEditorSession.Camera,
    private val cameraDrag: (SceneEditorSession.Camera,Boolean)->Unit,
    private val spatialFrame: ()->EditorSpatial.Frame?,
    private val groupKeys: ()->Set<String>,private val pickPolicy: ()->Int,
    private val surfacePick: (Double,Double,String,Float,Boolean,(String)->Unit)->Unit) : View(context) {
    override fun onSizeChanged(w: Int,h: Int,oldw: Int,oldh: Int) {
        super.onSizeChanged(w,h,oldw,oldh)
        surfaceSerial++;surfacePending=false;surfaceExcluded.clear();surfaceAt=Long.MIN_VALUE
    }
    override fun onDetachedFromWindow() {
        surfaceSerial++;surfacePending=false;surfaceExcluded.clear();surfaceAt=Long.MIN_VALUE
        super.onDetachedFromWindow()
    }
    private var nodes=JSONArray()
    private var surfacePending=false;private var surfaceSerial=0L
    private var surfaceStamp="";private var surfacePolicy= -1
    private var surfaceX=0f;private var surfaceY=0f;private var surfaceAt=Long.MIN_VALUE
    private val surfaceExcluded=mutableListOf<Pair<Int,Int>>()
    private fun selectSurface(event: MotionEvent) {
        if(surfacePending || width<=0 || height<=0 || event.x<0 || event.y<0 || event.x>=width || event.y>=height)return
        val policy=pickPolicy()
        val repeat=surfaceAt!=Long.MIN_VALUE && event.eventTime>=surfaceAt && event.eventTime-surfaceAt<=1500 &&
            hypot(event.x-surfaceX,event.y-surfaceY)<12*density && policy==surfacePolicy
        if(!repeat || surfaceExcluded.size>=128)surfaceExcluded.clear()
        surfaceX=event.x;surfaceY=event.y;surfaceAt=event.eventTime;surfacePolicy=policy
        // Sample the centre of the touched Android pixel, avoiding float-NDC row-boundary drift.
        val x=(floor(event.x.toDouble())+.5)/width*2-1
        val y=1-(floor(event.y.toDouble())+.5)/height*2
        val threshold=if(policy==1).001f else .05f
        val token=++surfaceSerial;surfacePending=true
        fun request(wrapped: Boolean) {
            val excluded=JSONArray(surfaceExcluded.map {listOf(it.first,it.second)}).toString()
            surfacePick(x,y,excluded,threshold,policy==2) {text->
                if(token!=surfaceSerial)return@surfacePick
                if(mode() in setOf("Disabled","Camera","Lighting","Bones") || policy!=pickPolicy()){surfacePending=false;return@surfacePick}
                try {
                    val result=JSONObject(text)
                    if(result.has("error"))error(result.getString("error"))
                    val row=result.optJSONObject("hit")
                    if(row==null && surfaceExcluded.isNotEmpty() && !wrapped) {
                        surfaceExcluded.clear();request(true);return@surfacePick
                    }
                    surfacePending=false
                    if(row==null){surfaceExcluded.clear();Toast.makeText(context,"No selectable surface at this pixel",Toast.LENGTH_SHORT).show()}
                    else {
                        val identity=row.getInt("model") to if(row.optBoolean("editable",true))row.getInt("node")else -1
                        surfaceExcluded.add(identity);surfaceAt=android.os.SystemClock.uptimeMillis();pick(row)
                        Toast.makeText(context,"Surface ${surfaceExcluded.size}: ${row.optString("name")} • tap again to cycle",Toast.LENGTH_SHORT).show()
                    }
                }catch(e:Exception){surfacePending=false;surfaceExcluded.clear();Toast.makeText(context,e.message ?: "Surface selection failed",Toast.LENGTH_LONG).show()}
            }
        }
        request(false)
    }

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
    private var frozenFrame: EditorSpatial.Frame?=null
    private var rejectedGesture=false
    private var latestAmount=0.0
    private val pickCycle=EditorSpatial.Cycle()
    private var snapshot=JSONObject()
    private var hasHandles=false
    private var axis=-1
    private var downX=0f;private var downY=0f
    private var gestureAxis=Pair(0f,0f);private var gestureUnits=1f
    private var before=emptyList<Double>();private var latest=emptyList<Double>()
    private var cameraBase=SceneEditorSession.Camera();private var cameraLatest=cameraBase
    private var cameraX=0f;private var cameraY=0f;private var cameraDistance=1f
    private var cameraPointers=0;private var cameraMoved=false
    private val density=resources.displayMetrics.density
    fun update(snapshot: JSONObject) {
        val stamp="${snapshot.optInt("_revision",-1)}:${snapshot.optLong("_pick_epoch",-1)}:${snapshot.optInt("frame",-1)}:${snapshot.optDouble("time",-1.0)}:${snapshot.optJSONObject("camera")}"
        if(stamp!=surfaceStamp){surfaceStamp=stamp;surfaceSerial++;surfacePending=false;surfaceExcluded.clear();surfaceAt=Long.MIN_VALUE}
        this.snapshot=snapshot;nodes=snapshot.optJSONArray("nodes") ?: JSONArray();invalidate()
    }
    private fun x(n: Double)=((n+1)*width*.5).toFloat()
    private fun y(n: Double)=((1-n)*height*.5).toFloat()
    private fun centroid(event: MotionEvent,count: Int=event.pointerCount): Pair<Float,Float> {
        val usable=count.coerceAtLeast(1);var x=0f;var y=0f
        for(i in 0 until usable){x+=event.getX(i);y+=event.getY(i)}
        return Pair(x/usable,y/usable)
    }
    private fun pointerDistance(event: MotionEvent): Float = if(event.pointerCount<2)1f else
        hypot(event.getX(0)-event.getX(1),event.getY(0)-event.getY(1)).coerceAtLeast(1f)
    private fun cameraTouch(event: MotionEvent): Boolean {
        when(event.actionMasked) {
            MotionEvent.ACTION_DOWN -> {
                cameraBase=try {cameraStart()}catch(_:Exception){return false};cameraLatest=cameraBase
                cameraX=event.x;cameraY=event.y;cameraDistance=1f;cameraPointers=1;cameraMoved=false
                parent?.requestDisallowInterceptTouchEvent(true);return true
            }
            MotionEvent.ACTION_POINTER_DOWN -> {
                cameraBase=cameraLatest;val c=centroid(event);cameraX=c.first;cameraY=c.second
                cameraDistance=pointerDistance(event);cameraPointers=event.pointerCount;return true
            }
            MotionEvent.ACTION_MOVE -> {
                if(cameraPointers<=0)return false
                if(event.pointerCount!=cameraPointers) {
                    cameraBase=cameraLatest;val c=centroid(event);cameraX=c.first;cameraY=c.second
                    cameraDistance=pointerDistance(event);cameraPointers=event.pointerCount;return true
                }
                val c=centroid(event);val dx=c.first-cameraX;val dy=c.second-cameraY
                val next=runCatching {
                    if(event.pointerCount>=2) {
                        val zoom=(cameraDistance/pointerDistance(event)).toDouble().coerceIn(.5,2.0)
                        CameraNavigation.gesture(cameraBase,0.0,0.0,
                            (dx/width.coerceAtLeast(1)).toDouble(),(-dy/height.coerceAtLeast(1)).toDouble(),zoom)
                    } else CameraNavigation.gesture(cameraBase,(dx*.2).toDouble().coerceIn(-180.0,180.0),
                        (-dy*.2).toDouble().coerceIn(-180.0,180.0),0.0,0.0,1.0)
                }.getOrElse {return true}
                cameraLatest=next
                cameraMoved=cameraMoved || hypot(dx,dy)>2*density || (event.pointerCount>=2 && abs(pointerDistance(event)-cameraDistance)>2*density)
                if(cameraMoved)cameraDrag(cameraLatest,false);return true
            }
            MotionEvent.ACTION_POINTER_UP -> {
                cameraBase=cameraLatest;cameraPointers=(event.pointerCount-1).coerceAtLeast(1)
                val remaining=(0 until event.pointerCount).firstOrNull {it!=event.actionIndex} ?: 0
                cameraX=event.getX(remaining);cameraY=event.getY(remaining);cameraDistance=1f;return true
            }
            MotionEvent.ACTION_UP -> {
                if(cameraMoved)cameraDrag(cameraLatest,true);cameraPointers=0
                parent?.requestDisallowInterceptTouchEvent(false);performClick();return true
            }
            MotionEvent.ACTION_CANCEL -> {cameraPointers=0;cancel();parent?.requestDisallowInterceptTouchEvent(false);return true}
        }
        return true
    }
    private data class Lamp(val index: Int,val x: Float,val y: Float,val depth: Double)
    private var lamps=listOf<Lamp>()
    private var dragged: Lamp?=null
    private var pointX=0f
    private var pointY=0f
    private fun guides(canvas: Canvas) {
        lamps=emptyList()
        if(!snapshot.has("view_projection"))return
        val matrix=EditorSpatial.vector(snapshot,"view_projection",16)
        fun screen(p: List<Double>)=runCatching {EditorSpatial.project(matrix,p)}.getOrNull()?.takeIf {it[2] in -1.0..1.0}
        paint.strokeWidth=1.5f*density
        if(mode()=="Bones") {
            paint.color=Color.CYAN;paint.style=Paint.Style.FILL
            val bones=snapshot.optJSONObject("studio")?.studioRows("bones") ?: return
            val points=bones.associate {r->
                (r.getString("model_key") to r.getInt("node")) to screen(EditorSpatial.vector(r,"position"))
            }
            for(r in bones) {
                val key=r.getString("model_key")
                val p=points[key to r.getInt("node")] ?: continue
                val parent=points[key to r.getInt("parent")]
                if(parent!=null)canvas.drawLine(x(p[0]),y(p[1]),x(parent[0]),y(parent[1]),paint)
                canvas.drawCircle(x(p[0]),y(p[1]),2*density,paint)
            }
            return
        }
        val lights=snapshot.optJSONObject("lighting")?.optJSONObject("current")?.studioRows("local_lights") ?: return
        lamps=lights.mapIndexedNotNull {i,l->
            val position=EditorSpatial.vector(l,"position")
            val p=screen(position) ?: return@mapIndexedNotNull null
            val lamp=Lamp(i,x(p[0]),y(p[1]),p[2])
            val px=if(dragged?.index==i)pointX else lamp.x
            val py=if(dragged?.index==i)pointY else lamp.y
            paint.color=Color.YELLOW;paint.style=Paint.Style.STROKE
            canvas.drawCircle(px,py,9*density,paint)
            if(l.getString("type")=="spot") {
                val dir=EditorSpatial.vector(l,"direction")
                screen(List(3){position[it]+dir[it]*.5})?.let {canvas.drawLine(px,py,x(it[0]),y(it[1]),paint)}
            }
            paint.style=Paint.Style.FILL;paint.textSize=12*density
            canvas.drawText((i+1).toString(),px-3*density,py+4*density,paint)
            lamp
        }
    }
    private fun lightTouch(e: MotionEvent): Boolean {
        if(e.actionMasked==MotionEvent.ACTION_DOWN) {
            dragged=lamps.minByOrNull {hypot(it.x-e.x,it.y-e.y)}?.takeIf {hypot(it.x-e.x,it.y-e.y)<24*density}
            downX=e.x;downY=e.y
        }
        val lamp=dragged ?: return false
        pointX=lamp.x+e.x-downX;pointY=lamp.y+e.y-downY
        if(e.actionMasked==MotionEvent.ACTION_UP || e.actionMasked==MotionEvent.ACTION_CANCEL) {
            dragged=null
            if(e.actionMasked==MotionEvent.ACTION_UP && hypot(e.x-downX,e.y-downY)>2*density)runCatching {
                val inverse=EditorSpatial.vector(snapshot,"inverse_view_projection",16)
                moveLight(lamp.index,EditorSpatial.project(inverse,listOf(2.0*pointX/width-1,1-2.0*pointY/height,lamp.depth)))
            }
        }
        invalidate();return true
    }
    override fun onDraw(canvas: Canvas) {
        super.onDraw(canvas)
        hasHandles=false
        if(mode()=="Bones" || mode()=="Lighting"){guides(canvas);return}
        dragged=null
        if(mode()=="Disabled")return
        val group=groupKeys()
        paint.color=Color.CYAN;paint.style=Paint.Style.STROKE;paint.strokeWidth=2*density
        for(i in 0 until nodes.length())runCatching {
            val row=nodes.getJSONObject(i)
            if(row.optBoolean("visible") && ("${row.getInt("model")}:${row.getInt("node")}" in group || ("${row.getInt("model")}:"+(-1)) in group)) {
                val b=row.getJSONArray("bounds")
                val lo=x(b.getDouble(0).coerceIn(-2.0,2.0));val hi=x(b.getDouble(2).coerceIn(-2.0,2.0))
                canvas.drawRect(lo,y(b.getDouble(3).coerceIn(-2.0,2.0)),hi,y(b.getDouble(1).coerceIn(-2.0,2.0)),paint)
            }
        }
        paint.style=Paint.Style.FILL
        val frame=runCatching {spatialFrame()}.getOrNull() ?: return
        val center=runCatching {EditorSpatial.project(frame.projection,frame.pivot)}.getOrNull() ?: return
        if(center[2] !in -1.0..1.0)return
        val points=frame.axes.map {axis->runCatching {EditorSpatial.project(frame.projection,(0..2).map {frame.pivot[it]+axis[it]})}.getOrNull()}
        origin=Pair(x(center[0]),y(center[1]));hasHandles=true
        val projected=points.map {p->if(p==null)Pair(0f,0f)else Pair(x(p[0])-origin.first,y(p[1])-origin.second)}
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
        if(mode()=="Camera")return cameraTouch(event)
        if(mode()=="Lighting")return lightTouch(event)
        if(mode()=="Disabled" || mode()=="Bones")return false
        when(event.actionMasked) {
            MotionEvent.ACTION_DOWN -> {
                downX=event.x;downY=event.y;axis=-1;rejectedGesture=false;frozenFrame=null
                var best=22*density
                if(hasHandles)for(i in 0..2) {
                    val a=axes[i];if(units[i]<2)continue
                    val rawAlong=(downX-origin.first)*a.first+(downY-origin.second)*a.second
                    if(rawAlong<24*density)continue
                    val along=rawAlong.coerceIn(24*density,70*density)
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
                    try {
                        frozenFrame=spatialFrame() ?: error("Preview handles are not ready")
                        before=start();latest=before;latestAmount=if(mode()=="Scale")1.0 else 0.0;gestureAxis=axes[axis];gestureUnits=units[axis]
                    }catch(e:Exception){rejectedGesture=true;Toast.makeText(context,e.message ?: "Cannot use this handle",Toast.LENGTH_LONG).show()}
                }
                parent?.requestDisallowInterceptTouchEvent(true);return true
            }
            MotionEvent.ACTION_MOVE -> {
                if(axis>=0 && !rejectedGesture && before.size==9) {
                    val delta=(event.x-downX)*gestureAxis.first+(event.y-downY)*gestureAxis.second
                    if(angleTracking) {
                        val angle=rotationAngle(event.x,event.y);var difference=angle-lastAngle
                        while(difference>Math.PI)difference-=2*Math.PI
                        while(difference< -Math.PI)difference+=2*Math.PI
                        totalAngle+=difference;lastAngle=angle
                    }
                    try {
                        val amount=when(mode()) {
                            "Rotate" -> if(angleTracking)Math.toDegrees(totalAngle)else delta*.5
                            "Scale" -> exp((delta/(100*density)).toDouble())
                            else -> (delta/gestureUnits.coerceAtLeast(2f)).coerceIn(-1000f,1000f).toDouble()
                        }
                        latestAmount=amount
                        latest=EditorSpatial.transform(before,frozenFrame ?: error("Handles changed"),mode(),axis,amount)
                        drag(latest,false,axis,latestAmount)
                    }catch(e:Exception){rejectedGesture=true;cancel();Toast.makeText(context,e.message ?: "Invalid transform",Toast.LENGTH_LONG).show()}
                };return true
            }
            MotionEvent.ACTION_UP -> {
                if(rejectedGesture){axis=-1;parent?.requestDisallowInterceptTouchEvent(false);return true}
                if(axis>=0 && latest.isNotEmpty()){if(latest!=before)try {drag(latest,true,axis,latestAmount)}catch(e:Exception){cancel();Toast.makeText(context,e.message ?: "Group save failed",Toast.LENGTH_LONG).show()}else cancel()}
                else if(hypot(event.x-downX,event.y-downY)<12*density) {
                    if(pickPolicy()!=3) {selectSurface(event);axis=-1;parent?.requestDisallowInterceptTouchEvent(false);performClick();return true}
                    val candidates=EditorSpatial.hits(snapshot,(event.x/width*2-1).toDouble(),(1-event.y/height*2).toDouble())
                    val pickIndex=pickCycle.choose(candidates,event.x.toDouble(),event.y.toDouble(),event.eventTime,(12*density).toDouble())
                    candidates.getOrNull(pickIndex)?.let {pick(it.row)}
                    if(candidates.size>1)Toast.makeText(context,"Selection ${pickIndex+1}/${candidates.size} • जल्दी फिर tap से अगला object",Toast.LENGTH_SHORT).show()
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
