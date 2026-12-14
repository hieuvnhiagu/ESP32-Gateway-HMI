#pragma once
#include <cstdint>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <string>
using String=std::string;
using SemaphoreHandle_t=void*;
constexpr int pdTRUE=1,pdPASS=1;
inline unsigned pdMS_TO_TICKS(unsigned n){return n;}
extern bool stubLockAvailable,stubHeld;
inline int xSemaphoreTake(void*,unsigned){if(!stubLockAvailable)return 0;stubHeld=true;return pdTRUE;}
inline void xSemaphoreGive(void*){stubHeld=false;}
inline void vTaskDelay(unsigned){}
inline int xTaskCreate(void(*)(void*),const char*,unsigned,void*,unsigned,void*){return pdPASS;}
struct StubSerial{template<class... A>void printf(const char*,A...){} void println(const char*){}};
static StubSerial Serial;
struct StubESP{unsigned getFreeHeap(){return 123456;} unsigned getMinFreeHeap(){return 100000;} unsigned getFlashChipSize(){return 4194304;} unsigned getHeapSize(){return 300000;} unsigned getMaxAllocHeap(){return 100000;} unsigned getCpuFreqMHz(){return 240;}};
static StubESP ESP;

inline unsigned long millis(){static unsigned long t=0;return ++t;}
