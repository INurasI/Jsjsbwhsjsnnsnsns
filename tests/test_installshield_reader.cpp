#include "resources/installshield_reader.h"
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <unistd.h>

int main() {
    char directory[] = "/tmp/tmnt-installshield-XXXXXX";
    assert(mkdtemp(directory) != nullptr);
    const std::string path = std::string(directory) + "/data1.hdr";
    FILE* header = std::fopen(path.c_str(), "wb");
    assert(header != nullptr);
    const char bad[] = "not an InstallShield archive";
    assert(std::fwrite(bad, 1, sizeof(bad) - 1, header) == sizeof(bad) - 1);
    std::fclose(header);

    const std::string report = tmnt::resources::inspectInstallShieldSet(path);
    assert(report.find("InstallShield open failed") != std::string::npos);
    unlink(path.c_str());
    rmdir(directory);
    std::puts("InstallShield reader rejects malformed header safely");
    return 0;
}
