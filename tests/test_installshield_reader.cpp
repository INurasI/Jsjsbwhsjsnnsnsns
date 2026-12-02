#include "resources/installshield_reader.h"
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <unistd.h>
#include <vector>

namespace {
void put32(std::vector<unsigned char>& bytes, size_t offset, unsigned int value) {
    for (unsigned int i = 0; i < 4; ++i) bytes.at(offset + i) = static_cast<unsigned char>(value >> (i * 8));
}

std::vector<unsigned char> makeHeader(unsigned int descriptorOffset = 512,
                                      unsigned int descriptorSize = 15068,
                                      unsigned int fileTableOffset = 0,
                                      unsigned int fileCount = 0,
                                      unsigned int fileTableOffset2 = 0) {
    std::vector<unsigned char> bytes(34288, 0);
    put32(bytes, 0, 0x28635349); // ISc(
    put32(bytes, 4, 0x020004b0); // InstallShield 12.0
    put32(bytes, 8, 0);
    put32(bytes, 12, descriptorOffset);
    put32(bytes, 16, descriptorSize);
    if (descriptorOffset + descriptorSize <= bytes.size() && descriptorSize >= 0x30) {
        const size_t cab = descriptorOffset;
        put32(bytes, cab + 0x0c, fileTableOffset);
        put32(bytes, cab + 0x14, 4);
        put32(bytes, cab + 0x18, 4);
        put32(bytes, cab + 0x28, fileCount);
        put32(bytes, cab + 0x2c, fileTableOffset2);
        if (fileCount && fileTableOffset + 4 <= descriptorSize)
            put32(bytes, cab + fileTableOffset, 0);
    }
    return bytes;
}

std::string inspectFixture(const std::vector<unsigned char>& bytes) {
    char directory[] = "/tmp/tmnt-installshield-XXXXXX";
    assert(mkdtemp(directory) != nullptr);
    const std::string path = std::string(directory) + "/data1.hdr";
    FILE* header = std::fopen(path.c_str(), "wb");
    assert(header != nullptr);
    assert(std::fwrite(bytes.data(), 1, bytes.size(), header) == bytes.size());
    std::fclose(header);
    const std::string report = tmnt::resources::inspectInstallShieldSet(path);
    unlink(path.c_str());
    rmdir(directory);
    return report;
}

std::string inspectOversizedSparseHeader() {
    char directory[] = "/tmp/tmnt-installshield-XXXXXX";
    assert(mkdtemp(directory) != nullptr);
    const std::string path = std::string(directory) + "/data1.hdr";
    FILE* header = std::fopen(path.c_str(), "wb");
    assert(header != nullptr);
    assert(fseek(header, 64L * 1024L * 1024L, SEEK_SET) == 0);
    assert(std::fputc(0, header) != EOF);
    std::fclose(header);
    const std::string report = tmnt::resources::inspectInstallShieldSet(path);
    unlink(path.c_str());
    rmdir(directory);
    return report;
}
}

int main() {
    const std::string invalidSignature = inspectFixture(
        std::vector<unsigned char>{'n', 'o', 't', ' ', 'I', 'S'});
    assert(invalidSignature.find("InstallShield open failed") != std::string::npos);

    // Mirrors the supplied PC installer header's fixed metadata. The zero-count
    // tables are structurally safe but intentionally not a real game inventory.
    const std::string pcHeaderShape = inspectFixture(makeHeader());
    assert(pcHeaderShape.find("InstallShield open failed") != std::string::npos);

    const std::string descriptorPastEof = inspectFixture(makeHeader(34280, 15068));
    assert(descriptorPastEof.find("InstallShield open failed") != std::string::npos);

    // A descriptor may fit in the file while a referenced table does not fit
    // inside that descriptor; reject before allocating or dereferencing it.
    const std::string tablePastDescriptor = inspectFixture(makeHeader(512, 15068, 15064, 1, 0));
    assert(tablePastDescriptor.find("InstallShield open failed") != std::string::npos);

    const std::string oversizedHeader = inspectOversizedSparseHeader();
    assert(oversizedHeader.find("InstallShield open failed") != std::string::npos);

    std::puts("InstallShield reader validates bounded header and table ranges");
    return 0;
}
