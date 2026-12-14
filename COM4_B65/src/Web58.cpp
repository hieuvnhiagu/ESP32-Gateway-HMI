#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClient.h>
#include "B602Web.h"
#include <esp_http_server.h>
#include <esp_timer.h>
#include "EspProtocol.h"
#include "Web58.h"
#include "Web58Logic.h"
#include "Web58Page.h"
#include "B60Metrics.h"
#include <esp_partition.h>
#include <SPIFFS.h>
#include "B62Sha256.h"
#include <vector>
#include <algorithm>
#include <cctype>
extern SemaphoreHandle_t inboxLock;
extern uint8_t inbox[16];
extern size_t inboxLen;
extern unsigned long accepted;
extern char lastChannel[5];
namespace {
// Owned by the HTTP server task; counters refer only to B60.3 TCP submissions.
uint64_t tcpSentBytes=0,tcpSent=0,tcpQueuedBytes=0,tcpQueued=0,tcpUnconfirmed=0;
long long tcpLastQueueMs=-1;
std::string lastWebResult;
struct InboxView { uint8_t data[16]{}; size_t length=0; unsigned long count=0; char channel[5]{}; b60::Metrics metrics; };
bool readInbox(InboxView& v) {
    if (!inboxLock || xSemaphoreTake(inboxLock,pdMS_TO_TICKS(15))!=pdTRUE) return false;
    v.length=inboxLen<=sizeof v.data?inboxLen:0;
    memcpy(v.data,inbox,v.length);v.count=accepted;memcpy(v.channel,lastChannel,sizeof v.channel);
    v.metrics=b60Metrics;
    xSemaphoreGive(inboxLock); // No network operation while holding application mutex.
    return true;
}
esp_err_t reply(httpd_req_t* r,const char* status,const char* type,const char* body) {
    httpd_resp_set_status(r,status);httpd_resp_set_type(r,type);
    httpd_resp_set_hdr(r,"Cache-Control","no-store");
    httpd_resp_set_hdr(r,"X-Content-Type-Options","nosniff");
    httpd_resp_set_hdr(r,"Referrer-Policy","no-referrer");
    httpd_resp_set_hdr(r,"X-Frame-Options","DENY");
    return httpd_resp_send(r,body,HTTPD_RESP_USE_STRLEN);
}
esp_err_t indexPage(httpd_req_t* r) {return reply(r,"200 OK","text/html; charset=utf-8",WEB58_PAGE);}
esp_err_t statusPage(httpd_req_t* r) {
    InboxView v;if(!readInbox(v))return reply(r,"503 Service Unavailable","application/json","{\"error\":\"inbox_busy\"}");
    const auto& id=espwire::identity();const String ip=WiFi.localIP().toString();
    char json[512];int n=snprintf(json,sizeof json,
        "{\"deviceId\":\"%s\",\"deviceName\":\"%s\",\"firmware\":\"%u.%u.%u\",\"ip\":\"%s\",\"uptimeSeconds\":%llu,\"accepted\":%lu,\"maxPayload\":%u,\"role\":\"FIRMWARE_SOURCE\",\"supported\":[\"Wi-Fi TCP SUBMIT\",\"Wi-Fi UDP SUBMIT (B59 debug)\"]}",
        id.id,id.name,unsigned(id.major),unsigned(id.minor),unsigned(id.patch),ip.c_str(),
        static_cast<unsigned long long>(esp_timer_get_time()/1000000ULL),v.count,unsigned(espwire::MAX));
    if(n<0 || size_t(n)>=sizeof json)return reply(r,"500 Internal Server Error","application/json","{\"error\":\"format\"}");
    return reply(r,"200 OK","application/json",json);
}
namespace b62 { extern bool mounted; size_t freeBytes(); }
esp_err_t debugPage(httpd_req_t* r) {
    InboxView v;if(!readInbox(v))return reply(r,"503 Service Unavailable","application/json","{\"error\":\"inbox_busy\"}");
    char hex[33];web58::hex(v.data,v.length,hex);
    // Raw partition capacity and mounted filesystem free space are distinct.
    const auto* part=esp_partition_find_first(ESP_PARTITION_TYPE_DATA,ESP_PARTITION_SUBTYPE_DATA_SPIFFS,nullptr);
    char partition[24]="null";if(part)snprintf(partition,sizeof partition,"%u",unsigned(part->size));
    char fsFree[24]="null";if(b62::mounted)snprintf(fsFree,sizeof fsFree,"%u",unsigned(b62::freeBytes()));
    char queueMs[24]="null";if(v.metrics.lastQueueMs>=0)snprintf(queueMs,sizeof queueMs,"%lld",v.metrics.lastQueueMs);
    char tcpMs[24]="null";if(tcpLastQueueMs>=0)snprintf(tcpMs,sizeof tcpMs,"%lld",tcpLastQueueMs);
    char json[2000];int n=snprintf(json,sizeof json,
        "{\"freeHeap\":%u,\"minFreeHeap\":%u,\"cpuMHz\":%u,\"rssi\":%ld,\"uart\":\"disabled\",\"i2cAddress\":null,\"spi\":\"disabled\",\"udp\":\"upstream debug only\",\"discovery\":\"disabled\",\"lastLength\":%u,\"lastChannel\":\"%s\",\"lastHex\":\"%s\","
        "\"flashBytes\":%u,\"heapBytes\":%u,\"maxAllocHeap\":%u,\"fsPartitionBytes\":%s,\"fsFreeBytes\":%s,\"sampleMs\":%llu,"
        "\"rx\":{\"UART\":{\"bytes\":%llu,\"messages\":%llu},\"I2C\":{\"bytes\":%llu,\"messages\":%llu},\"SPI\":{\"bytes\":%llu,\"messages\":%llu},\"WIFI\":{\"bytes\":%llu,\"messages\":%llu}},"
        "\"upstream\":{\"submittedBytes\":%llu,\"submitted\":%llu,\"queuedBytes\":%llu,\"queued\":%llu,\"unconfirmed\":%llu,\"lastQueueMs\":%s},\"tcp\":{\"submittedBytes\":%llu,\"submitted\":%llu,\"queuedBytes\":%llu,\"queued\":%llu,\"unconfirmed\":%llu,\"lastQueueMs\":%s}}",
        unsigned(ESP.getFreeHeap()),unsigned(ESP.getMinFreeHeap()),unsigned(ESP.getCpuFreqMHz()),long(WiFi.RSSI()),unsigned(v.length),v.channel,hex,
        unsigned(ESP.getFlashChipSize()),unsigned(ESP.getHeapSize()),unsigned(ESP.getMaxAllocHeap()),partition,fsFree,static_cast<unsigned long long>(esp_timer_get_time()/1000),
        (unsigned long long)v.metrics.rx[0].bytes,(unsigned long long)v.metrics.rx[0].messages,
        (unsigned long long)v.metrics.rx[1].bytes,(unsigned long long)v.metrics.rx[1].messages,
        (unsigned long long)v.metrics.rx[2].bytes,(unsigned long long)v.metrics.rx[2].messages,
        (unsigned long long)v.metrics.rx[3].bytes,(unsigned long long)v.metrics.rx[3].messages,
        (unsigned long long)v.metrics.udpSubmittedBytes,(unsigned long long)v.metrics.udpSubmitted,
        (unsigned long long)v.metrics.udpQueuedBytes,(unsigned long long)v.metrics.udpQueued,(unsigned long long)v.metrics.udpUnconfirmed,queueMs,
        (unsigned long long)tcpSentBytes,(unsigned long long)tcpSent,(unsigned long long)tcpQueuedBytes,(unsigned long long)tcpQueued,(unsigned long long)tcpUnconfirmed,tcpMs);
    if(n<0 || size_t(n)>=sizeof json)return reply(r,"500 Internal Server Error","application/json","{\"error\":\"format\"}");
    return reply(r,"200 OK","application/json",json);
}

// Stable Pi4 Ethernet address, reachable from the lab SoftAP as verified in B60.2.
// No Web authentication; do not expose this lab firmware to untrusted networks.
const IPAddress gatewayIp(192,168,50,2);
bool readBody(httpd_req_t* r,std::string& body){
    if(r->content_len<=0||r->content_len>128)return false;
    char b[129]{};size_t got=0;
    while(got<size_t(r->content_len)){int n=httpd_req_recv(r,b+got,size_t(r->content_len)-got);if(n<=0)return false;got+=size_t(n);}
    body.assign(b,got);return body.find('\0')==std::string::npos;
}
// Fixed non-secret same-origin request marker; not an authentication key.
bool webPost(httpd_req_t* r){char h[2]{};return httpd_req_get_hdr_value_len(r,"X-Lab-Request")==1&&httpd_req_get_hdr_value_str(r,"X-Lab-Request",h,sizeof h)==ESP_OK&&h[0]=='1';}
#include "B62Files.h"
std::string coreSubmit(const std::string& hex){
    if(WiFi.status()!=WL_CONNECTED)return "{\"ok\":false,\"code\":\"WIFI_NOT_CONNECTED\"}";
    WiFiClient c; c.setTimeout(2000);
    const unsigned long start=millis();
    if(!c.connect(gatewayIp,50051,2000))return "{\"ok\":false,\"code\":\"GATEWAY_CONNECT_FAILED\"}";
    const auto line="SUBMIT "+hex+"\n";
    const char* unknown="{\"ok\":false,\"code\":\"OUTCOME_UNKNOWN\"}";
    if(c.write(reinterpret_cast<const uint8_t*>(line.data()),line.size())!=line.size()){c.stop();++tcpUnconfirmed;return unknown;}
    tcpSentBytes+=hex.size()/2;++tcpSent;
    std::string out;out.reserve(128);
    while(millis()-start<15000){
        while(c.available()){int x=c.read();if(x<0)break;if(x=='\n'){
            c.stop();if(b603::queued(out)){tcpQueuedBytes+=hex.size()/2;++tcpQueued;tcpLastQueueMs=millis()-start;return out;}
            if(out=="{\"ok\":false,\"code\":\"QUEUE_FULL\"}"||out=="{\"ok\":false,\"code\":\"BAD_PAYLOAD\"}")return out;
            ++tcpUnconfirmed;return unknown;
        }if(out.size()>=512){c.stop();++tcpUnconfirmed;return unknown;}out.push_back(char(x));}
        if(!c.connected())break;vTaskDelay(pdMS_TO_TICKS(5));
    }
    c.stop();++tcpUnconfirmed;return unknown;
}
esp_err_t webLast(httpd_req_t* r){return reply(r,"200 OK","application/json",lastWebResult.empty()?"{\"code\":\"NO_WEB_TRANSFER\"}":lastWebResult.c_str());}
esp_err_t webSend(httpd_req_t* r){
    std::string body;
    if(!webPost(r)||!readBody(r,body)||!b603::payload(body))return reply(r,"400 Bad Request","application/json","{\"error\":\"invalid_payload_1_to_16_bytes\"}");
    lastWebResult=coreSubmit(body);
    Serial.printf("[WEB65] SUBMIT bytes=%u reply=%s\n", unsigned(body.size()/2), lastWebResult.c_str());
    return reply(r,"200 OK","application/json",lastWebResult.c_str());
}
// B65: direct browser -> COM4 -> Pi4. Never stages the full file in SPIFFS/RAM.
static constexpr size_t B65_MAX_FILE=2147483647u;
static bool b65Name(const std::string& s){return !s.empty()&&s.size()<=64&&s[0]!='.'&&std::all_of(s.begin(),s.end(),[](char c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='_'||c=='-'||c=='.';});}
static bool b65ReadLine(WiFiClient& c,std::string& s,unsigned long limit){const auto started=millis();while(millis()-started<limit){while(c.available()){int x=c.read();if(x<0)break;if(x=='\n')return true;if(x=='\r'||x==0||s.size()>=1024)return false;s+=char(x);}if(!c.connected())return false;vTaskDelay(pdMS_TO_TICKS(5));}return false;}
static bool b65Write(WiFiClient& c,const uint8_t* p,size_t n){while(n){const size_t k=c.write(p,n);if(!k||k>n)return false;p+=k;n-=k;}return true;}
static esp_err_t fileToPi4(httpd_req_t* r){
    auto fail=[&](const char* code){std::string s="{\"ok\":false,\"code\":\""+std::string(code)+"\"}";return reply(r,"200 OK","application/json",s.c_str());};
    char nameBuf[65]{};if(!webPost(r)||httpd_req_get_hdr_value_str(r,"X-File-Name",nameBuf,sizeof nameBuf)!=ESP_OK||!b65Name(nameBuf))return fail("INVALID_NAME_OR_REQUEST");
    size_t total=r->content_len;if(!total||total>B65_MAX_FILE)return fail("FILE_SIZE_LIMIT");
    if(WiFi.status()!=WL_CONNECTED)return fail("WIFI_NOT_CONNECTED");
    WiFiClient c;c.setTimeout(2000);if(!c.connect(gatewayIp,50052,2000))return fail("GATEWAY_CONNECT_FAILED");
    std::string h="FILE65 labtest51-local-only "+std::to_string(total)+" "+nameBuf+"\n",res;
    if(!b65Write(c,reinterpret_cast<const uint8_t*>(h.data()),h.size())||!b65ReadLine(c,res,10000)){c.stop();return fail("FILE_HANDSHAKE_FAILED");}
    if(res!="{\"ok\":true,\"code\":\"FILE_READY\"}"){c.stop();return reply(r,"200 OK","application/json",res.c_str());}
    b62crypto::Sha256 sha;uint8_t buf[1024];size_t done=0;
    while(done<total){int n=httpd_req_recv(r,reinterpret_cast<char*>(buf),std::min(total-done,sizeof buf));if(n<=0||!b65Write(c,buf,size_t(n))){c.stop();return fail("FILE_INCOMPLETE");}sha.update(buf,size_t(n));done+=size_t(n);}
    uint8_t d[32];sha.finish(d);char hex[66]{};const char* digits="0123456789abcdef";for(unsigned i=0;i<32;++i){hex[2*i]=digits[d[i]>>4];hex[2*i+1]=digits[d[i]&15];}hex[64]='\n';
    res.clear();if(!b65Write(c,reinterpret_cast<uint8_t*>(hex),65)||!b65ReadLine(c,res,15000)){c.stop();return fail("OUTCOME_UNKNOWN_CHECK_PI4");}c.stop();
    Serial.printf("[B65 FILE] %s bytes=%u reply=%s\n",nameBuf,unsigned(done),res.c_str());return reply(r,"200 OK","application/json",res.c_str());
}
// Read-only result lookup; the receipt ID + SHA from FILE_STORED identifies the file.
static esp_err_t fileStatusPi4(httpd_req_t* r){
    auto fail=[&](const char* code){std::string s="{\"ok\":false,\"code\":\""+std::string(code)+"\"}";return reply(r,"200 OK","application/json",s.c_str());};
    std::string body;if(!webPost(r)||!readBody(r,body))return fail("BAD_REQUEST");
    auto sep=body.find(' ');if(sep==std::string::npos)return fail("BAD_REQUEST");
    auto id=body.substr(0,sep),sha=body.substr(sep+1);
    if(id.rfind("f-",0)!=0||id.size()!=8||!b65Name(id)||sha.size()!=64||!std::all_of(sha.begin(),sha.end(),[](char c){return (c>='0'&&c<='9')||(c>='a'&&c<='f');}))return fail("BAD_REQUEST");
    if(WiFi.status()!=WL_CONNECTED)return fail("WIFI_NOT_CONNECTED");
    WiFiClient c;c.setTimeout(2000);if(!c.connect(gatewayIp,50052,2000))return fail("GATEWAY_CONNECT_FAILED");
    std::string h="FILE_STATUS65 labtest51-local-only "+id+" "+sha+"\n",res;
    if(!b65Write(c,reinterpret_cast<const uint8_t*>(h.data()),h.size())||!b65ReadLine(c,res,3000)){c.stop();return fail("STATUS_UNAVAILABLE");}c.stop();
    return reply(r,"200 OK","application/json",res.c_str());
}
// Live storage query; never report a stale fixed capacity as available.
static esp_err_t fileSpacePi4(httpd_req_t* r){
    auto fail=[&](const char* code){std::string s="{\"ok\":false,\"code\":\""+std::string(code)+"\"}";return reply(r,"200 OK","application/json",s.c_str());};
    if(WiFi.status()!=WL_CONNECTED)return fail("WIFI_NOT_CONNECTED");
    WiFiClient c;c.setTimeout(2000);if(!c.connect(gatewayIp,50052,2000))return fail("GATEWAY_CONNECT_FAILED");
    const std::string h="FILE_SPACE65 labtest51-local-only\n";std::string res;
    if(!b65Write(c,reinterpret_cast<const uint8_t*>(h.data()),h.size())||!b65ReadLine(c,res,5000)){c.stop();return fail("STORAGE_UNAVAILABLE");}c.stop();
    return reply(r,"200 OK","application/json",res.c_str());
}
httpd_handle_t startHttp() {
    httpd_handle_t server=nullptr;httpd_config_t cfg=HTTPD_DEFAULT_CONFIG();
    cfg.server_port=80;cfg.ctrl_port=32768;cfg.task_priority=2;cfg.stack_size=8192;
    cfg.max_open_sockets=3;cfg.lru_purge_enable=true;cfg.recv_wait_timeout=10;cfg.send_wait_timeout=2;
    cfg.max_uri_handlers=10;
    if(httpd_start(&server,&cfg)!=ESP_OK)return nullptr;
    const char* paths[]={"/","/api/status","/api/debug","/api/send","/api/send/last","/api/files","/api/files/op","/api/file-to-pi4","/api/file-status","/api/pi4-storage"};
    esp_err_t (*handlers[])(httpd_req_t*)={indexPage,statusPage,debugPage,webSend,webLast,b62::list,b62::op,fileToPi4,fileStatusPi4,fileSpacePi4};
    for(unsigned i=0;i<10;++i){httpd_uri_t uri{};uri.uri=paths[i];uri.method=(i==3||i==6||i==7||i==8)?HTTP_POST:HTTP_GET;uri.handler=handlers[i];
        if(httpd_register_uri_handler(server,&uri)!=ESP_OK){httpd_stop(server);return nullptr;}}
    return server;
}
void supervisor(void*) {
    httpd_handle_t server=nullptr;IPAddress servedIp;
    for(;;){
        const bool connected=WiFi.status()==WL_CONNECTED;const IPAddress ip=WiFi.localIP();
        const bool usable=connected && ip!=IPAddress(0,0,0,0);
        if(server && (!usable || ip!=servedIp)){
            if(httpd_stop(server)==ESP_OK){server=nullptr;Serial.println("[WEB65] HTTP stopped; waiting for Wi-Fi");}
            else {Serial.println("[WEB65] HTTP stop failed; retrying");vTaskDelay(pdMS_TO_TICKS(1000));continue;}
        }
        if(usable && !server){
            server=startHttp();
            if(server){servedIp=ip;Serial.printf("[WEB65] READY http://%s/\n",ip.toString().c_str());}
            else {Serial.println("[WEB65] HTTP start failed; retrying");vTaskDelay(pdMS_TO_TICKS(2000));continue;}
        }
        vTaskDelay(pdMS_TO_TICKS(500));
    }
}
}
void startWeb58(){
    b62::mount();
    if(xTaskCreate(supervisor,"web58Supervisor",4096,nullptr,1,nullptr)!=pdPASS)
        Serial.println("[WEB65] supervisor task creation failed; gateway communication unchanged");
}
