#pragma once
#include <cstdint>
#include <string>
#include <sstream>
#include <fstream>
#include <sys/statvfs.h>
// Per verified physical ID + route, session only. No influence on routing/retry.
struct B60Delivery {
    std::string physicalId;
    uint64_t ackBytes=0,acked=0,precommit=0,unknown=0;
    long long lastAckUs=-1; size_t lastAckBytes=0;
    void record(const std::string& id,size_t bytes,long long us,bool ack,bool pre){
        if(physicalId!=id){*this=B60Delivery{};physicalId=id;}
        if(ack){ackBytes+=bytes;++acked;lastAckUs=us;lastAckBytes=bytes;}
        else if(pre)++precommit;else ++unknown;
    }
    std::string json(const std::string& id)const{
        if(id.empty()||physicalId!=id)return "null";
        std::ostringstream o;o<<"{\"ackedBytes\":"<<ackBytes<<",\"acked\":"<<acked<<",\"precommitFailed\":"<<precommit<<",\"deliveryUnknown\":"<<unknown<<",\"lastAckUs\":";
        if(lastAckUs<0)o<<"null";else o<<lastAckUs;
        o<<",\"lastPayloadBps\":";if(lastAckUs<=0)o<<"null";else o<<double(lastAckBytes)*1000000.0/double(lastAckUs);o<<'}';return o.str();
    }
};
inline std::string b60Resources(){
    std::ifstream in("/proc/meminfo");std::string line;uint64_t total=0,available=0;bool haveTotal=false,haveAvail=false;
    while(std::getline(in,line)){std::istringstream s(line);std::string key;uint64_t n;if(!(s>>key>>n))continue;if(key=="MemTotal:"){total=n*1024;haveTotal=true;}if(key=="MemAvailable:"){available=n*1024;haveAvail=true;}}
    struct statvfs st{};bool haveFs=statvfs("/data",&st)==0;
    std::ostringstream o;o<<"{\"ramBytes\":"<<(haveTotal?std::to_string(total):"null")<<",\"ramAvailableBytes\":"<<(haveAvail?std::to_string(available):"null")<<",\"dataBytes\":"<<(haveFs?std::to_string(uint64_t(st.f_blocks)*st.f_frsize):"null")<<",\"dataAvailableBytes\":"<<(haveFs?std::to_string(uint64_t(st.f_bavail)*st.f_frsize):"null")<<'}';return o.str();
}
