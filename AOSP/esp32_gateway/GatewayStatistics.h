#pragma once
#include <algorithm>
#include <cstdint>
#include <ctime>
#include <deque>
#include <map>
#include <sstream>
#include <string>

// Session-only telemetry. Does not participate in delivery, retry or routing decisions.
struct GatewayStatistics {
    uint64_t submitted=0, acked=0, precommit=0, unknown=0, blocked=0, canceled=0, expired=0, queueFull=0, failoverAcked=0, commitRecovered=0;
    uint64_t eventSeq=0;
    std::map<std::string,std::string> previousTarget;
    std::deque<std::string> history;
    void event(const std::string& id,const std::string& code,const std::string& target="",const std::string& source="",const std::string& payload="",long long elapsed=-1,const std::string& stage="",const std::string& reason="",const std::string& prior="",bool recovered=false) {
        std::ostringstream o;
        // All string fields originate from validated IDs, canonical HEX or fixed codes.
        o<<"{\"seq\":"<<++eventSeq<<",\"epoch\":"<<std::time(nullptr)<<",\"pendingId\":\""<<id<<"\",\"code\":\""<<code<<"\",\"target\":\""<<target<<"\",\"source\":\""<<source<<"\",\"payloadHex\":\""<<payload<<"\",\"elapsedMs\":"<<elapsed<<",\"failedStage\":\""<<stage<<"\",\"failureReason\":\""<<reason<<"\",\"previousTarget\":\""<<prior<<"\",\"confirmation\":\""<<(code=="ACKED"?"APPLICATION_ACK_CRC16":code=="NOT_COMMITTED"?"PRECOMMIT_FAILED":code=="DELIVERY_UNKNOWN"?"NO_REPLAY":"")<<"\",\"commitRecovered\":"<<(recovered?"true":"false")<<"}";
        if(history.size()>=64)history.pop_front();
        history.push_back(o.str());
    }
    std::string json(size_t pending) const {
        std::ostringstream o;o<<"{\"scope\":\"CORE_SESSION\",\"submitted\":"<<submitted<<",\"acked\":"<<acked<<",\"precommitFailed\":"<<precommit<<",\"deliveryUnknown\":"<<unknown<<",\"blocked\":"<<blocked<<",\"canceled\":"<<canceled<<",\"expired\":"<<expired<<",\"queueFull\":"<<queueFull<<",\"failoverAcked\":"<<failoverAcked<<",\"commitRecovered\":"<<commitRecovered<<",\"pending\":"<<pending<<'}';return o.str();
    }
    std::string eventsJson() const {std::string out="[";for(auto it=history.rbegin();it!=history.rend();++it){if(out.size()>1)out+=',';out+=*it;}return out+"]";}
};
