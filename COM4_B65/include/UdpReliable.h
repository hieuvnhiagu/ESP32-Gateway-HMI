#pragma once
#include "EspProtocol.h"
namespace udpr {
// UDP-only envelope. Network byte order. ESP4 payload and CRC unchanged.
constexpr size_t SIZE=24, FRAME_AT=20;
constexpr uint8_t REQUEST=1, QUERY=2, RESPONSE=3, MISS=4, PREPARED=5;
inline uint32_t get32(const uint8_t* p){return (uint32_t(p[0])<<24)|(uint32_t(p[1])<<16)|(uint32_t(p[2])<<8)|p[3];}
inline void put32(uint8_t* p,uint32_t x){for(int i=3;i>=0;--i){p[i]=uint8_t(x);x>>=8;}}
inline bool valid(const uint8_t* p,size_t n){return n==SIZE&&p[0]==0x45&&p[1]==0x55&&p[2]==2;}
inline void make(uint8_t* p,uint8_t type,const uint8_t* session,uint32_t request,uint32_t txn,const uint8_t* frame){p[0]=0x45;p[1]=0x55;p[2]=2;p[3]=type;memcpy(p+4,session,8);put32(p+12,request);put32(p+16,txn);memcpy(p+20,frame,4);}
inline bool sameId(const uint8_t* a,const uint8_t* b){return memcmp(a+4,b+4,16)==0;}
struct Receiver {
 static constexpr size_t CACHE=64, COMMIT_CACHE=64, RETIRED=8;
 struct Entry{bool used=false;uint8_t request[SIZE]{}, response[SIZE]{};};
 Entry cache[CACHE]{}, commits[COMMIT_CACHE]{};size_t cursor=0, commitCursor=0;
 uint8_t session[8]{}, retired[RETIRED][8]{};size_t retiredCount=0, retiredNext=0;
 bool initialized=false;uint32_t high=0, activeTxn=0;espwire::Endpoint endpoint;
 Receiver(){endpoint.activeCap=espwire::CAP_UDP;}
 // Called from one UDP task. State survives Wi-Fi reconnect, but not ESP32 reboot.
 template<class Sink> bool process(const uint8_t* q,size_t n,uint8_t* r,Sink sink){
  if(!valid(q,n)||(q[3]!=REQUEST&&q[3]!=QUERY))return false;
  const auto* f=q+FRAME_AT;uint32_t id=get32(q+12), txn=get32(q+16);
  if(!id)return false;
  auto miss=[&](){memcpy(r,q,SIZE);r[3]=MISS;return true;};
  // Separate COMMIT history from frame cache. Exact request identity and CRC.
  for(const auto& e:commits)if(e.used&&sameId(e.request,q)){
   if(memcmp(e.request+FRAME_AT,f,4)!=0)return miss();
   memcpy(r,e.response,SIZE);return true;
  }
  for(const auto& e:cache)if(e.used&&sameId(e.request,q)){
   if(memcmp(e.request+FRAME_AT,f,4)!=0)return miss();
   if(q[3]==QUERY&&f[0]!=espwire::COMMIT)return miss();
   memcpy(r,e.response,SIZE);return true;
  }
  if(q[3]==QUERY){
   // Read-only proof that the exact live transaction has all data and valid CRC,
   // and that this COMMIT request has not been processed. A MISS is NOT proof.
   if(f[0]!=espwire::COMMIT||!initialized||memcmp(session,q+4,8)!=0||
      !txn||txn!=activeTxn||id<=high||!endpoint.active||f[1]!=endpoint.id||
      !endpoint.len||endpoint.len>espwire::MAX)return miss();
   const unsigned mask=(1u<<((endpoint.len+1)/2))-1;
   const uint16_t crc=espwire::crc(endpoint.data,endpoint.len);
   if(endpoint.mask!=mask||f[2]!=(crc>>8)||f[3]!=(crc&255))return miss();
   memcpy(r,q,SIZE);r[3]=PREPARED;return true;
  }
  if(!initialized||memcmp(session,q+4,8)!=0){
   if(f[0]!=espwire::PROBE||txn!=0||f[2]!=0xA5||f[3]!=0x5A)return miss();
   for(size_t i=0;i<retiredCount;i++)if(memcmp(retired[i],q+4,8)==0)return miss();
   if(initialized){memcpy(retired[retiredNext],session,8);retiredNext=(retiredNext+1)%RETIRED;if(retiredCount<RETIRED)++retiredCount;}
   memcpy(session,q+4,8);initialized=true;high=0;activeTxn=0;endpoint=espwire::Endpoint{};endpoint.activeCap=espwire::CAP_UDP;
   // Keep recent cached COMMITs across session changes until bounded cache eviction.
  }
  if(id<=high)return miss(); // never re-execute an older/evicted request in this session
  high=id;
  uint8_t reply[4]={espwire::ERROR,f[1],f[0],0};
  if(f[0]==espwire::PROBE||f[0]==espwire::GET_DEVICE_INFO||espwire::isBind(f[0])){if(txn==0){if(f[0]==espwire::PROBE||f[0]==espwire::BIND_ID)activeTxn=0;endpoint.process(f,reply,sink);}}
  else if(f[0]==espwire::BEGIN){if(txn==id){endpoint.process(f,reply,sink);if(reply[0]==0x90)activeTxn=txn;}}
  else if(txn&&txn==activeTxn){endpoint.process(f,reply,sink);if(f[0]==espwire::COMMIT&&reply[0]==0xB0)activeTxn=0;}
  make(r,RESPONSE,q+4,id,txn,reply);
  auto& e=cache[cursor++%CACHE];e.used=true;memcpy(e.request,q,SIZE);memcpy(e.response,r,SIZE);
  if(f[0]==espwire::COMMIT&&reply[0]==0xB0){auto& c=commits[commitCursor++%COMMIT_CACHE];c=e;}
  return true;
 }
};
}
