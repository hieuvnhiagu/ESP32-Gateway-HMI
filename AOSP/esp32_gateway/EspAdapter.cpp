#include "ICommunicationAdapter.h"
#include "EspProtocol.h"
#include "B64Capacity.h"
#include "UdpReliable.h"
#include <limits>
#include <algorithm>
#include <chrono>
#include <thread>
#include <cerrno>
#include <fcntl.h>
#include <poll.h>
#include <termios.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <netinet/tcp.h>
#include <cstdio>
#include <linux/i2c-dev.h>
#include <linux/spi/spidev.h>
#include <unistd.h>
namespace b47 {
using R=Result;using P=Protocol;using Clock=std::chrono::steady_clock;
class EspAdapter final:public ICommunicationAdapter {
 int fd=-1; int tcpFd=-1; int udpFd=-1; uint8_t udpSession[8]{}; uint32_t udpCounter=0, udpTxn=0; bool udpRecovered=false; Clock::time_point tcpLast{}; Bytes response;bool has=false;
 void closeTcp(){if(tcpFd>=0){::close(tcpFd);tcpFd=-1;}}
 R tcpError(const char* stage,R x,const Bytes& q,int err=0){
  fprintf(stderr,"[TCP ERROR] %s result=%s errno=%d opcode=0x%02X seq=%u\n",stage,name(x),err,unsigned(q[0]),unsigned(q[1]));
  closeTcp();return x;
 }
 // Discard only a socket known stale BEFORE sending a new frame. Never replay a sent frame.
 R ensureTcp(const Bytes& q){
  if(tcpFd>=0){
   uint8_t b;ssize_t n=recv(tcpFd,&b,1,MSG_PEEK|MSG_DONTWAIT);
   if(n>=0||(errno!=EAGAIN&&errno!=EWOULDBLOCK&&errno!=EINTR)||Clock::now()-tcpLast>std::chrono::seconds(8))closeTcp();
  }
  if(tcpFd>=0)return R::OK;
  tcpFd=socket(AF_INET,SOCK_STREAM|SOCK_CLOEXEC|SOCK_NONBLOCK,0);
  if(tcpFd<0)return tcpError("SOCKET",R::IO_ERROR,q,errno);
  int one=1;if(setsockopt(tcpFd,IPPROTO_TCP,TCP_NODELAY,&one,sizeof(one))<0)return tcpError("NODELAY",R::IO_ERROR,q,errno);
  sockaddr_in a{};a.sin_family=AF_INET;a.sin_port=htons(config_.port);inet_pton(AF_INET,config_.ip.c_str(),&a.sin_addr);
  if(connect(tcpFd,reinterpret_cast<sockaddr*>(&a),sizeof(a))<0){
   if(errno!=EINPROGRESS)return tcpError("CONNECT",R::IO_ERROR,q,errno);
   auto x=wait(tcpFd,POLLOUT,Clock::now()+std::chrono::milliseconds(config_.timeoutMs));
   if(x!=R::OK)return tcpError("CONNECT_WAIT",x,q,x==R::TIMEOUT?0:errno);
   int e=0;socklen_t l=sizeof(e);if(getsockopt(tcpFd,SOL_SOCKET,SO_ERROR,&e,&l)<0)return tcpError("CONNECT_STATUS",R::IO_ERROR,q,errno);
   if(e)return tcpError("CONNECT_STATUS",R::IO_ERROR,q,e);
  }
  tcpLast=Clock::now();return R::OK;
 }
 R tcpExchange(const Bytes& q,Bytes& r){
  auto x=ensureTcp(q);if(x!=R::OK)return x;
  auto end=Clock::now()+std::chrono::milliseconds(config_.timeoutMs);size_t off=0;
  while(off<q.size()){
   x=wait(tcpFd,POLLOUT,end);if(x!=R::OK)return tcpError("SEND_WAIT",x,q,0);
   auto n=::send(tcpFd,q.data()+off,q.size()-off,MSG_NOSIGNAL);
   if(n<0&&(errno==EINTR||errno==EAGAIN||errno==EWOULDBLOCK))continue;
   if(n<=0)return tcpError("SEND",n==0?R::DISCONNECTED:R::IO_ERROR,q,n<0?errno:0);
   off+=size_t(n);
  }
  r.resize(4);off=0;
  while(off<4){
   x=wait(tcpFd,POLLIN,end);if(x!=R::OK)return tcpError("RECEIVE_WAIT",x,q,0);
   auto n=::recv(tcpFd,r.data()+off,4-off,0);
   if(n<0&&(errno==EINTR||errno==EAGAIN||errno==EWOULDBLOCK))continue;
   if(n<=0)return tcpError("RECEIVE",n==0?R::DISCONNECTED:R::IO_ERROR,q,n<0?errno:0);
   off+=size_t(n);
  }
  tcpLast=Clock::now();return R::OK;
 }
 void closeUdp(){if(udpFd>=0){::close(udpFd);udpFd=-1;}}
 R udpError(const char* stage,R x,const Bytes& q){
  fprintf(stderr,"[UDP ERROR] %s result=%s opcode=0x%02X seq=%u request=%u\n",stage,name(x),unsigned(q[0]),unsigned(q[1]),udpCounter);return x;
 }
 bool initUdpSession(){
  int f=::open("/dev/urandom",O_RDONLY|O_CLOEXEC);if(f<0)return false;
  size_t off=0;while(off<sizeof udpSession){auto n=::read(f,udpSession+off,sizeof udpSession-off);if(n<0&&errno==EINTR)continue;if(n<=0){::close(f);return false;}off+=size_t(n);}::close(f);return true;
 }
 R udpExchange(const Bytes& q,Bytes& r){
  udpRecovered=false;
  if(!udpCounter&&!initUdpSession())return udpError("SESSION",R::IO_ERROR,q);
  if(udpCounter==std::numeric_limits<uint32_t>::max())return udpError("SESSION_EXHAUSTED_RESTART_CORE",R::IO_ERROR,q);
  ++udpCounter;
  if(q[0]==espwire::BEGIN)udpTxn=udpCounter;
  uint32_t txn=(q[0]==espwire::PROBE||q[0]==espwire::GET_DEVICE_INFO||q[0]==b64::QUERY||espwire::isBind(q[0]))?0:udpTxn;
  if(udpFd<0){
   udpFd=socket(AF_INET,SOCK_DGRAM|SOCK_CLOEXEC|SOCK_NONBLOCK,0);if(udpFd<0)return udpError("SOCKET",R::IO_ERROR,q);
   sockaddr_in a{};a.sin_family=AF_INET;a.sin_port=htons(config_.port);
   if(inet_pton(AF_INET,config_.ip.c_str(),&a.sin_addr)!=1||connect(udpFd,reinterpret_cast<sockaddr*>(&a),sizeof(a))<0){closeUdp();return udpError("CONNECT",R::IO_ERROR,q);}
  }
  uint8_t packet[udpr::SIZE];udpr::make(packet,udpr::REQUEST,udpSession,udpCounter,txn,q.data());
  const bool commit=q[0]==espwire::COMMIT;
  // B56: bounded recovery; resend COMMIT at most once and only after an
  // exact PREPARED response. Same request/txn/session; never resend BEGIN.
  auto end=Clock::now()+std::chrono::milliseconds(commit?4000:config_.timeoutMs);
  bool prepared=false, commitRetried=false;
  for(unsigned attempt=0;attempt<(commit?5u:2u);++attempt){
   const bool resend=commit&&attempt&&prepared&&!commitRetried;
   prepared=false;
   if(resend)commitRetried=true;
   packet[3]=(!attempt||!commit||resend)?udpr::REQUEST:udpr::QUERY;
   if(attempt)fprintf(stderr,"[UDP %s] opcode=0x%02X request=%u attempt=%u\n",resend?"COMMIT_RETRY_PREPARED":commit?"QUERY_TRANSACTION":"RETRY",unsigned(q[0]),udpCounter,attempt);
   const auto slice=commit?800:700;
   auto deadline=(attempt==(commit?4u:1u))?end:std::min(end,Clock::now()+std::chrono::milliseconds(slice));
   if(wait(udpFd,POLLOUT,deadline)!=R::OK)continue;
   auto n=::send(udpFd,packet,sizeof packet,0);if(n!=ssize_t(sizeof packet)){if(errno==EINTR||errno==EAGAIN||errno==EWOULDBLOCK)continue;closeUdp();return udpError("SEND",R::IO_ERROR,q);}
   for(;;){
    auto x=wait(udpFd,POLLIN,deadline);if(x==R::TIMEOUT)break;if(x!=R::OK){closeUdp();return udpError("RECEIVE_WAIT",x,q);}
    uint8_t b[udpr::SIZE+1];auto got=recv(udpFd,b,sizeof b,0);
    if(got<0){if(errno==EINTR||errno==EAGAIN||errno==EWOULDBLOCK)continue;closeUdp();return udpError("RECEIVE",R::IO_ERROR,q);}
    if(!udpr::valid(b,size_t(got))||!udpr::sameId(packet,b)){fprintf(stderr,"[UDP IGNORE] stale or malformed request=%u\n",udpCounter);continue;}
    if(b[3]==udpr::MISS){if(commit)continue;return udpError("NO_CACHED_RESULT",R::INVALID_FRAME,q);}
    if(b[3]==udpr::PREPARED){
     if(commit&&packet[3]==udpr::QUERY&&!commitRetried&&memcmp(b+udpr::FRAME_AT,q.data(),4)==0){
      prepared=true;fprintf(stderr,"[UDP TRANSACTION_PREPARED] request=%u txn=%u\n",udpCounter,txn);break;
     }
     continue;
    }
    if(b[3]!=udpr::RESPONSE)continue;
    const uint8_t* f=b+udpr::FRAME_AT;
    if(f[1]!=q[1]||(f[0]!=(q[0]|0x80)&&f[0]!=espwire::ERROR))continue;
    if(f[0]!=espwire::ERROR&&q[0]!=espwire::PROBE&&q[0]!=espwire::GET_DEVICE_INFO&&q[0]!=b64::QUERY&&(f[2]!=q[2]||f[3]!=q[3]))continue;
    r.assign(f,f+4);
    udpRecovered=commit&&attempt&&f[0]==0xB0;
    if(udpRecovered)fprintf(stderr,"[UDP COMMIT_RECOVERED] request=%u txn=%u retried=%d\n",udpCounter,txn,int(commitRetried));
    return R::OK;
   }
  }
  closeUdp();return udpError(commit?"COMMIT_UNCONFIRMED":"ACK_TIMEOUT",R::TIMEOUT,q);
 }
 bool net()const{return config_.protocol==P::ESP_TCP||config_.protocol==P::ESP_UDP;}
 R wait(int f,short ev,Clock::time_point end){for(;;){auto ms=std::chrono::duration_cast<std::chrono::milliseconds>(end-Clock::now()).count();if(ms<=0)return R::TIMEOUT;pollfd p{f,ev,0};int n=poll(&p,1,int(ms));if(n<0&&errno==EINTR)continue;if(n==0)return R::TIMEOUT;if(n<0)return R::IO_ERROR;if(p.revents&ev)return R::OK;return R::IO_ERROR;}}
 R stream(int f,const Bytes& q,Bytes& r,bool socketMode){auto end=Clock::now()+std::chrono::milliseconds(config_.timeoutMs);size_t off=0;while(off<q.size()){auto x=wait(f,POLLOUT,end);if(x!=R::OK)return x;ssize_t n=socketMode?::send(f,q.data()+off,q.size()-off,MSG_NOSIGNAL) : ::write(f,q.data()+off,q.size()-off);if(n<0&&(errno==EINTR||errno==EAGAIN))continue;if(n<=0)return R::IO_ERROR;off+=size_t(n);}r.resize(4);off=0;while(off<4){auto x=wait(f,POLLIN,end);if(x!=R::OK)return x;ssize_t n=::read(f,r.data()+off,4-off);if(n<0&&(errno==EINTR||errno==EAGAIN))continue;if(n<=0)return R::IO_ERROR;off+=size_t(n);}return R::OK;}
 R transfer(const Bytes& q,Bytes& r){r.assign(4,0);if(config_.protocol==P::SPI){spi_ioc_transfer tr{};tr.tx_buf=reinterpret_cast<uintptr_t>(q.data());tr.rx_buf=reinterpret_cast<uintptr_t>(r.data());tr.len=4;tr.speed_hz=100000;tr.bits_per_word=8;if(ioctl(fd,SPI_IOC_MESSAGE(1),&tr)!=4)return R::IO_ERROR;return R::OK;}return R::UNSUPPORTED;}
 R doOpen()override{if(net())return R::OK;fd=::open(config_.device.c_str(),O_RDWR|O_CLOEXEC|O_NOCTTY|O_NONBLOCK);if(fd<0)return R::IO_ERROR;if(config_.protocol==P::ESP_UART){termios t{};if(tcgetattr(fd,&t))return R::IO_ERROR;cfmakeraw(&t);t.c_cflag=(t.c_cflag&~(CSIZE|PARENB|CSTOPB|CRTSCTS))|CS8|CLOCAL|CREAD;t.c_cc[VMIN]=0;t.c_cc[VTIME]=0;if(cfsetispeed(&t,B115200)||cfsetospeed(&t,B115200)||tcsetattr(fd,TCSANOW,&t)||tcflush(fd,TCIOFLUSH))return R::IO_ERROR;}else if(config_.protocol==P::ESP_I2C){if(ioctl(fd,I2C_SLAVE,config_.port?config_.port:0x08)<0)return R::IO_ERROR;}else{uint8_t mode=SPI_MODE_0,bits=8;uint32_t speed=100000;if(ioctl(fd,SPI_IOC_WR_MODE,&mode)<0||ioctl(fd,SPI_IOC_WR_BITS_PER_WORD,&bits)<0||ioctl(fd,SPI_IOC_WR_MAX_SPEED_HZ,&speed)<0)return R::IO_ERROR;}return R::OK;}
 void doClose()override{closeTcp();closeUdp();has=false;response.clear();if(fd>=0){::close(fd);fd=-1;}}
 R exchange(const Bytes& q,Bytes& r){if(config_.protocol==P::SPI){Bytes discard;auto x=transfer(q,discard);if(x!=R::OK)return x;std::this_thread::sleep_for(std::chrono::milliseconds(200));x=transfer(Bytes(4,0),r);std::this_thread::sleep_for(std::chrono::milliseconds(200));return x;}if(config_.protocol==P::ESP_I2C){if(::write(fd,q.data(),4)!=4)return R::IO_ERROR;std::this_thread::sleep_for(std::chrono::milliseconds(200));r.resize(4);return ::read(fd,r.data(),4)==4?R::OK:R::IO_ERROR;}if(config_.protocol==P::ESP_UART){tcflush(fd,TCIFLUSH);return stream(fd,q,r,false);}
  if(config_.protocol==P::ESP_TCP)return tcpExchange(q,r);
  return udpExchange(q,r);}

 R doSend(const Bytes& b)override{if(has)return R::BUSY;if(b.size()!=4)return R::INVALID_ARGUMENT;auto x=exchange(b,response);has=x==R::OK;return x;}
 R doReceive(Bytes& b)override{if(!has)return R::INVALID_ARGUMENT;b=std::move(response);has=false;return R::OK;}
 void onRebind()override{udpCounter=0;udpTxn=0;udpRecovered=false;memset(udpSession,0,sizeof udpSession);}
 public:bool lastCommitRecovered()const override{return udpRecovered;}
 explicit EspAdapter(Config c):ICommunicationAdapter(std::move(c)){}~EspAdapter()override{doClose();}
};
std::unique_ptr<ICommunicationAdapter> makeEspAdapter(Config c){return std::make_unique<EspAdapter>(std::move(c));}
}
