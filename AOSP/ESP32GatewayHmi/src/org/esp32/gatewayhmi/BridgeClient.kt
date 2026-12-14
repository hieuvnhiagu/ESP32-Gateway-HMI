package org.esp32.gatewayhmi

import java.net.Socket
import java.net.InetSocketAddress
import java.io.IOException

class BridgeClient(private val token: String = "labtest51-local-only", private val port: Int = 50050) {
    init { require(token.matches(Regex("[A-Za-z0-9_-]{16,64}"))) }
    fun request(command: String): String {
        require(command.matches(Regex("[A-Z][A-Z0-9_]*( [A-Za-z0-9_-]{1,32}){0,2}")))
        android.util.Log.i("B57.4_HMI", "SEND: $command")
        Socket().use { s ->
            s.connect(InetSocketAddress("127.0.0.1", port), 2000)
            s.soTimeout = 35000
            s.getOutputStream().apply { write("$token $command\n".toByteArray(Charsets.US_ASCII)); flush() }
            val input = s.getInputStream().buffered()
            val out = java.io.ByteArrayOutputStream()
            while (out.size() < 65536) {
                val b = input.read()
                if (b < 0) throw IOException("Incomplete response")
                if (b == 10) {
                    val result=out.toString("UTF-8")
                    val detail=if(command=="SNAPSHOT"||command=="EVENTS"||command=="QUEUE") "${result.length} chars" else result.take(1024)
                    android.util.Log.i("B57.4_HMI", "RECV: $command | $detail")
                    return result
                }
                out.write(b)
            }
            throw IOException("Response too large")
        }
    }
}
