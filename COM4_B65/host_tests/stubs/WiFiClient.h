#pragma once
#include "WiFi.h"
extern std::string stubTcpReply,stubTcpSent;
extern bool stubTcpConnect;
struct WiFiClient{size_t pos=0;void setTimeout(unsigned){} bool connect(IPAddress,int,int){stubTcpSent.clear();return stubTcpConnect;} size_t write(const uint8_t* p,size_t n){stubTcpSent.append((const char*)p,n);return n;} int available(){return int(stubTcpReply.size()-pos);} int read(){return pos<stubTcpReply.size()?(unsigned char)stubTcpReply[pos++]:-1;} bool connected(){return pos<stubTcpReply.size();} void stop(){} };
