#include "ProtocolConverter.h"
#include <iomanip>
#include <sstream>
namespace b50 {
static int digit(char c) { if(c>='0'&&c<='9')return c-'0';if(c>='A'&&c<='F')return c-'A'+10;if(c>='a'&&c<='f')return c-'a'+10;return -1; }
bool decodeHex(const std::string& s,Bytes& out){out.clear();if(s.empty()||s.size()%2||s.size()>MAX_MESSAGE*2)return false;for(size_t i=0;i<s.size();i+=2){int a=digit(s[i]),b=digit(s[i+1]);if(a<0||b<0){out.clear();return false;}out.push_back(uint8_t(a*16+b));}return true;}
std::string hex(const Bytes& b){std::ostringstream o;o<<std::hex<<std::uppercase<<std::setfill('0');for(auto x:b)o<<std::setw(2)<<unsigned(x);return o.str();}
Bytes mailbox(const Bytes& p){if(p.empty()||p.size()>MAX_MESSAGE)return {};Bytes b={0,uint8_t(p.size())};b.insert(b.end(),p.begin(),p.end());b.resize(MAILBOX_BYTES,0);return b;}
Bytes modbusWrite(int base,const Bytes& p){auto b=mailbox(p);if(base<4||base>65536-int(MAILBOX_BYTES/2)||b.empty())return {};Bytes q={1,16,uint8_t(base>>8),uint8_t(base),0,uint8_t(MAILBOX_BYTES/2),uint8_t(MAILBOX_BYTES)};q.insert(q.end(),b.begin(),b.end());return q;}
Bytes i2cWrite(int base,const Bytes& p){auto b=mailbox(p);if(base<1||base>256-int(MAILBOX_BYTES)||b.empty())return {};Bytes q={uint8_t(base)};q.insert(q.end(),b.begin(),b.end());return q;}
}
