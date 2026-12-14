#pragma once
#include "B62Sha256.h"
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/socket.h>
#include <fcntl.h>
#include <unistd.h>
#include <dirent.h>
#include <poll.h>
#include <chrono>
#include <mutex>
#include <thread>
#include <vector>
#include <map>
#include <string>
#include <sstream>
#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <cstdint>
namespace b65 {
// ESP32 HTTP parser / signed 32-bit Content-Length compatibility ceiling.
constexpr uint64_t MAX_FILE=2147483647ull, RESERVE=16ull*1024*1024;
// Bound HMI JSON (<64 KiB), not a byte quota. Existing files remain visible.
constexpr size_t MAX_COUNT=128;
struct Space {uint64_t total=0,used=0,free=0,available=0,block=0,limit=0;};
inline uint64_t allowance(uint64_t available,uint64_t block){
 if(!block||available<=RESERVE)return 0;
 return std::min(MAX_FILE,((available-RESERVE)/block)*block);
}
inline bool readSpace(const std::string& dir,Space& s){
 struct statvfs f{};if(statvfs(dir.c_str(),&f)||!f.f_frsize)return false;
 s.block=f.f_frsize;s.total=uint64_t(f.f_blocks)*s.block;s.free=uint64_t(f.f_bfree)*s.block;
 s.available=uint64_t(f.f_bavail)*s.block;s.used=s.total>=s.free?s.total-s.free:0;s.limit=allowance(s.available,s.block);return true;
}
inline std::string err(const char* c){return std::string("{\"ok\":false,\"code\":\"")+c+"\"}";}
inline bool nameOk(const std::string& s){return !s.empty()&&s.size()<=64&&s[0]!='.'&&std::all_of(s.begin(),s.end(),[](char c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='_'||c=='-'||c=='.';});}
inline bool hexOk(const std::string& s){return s.size()==64&&std::all_of(s.begin(),s.end(),[](char c){return (c>='0'&&c<='9')||(c>='a'&&c<='f');});}
inline std::string digest(b62crypto::Sha256& sha){uint8_t d[32];sha.finish(d);std::string s;for(auto b:d){s+="0123456789abcdef"[b>>4];s+="0123456789abcdef"[b&15];}return s;}
using Clock=std::chrono::steady_clock;
inline bool receive(int fd,void* buf,size_t len,Clock::time_point deadline){auto* p=static_cast<char*>(buf);while(len){auto ms=std::chrono::duration_cast<std::chrono::milliseconds>(deadline-Clock::now()).count();if(ms<=0)return false;pollfd f{fd,POLLIN,0};int r=poll(&f,1,int(std::min<int64_t>(ms,10000)));if(r<0&&errno==EINTR)continue;if(r==0)continue;if(r<0)return false;auto n=recv(fd,p,len,0);if(n<0&&errno==EINTR)continue;if(n<=0)return false;p+=n;len-=size_t(n);}return true;}
inline bool line(int fd,std::string& s,size_t limit,Clock::time_point deadline){char c;while(s.size()<limit){if(!receive(fd,&c,1,deadline))return false;if(c=='\n')return true;if(c=='\r'||c=='\0')return false;s+=c;}return false;}
inline bool sendLine(int fd,std::string s){s+='\n';size_t off=0;while(off<s.size()){auto n=send(fd,s.data()+off,s.size()-off,MSG_NOSIGNAL);if(n<0&&errno==EINTR)continue;if(n<=0)return false;off+=size_t(n);}return true;}
inline bool writeAll(int fd,const uint8_t* p,size_t len){while(len){auto n=write(fd,p,len);if(n<0&&errno==EINTR)continue;if(n<=0)return false;p+=n;len-=size_t(n);}return true;}
struct Entry{std::string id,name,sha,path;uint64_t size=0;std::string json()const{return "{\"id\":\""+id+"\",\"name\":\""+name+"\",\"sha256\":\""+sha+"\",\"size\":"+std::to_string(size)+"}";}};
class Store {
 std::string dir;bool available=false;std::mutex mu;std::vector<Entry> entries;
 struct Checked { std::string json; Clock::time_point at; };
 std::map<std::string,Checked> checks;
public:
 Store(){const char* env=getenv("B65_FILE_DIR");dir=env&&*env?env:"/data/local/tmp/b65_files";if(mkdir(dir.c_str(),0700)&&errno!=EEXIST)return;struct stat st{};if(lstat(dir.c_str(),&st)||!S_ISDIR(st.st_mode)||st.st_uid!=geteuid()||(st.st_mode&0077))return;DIR* d=opendir(dir.c_str());if(!d)return;while(auto* e=readdir(d)){std::string s=e->d_name,p=dir+"/"+s;if(s.rfind(".upload-",0)==0){unlink(p.c_str());continue;}auto a=s.find('_'),b=s.find('_',a==std::string::npos?0:a+1);if(a==std::string::npos||b==std::string::npos)continue;auto id=s.substr(0,a),sha=s.substr(a+1,b-a-1),name=s.substr(b+1);if(id.rfind("f-",0)!=0||!nameOk(id)||!hexOk(sha)||!nameOk(name)||lstat(p.c_str(),&st)||!S_ISREG(st.st_mode)||st.st_size<=0)continue;entries.push_back({id,name,sha,p,uint64_t(st.st_size)});}closedir(d);available=true;}
 // Called under mu. Storage is sampled on the filesystem containing the actual file store.
 std::string storageLocked(){Space s;if(!available||!readSpace(dir,s))return err("STORAGE_UNAVAILABLE");uint64_t stored=0;for(const auto& e:entries)stored+=e.size;
  const bool countOk=entries.size()<MAX_COUNT;return "{\"ok\":true,\"code\":\"STORAGE65\",\"totalBytes\":"+std::to_string(s.total)+",\"usedBytes\":"+std::to_string(s.used)+",\"freeBytes\":"+std::to_string(s.free)+",\"availableBytes\":"+std::to_string(s.available)+",\"reserveBytes\":"+std::to_string(RESERVE)+",\"transportMaxBytes\":"+std::to_string(MAX_FILE)+",\"maxFileBytes\":"+std::to_string(countOk?s.limit:0)+",\"storedBytes\":"+std::to_string(stored)+",\"fileCount\":"+std::to_string(entries.size())+",\"maxCount\":"+std::to_string(MAX_COUNT)+",\"countOk\":"+(countOk?"true":"false")+"}";
 }
 std::string storage(){std::lock_guard<std::mutex> l(mu);return storageLocked();}
 std::string list(){std::lock_guard<std::mutex> l(mu);auto space=storageLocked();std::string out="{\"ok\":"+std::string(available?"true":"false")+",\"storage\":"+space+",\"files\":[";bool first=true;for(auto& e:entries){if(!first)out+=',';first=false;out+=e.json();}return out+"]}";}
 bool get(const std::string& id,Entry& out){std::lock_guard<std::mutex> l(mu);for(auto& e:entries)if(e.id==id){struct stat st{};if(lstat(e.path.c_str(),&st)||!S_ISREG(st.st_mode)||uint64_t(st.st_size)!=e.size)return false;out=e;return true;}return false;}
 // Only HMI CHECK_FILE publishes a result; Web can read a single stored file using its receipt.
 void publish(const std::string& id,const std::string& result){std::lock_guard<std::mutex> l(mu);for(const auto& e:entries)if(e.id==id){checks[id]={result,Clock::now()};return;}}
 std::string status(const std::string& id,const std::string& sha){std::lock_guard<std::mutex> l(mu);for(const auto& e:entries)if(e.id==id&&e.sha==sha){struct stat st{};if(lstat(e.path.c_str(),&st)||!S_ISREG(st.st_mode)||uint64_t(st.st_size)!=e.size)return err("FILE_NOT_FOUND");auto it=checks.find(id);if(it==checks.end())return "{\"ok\":true,\"code\":\"WAITING_FOR_CHECK\",\"file\":"+e.json()+"}";auto age=std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now()-it->second.at).count();return "{\"ok\":true,\"code\":\"CHECK_RESULT\",\"ageMs\":"+std::to_string(age)+",\"result\":"+it->second.json+"}";}return err("FILE_NOT_FOUND");}
 std::string remove(const std::string& id){std::lock_guard<std::mutex> l(mu);for(auto it=entries.begin();it!=entries.end();++it)if(it->id==id){if(unlink(it->path.c_str()))return err("DELETE_FAILED");checks.erase(id);entries.erase(it);return "{\"ok\":true,\"code\":\"FILE_DELETED\"}";}return err("FILE_NOT_FOUND");}
 void ingest(int fd,const std::string& token){timeval tv{5,0};setsockopt(fd,SOL_SOCKET,SO_SNDTIMEO,&tv,sizeof(tv));std::string h,cmd,key,raw,name,extra;auto fail=[&](const char* c){sendLine(fd,err(c));};if(!line(fd,h,256,Clock::now()+std::chrono::seconds(5))){fail("BAD_HEADER");return;}std::istringstream in(h);if(!(in>>cmd>>key)){fail("BAD_HEADER");return;}if(key!=token){fail("UNAUTHORIZED");return;}if(cmd=="FILE_SPACE65"){if(in>>extra){fail("BAD_HEADER");return;}sendLine(fd,storage());return;}if(!(in>>raw>>name)||(in>>extra)){fail("BAD_HEADER");return;}if(cmd=="FILE_STATUS65"){if(!nameOk(raw)||raw.rfind("f-",0)!=0||!hexOk(name)){fail("BAD_HEADER");return;}sendLine(fd,status(raw,name));return;}if(cmd!="FILE65"||!nameOk(name)||raw.empty()||raw.size()>10||!std::all_of(raw.begin(),raw.end(),[](char c){return c>='0'&&c<='9';})){fail("BAD_HEADER");return;}if(key!=token){fail("UNAUTHORIZED");return;}uint64_t size=0;for(char c:raw)size=size*10+uint64_t(c-'0');if(!size||size>MAX_FILE){fail("FILE_SIZE_LIMIT");return;}if(!available){fail("STORAGE_UNAVAILABLE");return;}
 {std::lock_guard<std::mutex> l(mu);if(entries.size()>=MAX_COUNT){fail("FILE_QUEUE_FULL");return;}}
 Space fs;if(!readSpace(dir,fs)){fail("STORAGE_UNAVAILABLE");return;}if(size>fs.limit){fail("PI4_NO_SPACE");return;}
 std::string tmp=dir+"/.upload-XXXXXX";std::vector<char> path(tmp.begin(),tmp.end());path.push_back(0);int out=mkstemp(path.data());if(out<0){fail("STORAGE_OPEN_FAILED");return;}tmp=path.data();std::string id="f-"+tmp.substr(tmp.size()-6);bool ok=sendLine(fd,"{\"ok\":true,\"code\":\"FILE_READY\"}");b62crypto::Sha256 sha;uint8_t buf[4096];uint64_t left=size;const char* failure=nullptr;uint64_t nextSpaceCheck=0;
 while(ok&&left){if(size-left>=nextSpaceCheck){Space current;if(!readSpace(dir,current)||current.available<RESERVE||left>current.available-RESERVE){failure="PI4_NO_SPACE";ok=false;break;}nextSpaceCheck=size-left+1024*1024;}
 size_t n=size_t(std::min<uint64_t>(left,sizeof buf));ok=receive(fd,buf,n,Clock::now()+std::chrono::seconds(20));if(ok&&!writeAll(out,buf,n)){failure=errno==ENOSPC?"PI4_NO_SPACE":"STORAGE_WRITE_FAILED";ok=false;}if(ok){sha.update(buf,n);left-=n;}}
 std::string supplied,actual;if(ok){actual=digest(sha);ok=line(fd,supplied,66,Clock::now()+std::chrono::seconds(20))&&hexOk(supplied)&&actual==supplied;}if(!ok){close(out);unlink(tmp.c_str());fail(failure?failure:left?"FILE_INCOMPLETE":"SHA256_MISMATCH");return;}
 bool synced=fsync(out)==0;int closed=close(out);if(!synced||closed){unlink(tmp.c_str());fail("STORAGE_SYNC_FAILED");return;}
 Space finalSpace;if(!readSpace(dir,finalSpace)||finalSpace.available<RESERVE){unlink(tmp.c_str());fail("PI4_NO_SPACE");return;}
 Entry e{id,name,actual,dir+"/"+id+"_"+actual+"_"+name,size};{std::lock_guard<std::mutex> l(mu);if(std::any_of(entries.begin(),entries.end(),[&](const Entry& x){return x.id==id;})||link(tmp.c_str(),e.path.c_str())){unlink(tmp.c_str());fail("STORAGE_COMMIT_FAILED");return;}unlink(tmp.c_str());entries.push_back(e);}sendLine(fd,"{\"ok\":true,\"code\":\"FILE_STORED\",\"file\":"+e.json()+"}");
 }
 void run(int listener,const std::string& token){for(;;){int c=accept(listener,nullptr,nullptr);if(c<0){if(errno==EINTR)continue;break;}ingest(c,token);close(c);}}
};
inline Store& store(){static Store* s=new Store();return *s;}
}
