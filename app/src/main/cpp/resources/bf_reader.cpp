#include "bf_reader.h"
#include <algorithm>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <iomanip>
#include <set>
#include <sstream>
#include <tuple>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>

namespace tmnt::resources {
namespace {
constexpr uint64_t H=68, I=8, M=84;
constexpr uint32_t MAX_CAPACITY=1000000;
uint32_t le32(const uint8_t* p) {
    return uint32_t(p[0]) | (uint32_t(p[1])<<8) | (uint32_t(p[2])<<16) | (uint32_t(p[3])<<24);
}
std::string hex(const uint8_t* p,size_t n) {
    std::ostringstream s; s<<std::hex<<std::setfill('0');
    for(size_t i=0;i<n;i++) s<<std::setw(2)<<unsigned(p[i]);
    return s.str();
}
void add(std::string& s,const std::string& v) { if(!s.empty()) s+="; "; s+=v; }
}
BfType BfReader::detectType(const uint8_t* p,size_t n) {
    if(!p || n<4) return BfType::Unknown;
    if(std::memcmp(p,"BUG\0",4)==0) return BfType::BugVariant;
    if(std::memcmp(p,"BIG\0",4)!=0 || n<8) return BfType::Unknown;
    // Only the observed v37 layout is implemented; unknown versions are refused.
    return le32(p+4)==37 ? BfType::BigV37 : BfType::Unknown;
}
std::string BfReader::typeName(BfType t) {
    switch(t) {
        case BfType::BigV37:return "BIG v37 candidate";
        case BfType::BgeBf:return "BGEBF (not implemented)";
        case BfType::BugVariant:return "BUG variant (not implemented)";
        default:return "Unknown/unsupported";
    }
}
BfReader::~BfReader() { if(fd_>=0) ::close(fd_); }
BfReader::BfReader(BfReader&& other) noexcept
    : fd_(other.fd_), fileSize_(other.fileSize_), baseOffset_(other.baseOffset_), opened_(other.opened_) {
    other.fd_=-1; other.fileSize_=0; other.baseOffset_=0; other.opened_=false;
}
BfReader& BfReader::operator=(BfReader&& other) noexcept {
    if(this!=&other) {
        if(fd_>=0) ::close(fd_);
        fd_=other.fd_; fileSize_=other.fileSize_; baseOffset_=other.baseOffset_; opened_=other.opened_;
        other.fd_=-1; other.fileSize_=0; other.baseOffset_=0; other.opened_=false;
    }
    return *this;
}
bool BfReader::open(const std::string& path,std::string& error) {
    int fd=::open(path.c_str(),O_RDONLY|O_CLOEXEC);
    if(fd<0){error="cannot open file";return false;}
    struct stat st{};
    if(::fstat(fd,&st)!=0 || st.st_size<0){::close(fd);error="cannot determine file size";return false;}
    if(fd_>=0) ::close(fd_);
    fd_=fd; fileSize_=static_cast<uint64_t>(st.st_size); baseOffset_=0; opened_=true; return true;
}
bool BfReader::openFd(int sourceFd,uint64_t sizeHint,std::string& error) {
    if(sourceFd<0){error="invalid file descriptor";return false;}
    int fd=::fcntl(sourceFd,F_DUPFD_CLOEXEC,0);
    if(fd<0){error="cannot duplicate file descriptor";return false;}
    struct stat st{};
    if(::fstat(fd,&st)!=0 || st.st_size<0){::close(fd);error="cannot stat file descriptor";return false;}
    const uint64_t actual=static_cast<uint64_t>(st.st_size);
    if(sizeHint!=UINT64_MAX && actual!=0 && sizeHint!=actual){::close(fd);error="file size hint mismatch";return false;}
    if(fd_>=0) ::close(fd_);
    fd_=fd; fileSize_=sizeHint==UINT64_MAX?actual:sizeHint; baseOffset_=0; opened_=true; return true;
}
bool BfReader::openFdRange(int sourceFd,uint64_t baseOffset,uint64_t length,std::string& error) {
    if(sourceFd<0){error="invalid file descriptor";return false;}
    if(baseOffset>UINT64_MAX-length){error="file range overflows";return false;}
    int fd=::fcntl(sourceFd,F_DUPFD_CLOEXEC,0);
    if(fd<0){error="cannot duplicate file descriptor";return false;}
    struct stat st{};
    if(::fstat(fd,&st)!=0){::close(fd);error="cannot stat file descriptor";return false;}
    if(st.st_size>0){
        const uint64_t actual=static_cast<uint64_t>(st.st_size);
        if(baseOffset>actual || length>actual-baseOffset){::close(fd);error="file range exceeds descriptor";return false;}
    }
    if(fd_>=0) ::close(fd_);
    fd_=fd; fileSize_=length; baseOffset_=baseOffset; opened_=true; return true;
}
bool BfReader::readAt(uint64_t off,void* dst,size_t len) const {
    if(!opened_ || fd_<0 || off>fileSize_ || len>fileSize_-off || baseOffset_>UINT64_MAX-off) return false;
    const uint64_t absolute=baseOffset_+off;
    if(absolute>static_cast<uint64_t>(INT64_MAX) || len>static_cast<uint64_t>(INT64_MAX)-absolute) return false;
    size_t done=0;
    while(done<len) {
        ssize_t n=::pread(fd_,static_cast<uint8_t*>(dst)+done,len-done,static_cast<off_t>(absolute+done));
        if(n<0 && errno==EINTR) continue;
        if(n<=0) return false;
        done+=static_cast<size_t>(n);
    }
    return true;
}
bool BfReader::parseHeader(BfHeader& h,BfDiagnostics& d) {
    h=BfHeader{}; d=BfDiagnostics{};
    if(!opened_){d.errors.push_back("archive is not open");return false;}
    if(fileSize_<H){d.errors.push_back("truncated header: expected 68 bytes");return false;}
    uint8_t b[H]{}; if(!readAt(0,b,sizeof(b))){d.errors.push_back("short header read");return false;}
    h.fileSize=fileSize_; h.magicHex=hex(b,4); h.type=detectType(b,sizeof(b));
    if(h.type!=BfType::BigV37){d.warnings.push_back("unsupported signature/version; layout not guessed");return false;}
    h.version=le32(b+4); h.entryCount=le32(b+8); h.capacity=le32(b+32);
    h.w36=le32(b+36); h.indexOffset=le32(b+52);
    if(h.capacity>MAX_CAPACITY)d.errors.push_back("capacity exceeds safe parser limit");
    if(h.entryCount>h.capacity)d.errors.push_back("entryCount exceeds capacity");
    if(h.entryCount && !h.capacity)d.errors.push_back("non-empty archive has zero capacity");
    h.indexEnd=H+uint64_t(h.entryCount)*I;
    h.metadataBase=H+uint64_t(h.capacity)*I;
    h.metadataEnd=h.metadataBase+uint64_t(h.entryCount)*M;
    if(h.indexEnd>fileSize_)d.errors.push_back("index extends beyond end of file");
    if(h.w36!=1 || h.indexOffset!=H)d.warnings.push_back("metadata descriptor mismatch; names disabled");
    d.headerOk=d.errors.empty(); return d.headerOk;
}
bool BfReader::listEntries(std::vector<BfEntry>& out,size_t limit,BfDiagnostics& d) {
    out.clear(); BfHeader h; BfDiagnostics hd;
    if(!parseHeader(h,hd)){d=std::move(hd);return false;} d=std::move(hd);
    size_t count=std::min<size_t>(h.entryCount,limit);
    if(count<h.entryCount)d.warnings.push_back("entry output limited to "+std::to_string(count)+" of "+std::to_string(h.entryCount));
    std::set<uint32_t> ids;
    std::vector<std::tuple<uint64_t,uint64_t,size_t>> ranges;
    for(size_t i=0;i<count;i++){
        uint8_t raw[8]{}; uint64_t pos=H+uint64_t(i)*I;
        if(!readAt(pos,raw,8)){d.errors.push_back("index entry read failed");return false;}
        BfEntry e; e.blockOffset=le32(raw); e.id=le32(raw+4);
        if(!ids.insert(e.id).second)add(e.diagnostic,"duplicate resource ID");
        uint64_t block=e.blockOffset;
        if(block>fileSize_ || fileSize_-block<4)add(e.diagnostic,"size prefix is outside file");
        else {
            uint8_t sz[4]{}; if(!readAt(block,sz,4))add(e.diagnostic,"size prefix read failed");
            else {
                e.storedSize=le32(sz); uint64_t payload=block+4;
                if(e.storedSize>fileSize_-payload){add(e.diagnostic,"stored payload extends beyond file");e.storedSize=0;}
                else {e.offset=static_cast<uint32_t>(payload);ranges.emplace_back(block,payload+e.storedSize,i);}
            }
        }
        if(h.w36==1 && h.indexOffset==H && block<h.metadataEnd)add(e.diagnostic,"block starts before end of metadata table");
        out.push_back(std::move(e));
    }
    std::sort(ranges.begin(),ranges.end()); bool overlap=false;
    for(size_t i=1;i<ranges.size();i++) if(std::get<0>(ranges[i])<std::get<1>(ranges[i-1])){
        overlap=true; add(out[std::get<2>(ranges[i])].diagnostic,"overlapping resource blocks");
        add(out[std::get<2>(ranges[i-1])].diagnostic,"overlapping resource blocks");
    }
    if(overlap)d.warnings.push_back("overlapping blocks; metadata decoding will be skipped");
    return true;
}
bool BfReader::readMetadata(std::vector<BfEntry>& entries,BfDiagnostics& d) {
    if(entries.empty())return true;
    BfHeader h; BfDiagnostics hd; if(!parseHeader(h,hd)){d=std::move(hd);return false;} d=std::move(hd);
    if(h.w36!=1 || h.indexOffset!=H){d.warnings.push_back("metadata descriptor mismatch; names omitted");return true;}
    if(h.metadataEnd>fileSize_){d.warnings.push_back("metadata table extends beyond file; names omitted");return true;}
    std::vector<std::pair<uint64_t,uint64_t>> ranges;
    for(const auto& e:entries)if(e.storedSize && e.offset>=4)
        ranges.emplace_back(uint64_t(e.offset)-4,uint64_t(e.offset)+e.storedSize);
    std::sort(ranges.begin(),ranges.end());
    for(size_t i=1;i<ranges.size();i++)if(ranges[i].first<ranges[i-1].second){
        d.warnings.push_back("overlapping blocks; metadata omitted");return true;
    }
    for(const auto& r:ranges)if(r.first<h.metadataEnd && r.second>h.metadataBase){
        d.warnings.push_back("resource block intersects metadata; names omitted");return true;
    }
    for(size_t i=0;i<entries.size();i++){
        uint8_t rec[M]{}; uint64_t pos=h.metadataBase+uint64_t(i)*M;
        if(!readAt(pos,rec,sizeof(rec))){d.warnings.push_back("metadata record read failed");continue;}
        uint32_t raw=le32(rec); entries[i].rawSizeMeta=raw&0x7fffffffU;
        entries[i].highBitSet=(raw&0x80000000U)!=0;
        entries[i].metadataWords={le32(rec+4),le32(rec+8),le32(rec+12),le32(rec+16)};
        if(entries[i].highBitSet)add(entries[i].diagnostic,"high bit set; compression not inferred");
        if(entries[i].storedSize && entries[i].rawSizeMeta!=entries[i].storedSize)
            add(entries[i].diagnostic,"metadata raw size differs from stored size");
        const uint8_t* name=rec+20; size_t n=0; while(n<64 && name[n])n++;
        bool valid=n>0 && n<64;
        for(size_t j=0;valid && j<n;j++)valid=name[j]>=0x20 && name[j]<=0x7e;
        if(!valid){add(entries[i].diagnostic,"invalid name field raw="+hex(name,64));entries[i].name.clear();entries[i].hasName=false;}
        else {entries[i].name.assign(reinterpret_cast<const char*>(name),n);entries[i].hasName=true;}
    }
    return true;
}
} // namespace tmnt::resources
