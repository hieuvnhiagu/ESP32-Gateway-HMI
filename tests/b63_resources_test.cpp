#include "B63Resources.h"
#include <cassert>
#include <iostream>
int main(){using namespace b63;
 std::istringstream a("cpu 100 20 30 400 50 6 7 8 900 800\n");auto c=cpu(a);assert(c&&c->total==621&&c->idle==450);
 std::istringstream bad("cpu 1 2\n");assert(!cpu(bad));
 assert(procTicks("99 (name with ) parenthesis) S 1 2 3 4 5 6 7 8 9 10 125 75 0 0")==200);
 assert(!procTicks("bad"));assert(pct(150,100,200)==25);assert(pct(10,10,10)==0);assert(!pct(1,2,100));assert(!pct(2,1,0));assert(!pct(12,1,5));
 std::istringstream mem("MemTotal: 4096 kB\nMemAvailable: 2048 kB\n");assert(kibField(mem,"MemAvailable:")==2097152);
 std::istringstream missing("MemFree: 500 kB\n");assert(!kibField(missing,"MemAvailable:"));
 assert(num(D{})=="null");assert(num(U{})=="null");assert(num(D{0})=="0.00");
 Monitor m;std::this_thread::sleep_for(std::chrono::milliseconds(2300));std::cout<<m.json()<<'\n';
}
