#include <Arduino.h>
#include <WiFi.h>
#include <WiFiUdp.h>
#include <esp_system.h>
#if __has_include(<esp_random.h>)
#include <esp_random.h>
#endif
#include "B59Upstream.h"
#include "B59Wire.h"
#include "B60Metrics.h"
namespace {
WiFiUDP upstream;
IPAddress peer,localAtSend;
bool waiting=false;
unsigned long startedAt=0;
char command[64]{};
size_t used=0;
bool overflow=false;
void finish(){upstream.stop();waiting=false;}
void submit(const char* ipText){
    if(waiting){Serial.println("[B59] BUSY: previous request awaiting response");return;}
    if(WiFi.status()!=WL_CONNECTED){Serial.println("[B59] WIFI_NOT_CONNECTED");return;}
    IPAddress ip;
    if(!ip.fromString(ipText)||ip==IPAddress(0,0,0,0)||ip==WiFi.localIP()||ip[0]>=224||ip[0]==127){Serial.println("[B59] INVALID_GATEWAY_IP");return;}
    // New socket with OS-assigned ephemeral local port. No use of 5001/5002.
    if(!upstream.begin(0)){Serial.println("[B59] SOCKET_OPEN_FAILED");return;}
    char text[13],hex[25],line[40];b59::payload(esp_random(),text,hex);
    const int n=snprintf(line,sizeof line,"SUBMIT %s\n",hex);
    if(n<=0||size_t(n)>=sizeof line||!upstream.beginPacket(ip,b59::PORT)){finish();Serial.println("[B59] SEND_NOT_STARTED");return;}
    if(upstream.write(reinterpret_cast<const uint8_t*>(line),size_t(n))!=size_t(n)){finish();Serial.println("[B59] SEND_NOT_STARTED");return;}
    if(upstream.endPacket()!=1){b60Unknown();finish();Serial.println("[B59] SEND_OUTCOME_UNKNOWN; inspect queue; do not blindly resend");return;}
    peer=ip;localAtSend=WiFi.localIP();startedAt=millis();waiting=true;b60Submit(strlen(text));
    Serial.printf("[B59] TX UDP target=%s:%u payload=%s hex=%s\n",ipText,unsigned(b59::PORT),text,hex);
}
void serviceReply(){
    if(!waiting)return;
    if(WiFi.status()!=WL_CONNECTED||WiFi.localIP()!=localAtSend){b60Unknown();finish();Serial.println("[B59] WIFI_CHANGED_OUTCOME_UNKNOWN; inspect queue");return;}
    for(unsigned i=0;i<4;++i){
        int n=upstream.parsePacket();if(n<=0)break;
        bool source=upstream.remoteIP()==peer && upstream.remotePort()==b59::PORT;
        char buf[256]{};
        if(!source||n>=int(sizeof buf)||upstream.read(reinterpret_cast<uint8_t*>(buf),size_t(n))!=n){while(upstream.available())upstream.read();continue;}
        char id[40]{};
        if(b59::pendingId(buf,size_t(n),id)){b60Queued(12,millis()-startedAt);Serial.printf("[B59] PI4_QUEUE_ACCEPTED id=%s elapsed_ms=%lu\n",id,millis()-startedAt);finish();return;}
        // A reply from the expected socket is not an application ACK. Treat non-success as unconfirmed.
        b60Unknown();Serial.printf("[B59] PI4_REPLY_NOT_ACCEPTED: %s\n",buf);finish();return;
    }
    if(millis()-startedAt>=b59::TIMEOUT_MS){b60Unknown();finish();Serial.println("[B59] TIMEOUT_OUTCOME_UNKNOWN; inspect queue before retry");}
}
}
void serviceB59(){
    serviceReply();
    // Bounded serial parsing; no blocking readStringUntil and no automatic sends.
    for(unsigned i=0;i<32 && Serial.available();++i){
        int c=Serial.read();if(c<0)break;
        if(c=='\r'||c=='\n'){
            if(overflow)Serial.println("[B59] COMMAND_TOO_LONG");
            else if(used){command[used]=0;if(!strncmp(command,"B59 ",4))submit(command+4);else Serial.println("[B59] Usage: B59 <Pi4 IPv4>");}
            used=0;overflow=false;
        }else if(!overflow){if(used+1<sizeof command)command[used++]=char(c);else overflow=true;}
    }
}
