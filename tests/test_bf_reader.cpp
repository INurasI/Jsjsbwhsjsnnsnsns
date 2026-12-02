#include "resources/bf_reader.h"
#include "resources/virtus_reader.h"
#include <cassert>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>
#include <fcntl.h>
#include <unistd.h>
using namespace tmnt::resources;
namespace fs=std::filesystem;
static void put32(std::vector<uint8_t>& b,size_t p,uint32_t v){
 b[p]=uint8_t(v);b[p+1]=uint8_t(v>>8);b[p+2]=uint8_t(v>>16);b[p+3]=uint8_t(v>>24);
}
static fs::path make(const fs::path& dir,const std::string& name,uint32_t version=37,bool overlap=false,bool bad=false){
 const size_t meta=84, blocks=meta+168; std::vector<uint8_t>b(blocks+16,0);
 b[0]='B';b[1]='I';b[2]='G';put32(b,4,version);put32(b,8,2);put32(b,32,2);put32(b,36,1);put32(b,52,68);
 uint32_t a=uint32_t(blocks),c=overlap?a:a+8;
 put32(b,68,bad?0xfffffff0U:a);put32(b,72,11);put32(b,76,c);put32(b,80,12);
 put32(b,a,4);b[a+4]='A';b[a+5]='B';b[a+6]='C';b[a+7]='D';
 put32(b,c,4);b[c+4]='E';b[c+5]='F';b[c+6]='G';b[c+7]='H';
 for(int i=0;i<2;i++){size_t m=meta+i*84;put32(b,m,4);std::string n=i?"beta":"alpha";for(size_t j=0;j<n.size();j++)b[m+20+j]=uint8_t(n[j]);}
 fs::path p=dir/name;std::ofstream f(p,std::ios::binary);f.write(reinterpret_cast<const char*>(b.data()),b.size());return p;
}
static BfReader open(const fs::path&p){BfReader r;std::string e;assert(r.open(p.string(),e));return r;}
int main(){
 auto dir=fs::temp_directory_path()/"tmnt_bf_reader_tests";fs::create_directories(dir);
 {auto r=open(make(dir,"valid.bf"));BfHeader h;BfDiagnostics d;assert(r.parseHeader(h,d));assert(h.entryCount==2&&h.capacity==2);std::vector<BfEntry>e;assert(r.listEntries(e,10,d));assert(r.readMetadata(e,d));assert(e[0].hasName&&e[0].name=="alpha"&&e[1].name=="beta");}
 {auto r=open(make(dir,"unknown.bf",38));BfHeader h;BfDiagnostics d;assert(!r.parseHeader(h,d));assert(h.type==BfType::Unknown);}
 {auto r=open(make(dir,"bad-range.bf",37,false,true));std::vector<BfEntry>e;BfDiagnostics d;assert(r.listEntries(e,10,d));assert(e[0].storedSize==0&&e[0].diagnostic.find("outside file")!=std::string::npos);}
 {auto r=open(make(dir,"overlap.bf",37,true));std::vector<BfEntry>e;BfDiagnostics d;assert(r.listEntries(e,10,d));assert(r.readMetadata(e,d));assert(!e[0].hasName&&!e[1].hasName);}
 {
  const fs::path inner=make(dir,"range-inner.bf");
  std::ifstream source(inner,std::ios::binary);
  std::vector<uint8_t> payload((std::istreambuf_iterator<char>(source)),{});
  const fs::path wrapped=dir/"range-wrapper.iso";
  {std::ofstream f(wrapped,std::ios::binary);std::vector<uint8_t>prefix(777,0xa5);f.write(reinterpret_cast<const char*>(prefix.data()),prefix.size());f.write(reinterpret_cast<const char*>(payload.data()),payload.size());}
  int fd=::open(wrapped.c_str(),O_RDONLY);assert(fd>=0);
  BfReader r;std::string err;assert(r.openFdRange(fd,777,payload.size(),err));::close(fd);
  BfHeader h;BfDiagnostics d;assert(r.parseHeader(h,d));assert(h.fileSize==payload.size()&&h.entryCount==2);
 }
 {
  fs::path p=dir/"data.virtus"; {std::ofstream f(p,std::ios::binary);f<<"VIRTUS";}
  int fd=::open(p.c_str(),O_RDONLY);assert(fd>=0);
  VirtusReader v;std::string err;assert(v.openFd(fd,6,err));::close(fd);
  VirtusHeader h;VirtusDiagnostics d;assert(v.probeHeader(h,d));
  assert(h.hasKnownSignature&&h.fileSize==6);
 }
 fs::remove_all(dir);std::cout<<"C++ archive reader tests: 6/6 passed\n";
}
