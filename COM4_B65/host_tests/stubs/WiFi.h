#pragma once
#include "Arduino.h"
struct IPAddress{uint32_t v;IPAddress():v(0){} IPAddress(int a,int b,int c,int d):v((uint32_t(a)<<24)|(uint32_t(b)<<16)|(uint32_t(c)<<8)|uint32_t(d)){} bool operator!=(const IPAddress& other)const{return v!=other.v;} bool operator==(const IPAddress& other)const{return v==other.v;} unsigned operator[](int n)const{return (v>>(24-8*n))&255;} bool fromString(const char* s){unsigned a,b,c,d;char extra;if(sscanf(s,"%u.%u.%u.%u%c",&a,&b,&c,&d,&extra)!=4||a>255||b>255||c>255||d>255)return false;v=(a<<24)|(b<<16)|(c<<8)|d;return true;} String toString()const{char b[16];snprintf(b,sizeof b,"%u.%u.%u.%u",v>>24,(v>>16)&255,(v>>8)&255,v&255);return b;}};
constexpr int WL_CONNECTED=3;
struct StubWiFi{IPAddress localIP(){return IPAddress(192,168,225,222);} int status(){return WL_CONNECTED;} long RSSI(){return -52;}};
static StubWiFi WiFi;
