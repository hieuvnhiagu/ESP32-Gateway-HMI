
#include <Arduino.h>
#include <WiFi.h>
#include "EspProtocol.h"
#include "Web58.h"
#include "B59Upstream.h"
#include "B60Metrics.h"
using namespace espwire;

// ==================================================
// CONFIGURATION
// ==================================================

SemaphoreHandle_t inboxLock;

b60::Metrics b60Metrics;
// Called only by main loop after upstream send/reply, not from interrupt context.
void b60Submit(size_t n){if(xSemaphoreTake(inboxLock,portMAX_DELAY)==pdTRUE){b60Metrics.submitted(n);xSemaphoreGive(inboxLock);}}
void b60Queued(size_t n,unsigned long ms){if(xSemaphoreTake(inboxLock,portMAX_DELAY)==pdTRUE){b60Metrics.queued(n,ms);xSemaphoreGive(inboxLock);}}
void b60Unknown(){if(xSemaphoreTake(inboxLock,portMAX_DELAY)==pdTRUE){++b60Metrics.udpUnconfirmed;xSemaphoreGive(inboxLock);}}
uint8_t inbox[16]{};
size_t inboxLen = 0;
unsigned long accepted = 0;
char lastChannel[5]{}; // Updated under inboxLock, read-only Web snapshot.

const char* ssid = "PI4_GATEWAY";
const char* password = "Pi4Test123";

// Report station link changes without hosting any downstream transport.
void wifiService()
{
    static bool online = false;
    static IPAddress lastIp;
    static unsigned long lastLog = 0;
    const bool connected = WiFi.status() == WL_CONNECTED;
    if (connected) {
        const auto ip = WiFi.localIP();
        if (!online || ip != lastIp) {
            online = true; lastIp = ip;
            Serial.printf("[WIFI] CONNECTED IP=%s RSSI=%ld dBm\n", ip.toString().c_str(), long(WiFi.RSSI()));
        }
    } else {
        if (online) { online = false; Serial.println("[WIFI] DISCONNECTED"); }
        if (millis() - lastLog >= 5000) {
            lastLog = millis();
            Serial.printf("[WIFI] Waiting for connection, status=%d\n", int(WiFi.status()));
        }
    }
}

// ==================================================
// SETUP
// ==================================================

void setup()
{
    Serial.begin(115200);

    delay(1000);

    Serial.println();
    Serial.println("======================");
    Serial.println("ESP32 GATEWAY BAI 65 (WEB SOURCE / WIFI ONLY)");
    Serial.println("======================");

    // Stable 48-bit hardware ID, formatted as 12 hex digits, shared across transports.
    auto& ident=espwire::identity();
    ident.major=1;ident.minor=9;ident.patch=3;
    ident.caps=0; // No downstream protocol endpoint advertised.
    snprintf(ident.id,sizeof ident.id,"%012llX",(unsigned long long)(ESP.getEfuseMac() & 0xFFFFFFFFFFFFULL));
    strcpy(ident.name,"ESP32-DEVKIT-V1");
    Serial.printf("[IDENTITY] id=%s name=%s firmware=1.9.3\n",ident.id,ident.name);
    // Application mutex
    inboxLock = xSemaphoreCreateMutex();

    if (!inboxLock)
    {
        Serial.println("INBOX INIT FAILED");

        return;
    }

    Serial.println("[ROLE] FIRMWARE_SOURCE; UART/I2C/SPI gateway disabled");
    Serial.println("[ROLE] No downstream UDP 5001 / discovery 5002; serial debug enabled");

    // ----------------------------------------------
    // WIFI INIT - FIXED
    // ----------------------------------------------

    WiFi.mode(WIFI_STA);

    WiFi.setAutoReconnect(true);
    WiFi.setSleep(false);

    WiFi.onEvent(
        [](WiFiEvent_t event, WiFiEventInfo_t info)
        {
            if (event ==
                ARDUINO_EVENT_WIFI_STA_DISCONNECTED)
            {
                Serial.printf(
                    "[WIFI] Disconnect reason: %u\n",
                    info.wifi_sta_disconnected.reason
                );
            }
        }
    );

    Serial.print("[WIFI] Connecting to: ");
    Serial.println(ssid);

    WiFi.begin(ssid, password);
    startWeb58();
    Serial.println("[B59] LAB command: B59 <Pi4 IPv4> (one UDP SUBMIT, no automatic retry)");

    Serial.println(
        "Firmware 1.9.3; Web TCP SUBMIT; B59 UDP SUBMIT diagnostic only"
    );
}

// ==================================================
// MAIN LOOP
// ==================================================

void loop()
{
    if (inboxLock)
    {
        wifiService();
        serviceB59();
    }

    delay(1);
}
