package org.esp32.gatewayhmi

// UI selections are not authority: SELECT is still validated by B57.3 Core.
internal data class RouteChoice(val target: String, val device: String, val protocol: String, val ready: Boolean)
internal data class PendingChoice(val id: String, val hex: String, val deadline: Long)
internal data class SendChoice(val pending: String, val hex: String, val target: String, val device: String)
internal class HmiSelection {
    var message: String? = null
        private set
    var device: String? = null
        private set
    var target: String? = null
        private set
    fun chooseMessage(id: String) { if (message != id) { message = id; device = null; target = null } }
    fun chooseDevice(id: String) { if (device != id) { device = id; target = null } }
    fun chooseRoute(route: RouteChoice) { if (route.ready && route.device == device) target = route.target }
    fun clear() { message = null; device = null; target = null }
    fun reconcile(pending: List<PendingChoice>, routes: List<RouteChoice>, now: Long) {
        if (pending.none { it.id == message && it.deadline > now }) { clear(); return }
        if (routes.none { it.device == device && it.ready }) { device = null; target = null; return }
        if (routes.none { it.target == target && it.device == device && it.ready }) target = null
    }
    fun sendChoice(pending: List<PendingChoice>, routes: List<RouteChoice>, now: Long): SendChoice? {
        val p = pending.firstOrNull { it.id == message && it.deadline > now } ?: return null
        val r = routes.firstOrNull { it.target == target && it.device == device && it.ready } ?: return null
        return SendChoice(p.id,p.hex,r.target,r.device)
    }
}
