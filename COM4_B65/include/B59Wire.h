#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <cstdio>
namespace b59 {
constexpr uint16_t PORT=50051;
constexpr unsigned TIMEOUT_MS=15000;
// One application payload per explicitly triggered lab request. 12 ASCII bytes.
inline void payload(uint32_t tag,char (&text)[13],char (&hex)[25]) {
    snprintf(text,sizeof text,"B59_%08lX",static_cast<unsigned long>(tag));
    constexpr char digits[]="0123456789ABCDEF";
    for(size_t i=0;i<12;++i){auto c=static_cast<uint8_t>(text[i]);hex[2*i]=digits[c>>4];hex[2*i+1]=digits[c&15];}
    hex[24]=0;
}
// Exact response emitted by existing Gateway::create(). No success on malformed JSON.
inline bool pendingId(const char* p,size_t n,char (&id)[40]) {
    constexpr char prefix[]="{\"ok\":true,\"code\":\"WAITING_FOR_DESTINATION\",\"id\":\"";
    constexpr char key[]="pending-";
    const size_t a=sizeof(prefix)-1,k=sizeof(key)-1;
    if(n && p[n-1]=='\n') --n;
    if(n<a+k+6+2 || memcmp(p,prefix,a) || memcmp(p+a,key,k) || p[n-2]!='\"' || p[n-1]!='}')return false;
    const size_t len=n-a-2;
    if(len>=sizeof id)return false;
    for(size_t i=k;i<len;++i)if(p[a+i]<'0'||p[a+i]>'9')return false;
    memcpy(id,p+a,len);id[len]=0;return true;
}
}
