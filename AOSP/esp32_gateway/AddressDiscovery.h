#pragma once
#include "DiscoveryWire.h"
#include <arpa/inet.h>
#include <sys/socket.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <fcntl.h>
#include <unistd.h>
#include <cerrno>
#include <chrono>
#include <map>
#include <vector>
#include <string>
#include <algorithm>
#include <cstdlib>
#ifndef B572_DISCOVERY_IFACE
#define B572_DISCOVERY_IFACE "wlan0"
#endif
namespace b572 {
using Clock=std::chrono::steady_clock;
// On a dedicated compatible-device bus only. Never indiscriminately write all 7-bit addresses.
inline bool parseI2c(const std::string& arg,std::string& path,std::vector<uint16_t>& addresses){
 auto at=arg.find('@');path=arg.substr(0,at);addresses.clear();if(path.empty())return false;
 if(at==std::string::npos){addresses={0x08,0x09,0x0a};return true;}
 size_t start=at+1;while(start<arg.size()){
  auto end=arg.find(',',start);auto token=arg.substr(start,end==std::string::npos?end:end-start);
  if(token.size()!=4||token[0]!='0'||token[1]!='x')return false;
  for(size_t i=2;i<4;++i)if(!((token[i]>='0'&&token[i]<='9')||(token[i]>='a'&&token[i]<='f')||(token[i]>='A'&&token[i]<='F')))return false;
  char* stop=nullptr;auto v=strtoul(token.c_str()+2,&stop,16);
  if(stop!=token.c_str()+4||v<0x08||v>0x77||addresses.size()>=16||std::find(addresses.begin(),addresses.end(),v)!=addresses.end())return false;
  addresses.push_back(uint16_t(v));if(end==std::string::npos)return true;start=end+1;
 }
 return false;
}
inline std::string i2cText(uint16_t a){const char* hex="0123456789ABCDEF";return std::string("0x")+hex[(a>>4)&15]+hex[a&15];}
class I2cCandidates {
 std::vector<uint16_t> addresses_;size_t pos_=0;
public:
 explicit I2cCandidates(std::vector<uint16_t> a):addresses_(std::move(a)){}
 uint16_t current()const{return addresses_[pos_];}
 uint16_t advance(){pos_=(pos_+1)%addresses_.size();return current();}
};
class NetworkDiscovery {
 int fd_=-1;uint32_t ip_=0,mask_=0;uint8_t nonce_[discoverywire::NONCE]{};bool outstanding_=false;
 Clock::time_point nextCheck_{},nextSend_{},sent_{};
 std::map<std::string,Clock::time_point> offers_;
 static bool randomNonce(uint8_t* p){int f=::open("/dev/urandom",O_RDONLY|O_CLOEXEC);if(f<0)return false;size_t off=0;while(off<discoverywire::NONCE){auto n=::read(f,p+off,discoverywire::NONCE-off);if(n<0&&errno==EINTR)continue;if(n<=0){::close(f);return false;}off+=size_t(n);}::close(f);return true;}
 static void interface(uint32_t& ip,uint32_t& mask){ip=mask=0;ifaddrs* l=nullptr;if(getifaddrs(&l))return;for(auto* a=l;a;a=a->ifa_next){if(!a->ifa_addr||!a->ifa_netmask||a->ifa_addr->sa_family!=AF_INET||!(a->ifa_flags&IFF_UP)||std::string(a->ifa_name)!=B572_DISCOVERY_IFACE)continue;ip=reinterpret_cast<sockaddr_in*>(a->ifa_addr)->sin_addr.s_addr;mask=reinterpret_cast<sockaddr_in*>(a->ifa_netmask)->sin_addr.s_addr;break;}freeifaddrs(l);}
 void reset(){if(fd_>=0)::close(fd_);fd_=-1;outstanding_=false;offers_.clear();nextSend_=Clock::time_point{};}
 void openSocket(){if(fd_>=0||!ip_||!mask_)return;int fd=socket(AF_INET,SOCK_DGRAM|SOCK_NONBLOCK|SOCK_CLOEXEC,0);if(fd<0)return;int one=1;sockaddr_in src{};src.sin_family=AF_INET;src.sin_addr.s_addr=ip_;if(setsockopt(fd,SOL_SOCKET,SO_BROADCAST,&one,sizeof(one))||bind(fd,reinterpret_cast<sockaddr*>(&src),sizeof(src))){::close(fd);return;}fd_=fd;}
public:
 ~NetworkDiscovery(){reset();}
 // Returns true when local interface address or mask changes; caller invalidates old routes.
 bool poll(){using namespace discoverywire;auto now=Clock::now();bool changed=false;
  if(now>=nextCheck_){uint32_t ip,mask;interface(ip,mask);changed=ip!=ip_||mask!=mask_;if(changed){reset();ip_=ip;mask_=mask;}openSocket();nextCheck_=now+std::chrono::seconds(1);}
  if(fd_<0)return changed;
  for(unsigned i=0;i<32;++i){uint8_t b[SIZE+1];sockaddr_in src{};socklen_t len=sizeof(src);auto n=recvfrom(fd_,b,sizeof b,MSG_DONTWAIT,reinterpret_cast<sockaddr*>(&src),&len);if(n<0){if(errno==EINTR)continue;break;}auto a=src.sin_addr.s_addr;
   if(!outstanding_||now-sent_>std::chrono::seconds(3)||!valid(b,size_t(n),OFFER)||memcmp(b+4,nonce_,NONCE)||src.sin_family!=AF_INET||ntohs(src.sin_port)!=PORT||a==ip_||(a&mask_)!=(ip_&mask_)||a==(ip_&mask_)||a==(ip_|~mask_))continue;
   char ip[INET_ADDRSTRLEN];if(inet_ntop(AF_INET,&src.sin_addr,ip,sizeof ip)&&(offers_.count(ip)||offers_.size()<16))offers_[ip]=now;
  }
  for(auto i=offers_.begin();i!=offers_.end();)if(now-i->second>std::chrono::seconds(10))i=offers_.erase(i);else ++i;
  if(now>=nextSend_){nextSend_=now+std::chrono::seconds(2);outstanding_=false;if(randomNonce(nonce_)){uint8_t b[SIZE];make(b,REQUEST,nonce_);sockaddr_in dst{};dst.sin_family=AF_INET;dst.sin_port=htons(PORT);dst.sin_addr.s_addr=ip_|~mask_;if(sendto(fd_,b,sizeof b,0,reinterpret_cast<sockaddr*>(&dst),sizeof(dst))==ssize_t(sizeof b)){outstanding_=true;sent_=now;}}}
  return changed;
 }
 std::vector<std::string> candidates()const{std::vector<std::string> r;for(auto& v:offers_)r.push_back(v.first);return r;}
};
}
