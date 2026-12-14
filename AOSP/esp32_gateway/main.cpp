#include "ChannelManager.h"
#include "DeviceRegistry.h"
#include "PendingQueue.h"
#include "GatewayStatistics.h"
#include "B60Telemetry.h"
#include "B63Resources.h"
#include "B64Capacity.h"
#include "B65Files.h"
#include "AddressDiscovery.h"
#include "ProtocolConverter.h"
#include <deque>
#include <iomanip>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <unistd.h>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <sstream>
#include <algorithm>
#include <chrono>
#include <poll.h>
#include <ifaddrs.h>
#include <net/if.h>
using namespace b48;
using C=Code; using P=Protocol; using R=Result;
static const char* code(C c){switch(c){case C::OK:return "OK";case C::UNKNOWN_CHANNEL:return "UNKNOWN_CHANNEL";case C::DUPLICATE_ID:return "DUPLICATE_ID";case C::INVALID_ID:return "INVALID_ID";case C::CAPACITY:return "CAPACITY";case C::DISABLED:return "DISABLED";case C::NOT_OPEN:return "NOT_OPEN";case C::ADAPTER_ERROR:return "ADAPTER_ERROR";}return "UNKNOWN";}
static std::string result(Outcome o){return std::string("{\"ok\":")+(o.ok()?"true":"false")+",\"code\":\""+code(o.code)+"\",\"adapter\":\""+name(o.adapter)+"\"}";}
static std::string error(const char* c){return std::string("{\"ok\":false,\"code\":\"")+c+"\"}";}
static std::string events(ChannelManager& m){std::ostringstream s;s<<"{\"events\":[";bool first=true;for(auto& e:m.events()){if(!first)s<<',';first=false;s<<"{\"seq\":"<<e.seq<<",\"id\":\""<<e.id<<"\",\"action\":\""<<e.action<<"\",\"code\":\""<<code(e.outcome.code)<<"\",\"adapter\":\""<<name(e.outcome.adapter)<<"\"}";}s<<"]}";return s.str();}
static bool readLine(int fd,std::string& out){auto end=std::chrono::steady_clock::now()+std::chrono::seconds(2);while(out.size()<256){auto ms=std::chrono::duration_cast<std::chrono::milliseconds>(end-std::chrono::steady_clock::now()).count();
 if(ms<=0)return false;pollfd p{fd,POLLIN,0};int n=poll(&p,1,static_cast<int>(ms));
 if(n<0&&errno==EINTR)continue;
 if(n<=0)return false;char ch;auto r=recv(fd,&ch,1,0);
 if(r!=1)return false;
 if(ch=='\n')return true;
 if(ch=='\r'||ch=='\0')return false;out+=ch;}return false;}
static void reply(int fd,std::string s){s+='\n';size_t pos=0;while(pos<s.size()){ssize_t n=send(fd,s.data()+pos,s.size()-pos,MSG_NOSIGNAL);
 if(n<0&&errno==EINTR)continue;
 if(n<=0)break;pos+=static_cast<size_t>(n);}}
#include "EspProtocol.h"
#include <ctime>
#include <cctype>

