// Linux test: real small tmpfs, no disk-filling writes.
#include "B65Files.h"
#include <cassert>
#include <iostream>
int main(){using namespace b65;char dir[]="/dev/shm/b653-test-XXXXXX";if(!mkdtemp(dir)){std::cout<<"SKIP: no writable /dev/shm\n";return 0;}setenv("B65_FILE_DIR",dir,1);Space s;assert(readSpace(dir,s));if(s.limit>=MAX_FILE){rmdir(dir);std::cout<<"SKIP: transport ceiling binds\n";return 0;}
 Store store;int fd[2];assert(socketpair(AF_UNIX,SOCK_STREAM,0,fd)==0);std::thread t([&]{store.ingest(fd[1],"test-token");close(fd[1]);});assert(sendLine(fd[0],"FILE65 test-token "+std::to_string(s.limit+1)+" too-big.bin"));std::string reply;assert(line(fd[0],reply,1024,Clock::now()+std::chrono::seconds(5)));assert(reply==err("PI4_NO_SPACE"));close(fd[0]);t.join();assert(rmdir(dir)==0);std::cout<<"PASS: real tmpfs capacity rejection at dynamic limit + 1; no file created\n";
}
