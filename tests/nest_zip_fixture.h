#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <openssl/sha.h>

namespace nest_fixture {
  inline std::string Hash(const std::string& bytes){
    unsigned char d[32];
    SHA256(reinterpret_cast<const unsigned char*>(bytes.data()),bytes.size(),d);
    std::string out;
    const char* h="0123456789abcdef";
    for(auto c:d){
      out+=h[c>>4];
      out+=h[c&15];
    }
    return out;
  }
  inline void LE(std::string& s,std::uint32_t n,int bytes){
    for(int i=0;i<bytes;++i)s+=char(n>>(8*i));
  }
  inline std::uint32_t CRC(const std::string& s){
    std::uint32_t n=~0U;
    for(unsigned char c:s){
      n^=c;
      for(int i=0;i<8;++i)n=(n>>1)^((n&1)?0xedb88320:0);
    }
    return ~n;
  }
  inline std::string Zip(const std::map<std::string,std::string>& files, bool symlink=false){
    std::string out,central;
    for(const auto& [name,data]:files){
      auto offset=out.size();
      auto crc=CRC(data);
      LE(out,0x04034b50,4);
      LE(out,20,2);
      LE(out,0,2);
      LE(out,0,2);
      LE(out,0,2);
      LE(out,0,2);
      LE(out,crc,4);
      LE(out,data.size(),4);
      LE(out,data.size(),4);
      LE(out,name.size(),2);
      LE(out,0,2);
      out+=name;
      out+=data;
      LE(central,0x02014b50,4);
      LE(central,0x0314,2);
      LE(central,20,2);
      LE(central,0,2);
      LE(central,0,2);
      LE(central,0,2);
      LE(central,0,2);
      LE(central,crc,4);
      LE(central,data.size(),4);
      LE(central,data.size(),4);
      LE(central,name.size(),2);
      LE(central,0,2);
      LE(central,0,2);
      LE(central,0,2);
      LE(central,0,2);
      LE(central,(symlink?0120777u:0100644u)<<16,4);
      LE(central,offset,4);
      central+=name;
    }
    auto offset=out.size();
    out+=central;
    LE(out,0x06054b50,4);
    LE(out,0,2);
    LE(out,0,2);
    LE(out,files.size(),2);
    LE(out,files.size(),2);
    LE(out,central.size(),4);
    LE(out,offset,4);
    LE(out,0,2);
    return out;
  }
}  // namespace nest_fixture