class Gateway {
 using Clock=std::chrono::steady_clock;
 ChannelManager m; DeviceRegistry registry; PendingQueue queue{3,300000}; GatewayStatistics stats;
 std::map<std::string,B60Delivery> payloadMetrics;
 uint64_t ingressUdpBytes=0,ingressTcpBytes=0,ingressHmiBytes=0;
 void collectExpired(){for(const auto& id:queue.takeExpired()){++stats.expired;stats.event(id,"EXPIRED");stats.previousTarget.erase(id);}}
 struct Health {
  std::string state="UNKNOWN", infoState="PENDING"; long long last=0,lastProbe=0,rtt=-1; unsigned misses=0;
  Bytes info; std::string name,reportedId,firmware,target,reportedProtocol; unsigned caps=0; uint16_t fingerprint=0; bool conflictSeen=false;
  Clock::time_point retryAt=Clock::now();
 };
 struct HealthEvent {long long epoch;std::string id,from,to;};
 std::deque<HealthEvent> healthEvents;
 std::string bindIp; bool autoNetwork; std::string i2cPath; std::vector<uint16_t> i2cAddresses; b572::NetworkDiscovery discovery;
 std::map<std::string,Clock::time_point> rejectedAddresses;
 uint64_t generation=static_cast<uint64_t>(Clock::now().time_since_epoch().count());
 static uint8_t capability(const std::string& p){return p=="UART"?espwire::CAP_UART:p=="I2C"?espwire::CAP_I2C:p=="SPI"?espwire::CAP_SPI:p=="WIFI_TCP"?espwire::CAP_TCP:espwire::CAP_UDP;}
 static std::string capsJson(unsigned mask){std::string out="[";const char* names[]={"UART","I2C","SPI","WIFI_TCP","WIFI_UDP"};for(unsigned i=0;i<5;i++)if(mask&(1u<<i)){if(out.size()>1)out+=',';out+='"';out+=names[i];out+='"';}return out+"]";}
 void state(const DeviceProfile& d,const std::string& value){auto& h=health[d.device_id];if(h.state==value)return;
  if(healthEvents.size()==64)healthEvents.pop_front();healthEvents.push_back({std::time(nullptr),d.device_id,h.state,value});
  printf("[HEALTH] %s %s -> %s\n",d.device_id.c_str(),h.state.c_str(),value.c_str());fflush(stdout);
  h.state=value;
  if(value!="READY"){h.info.clear();h.target.clear();h.infoState="PENDING";h.retryAt=Clock::now();}
 }
 std::string healthJson()const{std::ostringstream o;o<<'[';bool first=true;for(auto it=healthEvents.rbegin();it!=healthEvents.rend();++it){if(!first)o<<',';first=false;o<<"{\"epoch\":"<<it->epoch<<",\"id\":\""<<it->id<<"\",\"from\":\""<<it->from<<"\",\"to\":\""<<it->to<<"\"}";}o<<']';return o.str();}
 std::string networkJson()const{std::ostringstream o;o<<"{\"ingressBindIp\":\""<<bindIp<<"\",\"ingressPort\":50051,\"hmiPort\":50050,\"interfaces\":[";ifaddrs* list=nullptr;bool first=true;if(getifaddrs(&list)==0){for(auto* a=list;a;a=a->ifa_next){if(!a->ifa_addr||a->ifa_addr->sa_family!=AF_INET)continue;std::string n=a->ifa_name;if(n!="eth0"&&n!="wlan0")continue;char ip[INET_ADDRSTRLEN]{};auto* addr=reinterpret_cast<sockaddr_in*>(a->ifa_addr);if(!inet_ntop(AF_INET,&addr->sin_addr,ip,sizeof(ip)))continue;if(!first)o<<',';first=false;o<<"{\"id\":\""<<n<<"\",\"ip\":\""<<ip<<"\",\"up\":"<<((a->ifa_flags&IFF_UP)?"true":"false")<<",\"running\":"<<((a->ifa_flags&IFF_RUNNING)?"true":"false")<<'}';}freeifaddrs(list);}o<<"]}";return o.str();}
 std::map<std::string,Health> health; std::map<std::string,bool> managed;
 struct Done {std::string id,owner,channel,value;}; std::deque<Done> done;
 std::string last="null"; uint8_t nonce=0; size_t scan=0; Clock::time_point next=Clock::now();
 static bool validId(const std::string& s){return !s.empty()&&s.size()<=32&&std::all_of(s.begin(),s.end(),[](char c){return std::isalnum(static_cast<unsigned char>(c))||c=='_'||c=='-';});}
 uint8_t seq(){return ++nonce;}
 std::string exchangeError, deliveryStage; bool commitRecovered=false;
 bool exchange(const std::string& ch,const Bytes& q,const Bytes& expected){
  exchangeError.clear();Bytes r;auto x=m.send(ch,q);
  if(!x.ok())exchangeError=std::string("SEND_")+name(x.adapter);
  else {x=m.receive(ch,r);if(!x.ok())exchangeError=std::string("RECEIVE_")+name(x.adapter);else if(r!=expected)exchangeError="ACK_MISMATCH";}
  if(!exchangeError.empty()){fprintf(stderr,"[FRAME ERROR] channel=%s opcode=0x%02X seq=%u result=%s expected=%s actual=%s\n",ch.c_str(),unsigned(q[0]),unsigned(q[1]),exchangeError.c_str(),b50::hex(expected).c_str(),b50::hex(r).c_str());return false;}
  return true;
 }
 bool verified(const Health& h)const{return h.state=="READY"&&h.infoState=="VERIFIED"&&!h.target.empty();}
 bool conflict(const Health& h)const{if(!verified(h))return false;for(const auto& entry:health){const auto& other=entry.second;if(&other!=&h&&verified(other)&&other.reportedId==h.reportedId&&(other.name!=h.name||other.firmware!=h.firmware||other.caps!=h.caps||other.reportedProtocol==h.reportedProtocol))return true;}return false;}
 bool ready(const Health& h)const{return verified(h)&&!h.conflictSeen&&!conflict(h);}
 void syncConflicts(){std::vector<std::string> cleared;for(auto& e:health){auto& h=e.second;const bool c=conflict(h);if(c&&!h.conflictSeen){h.conflictSeen=true;printf("[ID_CONFLICT] %s id=%s\n",e.first.c_str(),h.reportedId.c_str());fflush(stdout);}else if(!c&&h.conflictSeen)cleared.push_back(e.first);}for(const auto& id:cleared){auto& h=health[id];h.conflictSeen=false;invalidate(h);}}
 static const char* reportedProtocol(uint8_t cap){switch(cap){case espwire::CAP_UART:return "UART";case espwire::CAP_I2C:return "I2C";case espwire::CAP_SPI:return "SPI";case espwire::CAP_TCP:return "WIFI_TCP";case espwire::CAP_UDP:return "WIFI_UDP";default:return "";}}
 void invalidate(Health& h){h.info.clear();h.target.clear();h.infoState="PENDING";h.retryAt=Clock::now();}
 bool probe(const DeviceProfile& d){
  exchangeError.clear();auto& h=health[d.device_id];if(!managed[d.channel_id]){state(d,"DISABLED");return false;}
  if(d.address=="UNASSIGNED"){state(d,"DISCOVERING");return false;}
  if(!m.open(d.channel_id).ok()){state(d,"OFFLINE");return false;}
  uint8_t n=seq();auto t=Clock::now();Bytes r;auto x=m.send(d.channel_id,{1,n,0xA5,0x5A});if(x.ok())x=m.receive(d.channel_id,r);
  bool ok=x.ok()&&r.size()==4&&r[0]==0x81&&r[1]==n;
  if(!ok){exchangeError=x.ok()?"ACK_MISMATCH":name(x.adapter);state(d,++h.misses>=2?"OFFLINE":"NOT_READY");invalidate(h);m.close(d.channel_id);return false;}
  uint16_t fp=uint16_t(r[2])<<8|r[3];if(h.fingerprint!=fp){invalidate(h);h.fingerprint=fp;}
  state(d,"READY");h.last=h.lastProbe=std::time(nullptr);h.rtt=std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now()-t).count();h.misses=0;return true;
 }
 // Full fresh read before payload; periodic scan reads small bounded batches.
 bool readInfo(const DeviceProfile& d,bool fresh=false){
  auto& h=health[d.device_id];if(h.state!="READY")return false;
  if(!fresh&&h.infoState=="VERIFIED")return true;
  if(!fresh&&Clock::now()<h.retryAt)return false;
  std::string oldTarget=h.target;std::string oldId=h.reportedId,oldName=h.name,oldFirmware=h.firmware;unsigned oldCaps=h.caps;
  if(fresh)h.info.clear();h.infoState="READING";
  unsigned batch=fresh?espwire::INFO_CHUNKS:(d.protocol=="SPI"||d.protocol=="I2C")?2:4;
  for(unsigned i=0;i<batch&&h.info.size()<espwire::INFO_SIZE;i++){
   uint8_t n=seq();Bytes r;auto x=m.send(d.channel_id,{espwire::GET_DEVICE_INFO,n,uint8_t(h.info.size()/2),0x5A});if(x.ok())x=m.receive(d.channel_id,r);
   if(!x.ok()||r.size()!=4||r[0]!=0x82||r[1]!=n){invalidate(h);h.infoState="UNAVAILABLE";h.retryAt=Clock::now()+std::chrono::seconds(5);return false;}
   h.info.push_back(r[2]);h.info.push_back(r[3]);
  }
  if(h.info.size()!=espwire::INFO_SIZE)return false;
  if(!espwire::validDeviceInfo(h.info.data(),h.info.size(),capability(d.protocol))||h.fingerprint!=(uint16_t(h.info[38])<<8|h.info[39])){invalidate(h);h.infoState="INVALID";h.retryAt=Clock::now()+std::chrono::seconds(5);return false;}
  const auto* b=h.info.data();h.reportedId.assign(reinterpret_cast<const char*>(b+9),b[7]);h.name.assign(reinterpret_cast<const char*>(b+21),b[8]);h.firmware=std::to_string(b[2])+"."+std::to_string(b[3])+"."+std::to_string(b[4]);h.caps=b[1];h.reportedProtocol=reportedProtocol(b[5]);h.infoState="VERIFIED";
  if(oldTarget.empty()||oldId!=h.reportedId||oldName!=h.name||oldFirmware!=h.firmware||oldCaps!=h.caps){std::ostringstream key;key<<"D_"<<d.channel_id<<"_"<<std::hex<<++generation;h.target=key.str();printf("[DEVICE VERIFIED] %s target=%s id=%s name=%s protocol=%s firmware=%s\n",d.channel_id.c_str(),h.target.c_str(),h.reportedId.c_str(),h.name.c_str(),d.protocol.c_str(),h.firmware.c_str());fflush(stdout);}
  syncConflicts();return true;
 }
 const DeviceProfile* targetProfile(const std::string& target)const{for(const auto& d:registry.list()){const auto& h=health.at(d.device_id);if(ready(h)&&h.target==target)return registry.find(d.device_id);}return nullptr;}
 bool verifyTarget(const DeviceProfile& d,const std::string& target){return probe(d)&&readInfo(d,true)&&ready(health[d.device_id])&&health[d.device_id].target==target;}
 std::string capacityCheck(const std::string& target,uint64_t bytes){
  auto* d=targetProfile(target);if(!d||!verifyTarget(*d,target))return error("TARGET_STALE_OR_UNVERIFIED");
  const auto& h=health.at(d->device_id);const auto device=h.reportedId;const uint8_t n=seq();Bytes data;
  for(size_t i=0;i<b64::CHUNKS;++i){Bytes r;auto x=m.send(d->channel_id,{b64::QUERY,n,uint8_t(i),b64::MAGIC});if(x.ok())x=m.receive(d->channel_id,r);
   if(!x.ok()||r.size()!=4||r[0]!=b64::REPLY||r[1]!=n)return error("CAPACITY_UNAVAILABLE");data.push_back(r[2]);data.push_back(r[3]);}
  b64::Sample s;if(!b64::decode(data.data(),data.size(),capability(d->protocol),device.c_str(),s))return error("CAPACITY_INVALID");
  const std::string decision=bytes?b64::decision(s,bytes):"CAPACITY_READ";
  std::ostringstream o;o<<"{\"ok\":"<<((decision=="CAPACITY_READ"||decision=="SIZE_FITS")?"true":"false")<<",\"code\":\""<<decision<<"\",\"target\":\""<<target<<"\",\"deviceId\":\""<<device<<"\",\"protocol\":\""<<d->protocol<<"\",\"heapFreeBytes\":"<<s.heap<<",\"largestBlockBytes\":"<<s.largest<<",\"flashBytes\":"<<s.flash<<",\"otaSlotBytes\":";
  if(s.otaKnown)o<<s.ota;else o<<"null";o<<",\"fileStorageFreeBytes\":null,\"requestedBytes\":"<<bytes<<",\"sizeCheckOnly\":true}";return o.str();
 }
 std::string deliver(const DeviceProfile& d,const Bytes& payload,const std::string& target){
  commitRecovered=false;uint8_t n=seq();std::string stage="BEGIN";
  auto step=[&](Bytes q){Bytes a=q;a[0]|=0x80;return exchange(d.channel_id,q,a);};
  uint8_t boundId[12]{};const auto& identity=health.at(d.device_id).reportedId;
  std::copy(identity.begin(),identity.end(),boundId);
  bool staged=true;for(unsigned i=0;i<espwire::ID_PARTS&&staged;++i){stage="BIND_ID_"+std::to_string(i);staged=step({uint8_t(espwire::BIND_ID+i),n,boundId[2*i],boundId[2*i+1]});}
  if(staged){stage="BEGIN";staged=step({0x10,n,uint8_t(payload.size()),0});}
  for(size_t i=0;staged&&i<payload.size();i+=2){stage="DATA_"+std::to_string(i/2);staged=step({uint8_t(0x20+i/2),n,payload[i],uint8_t(i+1<payload.size()?payload[i+1]:0)});}
  bool ack=false;if(staged){stage="COMMIT";uint16_t c=espwire::crc(payload.data(),payload.size());ack=step({0x30,n,uint8_t(c>>8),uint8_t(c)});}
  commitRecovered=ack&&d.protocol=="WIFI_UDP"&&m.lastCommitRecovered(d.channel_id);
  deliveryStage=stage;
  std::string detail=commitRecovered?",\"commitRecovered\":true":"";
  if(!ack){detail=",\"failedStage\":\""+stage+"\",\"failureReason\":\""+exchangeError+"\"";state(d,"NOT_READY");m.close(d.channel_id);}
  else health[d.device_id].last=std::time(nullptr);
  return std::string("{\"ok\":")+(ack?"true":"false")+",\"code\":\""+(ack?"ACKED":staged?"DELIVERY_UNKNOWN":"NOT_COMMITTED")+"\",\"target\":\""+target+"\",\"payloadHex\":\""+b50::hex(payload)+"\",\"confirmation\":\""+(ack?"APPLICATION_ACK_CRC16":staged?"NO_REPLAY":"PRECOMMIT_FAILED")+"\""+detail+"}";
 }
 std::string create(const std::string& owner,const std::string& ch,const std::string& payload,std::string* created=nullptr){auto id=queue.add(ch=="HMI"?"HMI_OPERATOR":"REMOTE",ch,owner,payload);collectExpired();if(id.empty()){++stats.queueFull;stats.event("","QUEUE_FULL","",ch);return error("QUEUE_FULL");}if(created)*created=id;++stats.submitted; if(ch=="UDP")ingressUdpBytes+=payload.size()/2;else if(ch=="TCP")ingressTcpBytes+=payload.size()/2;else if(ch=="HMI")ingressHmiBytes+=payload.size()/2;stats.event(id,"SUBMITTED","",ch,payload);return "{\"ok\":true,\"code\":\"WAITING_FOR_DESTINATION\",\"id\":\""+id+"\"}";}
 std::string remember(const PendingRequest& q,std::string r){r.pop_back();r+=",\"pendingId\":\""+q.id+"\",\"source\":\""+q.source_channel+"\"}";if(done.size()==32)done.pop_front();done.push_back({q.id,q.owner_ip,q.source_channel,r});last=r;return r;}
 std::string select(const std::string& id,const std::string& target){
  PendingRequest q;auto k=queue.lookup(id,q);collectExpired();if(k!=PendingLookup::FOUND)return error(k==PendingLookup::EXPIRED?"EXPIRED":"NOT_FOUND");
  auto* d=targetProfile(target);if(!d){++stats.blocked;stats.event(id,"TARGET_STALE_OR_UNVERIFIED",target,q.source_channel,q.payload_hex);return error("TARGET_STALE_OR_UNVERIFIED");}Bytes b;if(!b50::decodeHex(q.payload_hex,b))return error("BAD_PAYLOAD");
  auto elapsed=[&](){return std::max(0LL,static_cast<long long>(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count()-q.created_ms));};
  auto old=stats.previousTarget.find(id);std::string prior=old==stats.previousTarget.end()?"":old->second;
  if(!verifyTarget(*d,target)){++stats.blocked;stats.event(id,"CHANNEL_NOT_READY_PENDING_RETAINED",target,q.source_channel,q.payload_hex,elapsed(),"PROBE",exchangeError,prior);stats.previousTarget[id]=target;collectExpired();return error("CHANNEL_NOT_READY_PENDING_RETAINED");}
  if(queue.lookup(id,q)!=PendingLookup::FOUND){collectExpired();return error("EXPIRED");}
  const auto physicalId=health.at(d->device_id).reportedId;
  const auto t0=Clock::now();auto r=deliver(*d,b,target);
  const auto us=std::chrono::duration_cast<std::chrono::microseconds>(Clock::now()-t0).count();
  payloadMetrics[d->channel_id].record(physicalId,b.size(),us,r.find("\"code\":\"ACKED\"")!=std::string::npos,r.find("\"code\":\"NOT_COMMITTED\"")!=std::string::npos);
  if(r.find("\"code\":\"NOT_COMMITTED\"")!=std::string::npos){++stats.precommit;stats.event(id,"NOT_COMMITTED",target,q.source_channel,q.payload_hex,elapsed(),deliveryStage,exchangeError,prior);stats.previousTarget[id]=target;r.pop_back();r+=",\"pendingId\":\""+q.id+"\",\"source\":\""+q.source_channel+"\"}";last=r;collectExpired();return r;}
  bool ack=r.find("\"code\":\"ACKED\"")!=std::string::npos;
  if(ack){++stats.acked;if(commitRecovered)++stats.commitRecovered;if(!prior.empty()&&prior!=target)++stats.failoverAcked;}else ++stats.unknown;
  stats.event(id,ack?"ACKED":"DELIVERY_UNKNOWN",target,q.source_channel,q.payload_hex,elapsed(),ack?"":deliveryStage,ack?"":exchangeError,prior,commitRecovered);
  stats.previousTarget.erase(id);queue.erase(id);return remember(q,r);
 }
 std::string devices()const{std::ostringstream o;o<<'[';bool first=true;for(const auto& d:registry.list()){if(d.address=="UNASSIGNED"&&d.device_id!="SLOT_UDP")continue;if(!first)o<<',';first=false;const auto& h=health.at(d.device_id);o<<"{\"id\":\""<<(ready(h)?h.target:d.device_id)<<"\",\"physicalId\":\""<<h.reportedId<<"\",\"channel\":\""<<d.channel_id<<"\",\"protocol\":\""<<d.protocol<<"\",\"reportedProtocol\":\""<<(verified(h)?h.reportedProtocol:"")<<"\",\"address\":\""<<d.address<<"\",\"state\":\""<<((conflict(h)||h.conflictSeen)?"ID_CONFLICT":h.state=="READY"&&!ready(h)?"VERIFYING":h.state)<<"\",\"online\":"<<(ready(h)?"true":"false")<<",\"ready\":"<<(ready(h)?"true":"false")<<",\"lastResponseEpoch\":"<<h.last<<",\"lastProbeEpoch\":"<<h.lastProbe<<",\"lastProbeRttMs\":";if(h.rtt<0)o<<"null";else o<<h.rtt;o<<",\"probeMisses\":"<<h.misses<<",\"infoState\":\""<<h.infoState<<"\",\"infoChunks\":"<<h.info.size()/2<<",\"infoTotalChunks\":"<<espwire::INFO_CHUNKS<<",\"reportedDeviceId\":\""<<h.reportedId<<"\",\"deviceName\":\""<<h.name<<"\",\"firmwareVersion\":\""<<h.firmware<<"\",\"supportedProtocols\":"<<capsJson(h.caps)<<",\"payloadMetrics\":";auto pm=payloadMetrics.find(d.channel_id);o<<(pm==payloadMetrics.end()?"null":pm->second.json(h.reportedId))<<",\"configuredRate\":";if(d.protocol=="UART")o<<"115200";else if(d.protocol=="SPI")o<<"100000";else o<<"null";o<<'}';}o<<']';return o.str();}
 std::string queueJson(){std::ostringstream o;o<<"{\"pending\":[";bool first=true;for(auto& q:queue.listAll()){if(!first)o<<',';first=false;o<<"{\"id\":\""<<q.id<<"\",\"source\":\""<<q.source_channel<<"\",\"sourceIp\":\""<<q.owner_ip<<"\",\"payloadHex\":\""<<q.payload_hex<<"\",\"remainingMs\":"<<queue.remainingMs(q)<<'}';}o<<"]}";return o.str();}
 void add(const std::string& id,const std::string& ch,const std::string& proto,const std::string& address,Config c){if(!m.add(ch,c).ok()||!registry.registerDevice({id,ch,address,true,true,proto,"ESP4_CRC16",{"READ","FORWARD"}}))std::abort();health[id]={};managed[ch]=true;}
 // All address changes run on the single Core owner, never in the middle of deliver().
 bool isNetwork(const DeviceProfile& d)const{return d.protocol=="WIFI_UDP";}
 uint16_t servicePort(const DeviceProfile&)const{return 5001;}
 void bindAddress(const DeviceProfile& d,const std::string& ip,uint16_t port,const std::string& address){
  if(d.address==address)return;
  auto outcome=m.rebind(d.channel_id,ip,port);if(!outcome.ok())return;
  registry.setAddress(d.device_id,address);health[d.device_id]=Health{};
  printf("[ADDRESS] %s %s -> %s\n",d.channel_id.c_str(),d.address.c_str(),address.c_str());fflush(stdout);
 }
 void refreshNetwork(){if(!autoNetwork)return;
  if(discovery.poll()){rejectedAddresses.clear();for(const auto& d:registry.list())if(isNetwork(d))bindAddress(d,"0.0.0.0",servicePort(d),"UNASSIGNED");}
  auto now=Clock::now();for(auto i=rejectedAddresses.begin();i!=rejectedAddresses.end();)if(i->second<=now)i=rejectedAddresses.erase(i);else ++i;
 }
 void chooseNetwork(const DeviceProfile& d){if(!autoNetwork||!isNetwork(d)||d.address!="UNASSIGNED"||!managed[d.channel_id])return;
  for(const auto& ip:discovery.candidates()){
   auto addr=ip+":"+std::to_string(servicePort(d));if(rejectedAddresses.count(d.protocol+"@"+addr))continue;
   bool used=false;for(const auto& other:registry.list())if(other.protocol==d.protocol&&other.address==addr){used=true;break;}
   if(used)continue;bindAddress(d,ip,servicePort(d),addr);break;
  }
 }
 void rejectNetwork(const DeviceProfile& d){if(!autoNetwork||!isNetwork(d)||d.address=="UNASSIGNED")return;
  rejectedAddresses[d.protocol+"@"+d.address]=Clock::now()+std::chrono::seconds(5);
  bindAddress(d,"0.0.0.0",servicePort(d),"UNASSIGNED");
 }
