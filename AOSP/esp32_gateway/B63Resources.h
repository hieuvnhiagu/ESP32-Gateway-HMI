#pragma once
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <deque>
#include <fstream>
#include <iomanip>
#include <locale>
#include <mutex>
#include <optional>
#include <sstream>
#include <string>
#include <thread>
#include <condition_variable>
#include <sys/statvfs.h>
#include <unistd.h>

// Read-only sampler. CPU percentages use aggregate /proc/stat capacity, not one core.
namespace b63 {
using U=std::optional<uint64_t>;
using D=std::optional<double>;
using Clock=std::chrono::steady_clock;
struct Cpu { uint64_t total=0,idle=0; };
inline std::optional<Cpu> cpu(std::istream& in) {
    std::string line,tag; if(!std::getline(in,line))return {};
    std::istringstream s(line); uint64_t v[8]{};
    if(!(s>>tag)||tag!="cpu")return {};
    for(int i=0;i<4;++i)if(!(s>>v[i]))return {};
    for(int i=4;i<8;++i)if(!(s>>v[i]))break;
    Cpu c; for(auto n:v)c.total+=n; c.idle=v[3]+v[4]; return c;
}
inline U procTicks(const std::string& line) {
    auto end=line.rfind(')'); if(end==std::string::npos)return {};
    std::istringstream s(line.substr(end+1));std::string word;
    // state = field 3; utime/stime = fields 14/15.
    for(int i=3;i<14;++i)if(!(s>>word))return {};
    uint64_t u=0,k=0;if(!(s>>u>>k))return {};return u+k;
}
inline D pct(uint64_t now,uint64_t old,uint64_t denom) {
    if(!denom||now<old||now-old>denom)return {};
    return 100.0*double(now-old)/double(denom);
}
inline U kibField(std::istream& in,const std::string& key) {
    std::string line;while(std::getline(in,line)){std::istringstream s(line);std::string k,unit;uint64_t n;if(s>>k>>n>>unit && k==key && unit=="kB")return n*1024;}return {};
}
inline U field(const char* path,const char* key){std::ifstream f(path);return kibField(f,key);}
inline D temperature() {
    // Read CPU/SoC-labelled thermal zone only. Do not substitute GPU/battery.
    for(int i=0;i<64;++i){std::string base="/sys/class/thermal/thermal_zone"+std::to_string(i)+"/";std::ifstream f(base+"type");std::string t;std::getline(f,t);
        if(t.find("cpu")==std::string::npos && t.find("soc")==std::string::npos && t.find("bcm2711")==std::string::npos)continue;
        std::ifstream v(base+"temp");double m;if(v>>m && std::isfinite(m) && m>=-40000 && m<=150000)return m/1000.0;
    }return {};
}
struct Sample {uint64_t sec=0;D system,process,ramPct,temp,uptime;U ram,available,rss,fs,fsFree;};
inline std::string num(U v){return v?std::to_string(*v):"null";}
inline std::string num(D v){if(!v||!std::isfinite(*v))return "null";std::ostringstream o;o.imbue(std::locale::classic());o<<std::fixed<<std::setprecision(2)<<*v;return o.str();}
class Monitor {
    const Clock::time_point start=Clock::now();std::mutex mu;std::condition_variable cv;bool stop=false;std::deque<Sample> history;std::optional<Cpu> prev;U prevProc;std::thread worker;
    Sample read(){Sample x;x.sec=std::chrono::duration_cast<std::chrono::seconds>(Clock::now()-start).count();
        std::ifstream f("/proc/stat");auto c=cpu(f);std::ifstream p("/proc/self/stat");std::string line;std::getline(p,line);auto ticks=procTicks(line);
        if(c&&prev&&c->total>prev->total){auto dt=c->total-prev->total;auto idle=pct(c->idle,prev->idle,dt);if(idle)x.system=100-*idle;if(ticks&&prevProc)x.process=pct(*ticks,*prevProc,dt);}
        prev=c;prevProc=ticks;
        x.ram=field("/proc/meminfo","MemTotal:");x.available=field("/proc/meminfo","MemAvailable:");x.rss=field("/proc/self/status","VmRSS:");
        if(x.ram&&x.available&&*x.ram>0&&*x.available<=*x.ram)x.ramPct=100.0*double(*x.ram-*x.available)/double(*x.ram);
        struct statvfs st{};if(statvfs("/data",&st)==0){x.fs=uint64_t(st.f_blocks)*st.f_frsize;x.fsFree=uint64_t(st.f_bavail)*st.f_frsize;}
        x.temp=temperature();std::ifstream up("/proc/uptime");double u;if(up>>u&&std::isfinite(u)&&u>=0)x.uptime=u;return x;
    }
    void run(){for(;;){auto x=read();std::unique_lock<std::mutex> lk(mu);history.push_back(x);if(history.size()>60)history.pop_front();if(cv.wait_for(lk,std::chrono::seconds(1),[this]{return stop;}))return;}}
public:
    Monitor():worker([this]{run();}){} ~Monitor(){{std::lock_guard<std::mutex> lk(mu);stop=true;}cv.notify_one();worker.join();}
    Monitor(const Monitor&)=delete;Monitor& operator=(const Monitor&)=delete;
    std::string json(){std::deque<Sample> copy;{std::lock_guard<std::mutex> lk(mu);copy=history;}
        if(copy.empty())return "{\"ok\":false,\"code\":\"SAMPLING\"}";
        const auto& x=copy.back();auto age=std::chrono::duration_cast<std::chrono::seconds>(Clock::now()-start).count()-static_cast<long long>(x.sec);
        std::ostringstream o;o<<"{\"ok\":true,\"schema\":1,\"pid\":"<<getpid()<<",\"sampleAgeSec\":"<<age<<",\"coreUptimeSec\":"<<x.sec<<",\"systemUptimeSec\":"<<num(x.uptime)<<",\"cpuPct\":"<<num(x.system)<<",\"gatewayCpuPct\":"<<num(x.process)<<",\"ramBytes\":"<<num(x.ram)<<",\"ramAvailableBytes\":"<<num(x.available)<<",\"gatewayRssBytes\":"<<num(x.rss)<<",\"ramUsedPct\":"<<num(x.ramPct)<<",\"dataBytes\":"<<num(x.fs)<<",\"dataAvailableBytes\":"<<num(x.fsFree)<<",\"cpuTempC\":"<<num(x.temp)<<",\"history\":[";
        bool first=true;for(const auto& s:copy){if(!first)o<<',';first=false;o<<'['<<s.sec<<','<<num(s.system)<<','<<num(s.process)<<','<<num(s.ramPct)<<']';}o<<"]}";return o.str();
    }
};
inline Monitor& monitor(){static Monitor m;return m;}
}
