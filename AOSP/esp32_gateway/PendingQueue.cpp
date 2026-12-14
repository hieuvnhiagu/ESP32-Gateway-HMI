#include "PendingQueue.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <utility>

namespace {
std::int64_t steadyMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}
}

PendingQueue::PendingQueue(std::size_t capacity, std::int64_t ttl_ms, ClockFn clock)
    : capacity_(capacity), ttl_ms_(ttl_ms), clock_(clock ? std::move(clock) : ClockFn(steadyMs)) {}

std::int64_t PendingQueue::now() const { return clock_(); }

void PendingQueue::purgeExpired() {
    const auto current = now();
    for (auto it = requests_.begin(); it != requests_.end();) {
        if (current >= it->second.expires_ms) {
            const std::string id = it->first;
            expired_ids_.push_back(id);
            expired_events_.push_back(id);
            if (expired_ids_.size() > kExpiryHistory) expired_ids_.pop_front();
            if (expired_events_.size() > kExpiryHistory) expired_events_.pop_front();
            std::printf("[PENDING36] id=%s status=EXPIRED\n", id.c_str());
            std::fflush(stdout);
            it = requests_.erase(it);
        }
        else ++it;
    }
}

std::string PendingQueue::add(const std::string& device, const std::string& channel,
                              const std::string& owner_ip, const std::string& payload_hex) {
    purgeExpired();
    if (requests_.size() >= capacity_) return {};
    char id[40];
    std::snprintf(id, sizeof(id), "pending-%06llu", static_cast<unsigned long long>(++sequence_));
    const auto current = now();
    PendingRequest request{id, device, channel, owner_ip, current, current + ttl_ms_, payload_hex};
    requests_.emplace(request.id, std::move(request));
    return id;
}

PendingLookup PendingQueue::lookup(const std::string& id, PendingRequest& out) {
    purgeExpired();
    const auto it = requests_.find(id);
    if (it == requests_.end()) {
        return std::find(expired_ids_.begin(), expired_ids_.end(), id) != expired_ids_.end()
            ? PendingLookup::EXPIRED : PendingLookup::NOT_FOUND;
    }
    out = it->second;
    return PendingLookup::FOUND;
}

bool PendingQueue::erase(const std::string& id) { return requests_.erase(id) == 1; }

std::vector<PendingRequest> PendingQueue::listFor(const std::string& channel,
                                                   const std::string& owner_ip) {
    purgeExpired();
    std::vector<PendingRequest> result;
    for (const auto& pair : requests_) {
        const PendingRequest& req = pair.second;
        if (req.source_channel == channel && req.owner_ip == owner_ip) result.push_back(req);
    }
    return result;
}

std::size_t PendingQueue::size() { purgeExpired(); return requests_.size(); }

std::int64_t PendingQueue::remainingMs(const PendingRequest& entry) const {
    return std::max<std::int64_t>(0, entry.expires_ms - now());
}

std::vector<PendingRequest> PendingQueue::listAll() {
    purgeExpired();
    std::vector<PendingRequest> result;
    for (const auto& pair : requests_) result.push_back(pair.second);
    return result;
}

std::vector<std::string> PendingQueue::takeExpired() {
    purgeExpired();
    std::vector<std::string> out(expired_events_.begin(), expired_events_.end());
    expired_events_.clear();
    return out;
}
