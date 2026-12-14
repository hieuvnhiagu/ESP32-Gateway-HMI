#pragma once
// SPIFFS operations run only in the HTTP task (mount once before it starts).
namespace b62 {
constexpr size_t MAX_FILE=640*1024, MAX_TEXT=16*1024, MAX_FILES=32;
constexpr const char* TEMP="/.b62tmp";
bool mounted=false;
bool validName(const std::string& n){
 if(n.empty()||n.size()>24||!std::isalnum(static_cast<unsigned char>(n[0]))||n.find("..")!=std::string::npos)return false;
 for(unsigned char c:n)if(!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='.'||c=='_'||c=='-'))return false;
 return true;
}
bool textName(const std::string& n){auto i=n.rfind('.');if(i==std::string::npos)return false;auto e=n.substr(i);for(auto& c:e)c=char(std::tolower(static_cast<unsigned char>(c)));return e==".txt"||e==".json"||e==".csv"||e==".ini"||e==".md"||e==".cpp"||e==".h"||e==".c"||e==".log";}
std::string base(const char* p){std::string n=p?p:"";return !n.empty()&&n[0]=='/'?n.substr(1):n;}
void recover(){
 // A backup survives a reset between the two renames of a text edit.
 File root=SPIFFS.open("/");std::vector<std::string> backups;
 for(File f=root.openNextFile();f;f=root.openNextFile()){auto n=base(f.name());f.close();if(n.size()>1&&n[0]=='~'&&validName(n.substr(1)))backups.push_back(n);}
 root.close();for(const auto& n:backups){auto b="/"+n,p="/"+n.substr(1);if(SPIFFS.exists(p.c_str()))SPIFFS.remove(b.c_str());else SPIFFS.rename(b.c_str(),p.c_str());}
 SPIFFS.remove(TEMP);
}
void mount(){mounted=SPIFFS.begin(false);if(mounted)recover();Serial.printf("[B62] SPIFFS %s\n",mounted?"READY":"NOT MOUNTED; manual initialization required");}
size_t freeBytes(){if(!mounted)return 0;auto t=SPIFFS.totalBytes(),u=SPIFFS.usedBytes();return t>u?t-u:0;}
size_t countFiles(){size_t count=0;File root=SPIFFS.open("/");for(File f=root.openNextFile();f;f=root.openNextFile()){if(validName(base(f.name())))++count;f.close();}return count;}
// File API replies never echo unvalidated strings into JSON.
esp_err_t error(httpd_req_t* r,const char* status,const char* msg){std::string s="{\"ok\":false,\"error\":\"";s+=msg;s+="\"}";return reply(r,status,"application/json",s.c_str());}
esp_err_t ok(httpd_req_t* r){return reply(r,"200 OK","application/json","{\"ok\":true}");}
std::string header(httpd_req_t* r,const char* key){char buf[40]{};size_t n=httpd_req_get_hdr_value_len(r,key);if(!n||n>=sizeof buf||httpd_req_get_hdr_value_str(r,key,buf,sizeof buf)!=ESP_OK)return {};return std::string(buf,n);}
esp_err_t list(httpd_req_t* r){
 std::string s="{\"mounted\":";s+=mounted?"true":"false";s+=",\"maxFile\":"+std::to_string(MAX_FILE)+",\"maxText\":"+std::to_string(MAX_TEXT)+",\"total\":"+std::to_string(mounted?SPIFFS.totalBytes():0)+",\"used\":"+std::to_string(mounted?SPIFFS.usedBytes():0)+",\"free\":"+std::to_string(freeBytes())+",\"files\":[";
 size_t count=0;if(mounted){File root=SPIFFS.open("/");for(File f=root.openNextFile();f;f=root.openNextFile()){auto n=base(f.name());if(validName(n)&&count<MAX_FILES){if(count++)s+=",";s+="{\"name\":\""+n+"\",\"size\":"+std::to_string(f.size())+",\"text\":"+(textName(n)?"true":"false")+"}";}f.close();}}
 s+="]}";return reply(r,"200 OK","application/json",s.c_str());
}
esp_err_t download(httpd_req_t* r,const std::string& n){File f=SPIFFS.open(("/"+n).c_str(),"r");if(!f)return error(r,"404 Not Found","NOT_FOUND");httpd_resp_set_type(r,"application/octet-stream");httpd_resp_set_hdr(r,"Cache-Control","no-store");httpd_resp_set_hdr(r,"X-Content-Type-Options","nosniff");std::string h="attachment; filename=\""+n+"\"";httpd_resp_set_hdr(r,"Content-Disposition",h.c_str());uint8_t b[1024];while(f.available()){auto k=f.read(b,sizeof b);if(!k||httpd_resp_send_chunk(r,reinterpret_cast<char*>(b),k)!=ESP_OK){f.close();return ESP_FAIL;}vTaskDelay(1);}f.close();return httpd_resp_send_chunk(r,nullptr,0);}
esp_err_t sha(httpd_req_t* r,const std::string& p){
 File f=SPIFFS.open(p.c_str(),"r");if(!f)return error(r,"404 Not Found","NOT_FOUND");
 b62crypto::Sha256 ctx;uint8_t buf[1024],digest[32];size_t read=0;bool good=true;const size_t expected=f.size();
 while(read<expected){auto k=f.read(buf,std::min(sizeof buf,expected-read));if(!k){good=false;break;}ctx.update(buf,k);read+=k;vTaskDelay(1);}
 good=good&&read==expected&&f.size()==expected;f.close();if(!good)return error(r,"500 Internal Server Error","HASH_FAILED");
 ctx.finish(digest);char hex[65];for(int i=0;i<32;++i)snprintf(hex+2*i,3,"%02x",unsigned(digest[i]));
 std::string s="{\"ok\":true,\"sha256\":\""+std::string(hex)+"\"}";return reply(r,"200 OK","application/json",s.c_str());
}
esp_err_t op(httpd_req_t* r){
 if(!webPost(r))return error(r,"400 Bad Request","MISSING_MARKER");auto a=header(r,"X-File-Action");
 if(a=="init"){if(r->content_len||mounted)return error(r,"400 Bad Request","ALREADY_MOUNTED_OR_BODY");if(!SPIFFS.format())return error(r,"500 Internal Server Error","FORMAT_FAILED");mount();return mounted?ok(r):error(r,"500 Internal Server Error","MOUNT_FAILED");}
 if(!mounted)return error(r,"503 Service Unavailable","FS_NOT_MOUNTED");auto n=header(r,"X-File-Name");if(!validName(n))return error(r,"400 Bad Request","INVALID_NAME");auto p="/"+n,bak="/~"+n;bool exists=SPIFFS.exists(p.c_str());
 if(a!="upload"&&a!="edit"&&r->content_len)return error(r,"400 Bad Request","UNEXPECTED_BODY");
 if(a=="download")return download(r,n);if(a=="sha")return sha(r,p);
 if(a=="delete")return exists&&SPIFFS.remove(p.c_str())?ok(r):error(r,"400 Bad Request","DELETE_FAILED");
 if(a=="rename"){auto nn=header(r,"X-New-Name");if(!validName(nn))return error(r,"400 Bad Request","INVALID_NAME");auto np="/"+nn;if(!exists||SPIFFS.exists(np.c_str()))return error(r,"409 Conflict","NOT_FOUND_OR_EXISTS");return SPIFFS.rename(p.c_str(),np.c_str())?ok(r):error(r,"500 Internal Server Error","RENAME_FAILED");}
 if(a!="upload"&&a!="edit"&&a!="create")return error(r,"400 Bad Request","INVALID_ACTION");
 if((a=="edit"||a=="create")&&!textName(n))return error(r,"400 Bad Request","TEXT_ONLY");
 if((a=="edit")!=exists)return error(r,"409 Conflict","NOT_FOUND_OR_EXISTS");
 if(a!="edit"&&countFiles()>=MAX_FILES)return error(r,"507 Insufficient Storage","FILE_COUNT_LIMIT");
 size_t len=r->content_len,limit=a=="edit"?MAX_TEXT:MAX_FILE;if(len>limit)return error(r,"413 Payload Too Large","FILE_TOO_LARGE");if(freeBytes()<len+4096)return error(r,"507 Insufficient Storage","INSUFFICIENT_SPACE");
 if(SPIFFS.exists(bak.c_str()))return error(r,"409 Conflict","BACKUP_EXISTS_REBOOT");
 SPIFFS.remove(TEMP);File f=SPIFFS.open(TEMP,"w");if(!f)return error(r,"500 Internal Server Error","OPEN_FAILED");
 uint8_t buf[1024];size_t got=0;bool good=true;const auto started=millis();while(got<len){if(millis()-started>120000){good=false;break;}int k=httpd_req_recv(r,reinterpret_cast<char*>(buf),std::min(sizeof buf,len-got));if(k<=0||f.write(buf,k)!=size_t(k)){good=false;break;}got+=k;vTaskDelay(1);}f.close();
 File verify=SPIFFS.open(TEMP,"r");good=good&&verify&&verify.size()==len;verify.close();if(!good){SPIFFS.remove(TEMP);return error(r,"500 Internal Server Error","WRITE_OR_RECEIVE_FAILED");}
 if(exists&&!SPIFFS.rename(p.c_str(),bak.c_str())){SPIFFS.remove(TEMP);return error(r,"500 Internal Server Error","BACKUP_FAILED");}
 if(!SPIFFS.rename(TEMP,p.c_str())){if(exists)SPIFFS.rename(bak.c_str(),p.c_str());SPIFFS.remove(TEMP);return error(r,"500 Internal Server Error","COMMIT_FAILED");}
 if(exists)SPIFFS.remove(bak.c_str());Serial.printf("[B62] %s %s bytes=%u\n",a.c_str(),n.c_str(),unsigned(len));return ok(r);
}
}
