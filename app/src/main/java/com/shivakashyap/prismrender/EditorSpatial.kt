package com.shivakashyap.prismrender

import org.json.JSONObject
import kotlin.math.*

/** Preview-only spatial tools. Results reuse the persisted world-offset TRS format. */
object EditorSpatial {
    data class Hit(val row: JSONObject,val distance: Double)
    class Cycle {
        private var ids=emptyList<String>();private var lastX=0.0;private var lastY=0.0;private var lastTime=Long.MIN_VALUE;private var index=0
        fun choose(hits: List<Hit>,x: Double,y: Double,time: Long,tolerance: Double): Int {
            val next=hits.map {identity(it.row)}
            val repeated=lastTime!=Long.MIN_VALUE && time>=lastTime && time-lastTime<=1500 && hypot(x-lastX,y-lastY)<tolerance && next==ids
            index=if(repeated && hits.isNotEmpty())(index+1)%hits.size else 0
            ids=next;lastX=x;lastY=y;lastTime=time
            return index
        }
    }
    data class Frame(val origin: List<Double>,val pivot: List<Double>,val axes: List<List<Double>>,
                     val projection: List<Double>,val snap: Double=0.0)
    fun vector(row: JSONObject,key: String,size: Int=3): List<Double> {
        val a=row.getJSONArray(key);require(a.length()==size)
        return (0 until size).map {require(a.get(it) is Number);a.getDouble(it).also {n->require(n.isFinite())}}
    }
    private fun dot(a: List<Double>,b: List<Double>)=a.indices.sumOf {a[it]*b[it]}
    private fun unit(a: List<Double>): List<Double> {val n=sqrt(dot(a,a));require(n>1e-12 && n.isFinite());return a.map {it/n}}
    private fun difference(a: List<Double>,b: List<Double>)=(0..2).map {a[it]-b[it]}
    private fun multiply(m: List<Double>,p: List<Double>)=(0..3).map {r->(0..3).sumOf {c->m[c*4+r]*p[c]}}
    private fun point(m: List<Double>,p: List<Double>): List<Double> {
        val q=multiply(m,p+1.0);require(abs(q[3])>1e-12);return (0..2).map {q[it]/q[3]}
    }
    fun project(m: List<Double>,p: List<Double>): List<Double> {
        val q=multiply(m,p+1.0);require(q.all {it.isFinite()} && q[3]>1e-8) {"Pivot is behind the view"}
        return (0..2).map {q[it]/q[3]}
    }
    /** Surface entry/exit along a clipped segment, not bounding-box centre depth. */
    fun boxHit(a: List<Double>,b: List<Double>,lo: List<Double>,hi: List<Double>): Double? {
        var entry=Double.NEGATIVE_INFINITY;var exit=Double.POSITIVE_INFINITY
        for(i in 0..2) {
            if(!listOf(a[i],b[i],lo[i],hi[i]).all {it.isFinite()} || lo[i]>hi[i])return null
            val d=b[i]-a[i]
            if(abs(d)<1e-12){if(a[i]<lo[i] || a[i]>hi[i])return null;continue}
            val x=(lo[i]-a[i])/d;val y=(hi[i]-a[i])/d
            entry=max(entry,min(x,y));exit=min(exit,max(x,y));if(entry>exit)return null
        }
        val hit=if(entry>=0)entry else exit
        return hit.takeIf {it.isFinite() && it in 0.0..1.0}
    }
    fun hits(snapshot: JSONObject,x: Double,y: Double): List<Hit> {
        if(!x.isFinite() || !y.isFinite() || abs(x)>1 || abs(y)>1)return emptyList()
        val inverse=runCatching {vector(snapshot,"inverse_view_projection",16)}.getOrNull() ?: return emptyList()
        val near=runCatching {point(inverse,listOf(x,y,-1.0))}.getOrNull() ?: return emptyList()
        val far=runCatching {point(inverse,listOf(x,y,1.0))}.getOrElse {
            runCatching {point(inverse,listOf(x,y,.999999))}.getOrNull() ?: return emptyList()
        }
        val rows=snapshot.optJSONArray("nodes") ?: return emptyList()
        return (0 until rows.length()).mapNotNull {i->runCatching {
            val row=rows.getJSONObject(i)
            if(!row.optBoolean("active",false) || !row.optBoolean("pickable",false))return@runCatching null
            val m=vector(row,"inverse_world",16)
            boxHit(point(m,near),point(m,far),vector(row,"local_min"),vector(row,"local_max"))?.let {Hit(row,it)}
        }.getOrNull()}.sortedWith(compareBy<Hit> {it.distance}.thenBy {it.row.getInt("model")}.thenBy {it.row.getInt("node")})
            .distinctBy {identity(it.row)}
    }
    fun identity(row: JSONObject)="${row.getInt("model")}:${if(row.optBoolean("editable",true))row.getInt("node") else -1}"
    fun frame(snapshot: JSONObject,model: Int,node: Int,name: String,space: String,pivotMode: String,
              custom: List<Double>,snap: Double): Frame {
        require(space in setOf("World","Local") && pivotMode in setOf("Origin","Centre","Custom"))
        require(snap.isFinite() && snap>=0)
        val rows=snapshot.getJSONArray("nodes")
        val matches=(0 until rows.length()).map {rows.getJSONObject(it)}.filter {it.getInt("model")==model && it.optBoolean("active",false)}
        val row=matches.firstOrNull {node<0 || it.getInt("node")==node} ?: error("Selection is not loaded/active; wait for preview reload")
        require(node<0 || row.optBoolean("editable",true) && row.optString("name")==name) {"Select a static mesh again"}
        val m=vector(row,if(node<0)"model_matrix" else "world_matrix",16)
        val origin=(0..2).map {m[12+it]}
        val pivot=when(pivotMode) {
            "Custom" -> custom.toList().also {require(it.size==3 && it.all {n->n.isFinite() && abs(n)<=1e6}) {"Enter finite custom pivot XYZ within ±1000000 m"}}
            "Centre" -> {
                val group=if(node<0)matches else listOf(row)
                val lo=(0..2).map {axis->group.minOf {vector(it,"world_min")[axis]}}
                val hi=(0..2).map {axis->group.maxOf {vector(it,"world_max")[axis]}}
                (0..2).map {(lo[it]+hi[it])*.5}
            }
            else -> origin
        }
        val axes=if(space=="World")List(3){c->List(3){r->if(c==r)1.0 else 0.0}}
            else (0..2).map {c->unit((0..2).map {r->m[c*4+r]})}
        return Frame(origin,pivot,axes,vector(snapshot,"view_projection",16),snap)
    }
    private fun rotation(e: List<Double>): List<List<Double>> {
        val (x,y,z)=e.map {Math.toRadians(it)};val sx=sin(x);val cx=cos(x);val sy=sin(y);val cy=cos(y);val sz=sin(z);val cz=cos(z)
        return listOf(listOf(cz*cy,cz*sy*sx-sz*cx,cz*sy*cx+sz*sx),listOf(sz*cy,sz*sy*sx+cz*cx,sz*sy*cx-cz*sx),listOf(-sy,cy*sx,cy*cx))
    }
    private fun matrixVector(m: List<List<Double>>,v: List<Double>)=m.map {dot(it,v)}
    private fun product(a: List<List<Double>>,b: List<List<Double>>)=List(3){r->List(3){c->(0..2).sumOf {k->a[r][k]*b[k][c]}}}
    private fun decompose(a: List<List<Double>>): Pair<List<Double>,List<Double>> {
        val rawScale=(0..2).map {c->sqrt((0..2).sumOf {r->a[r][c]*a[r][c]})}
        require(rawScale.all {it.isFinite() && it in (.001-1e-12)..(1000.0+1e-9)}) {"Scale must stay within 0.001–1000"}
        val scale=rawScale.map {it.coerceIn(.001,1000.0)}
        val r=List(3){i->List(3){j->a[i][j]/rawScale[j]}}
        for(i in 0..2)for(j in i+1..2)require(abs((0..2).sumOf {k->r[k][i]*r[k][j]})<1e-6) {"This axis scale requires shear. Use an aligned axis or numeric Scale."}
        val y=asin((-r[2][0]).coerceIn(-1.0,1.0))
        val x: Double;val z: Double
        if(abs(cos(y))>1e-7){x=atan2(r[2][1],r[2][2]);z=atan2(r[1][0],r[0][0])}
        else {x=atan2(-r[1][2],r[1][1]);z=0.0}
        return Pair(listOf(x,y,z).map {Math.toDegrees(it)},scale)
    }
    /** Applies a frozen world-space tool delta, compensating translation around the chosen pivot. */
    fun transform(values: List<Double>,frame: Frame,mode: String,axis: Int,raw: Double): List<Double> {
        require(values.size==9 && values.all {it.isFinite()} && axis in 0..2 && raw.isFinite())
        checked(values)
        require(mode in setOf("Move","Rotate","Scale"))
        val u=unit(frame.axes[axis]);val snap=frame.snap
        val amount=if(snap<=0)raw else if(mode=="Scale")1+round((raw-1)/snap)*snap else round(raw/snap)*snap
        if(mode=="Move")return checked(values.toMutableList().also {out->for(i in 0..2)out[i]+=u[i]*amount})
        if((mode=="Rotate" && amount==0.0) || (mode=="Scale" && amount==1.0))return checked(values.toList())
        val d=if(mode=="Rotate") {
            val angle=Math.toRadians(amount);val c=cos(angle);val s=sin(angle)
            val skew=listOf(listOf(0.0,-u[2],u[1]),listOf(u[2],0.0,-u[0]),listOf(-u[1],u[0],0.0))
            List(3){i->List(3){j->(if(i==j)c else 0.0)+(1-c)*u[i]*u[j]+s*skew[i][j]}}
        } else {
            require(amount>0) {"Scale factor must stay positive"}
            List(3){i->List(3){j->(if(i==j)1.0 else 0.0)+(amount-1)*u[i]*u[j]}}
        }
        val r=rotation(values.subList(3,6));val a=List(3){i->List(3){j->r[i][j]*values[6+j]}}
        val (angles,scales)=decompose(product(d,a))
        val offset=difference(frame.origin,frame.pivot);val moved=matrixVector(d,offset)
        val out=values.toMutableList()
        for(i in 0..2){out[i]+=moved[i]-offset[i];out[i+3]=angles[i];out[i+6]=scales[i]}
        // Keep unchanged Euler representations, including values outside ±180 degrees.
        if((0..2).all {i->(0..2).all {j->abs(rotation(angles)[i][j]-r[i][j])<1e-10}})for(i in 0..2)out[3+i]=values[3+i]
        return checked(out)
    }
    /** Conjugates descendant world-offset edits when an ancestor receives a group delta. */
    fun rebaseInherited(values: List<Double>,frame: Frame,mode: String,axis: Int,raw: Double): List<Double> {
        checked(values)
        if(mode=="Move")return values
        val amount=if(mode=="Uniform" || frame.snap<=0)raw else if(mode=="Scale")1+round((raw-1)/frame.snap)*frame.snap else round(raw/frame.snap)*frame.snap
        require(amount.isFinite())
        if((mode=="Rotate" && amount==0.0) || (mode in setOf("Scale","Uniform") && amount==1.0))return values
        val u=unit(frame.axes[axis])
        fun linear(inverse: Boolean): List<List<Double>> {
            if(mode=="Uniform") {require(amount>0);val f=if(inverse)1/amount else amount;return List(3){i->List(3){j->if(i==j)f else 0.0}}}
            if(mode=="Scale") {require(amount>0);val f=if(inverse)1/amount else amount;return List(3){i->List(3){j->(if(i==j)1.0 else 0.0)+(f-1)*u[i]*u[j]}}}
            require(mode=="Rotate")
            val a=Math.toRadians(if(inverse)-amount else amount);val c=cos(a);val sn=sin(a)
            val skew=listOf(listOf(0.0,-u[2],u[1]),listOf(u[2],0.0,-u[0]),listOf(-u[1],u[0],0.0))
            return List(3){i->List(3){j->(if(i==j)c else 0.0)+(1-c)*u[i]*u[j]+sn*skew[i][j]}}
        }
        val d=linear(false);val inv=linear(true)
        val r=rotation(values.subList(3,6));val a=List(3){i->List(3){j->r[i][j]*values[6+j]}}
        val result=product(product(d,a),inv);val (angles,scales)=decompose(result)
        val t=matrixVector(d,values.take(3));val out=t+angles+scales
        return checked(out)
    }
    private fun checked(v: List<Double>)=v.also {
        require(v.take(6).all {it.isFinite() && abs(it)<=1e6} && v.takeLast(3).all {it.isFinite() && it in .001..1000.0}) {"Transform exceeds editor limits"}
    }
}
