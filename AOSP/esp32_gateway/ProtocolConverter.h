#pragma once
#include "CommunicationTypes.h"
#include <string>
namespace b50 {
using b47::Bytes;
// Explicit firmware contract: 2-byte BE length + 16 payload bytes (zero padded).
constexpr size_t MAX_MESSAGE = 16;
constexpr size_t MAILBOX_BYTES = 18;
bool decodeHex(const std::string& s, Bytes& out);
std::string hex(const Bytes& b);
Bytes mailbox(const Bytes& payload);
Bytes modbusWrite(int base, const Bytes& payload);
Bytes i2cWrite(int base, const Bytes& payload);
}
