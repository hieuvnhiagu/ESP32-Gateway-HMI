#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>
namespace espwire {
constexpr size_t FRAME=4, MAX=16;
constexpr uint8_t PROBE=1, GET_DEVICE_INFO=2, BEGIN=0x10, DATA=0x20, COMMIT=0x30, ERROR=0xEE, BIND_ID=0x40;
constexpr uint8_t ID_PARTS=6;
inline bool isBind(uint8_t op){return op>=BIND_ID&&op<BIND_ID+ID_PARTS;}
inline uint16_t crc(const uint8_t* p,size_t n){uint16_t c=0xffff;while(n--){c^=*p++;for(int i=0;i<8;i++)c=(c&1)?(c>>1)^0xa001:c>>1;}return c;}
// Fixed 40-byte read-only descriptor, two bytes per request.
// Layout: schema, supported mask, firmware major/minor/patch, active transport, reserved,
// ID length, name length, ID[12], name[17], CRC16 (BE). All padding is zero.
constexpr size_t INFO_SIZE=40, INFO_CHUNKS=INFO_SIZE/2;
constexpr uint8_t CAP_UART=1, CAP_I2C=2, CAP_SPI=4, CAP_TCP=8, CAP_UDP=16;
// B57.3 schema 3 (identity-guarded BEGIN): active transport in byte 5, reserved byte 6.
// The probe reply carries the descriptor CRC, not a board-specific magic ID.
struct Identity {char id[13]="LAB_DEVICE";char name[18]="Generic-device";uint8_t caps=31,major=1,minor=7,patch=0;};
inline Identity& identity(){static Identity i;return i;}
inline void makeDeviceInfo(uint8_t* out,uint8_t activeCap){
 memset(out,0,INFO_SIZE);const auto& i=identity();
 out[0]=3;out[1]=i.caps;out[2]=i.major;out[3]=i.minor;out[4]=i.patch;out[5]=activeCap;
 while(out[7]<12&&i.id[out[7]])++out[7];while(out[8]<17&&i.name[out[8]])++out[8];memcpy(out+9,i.id,out[7]);memcpy(out+21,i.name,out[8]);
 uint16_t c=crc(out,INFO_SIZE-2);out[38]=uint8_t(c>>8);out[39]=uint8_t(c);
}
inline bool safeInfoText(const uint8_t* p,size_t len,size_t capacity){
 if(!len||len>capacity)return false;
 for(size_t i=0;i<len;i++){uint8_t c=p[i];if(!((c>='A'&&c<='Z')||(c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='_'||c=='-'||c=='.'))return false;}
 for(size_t i=len;i<capacity;i++)if(p[i])return false;
 return true;
}
inline bool validDeviceInfo(const uint8_t* p,size_t n,uint8_t requiredCap){
 if(n!=INFO_SIZE||p[0]!=3||(p[1]&~0x1f)||!(p[1]&requiredCap)||p[5]!=requiredCap||p[6]!=0)return false;
 if(!safeInfoText(p+9,p[7],12)||!safeInfoText(p+21,p[8],17))return false;
 return crc(p,38)==uint16_t((uint16_t(p[38])<<8)|p[39]);
}
struct Endpoint {
 uint8_t activeCap=CAP_UART; uint8_t id=0,len=0, mask=0, data[MAX]{}; bool active=false;
 uint8_t guardSeq=0, guardParts=0;
 void clearTransaction(){active=false;guardParts=0;mask=0;}
 // Handler called once at successful commit. It must accept/store before returning true.
 template<class Sink> void process(const uint8_t* q,uint8_t* r,Sink sink){
  r[0]=ERROR;r[1]=q[1];r[2]=q[0];r[3]=0;
  if(q[0]==PROBE && q[2]==0xA5 && q[3]==0x5A){clearTransaction();r[0]=0x81;uint8_t info[INFO_SIZE];makeDeviceInfo(info,activeCap);r[2]=info[38];r[3]=info[39];return;}
  if(q[0]==GET_DEVICE_INFO && q[2]<INFO_CHUNKS && q[3]==0x5A){uint8_t info[INFO_SIZE];makeDeviceInfo(info,activeCap);r[0]=0x82;r[2]=info[2*q[2]];r[3]=info[2*q[2]+1];return;}
  if(isBind(q[0])){
   const unsigned part=q[0]-BIND_ID;
   if(part==0){clearTransaction();guardSeq=q[1];}
   if(part!=guardParts||q[1]!=guardSeq){clearTransaction();return;}
   uint8_t expected[12]{};const auto& ident=identity();size_t n=0;while(n<12&&ident.id[n])++n;memcpy(expected,ident.id,n);
   if(q[2]!=expected[2*part]||q[3]!=expected[2*part+1]){clearTransaction();return;}
   ++guardParts;
  }
  else if(q[0]==BEGIN){
   const bool bound=guardParts==ID_PARTS&&guardSeq==q[1];clearTransaction();
   if(!bound||q[2]==0||q[2]>MAX||q[3]!=0)return;
   id=q[1];len=q[2];mask=0;active=true;memset(data,0,MAX);
  }
  else if(active && q[1]==id && q[0]>=DATA && q[0]<DATA+8){unsigned i=2*(q[0]-DATA);if(i>=len || (i+1==len && q[3]!=0))return;data[i]=q[2];if(i+1<len)data[i+1]=q[3];mask|=1u<<(i/2);}
  else if(active && q[1]==id && q[0]==COMMIT){unsigned expected=(1u<<((len+1)/2))-1;uint16_t c=crc(data,len);if(mask!=expected || q[2]!=(c>>8) || q[3]!=(c&255))return;active=false;if(!sink(data,len))return;}
  else return;
  memcpy(r,q,FRAME);r[0]|=0x80;
 }
};
}
