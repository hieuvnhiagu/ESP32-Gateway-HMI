#pragma once
#include <map>
#include <vector>
#include <string>
#include <algorithm>
#include <memory>
inline std::map<std::string,std::string> fsData;
inline bool fsReady=false,fsFormatted=false;
class File {std::string p;size_t pos=0;bool good=false,dir=false;std::vector<std::string> names;public:
 File()=default;File(std::string n,bool write=false):p(n),good(true),dir(n=="/"){if(dir){for(auto& x:fsData)names.push_back(x.first);}else if(write)fsData[n]="";else good=fsData.count(n);}
 explicit operator bool() const{return good;} const char* name(){return p.c_str();} size_t size(){return good&&!dir?fsData[p].size():0;} bool available(){return pos<size();} size_t read(uint8_t* b,size_t n){n=std::min(n,size()-pos);memcpy(b,fsData[p].data()+pos,n);pos+=n;return n;}size_t write(const uint8_t* b,size_t n){fsData[p].append((const char*)b,n);return n;}File openNextFile(){return pos<names.size()?File(names[pos++]):File();}void close(){good=false;}
};
struct StubSPIFFS{bool begin(bool){return fsReady=fsFormatted;}bool format(){fsData.clear();fsFormatted=true;return true;}size_t totalBytes(){return 700000;}size_t usedBytes(){size_t n=0;for(auto& x:fsData)n+=x.second.size();return n;}File open(const char* p,const char* mode="r"){return fsReady?File(p,mode[0]=='w'):File();}bool exists(const char* p){return fsData.count(p);}bool remove(const char* p){return fsData.erase(p);}bool rename(const char* a,const char* b){if(!exists(a)||exists(b))return false;fsData[b]=fsData[a];fsData.erase(a);return true;}};inline StubSPIFFS SPIFFS;
