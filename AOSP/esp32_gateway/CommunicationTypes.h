#pragma once
#include <cstdint>
#include <cstddef>
#include <string>
#include <vector>
namespace b47 {
using Bytes=std::vector<uint8_t>;
enum class Protocol { TCP,UDP,DOIP,UART_MOCK,I2C_MOCK,CAN,SPI,UART_MODBUS,I2C_REGISTER, ESP_UART, ESP_I2C, ESP_TCP, ESP_UDP };
enum class Status { CLOSED,OPEN,ERROR,DISABLED };
enum class Result { OK,NOT_OPEN,INVALID_ARGUMENT,TIMEOUT,DISCONNECTED,IO_ERROR,INVALID_FRAME,REMOTE_REJECTED,UNSUPPORTED,BUSY };
struct Config { Protocol protocol; std::string ip="127.0.0.1"; uint16_t port=0; int timeoutMs=1200; std::string device=""; int mailboxBase=-1; };
struct Stats { uint64_t tx=0,rx=0,txBytes=0,rxBytes=0,errors=0,timeouts=0,recoveries=0; };
constexpr size_t MAX_PAYLOAD=4096;
const char* name(Result r);
}
