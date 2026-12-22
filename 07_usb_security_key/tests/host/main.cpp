// Desktop-only, in-memory CTAP interoperability fixture. No USB or NVS.
#include "Arduino.h"
#include "../../Authenticator.h"
#include <cstdio>
#include <iostream>
#include <string>
static bool approve=false;
namespace key {
bool cancelled(){return false;}
Error touch(bool){return approve ? OK : TIMEOUT;}
}
int main() {
  if (!key::begin()) return 1;
  std::string line;
  while (std::getline(std::cin,line)) {
    uint8_t req[key::MAX_MSG],resp[key::MAX_MSG];
    if (line.size()<3 || line.size()%2==0 || line.size()>2*sizeof req+1) return 2;
    approve=line[0]=='+';
    for (size_t i=0;i<line.size()/2;++i)
      req[i]=std::stoi(line.substr(1+2*i,2),nullptr,16);
    size_t n=key::transact(1,req,line.size()/2,resp);
    for (size_t i=0;i<n;++i) std::printf("%02x",resp[i]);
    std::puts(""); std::fflush(stdout);
  }
}
