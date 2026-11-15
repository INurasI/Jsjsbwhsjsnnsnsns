#include "resources/ps2_iso_reader.h"
#include "resources/ps2_big_reader.h"
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <unistd.h>
#include <vector>

namespace {
constexpr size_t kBlock = 2048;
constexpr uint32_t kDiscBlocks = 900;
constexpr uint32_t kBfBytes = 1600000;
void putLeBe32(uint8_t* p, uint32_t value) {
    p[0] = value; p[1] = value >> 8; p[2] = value >> 16; p[3] = value >> 24;
    p[4] = value >> 24; p[5] = value >> 16; p[6] = value >> 8; p[7] = value;
}
void putLeBe16(uint8_t* p, uint16_t value) {
    p[0] = value; p[1] = value >> 8; p[2] = value >> 8; p[3] = value;
}
void put32(uint8_t* p, uint32_t value) {
    p[0] = value; p[1] = value >> 8; p[2] = value >> 16; p[3] = value >> 24;
}
size_t dirRecord(uint8_t* p, uint32_t lba, uint32_t bytes, uint8_t flags, const std::string& name) {
    const size_t padding = name.size() % 2 == 0 ? 1 : 0;
    const size_t size = 33 + name.size() + padding;
    std::memset(p, 0, size);
    p[0] = static_cast<uint8_t>(size);
    putLeBe32(p + 2, lba);
    putLeBe32(p + 10, bytes);
    p[25] = flags;
    putLeBe16(p + 28, 1);
    p[32] = static_cast<uint8_t>(name.size());
    std::memcpy(p + 33, name.data(), name.size());
    return size;
}
std::vector<uint8_t> makeIso() {
    std::vector<uint8_t> iso(kDiscBlocks * kBlock, 0);
    uint8_t* pvd = iso.data() + 16 * kBlock;
    pvd[0] = 1; std::memcpy(pvd + 1, "CD001", 5); pvd[6] = 1;
    std::memcpy(pvd + 40, "TMNT_TEST_DISC", 14);
    putLeBe32(pvd + 80, kDiscBlocks);
    putLeBe16(pvd + 128, kBlock);
    uint8_t rootId = 0;
    (void)dirRecord(pvd + 156, 20, kBlock, 2, std::string(1, static_cast<char>(rootId)));
    uint8_t* term = iso.data() + 17 * kBlock;
    term[0] = 255; std::memcpy(term + 1, "CD001", 5); term[6] = 1;

    uint8_t* root = iso.data() + 20 * kBlock;
    size_t pos = 0;
    pos += dirRecord(root + pos, 20, kBlock, 2, std::string(1, '\0'));
    pos += dirRecord(root + pos, 20, kBlock, 2, std::string(1, '\1'));
    pos += dirRecord(root + pos, 21, 64, 0, "SYSTEM.CNF;1");
    pos += dirRecord(root + pos, 22, 128, 0, "SLUS_215.95;1");
    pos += dirRecord(root + pos, 23, kBlock, 2, "DATA");
    const std::string fatName = "SOUNDPS2.FAT;1";
    const std::string bigName = "SOUNDPS2.BIG;1";
    pos += dirRecord(root + pos, 25, 20 + 15, 0, fatName);
    pos += dirRecord(root + pos, 26, 128, 0, bigName);
    const std::string cnf = "BOOT2 = cdrom0:\\SLUS_215.95;1\nVER = 1.01\nVMODE = NTSC\n";
    std::memcpy(iso.data() + 21 * kBlock, cnf.data(), cnf.size());
    std::memcpy(iso.data() + 22 * kBlock, "ELF-TEST", 8);

    uint8_t* bf = iso.data() + 24 * kBlock;
    std::memcpy(bf, "BIG\0", 4); put32(bf + 4, 0x2a); put32(bf + 8, 1);
    put32(bf + 0x44, 1590000); // first resource payload offset
    put32(bf + 1590000, kBfBytes - 1590000 - 4); // observed length prefix = payload bytes - 4
    put32(bf + 0x182670 + 12, 3); // opaque file-table field (often folder index)
    std::memcpy(bf + 0x182670 + 20, "0123456789ABCDEF0123456789ABCDEF", 32);
    std::memcpy(bf + 0x182670 + 88, "model_player.bin", 16);

    uint8_t* fat = iso.data() + 25 * kBlock;
    const std::string audioPath = "sound/test.sb1";
    put32(fat, 0); put32(fat + 4, 0); put32(fat + 8, 100); put32(fat + 12, 0);
    put32(fat + 16, static_cast<uint32_t>(audioPath.size() + 1));
    std::memcpy(fat + 20, audioPath.c_str(), audioPath.size() + 1);
    uint8_t* data = iso.data() + 23 * kBlock;
    size_t dpos = 0;
    dpos += dirRecord(data + dpos, 23, kBlock, 2, std::string(1, '\0'));
    dpos += dirRecord(data + dpos, 20, kBlock, 2, std::string(1, '\1'));
    dpos += dirRecord(data + dpos, 24, kBfBytes, 0, "TURTLES.BF;1");
    return iso;
}
std::string run(const std::vector<uint8_t>& bytes, bool& ok) {
    char temp[] = "/tmp/tmnt-ps2-iso-XXXXXX";
    const int fd = mkstemp(temp);
    assert(fd >= 0);
    assert(write(fd, bytes.data(), bytes.size()) == static_cast<ssize_t>(bytes.size()));
    tmnt::resources::Ps2IsoReader reader;
    tmnt::resources::Ps2IsoReport report;
    std::string error;
    ok = reader.inspectFd(fd, bytes.size(), report, error);
    close(fd); unlink(temp);
    return ok ? tmnt::resources::Ps2IsoReader::formatReport(report) : error;
}
}
int main() {
    bool ok = false;
    const std::string report = run(makeIso(), ok);
    if (!ok) std::fprintf(stderr, "ISO parse error: %s\\n", report.c_str());
    assert(ok);
    assert(report.find("TMNT_TEST_DISC") != std::string::npos);
    assert(report.find("BOOT2 из SYSTEM.CNF") != std::string::npos);
    assert(report.find("SLUS_215.95;1") != std::string::npos);
    assert(report.find("SYSTEM.CNF;1") != std::string::npos);
    assert(report.find("DATA/") != std::string::npos);
    assert(report.find("DATA/TURTLES.BF;1") != std::string::npos);
    assert(report.find("ресурсов: 1") != std::string::npos);
    assert(report.find("0123456789ABCDEF0123456789ABCDEF") != std::string::npos);
    assert(report.find("model_player.bin") != std::string::npos);
    assert(report.find("hex-подобные строки на +20") != std::string::npos);
    assert(report.find("прежняя трактовка их как имени и hash была неверной") != std::string::npos);
    assert(report.find("len+4? | первые байты") != std::string::npos);
    assert(report.find(" | да | ") != std::string::npos);
    assert(report.find("sound/test.sb1") != std::string::npos);
    assert(report.find("Проверка диапазонов FAT: пройдена") != std::string::npos);
    assert(report.find("не распаковывались") != std::string::npos);

    auto invalid = makeIso();
    invalid[16 * kBlock + 1] = 'X';
    const std::string error = run(invalid, ok);
    assert(!ok && error.find("ISO9660") != std::string::npos);

    auto mismatchedVolume = makeIso();
    mismatchedVolume[16 * kBlock + 84] ^= 1;
    const std::string volumeError = run(mismatchedVolume, ok);
    assert(!ok && volumeError.find("тома") != std::string::npos);

    auto unsupportedBig = makeIso();
    put32(unsupportedBig.data() + 24 * kBlock + 4, 0x24);
    const std::string bigError = run(unsupportedBig, ok);
    assert(ok && bigError.find("BIG 0x2a") != std::string::npos);

    auto extractionIso = makeIso();
    uint8_t* extractionBf = extractionIso.data() + 24 * kBlock;
    put32(extractionBf + 8, 2);
    put32(extractionBf + 0x44, 1585000);
    put32(extractionBf + 0x44 + 8, 1590000);
    put32(extractionBf + 1585000, 4996);
    char sourcePath[] = "/tmp/tmnt-ps2-source-XXXXXX";
    char outputPath[] = "/tmp/tmnt-ps2-output-XXXXXX";
    const int sourceFd = mkstemp(sourcePath);
    const int outputFd = mkstemp(outputPath);
    assert(sourceFd >= 0 && outputFd >= 0);
    assert(write(sourceFd, extractionIso.data(), extractionIso.size()) == static_cast<ssize_t>(extractionIso.size()));
    tmnt::resources::Ps2BigReader bigReader;
    std::vector<uint8_t> readEntry;
    std::string readEntryError;
    assert(bigReader.readEntryFdRange(sourceFd, 24 * kBlock, kBfBytes, 0, readEntry, readEntryError));
    assert(readEntry.size() == 5000 && readEntry[0] == static_cast<uint8_t>(4996));
    uint32_t copied = 0;
    std::string extractError;
    assert(bigReader.copyEntryFdRange(sourceFd, 24 * kBlock, kBfBytes, 0, outputFd, copied, extractError));
    assert(copied == 5000);
    assert(lseek(outputFd, 0, SEEK_END) == static_cast<off_t>(copied));
    uint8_t extractedPrefix[4]{};
    assert(pread(outputFd, extractedPrefix, sizeof(extractedPrefix), 0) == sizeof(extractedPrefix));
    assert(extractedPrefix[0] == static_cast<uint8_t>(copied - 4));
    assert(!bigReader.copyEntryFdRange(sourceFd, 24 * kBlock, kBfBytes, 2, outputFd, copied, extractError));
    close(sourceFd); close(outputFd); unlink(sourcePath); unlink(outputPath);
    std::puts("PS2 ISO9660 reader tests passed");
    return 0;
}
