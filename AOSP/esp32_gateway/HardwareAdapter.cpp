#include "ICommunicationAdapter.h"
#include "ProtocolConverter.h"
#include <algorithm>
#include <chrono>
#include <thread>
#include <cerrno>
#include <fcntl.h>
#include <poll.h>
#include <termios.h>
#include <sys/ioctl.h>
#include <linux/i2c.h>
#include <linux/i2c-dev.h>
#include <unistd.h>
namespace b47 {
using R=Result; using Clock=std::chrono::steady_clock;
static uint16_t crc(const Bytes& b,size_t n){uint16_t c=0xffff;for(size_t i=0;i<n;++i){c^=b[i];for(int j=0;j<8;++j)c=(c&1)?uint16_t((c>>1)^0xa001):uint16_t(c>>1);}return c;}
class Hardware final:public ICommunicationAdapter {
 int fd=-1; Bytes req; bool uart;
 R wait(short ev,Clock::time_point end){for(;;){auto ms=std::chrono::duration_cast<std::chrono::milliseconds>(end-Clock::now()).count();if(ms<=0)return R::TIMEOUT;pollfd p{fd,ev,0};int n=poll(&p,1,int(ms));if(n<0&&errno==EINTR)continue;if(n==0)return R::TIMEOUT;if(n<0)return R::IO_ERROR;if(p.revents&ev)return R::OK;return R::IO_ERROR;}}
 R readN(Bytes& b,size_t n,Clock::time_point end){while(b.size()<n){auto r=wait(POLLIN,end);if(r!=R::OK)return r;uint8_t x[32];auto k=::read(fd,x,std::min(sizeof(x),n-b.size()));if(k<0&&(errno==EAGAIN||errno==EINTR))continue;if(k<=0)return R::IO_ERROR;b.insert(b.end(),x,x+k);}return R::OK;}
 R doOpen()override{fd=::open(config_.device.c_str(),O_RDWR|O_CLOEXEC|O_NOCTTY|O_NONBLOCK);if(fd<0)return R::IO_ERROR;if(!uart)return R::OK;termios t{};if(tcgetattr(fd,&t)!=0)return R::IO_ERROR;cfmakeraw(&t);t.c_cflag=(t.c_cflag&~(CSIZE|PARENB|CSTOPB|CRTSCTS))|CS8|CLOCAL|CREAD;t.c_cc[VMIN]=0;t.c_cc[VTIME]=0;if(cfsetispeed(&t,B9600)||cfsetospeed(&t,B9600)||tcsetattr(fd,TCSANOW,&t)||tcflush(fd,TCIOFLUSH))return R::IO_ERROR;return R::OK;}
 void doClose()override{req.clear();if(fd>=0){::close(fd);fd=-1;}}
 R doSend(const Bytes& b)override{if(!req.empty())return R::BUSY;if(uart){ // only slave 1 FC03/04, registers 0..3, count 1..4
  bool read=b.size()==6&&b[0]==1&&(b[1]==3||b[1]==4)&&b[2]==0&&b[4]==0&&b[5]>0&&unsigned(b[3])+b[5]<=4;
  bool write=config_.mailboxBase>=4&&b.size()==7+b50::MAILBOX_BYTES&&b[0]==1&&b[1]==16&&((int(b[2])<<8)|b[3])==config_.mailboxBase&&b[4]==0&&b[5]==b50::MAILBOX_BYTES/2&&b[6]==b50::MAILBOX_BYTES;
  if(!read&&!write)return R::INVALID_ARGUMENT;
  Bytes wire=b;auto c=crc(wire,wire.size());wire.push_back(uint8_t(c));wire.push_back(uint8_t(c>>8));std::this_thread::sleep_for(std::chrono::milliseconds(5));if(tcflush(fd,TCIFLUSH))return R::IO_ERROR;auto end=Clock::now()+std::chrono::milliseconds(config_.timeoutMs);size_t i=0;while(i<wire.size()){auto r=wait(POLLOUT,end);if(r!=R::OK)return r;auto n=::write(fd,wire.data()+i,wire.size()-i);if(n<0&&(errno==EINTR||errno==EAGAIN))continue;if(n<=0)return R::IO_ERROR;i+=size_t(n);}
 }else if(!(b.size()==2&&b[0]==0&&b[1]==1)&&!(config_.mailboxBase>=1&&b.size()==1+b50::MAILBOX_BYTES&&b[0]==config_.mailboxBase))return R::INVALID_ARGUMENT;
 req=b;return R::OK;}
 R doReceive(Bytes& b)override{if(req.empty())return R::INVALID_ARGUMENT;Bytes q=std::move(req);req.clear();if(!uart){
 if(q.size()>2){ // write once, then read back configured mailbox; no automatic replay
  i2c_msg wr{};wr.addr=0x42;wr.len=uint16_t(q.size());wr.buf=q.data();i2c_rdwr_ioctl_data wd{&wr,1};
  if(ioctl(fd,I2C_RDWR,&wd)!=1)return errno==ETIMEDOUT?R::TIMEOUT:R::IO_ERROR;
  uint8_t reg=q[0];Bytes rb(b50::MAILBOX_BYTES);i2c_msg m[2]{};m[0].addr=0x42;m[0].len=1;m[0].buf=&reg;m[1].addr=0x42;m[1].flags=I2C_M_RD;m[1].len=uint16_t(rb.size());m[1].buf=rb.data();i2c_rdwr_ioctl_data d{m,2};
  if(ioctl(fd,I2C_RDWR,&d)!=2)return errno==ETIMEDOUT?R::TIMEOUT:R::IO_ERROR;
  if(!std::equal(rb.begin(),rb.end(),q.begin()+1))return R::INVALID_FRAME;b=std::move(rb);return R::OK;
 }
 uint8_t reg=q[0],value=0;i2c_msg m[2]{};m[0].addr=0x42;m[0].len=1;m[0].buf=&reg;m[1].addr=0x42;m[1].flags=I2C_M_RD;m[1].len=1;m[1].buf=&value;i2c_rdwr_ioctl_data d{m,2};if(ioctl(fd,I2C_RDWR,&d)!=2)return errno==ETIMEDOUT?R::TIMEOUT:R::IO_ERROR;b={value};return value==0x42?R::OK:R::INVALID_FRAME;}

 auto end=Clock::now()+std::chrono::milliseconds(config_.timeoutMs);auto r=readN(b,3,end);if(r!=R::OK)return r;if(b[0]!=q[0])return R::INVALID_FRAME;bool exception=b[1]==(q[1]|0x80);if(!exception&&(b[1]!=q[1]||(q[1]!=16&&b[2]!=2*q[5])))return R::INVALID_FRAME;r=readN(b,exception?5:(q[1]==16?8:size_t(b[2])+5),end);if(r!=R::OK)return r;if(crc(b,b.size()-2)!=(uint16_t(b[b.size()-2])|(uint16_t(b.back())<<8)))return R::INVALID_FRAME;if(exception)return R::REMOTE_REJECTED;if(q[1]==16){if(!std::equal(b.begin(),b.begin()+6,q.begin()))return R::INVALID_FRAME;b.resize(6);return R::OK;}Bytes data(b.begin()+3,b.end()-2);b=std::move(data);return R::OK;}
public:explicit Hardware(Config c):ICommunicationAdapter(std::move(c)),uart(config_.protocol==Protocol::UART_MODBUS){}~Hardware()override{doClose();}
};
std::unique_ptr<ICommunicationAdapter> makeHardwareAdapter(Config c){if(c.device.empty())return nullptr;return std::make_unique<Hardware>(std::move(c));}
}
