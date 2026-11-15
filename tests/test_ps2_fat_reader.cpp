#include "resources/ps2_fat_reader.h"
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <string>
#include <unistd.h>
#include <vector>

namespace {
void put32(std::vector<uint8_t>& out, uint32_t value) {
    out.push_back(static_cast<uint8_t>(value));
    out.push_back(static_cast<uint8_t>(value >> 8));
    out.push_back(static_cast<uint8_t>(value >> 16));
    out.push_back(static_cast<uint8_t>(value >> 24));
}
std::vector<uint8_t> record(uint32_t self, uint32_t offset, uint32_t size, const std::string& path) {
    std::vector<uint8_t> out;
    put32(out, self); put32(out, offset); put32(out, size); put32(out, 0);
    put32(out, static_cast<uint32_t>(path.size() + 1));
    out.insert(out.end(), path.begin(), path.end()); out.push_back(0);
    return out;
}
std::string parse(const std::vector<uint8_t>& bytes, bool& ok) {
    char name[] = "/tmp/tmnt-ps2-fat-XXXXXX";
    const int fd = mkstemp(name);
    assert(fd >= 0);
    assert(write(fd, bytes.data(), bytes.size()) == static_cast<ssize_t>(bytes.size()));
    tmnt::resources::Ps2FatReader reader;
    tmnt::resources::Ps2FatReport report;
    std::string error;
    ok = reader.parseFd(fd, bytes.size(), report, error);
    close(fd); unlink(name);
    return ok ? tmnt::resources::Ps2FatReader::formatReport(report, UINT64_MAX) : error;
}
std::string parseRange(const std::vector<uint8_t>& bytes, uint64_t base, bool& ok) {
    char name[] = "/tmp/tmnt-ps2-fat-range-XXXXXX";
    const int fd = mkstemp(name);
    assert(fd >= 0);
    std::vector<uint8_t> wrapped;
    if (base < 1024 * 1024) wrapped.assign(static_cast<size_t>(base), 0xa5);
    wrapped.insert(wrapped.end(), bytes.begin(), bytes.end());
    assert(write(fd, wrapped.data(), wrapped.size()) == static_cast<ssize_t>(wrapped.size()));
    tmnt::resources::Ps2FatReader reader;
    tmnt::resources::Ps2FatReport report;
    std::string error;
    ok = reader.parseFdRange(fd, base, bytes.size(), report, error);
    close(fd); unlink(name);
    return ok ? tmnt::resources::Ps2FatReader::formatReport(report, UINT64_MAX) : error;
}
}

int main() {
    auto a = record(0, 0, 123, "sound/1.sb1");
    auto b = record(static_cast<uint32_t>(a.size()), 123, 456, "sound/2.sb1");
    a.insert(a.end(), b.begin(), b.end());
    bool ok = false;
    const std::string valid = parse(a, ok);
    assert(ok);
    assert(valid.find("записей: 2") != std::string::npos);
    assert(valid.find("BIG: 579 байт") != std::string::npos);
    assert(valid.find("sound/2.sb1") != std::string::npos);

    auto badOffset = record(1, 0, 10, "sound/bad.sb1");
    const std::string offsetError = parse(badOffset, ok);
    assert(!ok && offsetError.find("не совпадает") != std::string::npos);

    auto traversal = record(0, 0, 10, "../outside.bin");
    const std::string pathError = parse(traversal, ok);
    assert(!ok && pathError.find("переход") != std::string::npos);

    auto truncated = record(0, 0, 10, "sound/a.sb1");
    truncated.pop_back();
    const std::string truncatedError = parse(truncated, ok);
    assert(!ok && truncatedError.find("длина имени") != std::string::npos);

    const std::string ranged = parseRange(record(0, 0, 10, "sound/range.sb1"), 777, ok);
    assert(ok && ranged.find("sound/range.sb1") != std::string::npos);
    const std::string overflow = parseRange(record(0, 0, 10, "sound/a.sb1"), UINT64_MAX - 5, ok);
    assert(!ok && overflow.find("переполняет") != std::string::npos);
    std::puts("PS2 SOUNDPS2.FAT reader tests passed");
    return 0;
}
