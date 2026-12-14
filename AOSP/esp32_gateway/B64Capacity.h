#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>
namespace b64 {
constexpr uint8_t QUERY=0x03, REPLY=0x83, MAGIC=0x5A;
constexpr size_t SIZE=34, CHUNKS=SIZE/2;
struct Sample {uint32_t heap=0,largest=0,ota=0,flash=0;bool otaKnown=false;};
using Provider=Sample(*)();
inline Provider& provider(){static Provider p=nullptr;return p;}
inline void put32(uint8_t* p,uint32_t v){for(int i=3;i>=0;--i){p[i]=uint8_t(v);v>>=8;}}
inline uint32_t get32(const uint8_t* p){return (uint32_t(p[0])<<24)|(uint32_t(p[1])<<16)|(uint32_t(p[2])<<8)|p[3];}
inline uint16_t crc(const uint8_t* p,size_t n){uint16_t c=0xffff;while(n--){c^=*p++;for(int i=0;i<8;++i)c=(c&1)?(c>>1)^0xa001:c>>1;}return c;}
inline void encode(uint8_t* p,const Sample& s,uint8_t cap,const char* id){memset(p,0,SIZE);p[0]=1;p[1]=cap;p[2]=s.otaKnown?1:0;for(size_t i=0;i<12&&id[i];++i)p[4+i]=id[i];put32(p+16,s.heap);put32(p+20,s.largest);put32(p+24,s.otaKnown?s.ota:0);put32(p+28,s.flash);auto c=crc(p,SIZE-2);p[32]=uint8_t(c>>8);p[33]=uint8_t(c);}
inline bool decode(const uint8_t* p,size_t n,uint8_t cap,const char* id,Sample& s){if(n!=SIZE||p[0]!=1||p[1]!=cap||p[2]>1||p[3]||crc(p,32)!=(uint16_t(p[32])<<8|p[33]))return false;uint8_t expected[12]{};for(size_t i=0;i<12&&id[i];++i)expected[i]=id[i];if(memcmp(p+4,expected,12))return false;Sample v;v.otaKnown=p[2]==1;v.heap=get32(p+16);v.largest=get32(p+20);v.ota=get32(p+24);v.flash=get32(p+28);if(!v.flash||v.largest>v.heap||v.ota>v.flash||v.otaKnown!=(v.ota>0))return false;s=v;return true;}
// Size-only preflight. Neither space reservation nor image validation.
inline const char* decision(const Sample& s,uint64_t bytes){if(!bytes)return "BAD_SIZE";if(!s.otaKnown)return "OTA_SLOT_UNAVAILABLE";return bytes<=s.ota?"SIZE_FITS":"FILE_TOO_LARGE";}
struct Reader {
 uint8_t buf[SIZE]{},seq=0,next=0;bool active=false;
 void clear(){active=false;next=0;}
 bool process(const uint8_t* q,uint8_t* r,uint8_t cap,const char* id){if(q[0]!=QUERY||q[3]!=MAGIC||q[2]>=CHUNKS||!provider())return false;
  if(q[2]==0){encode(buf,provider()(),cap,id);seq=q[1];next=0;active=true;}
  if(!active||seq!=q[1]||next!=q[2]){clear();return false;}
  r[0]=REPLY;r[1]=seq;r[2]=buf[2*next];r[3]=buf[2*next+1];if(++next==CHUNKS)clear();return true;
 }
};
}
