package org.esp32.gatewayhmi

/** Read-only presentation of observed snapshots and real Core delivery events. No routing or retries. */
data class JournalRoute(val channel: String, val protocol: String, val target: String,
    val deviceId: String, val name: String, val address: String, val ready: Boolean)
data class JournalDelivery(val epoch: Long, val code: String, val target: String,
    val source: String, val payload: String, val pendingId: String, val recovered: Boolean = false)
data class JournalEntry(val epoch: Long, val title: String, val detail: String, val level: String)
class SystemJournal {
    private var connected = false
    private var observed = false
    private var previous = emptyMap<String, JournalRoute>()
    private val lastReady = linkedMapOf<String, JournalRoute>()
    private val targets = linkedMapOf<String, JournalRoute>()
    private val changes = mutableListOf<JournalEntry>()
    private var submitted: Long? = null
    private var lastSeq = 0L
    companion object {
        fun protocol(p: String) = when(p) { "WIFI_TCP" -> "TCP"; "WIFI_UDP" -> "Wi-Fi"; else -> p }
        fun channelProtocol(c: String) = when {
            c.startsWith("uart") -> "UART"; c.startsWith("i2c") -> "I2C"; c.startsWith("spi") -> "SPI"
            c.startsWith("wifi_tcp") -> "TCP"; c.startsWith("wifi_udp") -> "Wi-Fi"; else -> ""
        }
        fun source(s: String) = when(s) { "TCP" -> "Từ máy tính qua Ethernet (TCP)"; "UDP" -> "Từ máy tính qua Ethernet (UDP)"; "HMI" -> "Tạo trên HMI"; "DEMO" -> "Dữ liệu mô phỏng"; else -> "Nguồn chưa xác định" }
    }
    private fun record(t: Long,title: String, detail: String, level: String) {
        changes.add(JournalEntry(t,title,detail,level)); if(changes.size>80) changes.removeAt(0)
    }
    fun disconnected(t: Long) {
        if(!observed || connected) record(t,"Không kết nối được Gateway Core","HMI chưa đọc được trạng thái hệ thống. Không kết luận các thiết bị đã mất kết nối.","warning")
        observed=true; connected=false; previous=emptyMap()
    }
    fun observe(routes: List<JournalRoute>, t: Long, total: Long, maxSeq: Long) {
        val reset = (submitted?.let { total<it } == true) || (lastSeq>0 && maxSeq<lastSeq)
        if(reset) { changes.clear();previous=emptyMap();lastReady.clear();targets.clear();connected=false }
        submitted=total;lastSeq=maxSeq
        val first=!connected
        if(first) record(t,"Đã kết nối Gateway Core","HMI đã đọc được trạng thái hệ thống.","info")
        connected=true;observed=true
        val current=routes.filter{it.ready && it.deviceId.isNotBlank() && it.target.startsWith("D_")}.associateBy{it.channel}
        val priorIds=previous.values.map{it.deviceId}.toSet()
        current.values.groupBy{it.deviceId}.forEach{(id, rs)->
            if(first || id !in priorIds) record(t,if(first) "Thiết bị đang sẵn sàng" else "Phát hiện thiết bị sẵn sàng",
                "${rs.first().name} · ID: $id · ${rs.map{protocol(it.protocol)}.distinct().joinToString(", ")}","success")
        }
        if(!first) {
            previous.forEach{(ch, old)->
                val new=current[ch]
                if(new==null || new.deviceId!=old.deviceId) record(t,"Đường truyền không còn sẵn sàng", "${old.name} · ${protocol(old.protocol)} · ${old.address}","warning")
            }
            current.forEach{(ch, new)->
                val old=previous[ch]; val known=lastReady[ch]
                if(old==null || old.deviceId!=new.deviceId) {
                    if(known?.deviceId==new.deviceId) record(t,"Đường truyền đã sẵn sàng trở lại", "${new.name} · ${protocol(new.protocol)} · ${new.address}","success")
                    else if(new.deviceId in priorIds) record(t,"Đường truyền mới sẵn sàng", "${new.name} · ${protocol(new.protocol)} · ${new.address}","success")
                }
                if(known?.deviceId==new.deviceId && known.address!=new.address) record(t,"Địa chỉ đường truyền thay đổi", "${new.name} · ${protocol(new.protocol)}: ${known.address} → ${new.address}","info")
            }
        }
        current.forEach{(ch,r)->lastReady[ch]=r;targets[r.target]=r}
        while(targets.size>256) targets.remove(targets.keys.first())
        previous=current
    }
    fun seen(channel: String)=lastReady[channel]
    fun routeDescription(target: String): String {
        if(target.isBlank())return ""
        targets[target]?.let{return "${it.name} · ${protocol(it.protocol)} · ${it.address}"}
        val ch=target.removePrefix("D_").substringBeforeLast('_', "")
        val p=channelProtocol(ch)
        return if(p.isBlank()) "Đích cũ (chưa có thông tin)" else "$p · Đích cũ (chưa có danh tính)"
    }
    fun delivery(e: JournalDelivery): JournalEntry {
        val route=routeDescription(e.target);val payload=if(e.payload.isBlank()) "" else "Nội dung: ${e.payload.take(100)}. "
        val id=if(e.pendingId.isBlank()) "" else " · ${e.pendingId}"
        val (title, detail, level)=when(e.code){
            "SUBMITTED","WAITING_FOR_DESTINATION" -> Triple("Đã tiếp nhận bản tin", "${source(e.source)}. ${payload}Đang chờ chọn thiết bị và đường truyền.","info")
            "ACKED" -> Triple("Gửi dữ liệu thành công", "${payload}Thiết bị đã xác nhận tiếp nhận (ACK). ${route}${if(e.recovered) ". Đã khôi phục xác nhận." else ""}","success")
            "NOT_COMMITTED" -> Triple("Gửi chưa hoàn tất", "${payload}${route}. Có thể thử lại theo Core nếu bản tin còn hiệu lực.","warning")
            "DELIVERY_UNKNOWN" -> Triple("Chưa xác định kết quả gửi", "${payload}${route}. Không gửi lại bản tin này.","error")
            "TARGET_STALE_OR_UNVERIFIED","CHANNEL_NOT_READY_PENDING_RETAINED" -> Triple("Chưa thể gửi bản tin", "${payload}${route}. Đường truyền đã thay đổi hoặc chưa sẵn sàng; chọn lại nếu bản tin còn hiệu lực.","warning")
            "EXPIRED" -> Triple("Bản tin đã hết hạn", "Đã hết thời gian chờ xử lý.","warning")
            "CANCELED" -> Triple("Đã hủy bản tin", "${payload}Bản tin được hủy khỏi hàng đợi.","info")
            "QUEUE_FULL" -> Triple("Hàng đợi đã đầy", "${source(e.source)}. Core chưa tiếp nhận bản tin mới.","warning")
            else -> Triple("Sự kiện xử lý bản tin", "${payload}Chi tiết mã ${e.code} có trong nhật ký kỹ thuật.","info")
        }
        return JournalEntry(e.epoch,title,detail.trim()+id,level)
    }
    fun entries(deliveries: List<JournalDelivery>): List<JournalEntry> =
        (changes.asReversed()+deliveries.map(::delivery)).sortedByDescending{it.epoch}.take(100)
}
