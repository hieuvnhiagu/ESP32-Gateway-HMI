#pragma once
#include <map>
#include <string>
#include <vector>

// Person 2: logical endpoint and allowed application capabilities.
// IMPORTANT: ESP32_I2C1/ESP32_UART1/ESP32_SPI1 refer to ONE physical board.
// This is configuration, not proof of physical connection or authentication.
struct DeviceProfile {
    std::string device_id;
    std::string channel_id;
    std::string address;
    bool enabled = true;
    bool can_receive_data = true;
    std::string protocol = "UNSPECIFIED";
    std::string codec = "NONE";
    std::vector<std::string> commands;
};

class DeviceRegistry {
public:
    bool registerDevice(const DeviceProfile& device);
    const DeviceProfile* find(const std::string& device_id) const;
    bool setEnabled(const std::string& device_id, bool enabled);
    bool setAddress(const std::string& device_id, const std::string& address);
    std::vector<DeviceProfile> list() const;
    bool supports(const std::string& destination, const std::string& command) const;
    std::string profilesReply() const;  // safe, line-oriented HMI display
private:
    std::map<std::string, DeviceProfile> devices_;
};