public:
 Gateway(const std::string& ip,const std::string& uart,const std::string& i2c,const std::string& spi,const std::string& bind,std::vector<uint16_t> addresses={0x08,0x09,0x0a},PendingQueue::ClockFn testClock={}):queue(3,300000,testClock),bindIp(bind),autoNetwork(ip=="auto"),i2cPath(i2c),i2cAddresses(std::move(addresses)){
  add("SLOT_UART","uart0","UART",uart,{P::ESP_UART,"127.0.0.1",0,800,uart});
  for(size_t i=0;i<i2cAddresses.size();++i){auto a=i2cAddresses[i];auto suffix=std::to_string(i);add(i?"SLOT_I2C_"+suffix:"SLOT_I2C","i2c"+suffix,"I2C",b572::i2cText(a),{P::ESP_I2C,"127.0.0.1",a,800,i2cPath});}
  add("SLOT_SPI","spi0","SPI",spi,{P::SPI,"127.0.0.1",0,800,spi});
  const auto netIp=autoNetwork?"0.0.0.0":ip;
  for(unsigned i=0;i<(autoNetwork?4u:1u);++i){auto suffix=i?std::to_string(i+1):std::string{};
   add("SLOT_UDP"+suffix,"wifi_udp"+suffix,"WIFI_UDP",autoNetwork?"UNASSIGNED":ip+":5001",{P::ESP_UDP,netIp,5001,2000});
  }m.add("can0",{P::CAN},false);
 }
 void tick(){refreshNetwork();if(Clock::now()<next)return;auto ds=registry.list();
  for(size_t attempt=0;attempt<ds.size();++attempt){auto d=ds[scan++%ds.size()];if(!managed[d.channel_id])continue;
   chooseNetwork(d);d=*registry.find(d.device_id);
   if(d.address=="UNASSIGNED"){state(d,"DISCOVERING");continue;}
   auto& h=health[d.device_id];if(Clock::now()<h.retryAt&&h.state!="READY")continue;
   bool ok=probe(d);if(ok)readInfo(d);
   bool badInfo=h.infoState=="INVALID"||h.infoState=="UNAVAILABLE";
   if(!ok||badInfo){if(isNetwork(d))rejectNetwork(d);else h.retryAt=Clock::now()+std::chrono::seconds(3);}
   break;
  }
  syncConflicts();next=Clock::now()+std::chrono::milliseconds(200);collectExpired();
 }

 // B60.2: opt-in Wi-Fi TCP control from one configured Web ESP32. Existing local HMI and UDP paths are unchanged.
 std::string webRoutes(const std::string& sourceId)const{
  std::ostringstream o;o<<"{\"ok\":true,\"devices\":[";bool first=true;
  for(const auto& d:registry.list()){const auto& h=health.at(d.device_id);if(!ready(h)||h.reportedId==sourceId)continue;
   if(!first)o<<',';first=false;o<<"{\"id\":\""<<h.target<<"\",\"deviceId\":\""<<h.reportedId<<"\",\"protocol\":\""<<d.protocol<<"\",\"address\":\""<<d.address<<"\"}";}
  o<<"]}";return o.str();
 }
 std::string webCommand(const std::string& cmd,std::istringstream& in,bool local,const std::string& owner,const std::string& ch){
  const char* k=std::getenv("B602_WEB_KEY");const char* ip=std::getenv("B602_WEB_IP");const char* sid=std::getenv("B602_WEB_ID");
  auto hex32=[](const std::string& x,size_t n){return x.size()==n&&std::all_of(x.begin(),x.end(),[](char c){return (c>='0'&&c<='9')||(c>='A'&&c<='F');});};
  std::string key,target,raw,extra;
  if(local||ch!="TCP"||!k||!ip||!sid||!hex32(k,32)||!hex32(sid,12)||owner!=ip||!(in>>key)||key!=k)return error("WEB_UNAUTHORIZED");
  if(cmd=="WEB_ROUTES"||cmd=="WEB_DEBUG"){
   if(in>>extra)return error("BAD_REQUEST");
   if(cmd=="WEB_ROUTES")return webRoutes(sid);
   return "{\"ok\":true,\"devices\":"+devices()+",\"resources\":"+b60Resources()+",\"ingressTcpBytes\":"+std::to_string(ingressTcpBytes)+",\"deliveryEvents\":"+stats.eventsJson()+"}";
  }
  Bytes b;if(!(in>>target>>raw)||(in>>extra)||!validId(target)||!b50::decodeHex(raw,b))return error("BAD_PAYLOAD");
  auto* d=targetProfile(target);if(!d)return error("TARGET_STALE_OR_UNVERIFIED");
  if(health.at(d->device_id).reportedId==sid)return error("SOURCE_IS_DESTINATION");
  std::string pending;auto r=create(owner,ch,b50::hex(b),&pending);if(pending.empty())return r;
  r=select(pending,target);
  if(r.find("\"pendingId\":")==std::string::npos){r.pop_back();r+=",\"pendingId\":\""+pending+"\"}";}
  return r;
 }
 std::string handle(const std::string& line,bool local,const std::string& token,const std::string& owner,const std::string& ch){refreshNetwork();syncConflicts();std::istringstream in(line);std::string key,cmd,id,extra;if(local&&(!(in>>key)||key!=token))return error("UNAUTHORIZED");if(!(in>>cmd))return error("BAD_REQUEST");collectExpired();if(cmd=="WEB_ROUTES"||cmd=="WEB_DEBUG"||cmd=="WEB_SEND")return webCommand(cmd,in,local,owner,ch);if(cmd=="SUBMIT"){Bytes b;if(!(in>>id)||(in>>extra)||!b50::decodeHex(id,b))return error("BAD_PAYLOAD");return create(owner,ch,b50::hex(b));}if(cmd=="DIRECT"){if(!local)return error("READ_ONLY_REMOTE");std::string raw;Bytes b;if(!(in>>id>>raw)||(in>>extra)||!b50::decodeHex(raw,b))return error("BAD_PAYLOAD");auto* d=targetProfile(id);if(!d||!verifyTarget(*d,id))return error("TARGET_STALE_OR_UNVERIFIED");last=deliver(*d,b,id);return last;}
 if(cmd=="FILES"||cmd=="CHECK_FILE"||cmd=="DELETE_FILE"){
  if(!local)return error("READ_ONLY_REMOTE");if(cmd=="FILES"){if(in>>extra)return error("BAD_REQUEST");return b65::store().list();}
  if(!(in>>id)||!validId(id))return error("BAD_REQUEST");if(cmd=="DELETE_FILE"){if(in>>extra)return error("BAD_REQUEST");return b65::store().remove(id);}
  std::string target;if(!(in>>target)||(in>>extra)||!validId(target))return error("BAD_REQUEST");b65::Entry f;if(!b65::store().get(id,f))return error("FILE_NOT_FOUND");auto r=capacityCheck(target,f.size);r.pop_back();r+=",\"file\":"+f.json()+"}";b65::store().publish(id,r);return r;
 }
 if(cmd=="CAPACITY"||cmd=="CHECK_CAPACITY"){
  if(!local)return error("READ_ONLY_REMOTE");std::string raw;uint64_t bytes=0;
  if(!(in>>id)||!validId(id))return error("BAD_REQUEST");
  if(cmd=="CHECK_CAPACITY"){if(!(in>>raw)||raw.empty()||raw.size()>10||!std::all_of(raw.begin(),raw.end(),[](char c){return c>='0'&&c<='9';}))return error("BAD_SIZE");for(char c:raw)bytes=bytes*10+unsigned(c-'0');if(!bytes||bytes>UINT32_MAX)return error("BAD_SIZE");}
  if(in>>extra)return error("BAD_REQUEST");return capacityCheck(id,bytes);
 }
 if(cmd=="SELECT"){if(!local)return error("READ_ONLY_REMOTE");std::string target;if(!(in>>id>>target)||(in>>extra)||!validId(id)||!validId(target))return error("BAD_REQUEST");return select(id,target);}
 bool has=bool(in>>id);if((has&&!validId(id))||(in>>extra))return error("BAD_REQUEST");if(cmd=="STATUS"&&has){for(auto& d:done)if(d.id==id&&(local||(d.owner==owner&&d.channel==ch)))return d.value;PendingRequest q;if(queue.lookup(id,q)==PendingLookup::FOUND&&(local||(q.owner_ip==owner&&q.source_channel==ch)))return "{\"ok\":true,\"code\":\"WAITING_FOR_DESTINATION\"}";return error("NOT_FOUND_OR_EXPIRED");}if(!local)return error("READ_ONLY_REMOTE");
 if(!has){if(cmd=="RESOURCES")return b63::monitor().json();if(cmd=="SNAPSHOT"){auto s=m.snapshotJson();s.pop_back();std::string ds="[";for(auto it=done.rbegin();it!=done.rend();++it){if(ds.size()>1)ds+=',';ds+=it->value;}auto pendingCount=queue.size();collectExpired();return s+",\"resourcesB60\":"+b60Resources()+",\"ingressPayloadB60\":{\"udpBytes\":"+std::to_string(ingressUdpBytes)+",\"tcpBytes\":"+std::to_string(ingressTcpBytes)+",\"hmiBytes\":"+std::to_string(ingressHmiBytes)+"},\"statistics\":"+stats.json(pendingCount)+",\"deliveryEvents\":"+stats.eventsJson()+",\"devices\":"+devices()+",\"healthEvents\":"+healthJson()+",\"network\":"+networkJson()+",\"pendingTtlMs\":"+std::to_string(queue.ttlMs())+",\"queueCapacity\":"+std::to_string(queue.capacity())+",\"lastRead\":"+last+",\"deliveries\":"+ds+"]}";}if(cmd=="QUEUE")return queueJson();if(cmd=="EVENTS")return events(m);if(cmd=="PROFILES")return "{\"devices\":"+devices()+"}";return error("BAD_REQUEST");}
 if(cmd=="CANCEL"){PendingRequest q;if(queue.lookup(id,q)!=PendingLookup::FOUND)return error("NOT_FOUND_OR_EXPIRED");queue.erase(id);++stats.canceled;stats.event(id,"CANCELED","",q.source_channel,q.payload_hex);stats.previousTarget.erase(id);return remember(q,"{\"ok\":true,\"code\":\"CANCELED\"}");}

 for(auto& d:registry.list())if(d.channel_id==id||d.device_id==id||health[d.device_id].target==id){if(cmd=="TEST"||cmd=="READ"||cmd=="PROBE")return probe(d)&&readInfo(d,true)&&ready(health[d.device_id])?"{\"ok\":true,\"code\":\"READY\"}":error("NOT_READY");if(cmd=="CLOSE"||cmd=="DISABLE"){managed[d.channel_id]=false;state(d,"DISABLED");return result(cmd=="CLOSE"?m.close(d.channel_id):m.enable(d.channel_id,false));}if(cmd=="OPEN"||cmd=="ENABLE"||cmd=="RECOVER"){managed[d.channel_id]=true;m.enable(d.channel_id,true);return probe(d)&&readInfo(d,true)&&ready(health[d.device_id])?"{\"ok\":true,\"code\":\"READY\"}":error("NOT_READY");}}
 return error("BAD_COMMAND");}
};

