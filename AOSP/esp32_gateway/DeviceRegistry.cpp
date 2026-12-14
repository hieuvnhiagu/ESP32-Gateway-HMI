#include "DeviceRegistry.h"
#include <algorithm>
#include <cctype>

namespace {
bool safeField(const std::string& s) {
    if (s.empty() || s.size() > 120) return false;
    for (unsigned char c: s) {
        if (!(std::isalnum(c) || c == '_' || c == '-' || c == '.' ||
              c == '/' || c == ':' )) return false;
    }
    return true;
}
}
bool DeviceRegistry::registerDevice(const DeviceProfile& d) {
    if (!safeField(d.device_id) || !safeField(d.channel_id) ||
        !safeField(d.address) || !safeField(d.protocol) || !safeField(d.codec) ||
        d.commands.size() > 8) return false;
    for (const auto& cmd: d.commands) if (!safeField(cmd)) return false;
    return devices_.emplace(d.device_id, d).second;
}
const DeviceProfile* DeviceRegistry::find(const std::string& id) const {
    auto it=devices_.find(id);
    return it == devices_.end()?nullptr:&it->second;
}
bool DeviceRegistry::setEnabled(const std::string& id, bool enabled) {
    auto it=devices_.find(id); if (it==devices_.end()) return false;
    it->second.enabled=enabled; return true;
}
bool DeviceRegistry::setAddress(const std::string& id,const std::string& address) {
    auto it=devices_.find(id); if(it==devices_.end()||!safeField(address))return false;
    it->second.address=address;return true;
}
std::vector<DeviceProfile> DeviceRegistry::list() const {
    std::vector<DeviceProfile> v;
    for (const auto& d: devices_) v.push_back(d.second);
    return v;
}
bool DeviceRegistry::supports(const std::string& target,const std::string& command) const {
    const auto* p=find(target);
    return p && p->enabled && p->can_receive_data &&
        std::find(p->commands.begin(), p->commands.end(), command)!=p->commands.end();
}
std::string DeviceRegistry::profilesReply() const {
    std::string reply="HMI_PROFILES|"+std::to_string(devices_.size());
    for(const auto& entry:devices_) {
        const auto& d=entry.second;
        std::string commands="-";
        if(!d.commands.empty()) {
            commands.clear();
            for(const auto& c:d.commands) {
                if(!commands.empty())commands+="+";
                commands+=c;
            }
        }
        reply+="|"+d.device_id+","+d.protocol+","+d.channel_id+","+
            d.codec+","+commands+","+(d.enabled?"1":"0")+
            ","+(d.can_receive_data?"1":"0");
    }
    return reply;
}
