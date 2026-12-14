#pragma once
#include "CommunicationTypes.h"
#include <memory>
#include <utility>
namespace b47 {
// Single owner, synchronous, not thread safe. TX=transport acceptance, not ECU delivery.
class ICommunicationAdapter {
public:
 explicit ICommunicationAdapter(Config c):config_(std::move(c)){}
 virtual ~ICommunicationAdapter()=default;
 ICommunicationAdapter(const ICommunicationAdapter&)=delete;
 ICommunicationAdapter& operator=(const ICommunicationAdapter&)=delete;
 Result init(); Result rebind(const std::string& ip,uint16_t port); Result open(); void close(); Result send(const Bytes&); Result receive(Bytes&); Result recover();
 Status getStatus()const{return status_;} Stats getStatistics()const{return stats_;}
 virtual bool lastCommitRecovered()const{return false;}
 Protocol protocol()const{return config_.protocol;}
protected:
 Config config_; Status status_=Status::CLOSED; Stats stats_{};
 virtual void onRebind(){}
 virtual Result doOpen()=0; virtual void doClose()=0;
 virtual Result doSend(const Bytes&)=0; virtual Result doReceive(Bytes&)=0;
 Result record(Result); bool initialized_=false;
};
std::unique_ptr<ICommunicationAdapter> makeAdapter(Config c);
// Wire format shared with B43/B44: AA55 + BE length + payload + CRC16(length+payload).
Bytes binaryFrame(const Bytes& payload);
}