static int listener(const char* ip,int p,bool udp){int fd=socket(AF_INET,udp?SOCK_DGRAM:SOCK_STREAM,0);
 if(fd<0)return -1;int one=1;setsockopt(fd,SOL_SOCKET,SO_REUSEADDR,&one,sizeof(one));sockaddr_in a{};a.sin_family=AF_INET;a.sin_port=htons(uint16_t(p));
 if(inet_pton(AF_INET,ip,&a.sin_addr)!=1||bind(fd,reinterpret_cast<sockaddr*>(&a),sizeof(a))||(!udp&&listen(fd,8))){perror("[B57.6 BIND]");close(fd);return -1;}return fd;}

int main(int argc,char** argv){if(argc!=7){fprintf(stderr,"Usage: esp32_gateway TOKEN BIND_IP PEER_IP|auto UART_PATH I2C_PATH[@0x08,0x09,0x0A] SPI_PATH\n");return 2;}std::string token=argv[1];if(token.size()<16||token.size()>64)return 2;const char* bindIp=argv[2];int p[]={50050,50051};std::string i2cPath;std::vector<uint16_t> addresses;
 if(!b572::parseI2c(argv[5],i2cPath,addresses)){fprintf(stderr,"Invalid I2C allowlist\n");return 2;}
 in_addr peer{};if(std::string(argv[3])!="auto"&&inet_pton(AF_INET,argv[3],&peer)!=1){fprintf(stderr,"Invalid peer IP\n");return 2;}
 Gateway g(argv[3],argv[4],i2cPath,argv[6],bindIp,addresses);
int h=listener("127.0.0.1",p[0],false),t=listener(bindIp,p[1],false),u=listener(bindIp,p[1],true);
 int fileListener=listener(bindIp,50052,false);
 if(h<0||t<0||u<0||fileListener<0){for(int fd:{h,t,u,fileListener})if(fd>=0)close(fd);return 1;}b63::monitor();b65::store();std::thread([fileListener,token]{b65::store().run(fileListener,token);}).detach();printf("[ESP32 GATEWAY B65.3 READY] FILE_TCP=50052 HMI=127.0.0.1:%d TCP/UDP=%s:%d CAN=LOCKED\n",p[0],bindIp,p[1]);fflush(stdout);pollfd fds[]={{h,POLLIN,0},{t,POLLIN,0},{u,POLLIN,0}};for(;;){int n=poll(fds,3,100);
 if(n<0){if(errno==EINTR)continue;break;}if(n==0){g.tick();continue;}for(int i=0;i<3;++i){if(!(fds[i].revents&POLLIN))continue;sockaddr_in a{};socklen_t len=sizeof(a);char ip[INET_ADDRSTRLEN]{};
 if(i==2){char buf[257];auto k=recvfrom(u,buf,sizeof(buf),0,reinterpret_cast<sockaddr*>(&a),&len);
 if(k<=0)continue;inet_ntop(AF_INET,&a.sin_addr,ip,sizeof(ip));std::string line(buf,static_cast<size_t>(k));std::string r=error("BAD_REQUEST");
 if(line.size()<=256&&line.back()=='\n'){line.pop_back();
 if(line.find_first_of("\r\n") == std::string::npos&&line.find('\0')==std::string::npos)r=g.handle(line,false,token,ip,"UDP");}r+='\n';sendto(u,r.data(),r.size(),0,reinterpret_cast<sockaddr*>(&a),len);}else{int c=accept(fds[i].fd,reinterpret_cast<sockaddr*>(&a),&len);
 if(c<0)continue;inet_ntop(AF_INET,&a.sin_addr,ip,sizeof(ip));timeval tv{2,0};setsockopt(c,SOL_SOCKET,SO_SNDTIMEO,&tv,sizeof(tv));std::string line;reply(c,readLine(c,line)?g.handle(line,i==0,token,ip,i==0?"HMI":"TCP"):error("BAD_REQUEST"));close(c);}}g.tick();}for(int fd:{h,t,u})close(fd);return 1;}
