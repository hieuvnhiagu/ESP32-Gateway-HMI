package org.esp32.gatewayhmi

// Main-thread only: one in-flight request, one explicit action waiting behind a refresh.
internal class RequestGate {
    enum class Decision { START, QUEUED, REJECTED }
    var busy=false
        private set
    private var runningAction=false
    private var queued:String?=null
    val hasQueued get()=queued!=null
    fun offer(cmd:String?):Decision {
        if(!busy){busy=true;runningAction=cmd!=null;return Decision.START}
        if(cmd!=null&&!runningAction&&queued==null){queued=cmd;return Decision.QUEUED}
        return Decision.REJECTED
    }
    fun finish(allowQueued:Boolean):String? {
        val next=if(allowQueued)queued else null
        busy=false;runningAction=false;queued=null
        return next
    }
    fun clearQueued(){queued=null}
}
