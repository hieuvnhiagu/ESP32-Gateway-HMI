#include "B62Sha256.h"
#include <openssl/sha.h>
#include <cassert>
#include <vector>
#include <cstdio>
#include <algorithm>
int main(){
 size_t count=0;
 for(size_t n: {size_t(0),size_t(1),size_t(3),size_t(55),size_t(56),size_t(57),size_t(63),size_t(64),size_t(65),size_t(127),size_t(128),size_t(129),size_t(1023),size_t(1024),size_t(1025),size_t(65536),size_t(655360),size_t(1000000)}){
   std::vector<uint8_t> v(n);for(size_t i=0;i<n;++i)v[i]=uint8_t((i*37+i/13)%256);
   uint8_t ref[32]; SHA256(v.data(),v.size(),ref);
   for(size_t step: {size_t(1),size_t(7),size_t(63),size_t(64),size_t(65),size_t(1024),size_t(4096)}){
     b62crypto::Sha256 hash;uint8_t got[32];for(size_t i=0;i<n;i+=step)hash.update(v.data()+i,std::min(step,n-i));hash.finish(got);assert(memcmp(ref,got,32)==0);++count;
   }
 }
 std::printf("PASS: %zu SHA-256 streaming cases vs OpenSSL (0 to 1000000 bytes, variable chunks)\n",count);
}
