#pragma once
#include <cstdint>
#include <cstddef>
#include <cstring>
// Application payload only, never count discovery/ACK frames as application bytes.
namespace b60 {
struct Rx { uint64_t bytes=0,messages=0; };
struct Metrics {
    Rx rx[4]{}; // UART, I2C, SPI, WIFI
    uint64_t udpSubmittedBytes=0,udpSubmitted=0,udpQueuedBytes=0,udpQueued=0,udpUnconfirmed=0;
    long long lastQueueMs=-1;
    void receive(const char* channel,size_t n){
        const char* names[]={"UART","I2C","SPI","WIFI"};
        for(int i=0;i<4;i++)if(!strcmp(channel,names[i])){rx[i].bytes+=n;++rx[i].messages;return;}
    }
    void submitted(size_t n){udpSubmittedBytes+=n;++udpSubmitted;}
    void queued(size_t n,unsigned long ms){udpQueuedBytes+=n;++udpQueued;lastQueueMs=ms;}
};
}
extern b60::Metrics b60Metrics; // protected by existing inboxLock
void b60Submit(size_t n);
void b60Queued(size_t n,unsigned long ms);
void b60Unknown();
