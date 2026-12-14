#include "B65Files.h"
#include <cassert>
#include <iostream>
int main(){using namespace b65;assert(allowance(0,4096)==0);assert(allowance(RESERVE,4096)==0);assert(allowance(RESERVE+4095,4096)==0);assert(allowance(RESERVE+4096,4096)==4096);assert(allowance(RESERVE+8*1024*1024+4096,4096)==8*1024*1024+4096);assert(allowance(10ull*1024*1024*1024,4096)==MAX_FILE);assert(allowance(10ull*1024*1024*1024,0)==0);std::cout<<"PASS: seven capacity boundary cases (reserve, block rounding, former 8 MiB, HTTP cap)\n";}
