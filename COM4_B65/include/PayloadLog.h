#pragma once
#include <stddef.h>
#include <stdint.h>

// Render UTF-8 for a human-readable serial log without emitting terminal controls.
// The original bytes are not changed. Caller supplies 4*n+1 bytes (worst case).
namespace payloadlog {
inline bool safeCodepoint(uint32_t cp) {
    return cp >= 0xA0 && cp != 0xAD && cp != 0x061C &&
           !(cp >= 0x200B && cp <= 0x200F) &&
           !(cp >= 0x2028 && cp <= 0x202E) &&
           !(cp >= 0x2060 && cp <= 0x206F) && cp != 0xFEFF;
}
inline size_t safeUtf8(const uint8_t* p, size_t n) {
    if (!n) return 0;
    const uint8_t b = p[0];
    size_t k;
    uint32_t cp, min;
    if (b >= 0xC2 && b <= 0xDF) { k=2; cp=b&0x1F; min=0x80; }
    else if (b >= 0xE0 && b <= 0xEF) { k=3; cp=b&0x0F; min=0x800; }
    else if (b >= 0xF0 && b <= 0xF4) { k=4; cp=b&0x07; min=0x10000; }
    else return 0;
    if (k>n) return 0;
    for (size_t i=1;i<k;++i) {
        if ((p[i]&0xC0)!=0x80) return 0;
        cp=(cp<<6)|(p[i]&0x3F);
    }
    if (cp<min || cp>0x10FFFF || (cp>=0xD800 && cp<=0xDFFF) || !safeCodepoint(cp)) return 0;
    return k;
}
inline void formatText(const uint8_t* p, size_t n, char* out) {
    static const char digits[]="0123456789ABCDEF";
    size_t j=0;
    for (size_t i=0;i<n;) {
        const uint8_t b=p[i];
        if (b>=0x20 && b<=0x7E) {
            if (b=='\\' || b=='"') out[j++]='\\';
            out[j++]=static_cast<char>(b); ++i;
        } else {
            const size_t k=safeUtf8(p+i,n-i);
            if (k) {
                for(size_t t=0;t<k;++t) out[j++]=static_cast<char>(p[i++]);
            } else {
                out[j++]='\\'; out[j++]='x';
                out[j++]=digits[b>>4]; out[j++]=digits[b&15]; ++i;
            }
        }
    }
    out[j]='\0';
}
}
