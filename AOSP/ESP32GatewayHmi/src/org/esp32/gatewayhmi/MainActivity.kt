package org.esp32.gatewayhmi

import android.app.Activity
import android.app.AlertDialog
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.os.SystemClock
import android.content.res.ColorStateList
import android.graphics.Color
import android.graphics.Typeface
import android.graphics.drawable.GradientDrawable
import android.view.Gravity
import android.view.MotionEvent
import android.view.View
import android.widget.*
import org.json.JSONObject
import java.util.concurrent.Executors

class MainActivity : Activity() {
    private val worker = Executors.newSingleThreadExecutor()
    private val handler = Handler(Looper.getMainLooper())
    private val gate = RequestGate()
    private val selection = HmiSelection()
    private var active = false
    private var confirmOpen = false
    private var touchActive = false
    private var lastScrollAt = 0L
    private var page = 0
    private var systemPage = 0
    private var diagnosticChannel: String? = null
    private var diagnosticBack = 1
    private val journal = SystemJournal()
    private var detailDevice: String? = null
    private var snapshot: JSONObject? = null
    private var resourceData: JSONObject? = null
    private var fileData: JSONObject? = null
    private var fileId: String? = null
    private var fileTarget: String? = null
    private var fileCheck: JSONObject? = null
    private var fileCheckAt = 0L
    private fun files65(): List<JSONObject> {
        val a=fileData?.optJSONArray("files") ?: return emptyList()
        return (0 until a.length()).mapNotNull{a.optJSONObject(it)}
    }
    private fun checkFile65(){
        val id=fileId ?: return; val target=fileTarget ?: return
        fileCheck=null;request("CHECK_FILE $id $target")
    }

