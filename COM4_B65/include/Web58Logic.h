#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace web58 {
constexpr size_t KEY_BYTES = 16;
constexpr size_t KEY_CHARS = KEY_BYTES * 2;
constexpr size_t AUTH_CHARS = 7 + KEY_CHARS;
inline void hex(const uint8_t* data, size_t n, char* out) {
    const char digits[] = "0123456789ABCDEF";
    for(size_t i=0;i<n;++i) { out[2*i]=digits[data[i]>>4]; out[2*i+1]=digits[data[i]&15]; }
    out[2*n]='\0';
}
// Compare full header; no early exit based on matching secret prefix.
inline bool authorized(const char* header, size_t len, const char* key) {
    if (!header || !key || len != AUTH_CHARS || strlen(key) != KEY_CHARS) return false;
    const char prefix[]="Bearer ";
    unsigned diff=0;
    for(size_t i=0;i<7;++i) diff |= static_cast<unsigned char>(header[i]) ^ static_cast<unsigned char>(prefix[i]);
    for(size_t i=0;i<KEY_CHARS;++i) diff |= static_cast<unsigned char>(header[i+7]) ^ static_cast<unsigned char>(key[i]);
    return diff==0;
}
}
