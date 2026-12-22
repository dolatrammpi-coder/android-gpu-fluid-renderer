package com.shivakashyap.prismrender

import org.json.JSONArray
import org.json.JSONObject
import java.net.InetAddress
import java.net.ServerSocket
import java.net.Socket
import java.util.concurrent.Executors
import java.util.concurrent.RejectedExecutionException

/** Explicit opt-in, token-free IPv4 loopback HTTP + stateless MCP server. */
class PrismControlServer(private val call: (String,JSONObject)->JSONObject): AutoCloseable {
    private val socket=ServerSocket(8085,8,InetAddress.getByName("127.0.0.1"))
    private val clients=java.util.Collections.synchronizedSet(mutableSetOf<Socket>())
    private val worker=java.util.concurrent.ThreadPoolExecutor(1,1,0,java.util.concurrent.TimeUnit.SECONDS,java.util.concurrent.ArrayBlockingQueue<Runnable>(8))
    @Volatile private var closed=false
    init {Thread({while(!closed)try {val c=socket.accept();c.soTimeout=10000;clients.add(c);try{worker.execute {c.use {serve(it)};clients.remove(c)}}catch(e: RejectedExecutionException){c.close();clients.remove(c)}}catch(e: Exception){if(!closed)close()}},"PrismControlAccept").apply {isDaemon=true;start()}}
    private fun serve(c: Socket) {
        fun send(status: Int,value: JSONObject?=null) {val data=value?.toString()?.toByteArray(Charsets.UTF_8) ?: byteArrayOf();c.getOutputStream().apply {write("HTTP/1.1 $status ${when(status){200->"OK";202->"Accepted";400->"Bad Request";404->"Not Found";405->"Method Not Allowed";else->"Error"}}\r\nContent-Type: application/json; charset=utf-8\r\nContent-Length: ${data.size}\r\nConnection: close\r\n\r\n".toByteArray());write(data);flush()}}
        try {
            val input=c.getInputStream().buffered();var headerBytes=0
            fun line(): String {val out=java.io.ByteArrayOutputStream();while(true){val b=input.read();require(b>=0);headerBytes++;require(headerBytes<=16384);if(b==10)break;out.write(b)};return out.toString("US-ASCII").removeSuffix("\r")}
            val first=line().split(' ');require(first.size==3 && first[2]=="HTTP/1.1");val method=first[0];val path=first[1];val headers=mutableMapOf<String,String>()
            while(true){val l=line();if(l.isEmpty())break;val at=l.indexOf(':');require(at>0);val key=l.substring(0,at).lowercase();require(!headers.containsKey(key));headers[key]=l.substring(at+1).trim()}
            require(!headers.containsKey("transfer-encoding")) {"Use Content-Length"}
            headers["origin"]?.let {val uri=java.net.URI(it);require(uri.scheme in listOf("http","https") && uri.host in listOf("127.0.0.1","localhost","::1")) {"Nonlocal browser origin"}}
            if(method=="GET") {when(path){"/health"->send(200,JSONObject().put("service","Prism Control").put("port",8085).put("authentication","none").put("version",BuildConfig.VERSION_NAME));"/v1/tools"->send(200,JSONObject().put("tools",PrismControl.tools));"/v1/state"->send(200,call("scene.get",JSONObject()));"/mcp"->send(405);else->send(404)};return}
            if(method!="POST"){send(405);return}
            if(path!="/mcp" && path!="/v1/call"){send(404);return}
            val length=headers["content-length"]?.toIntOrNull() ?: error("Content-Length required");require(length in 1..4194304)
            val data=ByteArray(length);var offset=0;while(offset<length){val n=input.read(data,offset,length-offset);require(n>0);offset+=n}
            val req=try{JSONObject(data.toString(Charsets.UTF_8))}catch(e: Exception){send(400,JSONObject().put("jsonrpc","2.0").put("id",JSONObject.NULL).put("error",JSONObject().put("code",-32700).put("message","Invalid JSON object")));return}
            if(path=="/v1/call"){require(!req.has("arguments") || req.opt("arguments") is JSONObject);send(200,call(req.getString("command"),req.optJSONObject("arguments") ?: JSONObject()));return}
            var id: Any=JSONObject.NULL
            fun rpcError(code: Int,message: String){send(200,JSONObject().put("jsonrpc","2.0").put("id",id).put("error",JSONObject().put("code",code).put("message",message)))}
            if(req.optString("jsonrpc")!="2.0" || req.opt("method") !is String){rpcError(-32600,"Invalid JSON-RPC request");return}
            if(req.has("id")){id=req.get("id");if(id !is String && id !is Number){rpcError(-32600,"id must be string or number");return}}
            if(!req.has("id")){send(202);return}
            if(req.has("params") && req.opt("params") !is JSONObject){rpcError(-32602,"params must be an object");return}
            val params=req.optJSONObject("params") ?: JSONObject()
            val result=when(req.getString("method")) {
                "initialize"->JSONObject().put("protocolVersion","2025-11-25").put("capabilities",JSONObject().put("tools",JSONObject().put("listChanged",false))).put("serverInfo",JSONObject().put("name","Prism Control").put("version",BuildConfig.VERSION_NAME)).put("instructions","Read scene.get and tools before changes. Use revision for writes. Save Copy requires Android destination picker. Loopback only; no token.")
                "ping"->JSONObject()
                "tools/list"->JSONObject().put("tools",PrismControl.tools)
                "tools/call"->{if(params.has("arguments") && params.opt("arguments") !is JSONObject){rpcError(-32602,"arguments must be an object");return};val name=params.optString("name");if((0 until PrismControl.tools.length()).none {PrismControl.tools.getJSONObject(it).getString("name")==name}){rpcError(-32602,"Unknown tool");return};val value=call(name,params.optJSONObject("arguments") ?: JSONObject());run {val metadata=JSONObject(value.toString());val png=metadata.optString("png_base64");metadata.remove("png_base64");val content=JSONArray();if(png.isNotEmpty())content.put(JSONObject().put("type","image").put("mimeType","image/png").put("data",png));content.put(JSONObject().put("type","text").put("text",metadata.toString()));JSONObject().put("structuredContent",metadata).put("content",content).put("isError",!value.optBoolean("ok",false))}}
                else->{rpcError(-32601,"Method not found");return}
            }
            send(200,JSONObject().put("jsonrpc","2.0").put("id",id).put("result",result))
        } catch(e: Exception){runCatching {send(400,JSONObject().put("ok",false).put("error",e.message ?: "Bad request"))}}
    }
    override fun close(){closed=true;runCatching {socket.close()};synchronized(clients){clients.forEach {runCatching {it.close()}};clients.clear()};worker.shutdownNow()}
}
