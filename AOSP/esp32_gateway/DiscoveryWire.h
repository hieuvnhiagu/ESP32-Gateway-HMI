#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>
namespace discoverywire {
constexpr uint16_t PORT=5002;
constexpr size_t SIZE=14, NONCE=8;
constexpr uint8_t REQUEST=1, OFFER=2;
inline uint16_t crc(const uint8_t* p,size_t n){uint16_t c=0xffff;while(n--){c^=*p++;for(int i=0;i<8;++i)c=(c&1)?(c>>1)^0xa001:c>>1;}return c;}
inline void make(uint8_t* b,uint8_t kind,const uint8_t* nonce){b[0]='G';b[1]='D';b[2]=1;b[3]=kind;memcpy(b+4,nonce,NONCE);auto c=crc(b,12);b[12]=uint8_t(c>>8);b[13]=uint8_t(c);}
inline bool valid(const uint8_t* b,size_t n,uint8_t kind){return n==SIZE&&b[0]=='G'&&b[1]=='D'&&b[2]==1&&b[3]==kind&&crc(b,12)==(uint16_t(b[12])<<8|b[13]);}
// Offers advertise only reachability. A fresh ESP4 descriptor is required on each data channel.
}
