#pragma once
#include "ICommunicationAdapter.h"
#include <map>
#include <deque>
namespace b48 {
using namespace b47;
enum class Code { OK, UNKNOWN_CHANNEL, DUPLICATE_ID, INVALID_ID, CAPACITY, DISABLED, NOT_OPEN, ADAPTER_ERROR };
struct Outcome { Code code; Result adapter=Result::OK; bool ok() const {return code==Code::OK;} };
struct Snapshot { std::string id; Protocol protocol; bool enabled; Status status; Stats stats; uint64_t rejected; };
struct Event { uint64_t seq; std::string id, action; Outcome outcome; };
class ChannelManager {
 struct Channel { std::unique_ptr<ICommunicationAdapter> adapter; bool enabled; uint64_t rejected=0; };
 std::map<std::string,Channel> channels_;
 std::deque<Event> events_; uint64_t seq_=0;
 Outcome log(const std::string&,const char*,Outcome);
 Outcome operate(const std::string&,const char*,bool,Result (ICommunicationAdapter::*)());
public:
 static constexpr size_t MAX_CHANNELS=32, MAX_EVENTS=128;
 Outcome add(const std::string&,Config,bool enabled=true);
 Outcome rebind(const std::string&,const std::string&,uint16_t);
 Outcome enable(const std::string&,bool);
 Outcome open(const std::string&); Outcome close(const std::string&); Outcome recover(const std::string&);
 Outcome send(const std::string&,const Bytes&); Outcome receive(const std::string&,Bytes&);
 bool lastCommitRecovered(const std::string& id)const{auto it=channels_.find(id);return it!=channels_.end()&&it->second.adapter->lastCommitRecovered();}
 std::vector<Snapshot> snapshot()const;
 std::vector<Event> events()const{return {events_.begin(),events_.end()};}
 std::string snapshotJson()const;
 ~ChannelManager();
};
}
