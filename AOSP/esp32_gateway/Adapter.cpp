#include "ICommunicationAdapter.h"
#include <algorithm>
#include <arpa/inet.h>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
namespace b47 {
using R=Result; using Clock=std::chrono::steady_clock; using Deadline=Clock::time_point;
const char* name(R r){switch(r){case R::OK:return "OK";case R::NOT_OPEN:return "NOT_OPEN";case R::INVALID_ARGUMENT:return "INVALID_ARGUMENT";case R::TIMEOUT:return "TIMEOUT";case R::DISCONNECTED:return "DISCONNECTED";case R::IO_ERROR:return "IO_ERROR";case R::INVALID_FRAME:return "INVALID_FRAME";case R::REMOTE_REJECTED:return "REMOTE_REJECTED";case R::UNSUPPORTED:return "UNSUPPORTED";case R::BUSY:return "BUSY";}return "UNKNOWN";}
R ICommunicationAdapter::record(R r){if(r!=R::OK){++stats_.errors;if(r==R::TIMEOUT)++stats_.timeouts;}return r;}
R ICommunicationAdapter::init(){if(config_.protocol==Protocol::CAN){status_=Status::DISABLED;return record(R::UNSUPPORTED);}if(status_==Status::OPEN)return record(R::BUSY);if(config_.timeoutMs<1||config_.timeoutMs>30000)return record(R::INVALID_ARGUMENT);if(config_.protocol==Protocol::TCP||config_.protocol==Protocol::UDP||config_.protocol==Protocol::DOIP||config_.protocol==Protocol::ESP_TCP||config_.protocol==Protocol::ESP_UDP){in_addr a{};if(!config_.port||inet_pton(AF_INET,config_.ip.c_str(),&a)!=1)return record(R::INVALID_ARGUMENT);}initialized_=true;return R::OK;}
// Rebind only addressable ESP4 adapters; retain channel statistics. No application replay.
R ICommunicationAdapter::rebind(const std::string& ip,uint16_t port){
 if(config_.protocol==Protocol::ESP_I2C){if(port<0x08||port>0x77)return R::INVALID_ARGUMENT;}
 else if(config_.protocol==Protocol::ESP_TCP||config_.protocol==Protocol::ESP_UDP){in_addr a{};if(!port||inet_pton(AF_INET,ip.c_str(),&a)!=1)return R::INVALID_ARGUMENT;}
 else return R::UNSUPPORTED;
 close();onRebind();config_.ip=ip;config_.port=port;return init();
}
R ICommunicationAdapter::open(){if(status_==Status::DISABLED)return record(R::UNSUPPORTED);if(!initialized_)return record(R::INVALID_ARGUMENT);if(status_==Status::OPEN)return R::OK;auto r=doOpen();status_=r==R::OK?Status::OPEN:Status::ERROR;if(r!=R::OK)doClose();return record(r);}
void ICommunicationAdapter::close(){doClose();if(status_!=Status::DISABLED)status_=Status::CLOSED;}
static bool fatal(R r){return r==R::TIMEOUT||r==R::DISCONNECTED||r==R::IO_ERROR||r==R::INVALID_FRAME;}
R ICommunicationAdapter::send(const Bytes& b){if(status_==Status::DISABLED)return record(R::UNSUPPORTED);if(status_!=Status::OPEN)return record(R::NOT_OPEN);auto r=doSend(b);if(r==R::OK){++stats_.tx;stats_.txBytes+=b.size();}else if(fatal(r)){doClose();status_=Status::ERROR;}return record(r);}
R ICommunicationAdapter::receive(Bytes& b){b.clear();if(status_==Status::DISABLED)return record(R::UNSUPPORTED);if(status_!=Status::OPEN)return record(R::NOT_OPEN);auto r=doReceive(b);if(r==R::OK){++stats_.rx;stats_.rxBytes+=b.size();}else{b.clear();if(fatal(r)){doClose();status_=Status::ERROR;}}return record(r);}
R ICommunicationAdapter::recover(){if(status_==Status::DISABLED)return record(R::UNSUPPORTED);close();auto r=open();if(r==R::OK)++stats_.recoveries;return r;}
static uint16_t crc16(const uint8_t* p,size_t n){uint16_t c=0xffff;for(size_t i=0;i<n;++i){c^=uint16_t(p[i])<<8;for(int j=0;j<8;++j)c=uint16_t((c&0x8000)?(c<<1)^0x1021:c<<1);}return c;}
static uint16_t u16(const Bytes& b,size_t i){return uint16_t((uint16_t(b[i])<<8)|b[i+1]);}
static void add16(Bytes& b,uint16_t n){b.push_back(n>>8);b.push_back(n&255);}
Bytes binaryFrame(const Bytes& p){if(p.size()>MAX_PAYLOAD)return {};Bytes b={0xaa,0x55};add16(b,uint16_t(p.size()));b.insert(b.end(),p.begin(),p.end());add16(b,crc16(b.data()+2,b.size()-2));return b;}
static bool validWire(const Bytes& b){if(b.empty()||b.size()>MAX_PAYLOAD+6)return false;if(b[0]==0xaa){if(b.size()<6||b[1]!=0x55)return false;size_t n=u16(b,2);return n<=MAX_PAYLOAD&&b.size()==n+6&&crc16(b.data()+2,n+2)==u16(b,b.size()-2);}return b.size()<=MAX_PAYLOAD+1&&b.back()=='\n'&&std::find(b.begin(),b.end()-1,uint8_t('\n'))==b.end()-1;}
static R waitfd(int fd,short events,Deadline d){for(;;){auto left=std::chrono::duration_cast<std::chrono::milliseconds>(d-Clock::now()).count();if(left<=0)return R::TIMEOUT;pollfd p{fd,events,0};int r=poll(&p,1,int(left));if(r<0&&errno==EINTR)continue;if(r==0)return R::TIMEOUT;if(r<0)return R::IO_ERROR;if(p.revents&events)return R::OK;if(p.revents&POLLHUP)return R::DISCONNECTED;return R::IO_ERROR;}}
class SocketAdapter:public ICommunicationAdapter{
protected:
 int fd_=-1; bool datagram_; Deadline deadline()const{return Clock::now()+std::chrono::milliseconds(config_.timeoutMs);}
 R doOpen()override{fd_=socket(AF_INET,datagram_?SOCK_DGRAM:SOCK_STREAM,0);if(fd_<0)return R::IO_ERROR;int flags=fcntl(fd_,F_GETFL,0);if(flags<0||fcntl(fd_,F_SETFL,flags|O_NONBLOCK)<0)return R::IO_ERROR;sockaddr_in a{};a.sin_family=AF_INET;a.sin_port=htons(config_.port);inet_pton(AF_INET,config_.ip.c_str(),&a.sin_addr);int r=connect(fd_,reinterpret_cast<sockaddr*>(&a),sizeof(a));if(r==0)return R::OK;if(errno!=EINPROGRESS)return R::IO_ERROR;auto w=waitfd(fd_,POLLOUT,deadline());if(w!=R::OK)return w;int err=0;socklen_t len=sizeof(err);return getsockopt(fd_,SOL_SOCKET,SO_ERROR,&err,&len)==0&&err==0?R::OK:R::IO_ERROR;}
 void doClose()override{if(fd_>=0){::close(fd_);fd_=-1;}}
 R writeWire(const Bytes& b,Deadline d){size_t off=0;do{auto r=waitfd(fd_,POLLOUT,d);if(r!=R::OK)return r;ssize_t n=::send(fd_,b.data()+off,b.size()-off,MSG_NOSIGNAL);if(n<0&&(errno==EINTR||errno==EAGAIN||errno==EWOULDBLOCK))continue;if(n<=0)return R::IO_ERROR;off+=size_t(n);if(datagram_&&off!=b.size())return R::IO_ERROR;}while(off<b.size());return R::OK;}
 R readN(Bytes& b,size_t n,Deadline d){while(n){auto r=waitfd(fd_,POLLIN,d);if(r!=R::OK)return r;uint8_t tmp[1024];ssize_t k=::recv(fd_,tmp,std::min(n,sizeof(tmp)),0);if(k<0&&(errno==EINTR||errno==EAGAIN||errno==EWOULDBLOCK))continue;if(k==0)return R::DISCONNECTED;if(k<0)return R::IO_ERROR;b.insert(b.end(),tmp,tmp+k);n-=size_t(k);}return R::OK;}
 R doSend(const Bytes& b)override{return validWire(b)?writeWire(b,deadline()):R::INVALID_ARGUMENT;}
 R doReceive(Bytes& b)override{auto d=deadline();if(datagram_){for(;;){auto r=waitfd(fd_,POLLIN,d);if(r!=R::OK)return r;uint8_t tmp[MAX_PAYLOAD+7];ssize_t n=::recv(fd_,tmp,sizeof(tmp),0);if(n<0&&(errno==EINTR||errno==EAGAIN||errno==EWOULDBLOCK))continue;if(n<0)return R::IO_ERROR;b.assign(tmp,tmp+n);break;}}else{auto r=readN(b,1,d);if(r!=R::OK)return r;if(b[0]==0xaa){r=readN(b,3,d);if(r!=R::OK)return r;if(b[1]!=0x55||u16(b,2)>MAX_PAYLOAD)return R::INVALID_FRAME;r=readN(b,u16(b,2)+2,d);if(r!=R::OK)return r;}else{while(b.back()!='\n'){if(b.size()>=MAX_PAYLOAD+1)return R::INVALID_FRAME;r=readN(b,1,d);if(r!=R::OK)return r;}}}return validWire(b)?R::OK:R::INVALID_FRAME;}
public:SocketAdapter(Config c,bool udp):ICommunicationAdapter(std::move(c)),datagram_(udp){}~SocketAdapter()override{doClose();}
};
class TcpAdapter final:public SocketAdapter{public:explicit TcpAdapter(Config c):SocketAdapter(std::move(c),false){}};
class UdpAdapter final:public SocketAdapter{public:explicit UdpAdapter(Config c):SocketAdapter(std::move(c),true){}};
class DoipAdapter final:public SocketAdapter{
 bool pending_=false; static constexpr uint16_t SA=0x0e00,TA=0x1000;
 static Bytes frame(uint16_t t,const Bytes& p){Bytes b={2,0xfd};add16(b,t);uint32_t n=uint32_t(p.size());for(int s=24;s>=0;s-=8)b.push_back(uint8_t(n>>s));b.insert(b.end(),p.begin(),p.end());return b;}
 R readFrame(uint16_t& t,Bytes& p,Deadline d){Bytes h;auto r=readN(h,8,d);if(r!=R::OK)return r;if(h[0]!=2||h[1]!=0xfd)return R::INVALID_FRAME;uint32_t n=(uint32_t(h[4])<<24)|(uint32_t(h[5])<<16)|(uint32_t(h[6])<<8)|h[7];if(n>MAX_PAYLOAD)return R::INVALID_FRAME;t=u16(h,2);p.clear();return readN(p,n,d);}
 R next(uint16_t& t,Bytes& p,Deadline d){for(;;){auto r=readFrame(t,p,d);if(r!=R::OK)return r;if(t!=7)return R::OK;if(!p.empty())return R::INVALID_FRAME;Bytes a;add16(a,SA);r=writeWire(frame(8,a),d);if(r!=R::OK)return r;}}
 R doOpen()override{auto r=SocketAdapter::doOpen();if(r!=R::OK)return r;auto d=deadline();Bytes q;add16(q,SA);q.insert(q.end(),5,0);r=writeWire(frame(5,q),d);if(r!=R::OK)return r;uint16_t t;Bytes p;r=next(t,p,d);if(r!=R::OK)return r;if(t!=6||p.size()!=9||u16(p,0)!=SA||u16(p,2)!=TA)return R::INVALID_FRAME;return p[4]==0x10?R::OK:R::REMOTE_REJECTED;}
 void doClose()override{pending_=false;SocketAdapter::doClose();}
 R doSend(const Bytes& b)override{if(pending_)return R::BUSY;if(b.empty()||b.size()>MAX_PAYLOAD-4||(b.size()>=2&&b[0]==0x3e&&b[1]==0x80))return R::INVALID_ARGUMENT;Bytes p;add16(p,SA);add16(p,TA);p.insert(p.end(),b.begin(),b.end());auto r=writeWire(frame(0x8001,p),deadline());if(r==R::OK)pending_=true;return r;}
 R doReceive(Bytes& b)override{if(!pending_)return R::INVALID_ARGUMENT;auto d=deadline();uint16_t t;Bytes p;auto r=next(t,p,d);if(r!=R::OK)return r;if(p.size()<5||u16(p,0)!=TA||u16(p,2)!=SA)return R::INVALID_FRAME;if(t==0x8003){pending_=false;return R::REMOTE_REJECTED;}if(t!=0x8002||p[4]!=0)return R::INVALID_FRAME;r=next(t,p,d);if(r!=R::OK)return r;if(t!=0x8001||p.size()<5||u16(p,0)!=TA||u16(p,2)!=SA)return R::INVALID_FRAME;b.assign(p.begin()+4,p.end());pending_=false;return R::OK;}
public:explicit DoipAdapter(Config c):SocketAdapter(std::move(c),false){}~DoipAdapter()override{doClose();}
};
class MockAdapter final:public ICommunicationAdapter{Bytes queued_;bool has_=false;
 R doOpen()override{return R::OK;}void doClose()override{queued_.clear();has_=false;}
 R doSend(const Bytes& b)override{if(b.empty()||b.size()>MAX_PAYLOAD)return R::INVALID_ARGUMENT;if(has_)return R::BUSY;queued_=b;has_=true;return R::OK;}
 R doReceive(Bytes& b)override{if(!has_)return R::TIMEOUT;b=std::move(queued_);has_=false;return R::OK;}
public:explicit MockAdapter(Config c):ICommunicationAdapter(std::move(c)){} };
class DisabledAdapter final:public ICommunicationAdapter{R doOpen()override{return R::UNSUPPORTED;}void doClose()override{}R doSend(const Bytes&)override{return R::UNSUPPORTED;}R doReceive(Bytes&)override{return R::UNSUPPORTED;}
public:explicit DisabledAdapter(Config c):ICommunicationAdapter(std::move(c)){status_=Status::DISABLED;}};
std::unique_ptr<ICommunicationAdapter> makeHardwareAdapter(Config c);
std::unique_ptr<ICommunicationAdapter> makeEspAdapter(Config c);
std::unique_ptr<ICommunicationAdapter> makeAdapter(Config c){switch(c.protocol){case Protocol::TCP:return std::make_unique<TcpAdapter>(c);case Protocol::UDP:return std::make_unique<UdpAdapter>(c);case Protocol::DOIP:return std::make_unique<DoipAdapter>(c);case Protocol::UART_MOCK:case Protocol::I2C_MOCK:return std::make_unique<MockAdapter>(c);case Protocol::UART_MODBUS:case Protocol::I2C_REGISTER:return makeHardwareAdapter(c);case Protocol::SPI:case Protocol::ESP_UART:case Protocol::ESP_I2C:case Protocol::ESP_TCP:case Protocol::ESP_UDP:return makeEspAdapter(c);case Protocol::CAN:return std::make_unique<DisabledAdapter>(c);}return nullptr;}
}
