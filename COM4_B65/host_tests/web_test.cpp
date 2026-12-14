#include <cassert>
#include <iostream>
#include "../src/Web58.cpp"
SemaphoreHandle_t inboxLock=reinterpret_cast<void*>(1);
b60::Metrics b60Metrics;
uint8_t inbox[16]{};size_t inboxLen=0;unsigned long accepted=0;char lastChannel[5]{};
bool stubLockAvailable=true,stubHeld=false;
std::vector<httpd_uri_t> stubRoutes;
std::string stubTcpReply,stubTcpSent;bool stubTcpConnect=true;
httpd_req_t req(const char* path,const char* input=nullptr,const char* marker="1"){
 httpd_req_t r;if(input){r.input=input;r.content_len=r.input.size();r.custom=marker;}
 for(const auto& u:stubRoutes)if(!strcmp(u.uri,path)){assert(u.method==(input?HTTP_POST:HTTP_GET));assert(u.handler(&r)==ESP_OK);assert(r.noStore);return r;}assert(false);return r;
}
httpd_req_t fileop(std::string a,std::string n="",std::string data="",std::string nn="",std::string marker="1"){httpd_req_t r;r.custom=marker;r.headers={{"X-File-Action",a},{"X-File-Name",n},{"X-New-Name",nn}};r.input=data;r.content_len=data.size();b62::op(&r);return r;}
int main(){
 auto& id=espwire::identity();strcpy(id.id,"00C96D5C3314");strcpy(id.name,"ESP32-DEVKIT-V1");id.major=1;id.minor=9;id.patch=3;id.caps=0;
 assert(startHttp()&&stubRoutes.size()==10);
 auto p=req("/");assert(p.body.find("User Mode")!=std::string::npos&&p.body.find("Debug Mode")!=std::string::npos);
 auto s=req("/api/status");assert(s.body.find("1.9.3")!=std::string::npos&&s.body.find("FIRMWARE_SOURCE")!=std::string::npos&&s.body.find("Wi-Fi TCP SUBMIT")!=std::string::npos);
 auto d=req("/api/debug");assert(d.status=="200 OK"&&d.body.find("\"uart\":\"disabled\"")!=std::string::npos&&d.body.find("\"i2cAddress\":null")!=std::string::npos&&d.body.find("\"fsFreeBytes\":null")!=std::string::npos);
 std::cout<<"PASS: ten routes, User/Debug without key, source role, truthful disabled channels and unknown FS free space\n";
 stubTcpReply="{\"ok\":true,\"code\":\"WAITING_FOR_DESTINATION\",\"id\":\"pending-000001\"}\n";
 assert(req("/api/send","000102030405060708090A0B0C0D0E0F").body.find("pending-000001")!=std::string::npos);
 assert(stubTcpSent=="SUBMIT 000102030405060708090A0B0C0D0E0F\n");
 assert(tcpSent==1&&tcpQueued==1&&tcpSentBytes==16&&tcpQueuedBytes==16);
 assert(req("/api/send/last").body.find("pending-000001")!=std::string::npos);
 for(auto x:{"","A","GG","aa","000102030405060708090A0B0C0D0E0F00"})assert(req("/api/send",x).status=="400 Bad Request");
 assert(req("/api/send","00","").status=="400 Bad Request"&&tcpSent==1);
 std::cout<<"PASS: exact TCP SUBMIT, 16-byte queue receipt, metrics, invalid size/hex and missing marker rejected\n";
 stubTcpReply="{\"ok\":false,\"code\":\"QUEUE_FULL\"}\n";assert(req("/api/send","00").body.find("QUEUE_FULL")!=std::string::npos);
 stubTcpReply="";assert(req("/api/send","00").body.find("OUTCOME_UNKNOWN")!=std::string::npos);assert(tcpUnconfirmed==1&&tcpSent==3&&tcpQueued==1);
 stubTcpConnect=false;assert(req("/api/send","00").body.find("GATEWAY_CONNECT_FAILED")!=std::string::npos&&tcpSent==3);
 stubLockAvailable=false;assert(req("/api/debug").status=="503 Service Unavailable");
 std::cout<<"PASS: queue full, unknown reply, connection failure, busy snapshot; no automatic resend\n";
 stubLockAvailable=true;
 stubTcpConnect=true;
 std::string sample(65536,'x');for(size_t i=0;i<sample.size();++i)sample[i]=char(i%256);
 stubTcpReply="{\"ok\":true,\"code\":\"FILE_READY\"}\n{\"ok\":true,\"code\":\"FILE_STORED\"}\n";
 httpd_req_t large;large.custom="1";large.headers={{"X-File-Name","sample.bin"}};large.input=sample;large.content_len=sample.size();fileToPi4(&large);
 assert(large.body.find("FILE_STORED")!=std::string::npos);
 assert(stubTcpSent=="FILE65 labtest51-local-only 65536 sample.bin\n"+sample+"7daca2095d0438260fa849183dfc67faa459fdf4936e1bc91eec6b281b27e4c2\n");
 large.readPos=0;large.headers["X-File-Name"]="../sample.bin";fileToPi4(&large);assert(large.body.find("INVALID_NAME_OR_REQUEST")!=std::string::npos);
 large.headers["X-File-Name"]="sample.bin";large.content_len=B65_MAX_FILE+1;fileToPi4(&large);assert(large.body.find("FILE_SIZE_LIMIT")!=std::string::npos);
 std::cout<<"PASS: B65 HTTP raw binary streaming, exact TCP header/payload/digest, invalid name and size rejected\n";
 stubTcpReply="{\"ok\":true,\"code\":\"STORAGE65\",\"maxFileBytes\":123456}\n";
 assert(req("/api/pi4-storage").body.find("123456")!=std::string::npos);
 assert(stubTcpSent=="FILE_SPACE65 labtest51-local-only\n");
 stubTcpConnect=false;assert(req("/api/pi4-storage").body.find("GATEWAY_CONNECT_FAILED")!=std::string::npos);stubTcpConnect=true;
 std::cout<<"PASS: B65.3 live storage HTTP proxy and gateway failure\n";
 stubTcpReply="{\"ok\":true,\"code\":\"WAITING_FOR_CHECK\"}\n";
 const std::string receipt="f-Abc123 "+std::string(64,'a');
 assert(req("/api/file-status",receipt.c_str()).body.find("WAITING_FOR_CHECK")!=std::string::npos);
 assert(stubTcpSent=="FILE_STATUS65 labtest51-local-only "+receipt+"\n");
 assert(req("/api/file-status","f-Abc123 bad").body.find("BAD_REQUEST")!=std::string::npos);
 assert(req("/api/file-status",receipt.c_str(),"").body.find("BAD_REQUEST")!=std::string::npos);
 stubTcpConnect=false;assert(req("/api/file-status",receipt.c_str()).body.find("GATEWAY_CONNECT_FAILED")!=std::string::npos);stubTcpConnect=true;
 std::cout<<"PASS: B65.2 status proxy, exact command, invalid receipt and connection failure\n";
 b62::mount();assert(!b62::mounted);assert(fileop("create","a.txt").status=="503 Service Unavailable");
 assert(fileop("init").status=="200 OK"&&b62::mounted);assert(fileop("init").status=="400 Bad Request");
 assert(fileop("create","a.txt").status=="200 OK");assert(fileop("edit","a.txt","abc").status=="200 OK");
 assert(fileop("download","a.txt").body=="abc");assert(fileop("sha","a.txt").body.find("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad")!=std::string::npos);
 assert(fileop("upload","fw.bin",std::string("\0\xff",2)).status=="200 OK");assert(fileop("download","fw.bin").body==std::string("\0\xff",2));assert(fileop("edit","fw.bin","bad").status=="400 Bad Request");
 assert(fileop("upload","fw.bin","dup").status=="409 Conflict");assert(fileop("upload","../x","bad").status=="400 Bad Request");assert(fileop("upload","big.bin",std::string(b62::MAX_FILE+1,'x')).status=="413 Payload Too Large");
 assert(fileop("rename","a.txt","","b.txt").status=="200 OK");assert(req("/api/files").body.find("b.txt")!=std::string::npos);assert(fileop("delete","b.txt").status=="200 OK");assert(fileop("delete","fw.bin","","","").status=="400 Bad Request");
 std::string binary;for(int i=0;i<65536;++i)binary.push_back(char(i%256));
 assert(fileop("upload","data64.bin",binary).status=="200 OK");assert(fileop("download","data64.bin").body==binary);
 httpd_req_t partial;partial.custom="1";partial.headers={{"X-File-Action","upload"},{"X-File-Name","partial.bin"}};partial.input="abc";partial.content_len=100; b62::op(&partial);assert(partial.status=="500 Internal Server Error"&&!SPIFFS.exists("/partial.bin")&&!SPIFFS.exists(b62::TEMP));
 fsData["/full.bin"]=std::string(630000,'x');assert(fileop("upload","space.bin",std::string(16384,'x')).status=="507 Insufficient Storage");SPIFFS.remove("/full.bin");
 std::cout<<"PASS: 64 KiB binary exact round-trip, truncated upload cleanup, low-space rejection\n";
 fsData["/~recover.txt"]="original";fsData[b62::TEMP]="partial";b62::recover();assert(fsData["/recover.txt"]=="original"&&!SPIFFS.exists(b62::TEMP));assert(req("/api/debug").body.find("\"fsFreeBytes\":null")==std::string::npos);
 std::cout<<"PASS: mount/init, text CRUD, binary upload/download, SHA-256, filename and limit checks, recovery, FS free metrics\n";
}
