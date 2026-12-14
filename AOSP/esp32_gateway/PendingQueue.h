#pragma once
#include <cstdint>
#include <functional>
#include <deque>
#include <map>
#include <string>
#include <vector>

// Person 2: bounded in-memory queue of destination-less requests.
// B50: store immutable received payload as canonical hex; empty means legacy read intent.
struct PendingRequest {
    std::string id;
    std::string source_device;
    std::string source_channel;
    std::string owner_ip;
    std::int64_t created_ms = 0;
    std::int64_t expires_ms = 0;
    std::string payload_hex;
};

enum class PendingLookup { FOUND, NOT_FOUND, EXPIRED };

class PendingQueue {
public:
    using ClockFn = std::function<std::int64_t()>;
    PendingQueue(std::size_t capacity, std::int64_t ttl_ms, ClockFn clock = {});

    // Creates an entry. Empty ID means that the capacity limit has been reached.
    std::string add(const std::string& device, const std::string& channel,
                    const std::string& owner_ip, const std::string& payload_hex = {});
    PendingLookup lookup(const std::string& id, PendingRequest& out);
    bool erase(const std::string& id);
    std::vector<PendingRequest> listFor(const std::string& channel, const std::string& owner_ip);
    std::vector<PendingRequest> listAll();
    std::size_t size();
    std::vector<std::string> takeExpired();
    std::int64_t remainingMs(const PendingRequest& entry) const;
    std::size_t capacity() const { return capacity_; }
    std::int64_t ttlMs() const { return ttl_ms_; }
private:
    std::int64_t now() const;
    void purgeExpired();
    std::size_t capacity_;
    std::int64_t ttl_ms_;
    ClockFn clock_;
    std::map<std::string, PendingRequest> requests_;
    std::uint64_t sequence_ = 0;
    static constexpr std::size_t kExpiryHistory = 128;
    std::deque<std::string> expired_ids_;
    std::deque<std::string> expired_events_;
};