    private var resourceAt = 0L
    private var queueData: JSONObject? = null
    private var eventData: JSONObject? = null
    private var capturedAt = 0L
    private var actionRunning = false
    private var lastResult: JSONObject? = null
    private var lastResultRoute = ""
    // If the socket loses a SELECT response, block retry for that pending ID in this HMI session.
    // Core also removes DELIVERY_UNKNOWN from the queue. Never replay automatically.
    private val uncertain = mutableSetOf<String>()
    private lateinit var content: LinearLayout
    private lateinit var tabs: LinearLayout
    private lateinit var scroll: ScrollView
    private lateinit var status: TextView
    private lateinit var notice: TextView
    private var renderedKey = ""
    private var ttlLabel: TextView? = null
    private var sendButton: Button? = null
    private val bg = Color.rgb(13,20,32)
    private val panel = Color.rgb(25,36,53)
    private val muted = Color.rgb(174,190,211)
    private val ink = Color.rgb(241,245,249)
    private val blue = Color.rgb(37,99,235)
    private val green = Color.rgb(134,239,172)
    private val amber = Color.rgb(253,224,130)
    private val red = Color.rgb(252,165,165)
    private fun dp(n: Int) = (n * resources.displayMetrics.density + .5f).toInt()
    private fun now() = SystemClock.elapsedRealtime()
    private fun interacting() = touchActive || SystemClock.uptimeMillis()-lastScrollAt < 350
    private fun col() = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL }
    private fun horizontal() = LinearLayout(this).apply { orientation=LinearLayout.HORIZONTAL; gravity=Gravity.CENTER_VERTICAL }
    private fun rounded(c: Int, radius: Int = 12) = GradientDrawable().apply { setColor(c); cornerRadius=dp(radius).toFloat() }
    private fun label(s: String, size: Float = 15f, color: Int = ink, bold: Boolean = false) = TextView(this).apply {
        text=s; textSize=size; setTextColor(color); setPadding(0,dp(1),0,dp(1)); if(bold) setTypeface(null,Typeface.BOLD)
    }
    private fun button(s: String, on: Boolean = true, selected: Boolean = false, action: () -> Unit) = Button(this).apply {
        text=s; isAllCaps=false; textSize=14f; minHeight=dp(48); minimumHeight=dp(48); minimumWidth=0; minWidth=0
        setPadding(dp(8),dp(5),dp(8),dp(5)); background=rounded(if(selected)blue else Color.rgb(39,55,76),8)
        backgroundTintList=ColorStateList(arrayOf(intArrayOf(-android.R.attr.state_enabled),intArrayOf()),intArrayOf(Color.rgb(32,43,58),if(selected)blue else Color.rgb(39,55,76)))
        setTextColor(ColorStateList(arrayOf(intArrayOf(-android.R.attr.state_enabled),intArrayOf()),intArrayOf(Color.rgb(126,143,163),ink)))
        isEnabled=on; setOnClickListener { action() }
    }
    private fun add(parent: LinearLayout, v: View, margin: Int=6) {
        parent.addView(v,LinearLayout.LayoutParams(-1,-2).apply { bottomMargin=dp(margin) })
    }
    private fun weighted(parent: LinearLayout, v: View, margin: Int=6) {
        parent.addView(v,LinearLayout.LayoutParams(0,-2,1f).apply { marginEnd=dp(margin) })
    }
    private fun card(parent: LinearLayout = content, title: String = ""): LinearLayout {
        val c=col().apply { background=rounded(panel); setPadding(dp(12),dp(8),dp(12),dp(8)) }
        add(parent,c,8); if(title.isNotBlank())add(c,label(title,16f,ink,true),4); return c
    }
    private fun section(parent: LinearLayout, s: String) { add(parent,label(s,16f,ink,true),5) }
    private fun proto(p: String) = when(p) { "WIFI_TCP" -> "TCP"; "WIFI_UDP" -> "Wi-Fi"; else -> p }
    private fun name(d: JSONObject) = d.optString("deviceName").ifBlank { "Thiết bị" }
    private fun devices() = GatewayModels.objects(snapshot?.optJSONArray("devices"))
    private fun ready(d: JSONObject) = GatewayModels.ready(d) && d.optBoolean("online") && GatewayModels.verifiedIdentity(d)!=null && d.optString("id").startsWith("D_")
    private fun groups() = devices().filter { GatewayModels.verifiedIdentity(it)!=null }.groupBy { it.optString("reportedDeviceId") }
    private fun routes() = devices().map { RouteChoice(it.optString("id"),it.optString("reportedDeviceId"),it.optString("protocol"),ready(it)) }
    private fun pending() = GatewayModels.objects(queueData?.optJSONArray("pending"))
    private fun choices() = pending().map { PendingChoice(it.optString("id"),it.optString("payloadHex"),capturedAt+it.optLong("remainingMs")) }
    private fun history() = GatewayModels.objects(snapshot?.optJSONArray("deliveryEvents"))
    private fun readable(hex: String): String = try {
        val b=ByteArray(hex.length/2){ i->hex.substring(2*i,2*i+2).toInt(16).toByte() }; val s=b.toString(Charsets.UTF_8)
        if(s.isBlank()||s.any{it.isISOControl()||it=='\uFFFD'}) "HEX: $hex" else s
    } catch(_:Exception) { "HEX: $hex" }
    private fun timeText(epoch: Long) = if(epoch<=0) "—" else java.text.SimpleDateFormat("HH:mm:ss · dd/MM/yyyy",java.util.Locale.getDefault()).format(java.util.Date(epoch*1000))
    private fun codeName(code: String) = when(code) {
        "ACKED" -> "Gửi thành công"
        "WAITING_FOR_DESTINATION","SUBMITTED" -> "Đã thêm bản tin chờ"
        "NOT_COMMITTED" -> "Chưa hoàn tất – có thể thử lại"
        "DELIVERY_UNKNOWN" -> "Chưa xác định kết quả – không gửi lại"
        "TARGET_STALE_OR_UNVERIFIED","CHANNEL_NOT_READY_PENDING_RETAINED" -> "Đường truyền chưa sẵn sàng – chọn lại"
        "NOT_FOUND","NOT_FOUND_OR_EXPIRED","EXPIRED" -> "Bản tin không còn hiệu lực"
        "CANCELED" -> "Đã hủy bản tin"
        "QUEUE_FULL" -> "Hàng đợi đã đầy"
        "READY" -> "Kênh sẵn sàng"
        "NOT_READY" -> "Kênh chưa sẵn sàng"
        else -> GatewayModels.codeText(code)
    }
    private fun codeColor(code: String) = when(code) { "ACKED","READY" -> green; "DELIVERY_UNKNOWN","NOT_COMMITTED","TARGET_STALE_OR_UNVERIFIED","CHANNEL_NOT_READY_PENDING_RETAINED" -> amber; "SUBMITTED","WAITING_FOR_DESTINATION","CANCELED" -> muted; else -> red }
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        window.statusBarColor=bg; window.navigationBarColor=bg; window.decorView.systemUiVisibility=0
        val root=col().apply { setBackgroundColor(bg); setPadding(dp(12),dp(6),dp(12),dp(6)) }; setContentView(root)
        val header=horizontal(); val title=col(); title.addView(label("Communication Gateway",20f,ink,true)); title.addView(label("Raspberry Pi 4  ·  HMI B65",12f,muted)); header.addView(title,LinearLayout.LayoutParams(0,-2,1f))
        status=label("Đang kết nối…",13f,amber,true); header.addView(status); header.addView(button("Làm mới"){request(null)},LinearLayout.LayoutParams(-2,-2).apply{marginStart=dp(8)}); add(root,header,6)
        notice=label("",14f,muted).apply { visibility=View.GONE }; add(root,notice,4)
        tabs=horizontal()
        scroll=ScrollView(this).apply { isFillViewport=true; clipToPadding=false }; content=col(); scroll.addView(content,FrameLayout.LayoutParams(-1,-2))
        root.addView(scroll,LinearLayout.LayoutParams(-1,0,1f))
        val separator=View(this).apply{setBackgroundColor(Color.rgb(49,63,81))}
        root.addView(separator,LinearLayout.LayoutParams(-1,dp(1)).apply{bottomMargin=dp(6)})
        add(root,tabs,0)
        scroll.setOnScrollChangeListener { _,_,y,_,oldY -> if(y!=oldY) lastScrollAt=SystemClock.uptimeMillis() }
        drawTabs(); render()
    }
    private fun drawTabs() {
        tabs.removeAllViews()
        val names=listOf("Tổng quan","Thiết bị","Gửi dữ liệu","Hệ thống","Tài nguyên")
        val marks=listOf("▦","▣","➤","⚙","▥")
        names.forEachIndexed { i,s ->
            val tile=col().apply{gravity=Gravity.CENTER;background=rounded(if(i==page)Color.rgb(35,67,103) else bg,8);setPadding(dp(4),dp(5),dp(4),dp(5));minimumHeight=dp(52);isClickable=true;isFocusable=true;setOnClickListener{go(i)}}
            tile.addView(label(marks[i],19f,if(i==page)Color.rgb(147,197,253) else muted).apply{gravity=Gravity.CENTER})
            tile.addView(label(s,12f,ink,i==page).apply{gravity=Gravity.CENTER})
            weighted(tabs,tile,if(i==4)0 else 6)
        }
    }
    private fun go(p: Int) { page=p; detailDevice=null; if(p==3)systemPage=0; drawTabs(); render(); if((p==4||p==2)&&!gate.busy)request(null) }
    override fun dispatchTouchEvent(ev: MotionEvent): Boolean {
        if(ev.actionMasked==MotionEvent.ACTION_DOWN)touchActive=true
        return try { super.dispatchTouchEvent(ev) } finally { if(ev.actionMasked==MotionEvent.ACTION_UP||ev.actionMasked==MotionEvent.ACTION_CANCEL){touchActive=false;lastScrollAt=SystemClock.uptimeMillis()} }
    }
    private val renderLater=object:Runnable { override fun run(){if(!active||isDestroyed)return;if(confirmOpen||interacting()){handler.postDelayed(this,200);return};render()} }
    private fun scheduleRender(){handler.removeCallbacks(renderLater);handler.post(renderLater)}
    private val autoRefresh=object:Runnable { override fun run(){if(!active)return;if(!gate.busy&&!interacting()&&!confirmOpen)request(null);handler.postDelayed(this,4000)} }
    private val countdown=object:Runnable { override fun run(){if(!active)return;updateCountdown();handler.postDelayed(this,1000)} }
    override fun onStart(){super.onStart();active=true;request(null);handler.postDelayed(autoRefresh,4000);handler.post(countdown)}
    override fun onStop(){active=false;touchActive=false;gate.clearQueued();handler.removeCallbacks(renderLater);handler.removeCallbacks(autoRefresh);handler.removeCallbacks(countdown);super.onStop()}
    override fun onDestroy(){handler.removeCallbacksAndMessages(null);worker.shutdownNow();super.onDestroy()}
    private fun showNotice(s: String,color: Int=muted){notice.text=s;notice.setTextColor(color);notice.visibility=if(s.isBlank())View.GONE else View.VISIBLE}
    private fun request(cmd: String?) {
        if(!active||isDestroyed)return
        // Explicit actions are never queued or automatically replayed. Operator can tap again after refresh.
        if(gate.busy){if(cmd!=null)showNotice("Đang cập nhật hoặc xử lý lệnh. Lệnh mới chưa gửi.",amber);return}
        if(gate.offer(cmd)!=RequestGate.Decision.START)return
        actionRunning=cmd!=null
        val wantResources=page==4
        val wantFiles=page==2
        val isMessageAction=cmd!=null && (cmd.startsWith("SELECT ")||cmd.startsWith("SUBMIT ")||cmd.startsWith("CANCEL "))
        val resultRoute=if(cmd?.startsWith("SELECT ")==true) devices().firstOrNull{it.optString("id")==cmd.substringAfterLast(' ')}?.let{"${name(it)} · ${proto(it.optString("protocol"))}"}.orEmpty() else ""
        if(cmd!=null){showNotice("Đang xử lý…",amber);render()}
        worker.execute {
            var response: JSONObject?=null
            try {
                val client=BridgeClient()
                response=cmd?.let { JSONObject(client.request(it)) }
                val s=JSONObject(client.request("SNAPSHOT"));require(s.getInt("schema")==1);s.getJSONArray("devices");s.getJSONArray("channels")
                val start=now();val q=JSONObject(client.request("QUEUE"));q.getJSONArray("pending")
                val res=if(wantResources)try{JSONObject(client.request("RESOURCES"))}catch(_:Exception){null}else null
                val fs=if(wantFiles)try{JSONObject(client.request("FILES"))}catch(_:Exception){null}else null
                val resAt=now()
                // Large frame-level events are only requested on the log screen, not on every refresh.
                val r=response
                handler.post {
                    gate.finish(false);actionRunning=false
                    if(!active||isDestroyed)return@post
                    snapshot=s;queueData=q;capturedAt=start
                    if(wantResources){resourceData=res;resourceAt=resAt}
                    val previousFile=fileId
                    if(wantFiles){fileData=fs;val files=files65();if(files.none{it.optString("id")==fileId}){fileId=files.lastOrNull()?.optString("id");fileCheck=null};if(fileTarget!=null&&devices().none{ready(it)&&it.optString("id")==fileTarget}){fileTarget=null;fileCheck=null}}
                    if(cmd?.startsWith("CHECK_FILE ")==true&&cmd=="CHECK_FILE $fileId $fileTarget"){fileCheck=r;fileCheckAt=now()}
                    if(cmd?.startsWith("DELETE_FILE ")==true){fileCheck=null}

                    journal.observe(devices().map { d -> JournalRoute(d.optString("channel"),d.optString("protocol"),d.optString("id"),d.optString("reportedDeviceId"),name(d),d.optString("address"),ready(d)) },System.currentTimeMillis()/1000,s.optJSONObject("statistics")?.optLong("submitted")?:0,history().maxOfOrNull{it.optLong("seq")}?:0)
                    uncertain.retainAll(pending().map{it.optString("id")}.toSet())
                    selection.reconcile(choices(),routes(),now())
                    status.text="Core hoạt động";status.setTextColor(green)
                    if(r!=null){if(cmd?.startsWith("CHECK_FILE ")==true){if(r.has("file"))showNotice("") else showNotice("Kiểm tra file: "+r.optString("code"),amber)} else if(cmd?.startsWith("CAPACITY ")==true||cmd?.startsWith("CHECK_CAPACITY ")==true){showNotice("");showCapacity(r)} else {if(isMessageAction){lastResult=r;lastResultRoute=resultRoute};if(page==2&&isMessageAction)showNotice("") else showNotice(codeName(r.optString("code")),codeColor(r.optString("code")))}}
                    scheduleRender()
                    if(cmd==null&&page==2&&previousFile!=fileId&&fileId!=null&&fileTarget!=null&&!confirmOpen){checkFile65()}
                }
            } catch(ex: Exception) {
                val r=response
                android.util.Log.e("B57.6_HMI","Request failed",ex)
                handler.post {
                    gate.finish(false);actionRunning=false
                    if(!active||isDestroyed)return@post
                    if(r!=null){if(isMessageAction){lastResult=r;lastResultRoute=resultRoute};showNotice(codeName(r.optString("code"))+" · Không làm mới được.",amber)}
                    else if(cmd!=null){if(cmd.startsWith("SELECT ")) uncertain.add(cmd.split(' ')[1]);showNotice("Chưa xác định kết quả lệnh. Không tự gửi lại.",amber)}
                    journal.disconnected(System.currentTimeMillis()/1000);snapshot=null;resourceData=null;fileData=null;fileCheck=null;queueData=null;eventData=null;selection.clear();status.text="Mất kết nối Core";status.setTextColor(red);render()
                }
            }
        }
    }
    private fun confirm(title: String, body: String, action: () -> Unit) {
        if(confirmOpen||actionRunning)return
        confirmOpen=true
        val d=AlertDialog.Builder(this).setTitle(title).setMessage(body).setNegativeButton("Quay lại",null).setPositiveButton("Xác nhận"){_,_->action()}.create()
        d.setOnDismissListener{confirmOpen=false;scheduleRender()};d.show()
    }
    private fun capacityDialog(d: JSONObject) {
        if(confirmOpen||actionRunning)return
        request("CAPACITY ${d.optString("id")}")
    }
    private fun showCapacity(r: JSONObject){
        val code=r.optString("code")
        val title=when(code){"SIZE_FITS"->"Đủ kích thước vùng OTA";"FILE_TOO_LARGE"->"File lớn hơn vùng OTA";"CAPACITY_READ"->"Dung lượng thiết bị";"OTA_SLOT_UNAVAILABLE"->"Không có vùng OTA khả dụng";else->"Không đọc được dung lượng · $code"}
        fun bytes(key:String)=if(!r.has(key)||r.isNull(key))"Không có số đo" else "${r.optLong(key)} byte"
        val message=if(!r.has("heapFreeBytes"))code else "Thiết bị: ${r.optString("deviceId")}\nGiao thức: ${r.optString("protocol")}\nRAM heap trống: ${bytes("heapFreeBytes")}\nKhối RAM lớn nhất: ${bytes("largestBlockBytes")}\nFlash vật lý: ${bytes("flashBytes")}\nPhân vùng OTA kế tiếp: ${bytes("otaSlotBytes")}\nBộ nhớ file thường: ${bytes("fileStorageFreeBytes")}\n\nSố đo tại thời điểm truy vấn. Chưa giữ chỗ bộ nhớ."
        confirmOpen=true;val dialog=AlertDialog.Builder(this).setTitle(title).setMessage(message).setPositiveButton("Đóng",null).create();dialog.setOnDismissListener{confirmOpen=false;scheduleRender()};dialog.show()
    }
    private fun newMessage() {
        if(confirmOpen||actionRunning)return
        val edit=EditText(this).apply{hint="Nội dung UTF-8 (1–16 byte)";setSingleLine(true)}
        confirmOpen=true
        val dialog=AlertDialog.Builder(this).setTitle("Tạo bản tin tại HMI").setView(edit).setNegativeButton("Hủy",null).setPositiveButton("Thêm",null).create()
        dialog.setOnDismissListener{confirmOpen=false;scheduleRender()}
        dialog.setOnShowListener { dialog.getButton(AlertDialog.BUTTON_POSITIVE).setOnClickListener {
            val b=edit.text.toString().toByteArray(Charsets.UTF_8);if(b.isEmpty()||b.size>16){edit.error="Cần 1–16 byte";return@setOnClickListener}
            val hex=b.joinToString(""){"%02X".format(it.toInt() and 255)};dialog.dismiss();request("SUBMIT $hex")
        }};dialog.show()
    }
    private fun metric(parent: LinearLayout, title: String, value: String, color: Int=ink, action: (() -> Unit)?=null, mark: String="") {
        val c=col().apply{background=rounded(panel,10);setPadding(dp(12),dp(8),dp(8),dp(8))}
        if(mark.isNotBlank())c.addView(label(mark,17f,Color.rgb(147,197,253)))
        c.addView(label(value,25f,color,true));c.addView(label(title,13f,muted));weighted(parent,c)
        if(action!=null){c.isClickable=true;c.isFocusable=true;c.setOnClickListener{action()}}
    }
    private fun protoOrder(p: String)=listOf("UART","I2C","SPI","WIFI_UDP").indexOf(p).let{if(it<0)99 else it}
    private fun deviceCard(parent: LinearLayout, id: String, g: List<JSONObject>, clickable: Boolean) {
        val c=card(parent);val first=g.first();val online=g.count{ready(it)}
        val r=horizontal();r.addView(label("▣",22f,Color.rgb(147,197,253)),LinearLayout.LayoutParams(dp(30),-2))
        val title=col();title.addView(label(name(first),17f,ink,true));title.addView(label(id,12f,muted));r.addView(title,LinearLayout.LayoutParams(0,-2,1f));r.addView(label(if(online>0)"ONLINE" else "OFFLINE",12f,if(online>0)green else muted,true));add(c,r,6)
        // One chip per protocol; multiple routes remain separately selectable on the send page.
        g.groupBy{it.optString("protocol")}.entries.sortedBy{protoOrder(it.key)}.chunked(5).forEach{ group ->
            val chips=horizontal();group.forEach { (protocol,ds) -> val on=ds.any{ready(it)};val p=label((if(clickable)"" else if(on)"✓\n" else "–\n")+proto(protocol),13f,if(on)green else muted,true).apply{gravity=Gravity.CENTER;background=rounded(if(on)Color.rgb(20,56,46) else Color.rgb(39,55,76),7);setPadding(dp(5),dp(6),dp(5),dp(6))};if(clickable)chips.addView(p,LinearLayout.LayoutParams(-2,-2).apply{marginEnd=dp(6)}) else weighted(chips,p,4) };add(c,chips,0)
        }
        if(clickable){c.isClickable=true;c.isFocusable=true;c.setOnClickListener{page=1;detailDevice=id;drawTabs();render()}}
    }
    private fun render() {
        val key="$page:$systemPage:$detailDevice:$diagnosticChannel";val y=if(key==renderedKey)scroll.scrollY else 0;renderedKey=key
        content.removeAllViews();ttlLabel=null;sendButton=null
        if(snapshot==null){card(title="Chưa kết nối Gateway").addView(label("Khởi chạy Core B65 trên Pi4 rồi nhấn Làm mới.",16f,muted));return}
        selection.reconcile(choices(),routes(),now())
        when(page){0->overview();1->devicePage();2->sendPage();4->resourceScreen();else->systemScreen()}
        scroll.post{if(renderedKey==key)scroll.scrollTo(0,y)};updateCountdown()
    }
    private fun resourceScreen(){
        val r=resourceData
        section(content,"Tài nguyên Raspberry Pi 4")
        if(r==null || !r.optBoolean("ok")){
            card(title="Chưa có số đo B63").addView(label("Cần Core B63. Nhấn Làm mới để lấy mẫu; CPU cần ít nhất hai mẫu.",14f,amber));return
        }
        fun value(k:String):Double?=if(r.isNull(k))null else r.optDouble(k).takeIf{it.isFinite()&&it>=0}
        fun percent(n:Double?)=n?.let{String.format(java.util.Locale.US,"%.2f%%",it)}?:"Không có số đo"
        fun bytes(n:Double?):String=when{n==null->"Không có số đo";n>=1073741824.0->String.format(java.util.Locale.US,"%.2f GiB",n/1073741824.0);else->String.format(java.util.Locale.US,"%.2f MiB",n/1048576.0)}
        fun duration(n:Double?):String=n?.toLong()?.let{ "${it/86400}d ${(it/3600)%24}h ${(it/60)%60}m ${it%60}s" }?:"Không có số đo"
        val age=r.optLong("sampleAgeSec",-1)+(now()-resourceAt).coerceAtLeast(0L)/1000
        val meta=card(title="Thông tin mẫu")
        meta.addView(label("PID Gateway: ${r.optInt("pid")} · Tuổi mẫu: ${age}s · Lấy mẫu khoảng 1 giây",13f,if(age>8)amber else muted))
        meta.addView(label("Pi4 uptime: ${duration(value("systemUptimeSec"))} · Core uptime: ${duration(value("coreUptimeSec"))}",14f,ink))
        if(age>8)meta.addView(label("Mẫu có thể đã cũ. Không dùng để quyết định dung lượng truyền.",14f,amber))
        fun bar(parent:LinearLayout,title:String,p:Double?,detail:String){
            parent.addView(label("$title: ${percent(p)}",16f,ink,true))
            val v=ProgressBar(this,null,android.R.attr.progressBarStyleHorizontal).apply{max=1000;progress=((p?:0.0)*10).toInt().coerceIn(0,1000);progressTintList=ColorStateList.valueOf(if((p?:0.0)>85)amber else green);visibility=if(p==null)View.GONE else View.VISIBLE}
            parent.addView(v,LinearLayout.LayoutParams(-1,dp(12)));parent.addView(label(detail,13f,muted))
        }
        val row=horizontal();val cpuCard=col().apply{background=rounded(panel);setPadding(dp(12),dp(8),dp(12),dp(8))};val ramCard=col().apply{background=rounded(panel);setPadding(dp(12),dp(8),dp(12),dp(8))}
        bar(cpuCard,"CPU hệ thống",value("cpuPct"),"Tất cả lõi, idle + iowait không tính là bận")
        bar(cpuCard,"CPU Gateway",value("gatewayCpuPct"),"Tỷ lệ trên tổng năng lực CPU Pi4 (mọi luồng Core)")
        val temp=if(r.isNull("cpuTempC"))null else r.optDouble("cpuTempC").takeIf{it.isFinite()}
        cpuCard.addView(label("Nhiệt độ CPU/SoC: ${temp?.let{String.format(java.util.Locale.US,"%.1f °C",it)}?:"Không có số đo"}",14f,ink))
        bar(ramCard,"RAM hệ thống",value("ramUsedPct"),"Tổng: ${bytes(value("ramBytes"))} · Khả dụng: ${bytes(value("ramAvailableBytes"))}")
        ramCard.addView(label("Gateway RSS: ${bytes(value("gatewayRssBytes"))}",16f,ink,true));ramCard.addView(label("RSS là bộ nhớ resident của tiến trình, có thể gồm trang dùng chung.",13f,muted))
        weighted(row,cpuCard,6);weighted(row,ramCard,0);add(content,row,8)
        val disk=card(title="Bộ nhớ lưu trữ /data")
        val total=value("dataBytes");val free=value("dataAvailableBytes");val used=if(total!=null&&free!=null&&total>0&&free<=total)100.0*(total-free)/total else null
        bar(disk,"Không khả dụng",used,"Tổng: ${bytes(total)} · Khả dụng (statvfs f_bavail): ${bytes(free)}")
        disk.addView(label("Giá trị /data là của Pi4, không phải RAM hay Flash ESP32. Kiểm tra lại và chừa dung lượng dự phòng trước khi ghi file.",13f,muted))
        val trend=card(title="Biến động gần nhất · tối đa 60 mẫu")
        val hist=r.optJSONArray("history")
        val series=ArrayList<List<Double?>>()
        for(k in 1..3){val values=ArrayList<Double?>();if(hist!=null)for(i in 0 until hist.length()){val a=hist.optJSONArray(i);values.add(if(a==null||a.isNull(k))null else a.optDouble(k).takeIf{it.isFinite()&&it in 0.0..100.0})};series.add(values)}
        val colors=intArrayOf(Color.rgb(96,165,250),green,amber)
        val titles=listOf("CPU hệ thống","CPU Gateway","RAM hệ thống")
        for(i in 0..2){val valid=series[i].filterNotNull();val stats=if(valid.isEmpty())"Không có số đo" else "TB ${percent(valid.average())} · đỉnh ${percent(valid.maxOrNull())}";trend.addView(label("${titles[i]}: $stats",13f,colors[i]))}
        trend.addView(object:View(this){val paint=android.graphics.Paint(android.graphics.Paint.ANTI_ALIAS_FLAG)
            override fun onDraw(canvas:android.graphics.Canvas){super.onDraw(canvas);val l=dp(32).toFloat();val rr=width-dp(8).toFloat();val t=dp(8).toFloat();val b=height-dp(18).toFloat();if(rr<=l||b<=t)return
                paint.strokeWidth=dp(1).toFloat();paint.textSize=dp(10).toFloat();for(i in 0..4){val y=t+(b-t)*i/4f;paint.color=Color.rgb(64,78,96);canvas.drawLine(l,y,rr,y,paint);paint.color=muted;canvas.drawText("${100-i*25}%",0f,y+dp(3),paint)}
                for(k in series.indices){val a=series[k];paint.color=colors[k];paint.strokeWidth=dp(2).toFloat();var px=0f;var py=0f;var prior=false
                    for(i in a.indices){val v=a[i];if(v==null){prior=false;continue};val x=if(a.size<=1)rr else l+(rr-l)*i/(a.size-1).toFloat();val y=b-(b-t)*(v/100).toFloat();if(prior)canvas.drawLine(px,py,x,y,paint)else canvas.drawCircle(x,y,dp(2).toFloat(),paint);px=x;py=y;prior=true}}
                paint.color=muted;canvas.drawText("Cũ hơn",l,b+dp(14),paint);canvas.drawText("Mới nhất",rr-dp(50),b+dp(14),paint)
            }
        },LinearLayout.LayoutParams(-1,dp(150)))
        trend.addView(label("Mẫu theo thứ tự thu thập trong phiên Core. Không đo CPU riêng của HMI/scrcpy; scrcpy có thể làm tăng tải hệ thống.",13f,muted))
    }
    private fun overview() {
        val r=horizontal();metric(r,"Thiết bị",groups().count{it.value.any{d->ready(d)}}.toString(),ink,{go(1)},"▣");metric(r,"Đường truyền",devices().count{ready(it)}.toString(),ink,{go(1)},"⌘");metric(r,"Bản tin chờ",pending().size.toString(),ink,{go(2)},"▤");add(content,r,14)
        section(content,"Thiết bị đang kết nối")
        val online=groups().filterValues{it.any{d->ready(d)}}
        if(online.isEmpty())card().addView(label("Chưa có thiết bị được xác minh.",16f,muted))
        online.forEach{(id,g)->deviceCard(content,id,g,false)}
    }
    private fun devicePage() {
        val g=groups();val id=detailDevice
        if(id!=null){add(content,button("← Danh sách thiết bị"){detailDevice=null;render()});val ds=g[id];if(ds==null){card().addView(label("Thiết bị không còn được xác minh.",16f,amber));return};deviceCard(content,id,ds,false);val c=card(title="Thông tin kết nối");c.addView(label("Firmware: ${ds.first().optString("firmwareVersion")}",14f,muted));ds.forEach{d->c.addView(label("${proto(d.optString("protocol"))}  ·  ${if(ready(d))"Sẵn sàng" else "Chưa sẵn sàng"}",16f,if(ready(d))green else amber,true));c.addView(label(d.optString("address"),14f,muted));c.addView(button("Đọc bộ nhớ · ${proto(d.optString("protocol"))}",ready(d)&&!actionRunning){capacityDialog(d)})};return}
        val heading=horizontal();heading.addView(label("Thiết bị",17f,ink,true),LinearLayout.LayoutParams(0,-2,1f));heading.addView(label("${g.count{it.value.any{d->ready(d)}}} đang kết nối",13f,green));add(content,heading,6)
        if(g.isEmpty())card().addView(label("Chưa có thiết bị được xác minh.",16f,muted))
        g.forEach{(device,ds)->deviceCard(content,device,ds,true)}
    }
    private fun sendPage() {
        val qs=pending();val available=groups().filterValues{it.any{d->ready(d)}}
        val top=horizontal();top.addView(label("Gửi dữ liệu",18f,ink,true),LinearLayout.LayoutParams(0,-2,1f));top.addView(label("${qs.size} bản tin chờ",13f,amber));add(content,top,5)
        val result=lastResult
        if(result!=null){val c=card();val code=result.optString("code");c.addView(label(codeName(code),16f,codeColor(code),true));val hex=result.optString("payloadHex");if(hex.isNotBlank())c.addView(label(readable(hex),14f,muted));if(lastResultRoute.isNotBlank())c.addView(label(lastResultRoute,13f,muted));if(code=="DELIVERY_UNKNOWN")c.addView(label("Không phát lại dữ liệu.",13f,amber))}
        filePanel65()
        section(content,"1. Chọn bản tin ngắn")
        if(qs.isEmpty())card().addView(label("Chưa có bản tin. Gửi dữ liệu từ máy tính hoặc tạo bản tin.",14f,muted))
        qs.forEach { q ->
            val id=q.optString("id");val selected=selection.message==id;val expired=capturedAt+q.optLong("remainingMs")<=now()
            val item=horizontal().apply{background=rounded(if(selected)Color.rgb(31,62,97) else panel,8).apply{if(selected)setStroke(dp(1),Color.rgb(96,165,250))};setPadding(dp(10),dp(6),dp(10),dp(6));minimumHeight=dp(48);isEnabled=!actionRunning&&!expired;isClickable=isEnabled;isFocusable=isEnabled;setOnClickListener{if(!actionRunning&&!expired){selection.chooseMessage(id);lastResult=null;lastResultRoute="";render()}}}
            item.addView(label(if(selected)"◉" else "○",19f,if(selected)Color.rgb(96,165,250) else muted),LinearLayout.LayoutParams(dp(28),-2))
            val text=col();text.addView(label(readable(q.optString("payloadHex")),15f,ink,true));text.addView(label("Bản tin #${id.substringAfterLast('-')}",12f,muted));item.addView(text,LinearLayout.LayoutParams(0,-2,1f));if(expired)item.addView(label("Hết hạn",12f,amber));add(content,item,5)
        }
        val selectedQ=qs.firstOrNull{it.optString("id")==selection.message}
        section(content,"2. Chọn thiết bị nhận")
        val current=selection.device?.let{available[it]}?.firstOrNull()
        add(content,button((current?.let{name(it)+"  ·  "+it.optString("reportedDeviceId")} ?: "Chọn thiết bị")+"   ⌄",!actionRunning&&selectedQ!=null&&available.isNotEmpty()){chooseDestination()},5)
        if(available.isEmpty())add(content,label("Không có thiết bị sẵn sàng.",13f,muted))
        section(content,"3. Chọn giao thức")
        val ds=selection.device?.let{available[it]}.orEmpty().filter{ready(it)}
        // A single row of four standard protocol choices, just like the approved mockup.
        // Multiple physical routes of the same protocol get a separate address picker.
        val protocols=listOf("UART","I2C","SPI","WIFI_UDP")
        val row=horizontal()
        protocols.forEachIndexed{i,p->val matches=ds.filter{it.optString("protocol")==p};val chosen=matches.any{it.optString("id")==selection.target};weighted(row,button(proto(p),!actionRunning&&matches.isNotEmpty(),chosen){if(matches.size==1)chooseRoute(matches.first()) else chooseProtocolRoute(p,matches)},if(i==protocols.lastIndex)0 else 5)}
        add(content,row,6)
        val selectedRoute=ds.firstOrNull{it.optString("id")==selection.target}
        if(selectedRoute!=null&&ds.count{it.optString("protocol")==selectedRoute.optString("protocol")}>1)add(content,label("Địa chỉ: ${selectedRoute.optString("address")}",13f,muted))
        val choice=selection.sendChoice(choices(),routes(),now());val blocked=selection.message in uncertain
        if(blocked)add(content,label("Lần gửi trước chưa rõ kết quả. Không gửi lại bản tin này trong phiên HMI.",13f,amber))
        val b=button("➤  Gửi dữ liệu",choice!=null&&!actionRunning&&!blocked,true){sendSelected()};sendButton=b;add(content,b,5)
        // Auxiliary actions stay below the main workflow instead of creating extra cards.
        val extra=horizontal();weighted(extra,button("+ Tạo bản tin",!actionRunning){newMessage()})
        if(selectedQ!=null){weighted(extra,button("Hủy bản tin",!actionRunning){val id=selectedQ.optString("id");confirm("Hủy bản tin",readable(selectedQ.optString("payloadHex"))){request("CANCEL $id")}});val t=label("",12f,amber);ttlLabel=t;extra.addView(t)}
        add(content,extra,0)
    }
    private fun filePanel65(){
        val c=card(title="File từ Web COM4 · Kiểm tra trước khi gửi ECU")
        val fs=files65();val routes=devices().filter{ready(it)}
        if(fileData?.optBoolean("ok")!=true){c.addView(label("Chưa đọc được kho file Pi4. Nhấn Làm mới.",14f,amber));return}
        val storage=fileData?.optJSONObject("storage")
        if(storage?.optBoolean("ok")==true){
            val total=storage.optLong("totalBytes");val used=storage.optLong("usedBytes")
            val ratio=if(total>0)String.format(java.util.Locale.US,"%.2f%%",used.toDouble()*100/total) else "—"
            c.addView(label("Pi4 đã dùng: $used / $total byte ($ratio)\nCòn trống khả dụng: ${storage.optLong("availableBytes")} byte\nNhận file tối đa hiện tại: ${storage.optLong("maxFileBytes")} byte · Kho: ${storage.optLong("fileCount")}/${storage.optLong("maxCount")} file",13f,ink))
        }else c.addView(label("Chưa đọc được dung lượng lưu trữ Pi4",13f,amber))
        if(fs.isEmpty()){c.addView(label("Chưa có file. Chọn Gửi file đến Pi4 trên Web COM4.",14f,muted));return}
        fs.forEach{f->val id=f.optString("id");c.addView(button((if(fileId==id)"✓ " else "")+f.optString("name")+" · "+f.optLong("size")+" byte",!actionRunning&&!gate.busy,fileId==id){fileId=id;fileCheck=null;if(fileTarget!=null)checkFile65() else render()})}
        val f=fs.firstOrNull{it.optString("id")==fileId} ?: return
        c.addView(label("SHA-256 khi lưu: "+f.optString("sha256"),12f,muted))
        c.addView(label("Chọn thiết bị nhận và giao thức",14f,ink,true))
        routes.forEach{d->val target=d.optString("id");c.addView(button((if(fileTarget==target)"✓ " else "")+name(d)+" · "+proto(d.optString("protocol"))+" · "+d.optString("address"),!actionRunning&&!gate.busy,fileTarget==target){fileTarget=target;checkFile65()})}
        val r=fileCheck
        if(r!=null&&r.optJSONObject("file")?.optString("id")==fileId){
            val code=r.optString("code");val text=when(code){"SIZE_FITS"->"Đủ kích thước vùng OTA";"FILE_TOO_LARGE"->"File vượt kích thước vùng OTA";"OTA_SLOT_UNAVAILABLE"->"Không có vùng OTA khả dụng";else->"Không kiểm tra được: $code"}
            c.addView(label(text,17f,if(code=="SIZE_FITS")green else red,true))
            fun b(k:String)=if(!r.has(k)||r.isNull(k))"Không có số đo" else "${r.optLong(k)} byte"
            c.addView(label("Kích thước file: ${f.optLong("size")} byte\nOTA kế tiếp: ${b("otaSlotBytes")}\nRAM heap trống: ${b("heapFreeBytes")}\nFlash vật lý: ${b("flashBytes")}\nKhối RAM lớn nhất: ${b("largestBlockBytes")}\nTuổi số đo: ${(now()-fileCheckAt)/1000} giây",14f,ink))
            if(!r.isNull("otaSlotBytes")&&r.has("otaSlotBytes")){val ota=r.optLong("otaSlotBytes");val size=f.optLong("size");val diff=ota-size;val ratio=if(ota>0)String.format(java.util.Locale.US,"%.2f%%",size.toDouble()*100/ota) else "—";c.addView(label("File / OTA: $size / $ota byte ($ratio)",14f,ink));c.addView(label(if(diff>=0)"Còn dư theo kích thước: $diff byte" else "Vượt ${-diff} byte",14f,if(diff>=0)green else red))}
        }
        c.addView(button("Kiểm tra lại dung lượng",fileTarget!=null&&!actionRunning&&!gate.busy){checkFile65()})
        c.addView(label("B65 chỉ lưu file trên Pi4 và kiểm tra kích thước. Chưa truyền tới ECU, chưa xác thực firmware hoặc giữ chỗ OTA.",13f,muted))
        c.addView(button("Xóa file trên Pi4",!actionRunning&&!gate.busy){confirm("Xóa file",f.optString("name")){request("DELETE_FILE ${f.optString("id")}")}})
    }
    private fun chooseDestination(){
        if(confirmOpen||actionRunning)return
        val entries=groups().filterValues{it.any{d->ready(d)}}.entries.toList();if(entries.isEmpty())return
        confirmOpen=true
        val dialog=AlertDialog.Builder(this).setTitle("Chọn thiết bị nhận").setItems(entries.map{(id,ds)->"${name(ds.first())} · $id"}.toTypedArray()){_,i->selection.chooseDevice(entries[i].key);render()}.setNegativeButton("Quay lại",null).create()
        dialog.setOnDismissListener{confirmOpen=false;scheduleRender()};dialog.show()
    }
    private fun chooseRoute(d: JSONObject){selection.chooseRoute(RouteChoice(d.optString("id"),d.optString("reportedDeviceId"),d.optString("protocol"),ready(d)));render()}
    private fun chooseProtocolRoute(p: String,ds: List<JSONObject>){
        if(confirmOpen||actionRunning||ds.isEmpty())return
        confirmOpen=true
        val dialog=AlertDialog.Builder(this).setTitle("Chọn địa chỉ ${proto(p)}").setItems(ds.map{it.optString("address")}.toTypedArray()){_,i->chooseRoute(ds[i])}.setNegativeButton("Quay lại",null).create()
        dialog.setOnDismissListener{confirmOpen=false;scheduleRender()};dialog.show()
    }
    private fun updateCountdown(){val p=choices().firstOrNull{it.id==selection.message};val left=if(p==null)0 else maxOf(0,p.deadline-now());ttlLabel?.text=if(left<=0)"Đã hết hạn" else "Còn ${(left+999)/1000} giây";if(left<=0)sendButton?.isEnabled=false}
    private fun sendSelected() {
        val c=selection.sendChoice(choices(),routes(),now())?:return
        if(c.pending in uncertain||actionRunning)return
        val d=devices().firstOrNull{it.optString("id")==c.target&&ready(it)}?:return
        confirm("Xác nhận gửi dữ liệu","${readable(c.hex)}\nĐến: ${name(d)} (${c.device})\nQua: ${proto(d.optString("protocol"))} · ${d.optString("address")}") {
            val fresh=selection.sendChoice(choices(),routes(),now())
            if(fresh!=c||c.pending in uncertain){showNotice("Bản tin hoặc đường truyền đã thay đổi. Chọn lại.",amber);return@confirm}
            request("SELECT ${c.pending} ${c.target}")
        }
    }
    private fun systemScreen() {
        section(content,"Hệ thống")
        if(systemPage!=0)add(content,button(when(systemPage){4->"← Nhật ký hệ thống";5,6->"← Chẩn đoán đường truyền";else->"← Hệ thống"}){systemPage=when(systemPage){4->2;5->diagnosticBack;6->1;else->0};render()})
        val stats=snapshot?.optJSONObject("statistics")
        if(systemPage==0){
            val res=snapshot?.optJSONObject("resourcesB60")
            if(res!=null){val c=card(title="Tài nguyên Pi4 · B60.1")
                listOf("ramBytes" to "Tổng dung lượng RAM", "ramAvailableBytes" to "RAM còn khả dụng", "dataBytes" to "Dung lượng lưu trữ /data", "dataAvailableBytes" to "Dung lượng lưu trữ còn trống /data").forEach{(k,v)->add(c,label("$v: ${if(res.isNull(k)) "—" else java.lang.String.format(java.util.Locale.US,"%.2f GiB",res.optLong(k)/1073741824.0)}",14f))}
                val ingress=snapshot?.optJSONObject("ingressPayloadB60")
                if(ingress!=null)listOf("udpBytes" to "UDP", "tcpBytes" to "TCP", "hmiBytes" to "HMI").forEach{(k,v)->add(c,label("Dung lượng dữ liệu nhận vào hàng đợi qua $v: ${ingress.optLong(k)} B",13f,muted))}
            }
        }

        fun stat(k:String)=stats?.optLong(k)?.toString()?:"—"
        when(systemPage){
            0->{
                val row1=horizontal();metric(row1,"Đã tiếp nhận",stat("submitted"));metric(row1,"Gửi thành công",stat("acked"),green);add(content,row1,5)
                val row2=horizontal();metric(row2,"Lượt gửi chưa hoàn tất",stat("precommitFailed"),red);metric(row2,"Chưa rõ kết quả",stat("deliveryUnknown"),amber);add(content,row2,9)
                section(content,"Lịch sử truyền dữ liệu")
                val h=history().filter{it.optString("code")!="SUBMITTED"}
                if(h.isEmpty())card().addView(label("Chưa có kết quả trong phiên Core.",14f,muted))
                h.take(3).forEach{v->historyItem(content,v)}
                if(h.size>3)add(content,button("Xem toàn bộ lịch sử (${h.size})"){systemPage=3;render()})
                add(content,button("⌁  Chẩn đoán đường truyền     ›"){systemPage=1;render()})
                add(content,button("▤  Nhật ký hệ thống     ›"){systemPage=2;render()},0)
            }
            3->{section(content,"Lịch sử truyền (phiên Core)");history().filter{it.optString("code")!="SUBMITTED"}.forEach{historyItem(content,it)}}
            1->diagnostics(false)
            2->journalScreen()
            4->technicalJournal()
            5->channelDetails()
            6->{
                section(content,"Chẩn đoán nâng cao")
                val c=card(title="Thống kê kỹ thuật");listOf("precommitFailed","blocked","canceled","expired","queueFull","failoverAcked","commitRecovered","pending").forEach{c.addView(label("$it: ${stat(it)}",14f,muted))};c.addView(label("Bộ đếm theo phiên Core; lỗi dò slot trống không đồng nghĩa lỗi payload.",13f,muted));val n=card(title="Mạng");val net=snapshot?.optJSONObject("network");n.addView(label("Ethernet ingress: ${net?.optString("ingressBindIp")}:${net?.optInt("ingressPort")}",14f));GatewayModels.objects(net?.optJSONArray("interfaces")).forEach{n.addView(label("${it.optString("id")} · ${it.optString("ip")}",14f,muted))}
                diagnostics(true)
            }

        }
    }
    private fun channelList() = GatewayModels.objects(snapshot?.optJSONArray("channels"))
    private fun journalColor(level: String) = when(level){"success"->green;"warning"->amber;"error"->red;else->Color.rgb(147,197,253)}
    private fun journalScreen(){
        section(content,"Nhật ký hệ thống")
        add(content,label("Sự kiện mới nhất ở trên. Thời gian kết nối là lúc HMI quan sát được; bản tin dùng thời gian Core.",12f,muted))
        if(snapshot==null)add(content,label("Chưa kết nối Core. Chỉ hiển thị sự kiện HMI đã quan sát.",13f,amber))
        val deliveries=history().map { v -> JournalDelivery(v.optLong("epoch"),v.optString("code"),v.optString("target"),v.optString("source"),v.optString("payloadHex").let{if(it.isBlank()) "" else readable(it)},v.optString("pendingId"),v.optBoolean("commitRecovered")) }
        val events=journal.entries(deliveries)
        if(events.isEmpty())add(content,label("Chưa có sự kiện.",14f,muted))
        events.forEach{e->
            val c=card();val r=horizontal();r.addView(label(when(e.level){"success"->"✓";"warning","error"->"!";else->"•"},19f,journalColor(e.level)),LinearLayout.LayoutParams(dp(24),-2));r.addView(label(e.title,15f,journalColor(e.level),true),LinearLayout.LayoutParams(0,-2,1f));add(c,r,2)
            add(c,label(timeText(e.epoch),12f,muted),3);add(c,label(e.detail,14f,ink),0)
        }
        add(content,button("Xem nhật ký kỹ thuật"){systemPage=4;render();loadEvents()})
    }
    private fun technicalJournal(){
        val c=card(title="Thay đổi trạng thái Core")
        GatewayModels.objects(snapshot?.optJSONArray("healthEvents")).take(40).forEach{v->add(c,label("${timeText(v.optLong("epoch"))} · ${v.optString("id")} · ${v.optString("from")} → ${v.optString("to")}",13f,muted))}
        val e=card(title="Nhật ký frame");add(e,button("Đọc nhật ký frame",!actionRunning){loadEvents()});if(eventData==null)e.addView(label("Nhấn đọc nhật ký để xem chi tiết.",14f,muted))
        GatewayModels.objects(eventData?.optJSONArray("events")).asReversed().take(40).forEach{v->add(e,label("#${v.optLong("seq")} ${v.optString("id")} ${v.optString("action")} ${v.optString("code")}",13f,muted))}
    }
    private fun diagnostics(all: Boolean){
        if(!all)section(content,"Chẩn đoán đường truyền")
        val ds=devices()
        val channels=channelList().filter{a->all||ds.any{it.optString("channel")==a.optString("id")&&ready(it)}||journal.seen(a.optString("id"))!=null}
        if(channels.isEmpty())add(content,label("Chưa có đường truyền được xác minh.",14f,muted))
        channels.forEach { a ->
            val id=a.optString("id");val d=ds.firstOrNull{it.optString("channel")==id};val on=d?.let{ready(it)}==true
            val known=journal.seen(id);val assigned=d?.optString("address").orEmpty()
            val state=when{on->"Sẵn sàng";d?.optString("state")=="ID_CONFLICT"->"Trùng danh tính";d?.optString("state")=="DISABLED"||a.optString("status")=="DISABLED"->"Đã tắt";d?.optString("state")=="VERIFYING"->"Đang xác minh";known!=null->"Chưa sẵn sàng";else->"Chưa có thiết bị"}
            val c=card();val r=horizontal();r.addView(label(if(on)"✓" else "–",18f,if(on)green else amber),LinearLayout.LayoutParams(dp(24),-2));r.addView(label(proto(a.optString("protocol")),16f,ink,true),LinearLayout.LayoutParams(0,-2,1f));r.addView(label(state+"   ›",13f,if(on)green else muted));add(c,r,3)
            val description=if(on&&d!=null) "${name(d)} · $assigned" else if(known!=null) "Lần cuối: ${known.name} · ${known.address}" else "$id · $assigned"
            add(c,label(description,13f,muted),0);c.isClickable=true;c.isFocusable=true;c.setOnClickListener{diagnosticChannel=id;diagnosticBack=if(all)6 else 1;systemPage=5;render()}
        }
        if(!all)add(content,button("Chẩn đoán nâng cao · tất cả slot"){systemPage=6;render()})
    }
    private fun channelDetails(){
        val id=diagnosticChannel.orEmpty();val a=channelList().firstOrNull{it.optString("id")==id}
        if(a==null){add(content,label("Chưa đọc được dữ liệu kênh.",14f,amber));return}
        val p=a.optString("protocol");val c=card(title="${proto(p)} · $id")
        add(c,label("Trạng thái Core: ${a.optString("status")}",14f,muted))
        listOf("tx" to "Frame đã gửi", "rx" to "Frame đã nhận", "errors" to "Lỗi kênh (gồm lỗi dò)", "timeouts" to "Quá thời gian chờ", "recoveries" to "Lượt phục hồi").forEach{(k,v)->add(c,label("$v: ${a.optLong(k)}",14f))}
        devices().filter{it.optString("channel")==id}.forEach{d->add(c,label("Địa chỉ: ${d.optString("address")} · ${d.optString("state")} · ${d.optString("infoState")} (${d.optInt("infoChunks")}/${d.optInt("infoTotalChunks")})",13f,muted))}
        devices().filter{it.optString("channel")==id&&ready(it)}.forEach{d->
            val q=d.optJSONObject("payloadMetrics")
            val rate=d.optLong("configuredRate",-1)
            if(rate>0)add(c,label("${if(d.optString("protocol")=="UART") "Tốc độ Baud" else "Tần số xung nhịp SPI"}: $rate ${if(d.optString("protocol")=="UART") "baud · 8N1" else "Hz · SPI Mode 0"}",14f))
            if(d.optString("protocol")=="I2C")add(c,label("Tần số xung nhịp I2C: chưa thu thập từ driver",13f,muted))
            if(!d.isNull("lastProbeRttMs"))add(c,label("Thời gian gửi và nhận phản hồi kiểm tra kết nối (RTT): ${d.optLong("lastProbeRttMs")} ms",14f))
            if(q!=null){add(c,label("Dung lượng gửi được đích xác nhận: ${q.optLong("ackedBytes")} B",14f));add(c,label("Số bản tin gửi thành công: ${q.optLong("acked")}",14f))
                add(c,label("Số lượt gửi lỗi trước COMMIT: ${q.optLong("precommitFailed")} · Chưa rõ kết quả: ${q.optLong("deliveryUnknown")}",14f))
                if(!q.isNull("lastAckUs"))add(c,label("Thời gian gửi và nhận ACK gần nhất (RTT): ${q.optLong("lastAckUs")/1000.0} ms",14f))
                if(!q.isNull("lastPayloadBps"))add(c,label("Tốc độ truyền dữ liệu thực tế lần gửi gần nhất: ${java.lang.String.format(java.util.Locale.US,"%.1f",q.optDouble("lastPayloadBps"))} B/s",14f))
            }else add(c,label("Chưa có số liệu truyền dữ liệu trên tuyến này",13f,muted))
        }
        add(c,label("Frame gồm cả kiểm tra kết nối, xác minh và dữ liệu; không phải số bản tin.",12f,muted))
        if(p!="CAN"&&id!="can0"){val r=horizontal();weighted(r,button("Bật",!actionRunning){request("ENABLE $id")});weighted(r,button("Tắt",!actionRunning){confirm("Tắt kênh",id){request("DISABLE $id")}});weighted(r,button("Kiểm tra",!actionRunning){request("TEST $id")});add(c,r,0)}
    }
    private fun historyItem(parent: LinearLayout,v: JSONObject){
        val code=v.optString("code");val target=v.optString("target");val route=devices().firstOrNull{it.optString("id")==target}
        val description=route?.let{"${name(it)} · ${proto(it.optString("protocol"))}"}?:journal.routeDescription(target).ifBlank{v.optString("pendingId")}
        val row=horizontal().apply{background=rounded(panel,8);setPadding(dp(10),dp(7),dp(10),dp(7))}
        row.addView(label(if(code=="ACKED")"✓" else "!",18f,codeColor(code)),LinearLayout.LayoutParams(dp(25),-2))
        val text=col();text.addView(label(v.optString("payloadHex").let{if(it.isBlank())codeName(code) else readable(it)},15f,ink,true));text.addView(label("$description · ${timeText(v.optLong("epoch"))}",12f,muted));row.addView(text,LinearLayout.LayoutParams(0,-2,1f));row.addView(label(if(code=="ACKED")"ACK" else codeName(code),12f,codeColor(code)));add(parent,row,5)
        row.isClickable=true;row.isFocusable=true;row.setOnClickListener{showHistoryDetails(v)}
    }
    private fun showHistoryDetails(v: JSONObject){
        if(confirmOpen)return;confirmOpen=true
        val d=AlertDialog.Builder(this).setTitle("Chi tiết kết quả").setMessage("${codeName(v.optString("code"))}\n${v.optString("pendingId")}\nHEX: ${v.optString("payloadHex")}\n${v.optString("target")}\n${v.optString("failedStage")} ${v.optString("failureReason")}").setPositiveButton("Đóng",null).create();d.setOnDismissListener{confirmOpen=false;scheduleRender()};d.show()
    }
    private fun loadEvents(){
        if(!active||gate.busy)return
        if(gate.offer(null)!=RequestGate.Decision.START)return
        worker.execute{try{val e=JSONObject(BridgeClient().request("EVENTS"));e.getJSONArray("events");handler.post{gate.finish(false);if(active&&!isDestroyed){eventData=e;scheduleRender()}}}catch(ex:Exception){handler.post{gate.finish(false);if(active&&!isDestroyed)showNotice("Không đọc được nhật ký frame.",amber)}}}
    }
}
