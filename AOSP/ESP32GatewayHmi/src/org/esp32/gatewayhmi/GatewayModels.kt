package org.esp32.gatewayhmi

import org.json.JSONArray
import org.json.JSONObject

object GatewayModels {
    fun objects(a: JSONArray?): List<JSONObject> = if (a == null) emptyList() else (0 until a.length()).mapNotNull { a.optJSONObject(it) }
    fun ready(d: JSONObject) = d.optBoolean("ready") && d.optString("state") == "READY" && d.optString("infoState") == "VERIFIED"
    fun codeText(code: String): String = when(code) {
        "ACKED" -> "Đã xác nhận dữ liệu (Application ACK CRC16)"
        "NOT_COMMITTED" -> "Lỗi trước COMMIT. Có thể chọn lại đích nếu Pending còn hiệu lực."
        "DELIVERY_UNKNOWN" -> "Chưa xác định thiết bị đã nhận hay chưa. Không gửi lại."
        "TARGET_STALE_OR_UNVERIFIED" -> "Đích đã thay đổi hoặc chưa xác minh. Chọn lại thiết bị; bản tin vẫn trong Pending."
        "CHANNEL_NOT_READY_PENDING_RETAINED" -> "Kênh chưa sẵn sàng. Bản tin được giữ nếu còn thời hạn."
        "EXPIRED", "NOT_FOUND_OR_EXPIRED" -> "Bản tin hết hạn hoặc không còn khả dụng."
        "NOT_FOUND" -> "Bản tin không còn trong hàng đợi."
        "QUEUE_FULL" -> "Hàng đợi đã đầy."
        "CANCELED" -> "Đã hủy bản tin."
        "SUBMITTED", "WAITING_FOR_DESTINATION" -> "Đang chờ chọn đích."
        else -> code
    }
    fun verifiedIdentity(d: JSONObject): String? = d.optString("reportedDeviceId").takeIf { d.optString("infoState") == "VERIFIED" && it.isNotBlank() }
    // Group by the actual verified ID, not by protocol. Unverified endpoints remain clearly labeled.
    fun groupKey(d: JSONObject): String = verifiedIdentity(d)?.let { "ID phản hồi: $it" } ?: "Chưa xác minh: ${d.optString("channel")} · ${d.optString("address")}"
}
