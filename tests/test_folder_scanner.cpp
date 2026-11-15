#include "resources/folder_scanner.h"

#include <cassert>
#include <iostream>
#include <vector>

int main() {
    using tmnt::resources::FolderScanner;
    using Entry = std::pair<std::string, int64_t>;

    assert(FolderScanner::isSafeRelativePath("Sound/data1.cab"));
    assert(!FolderScanner::isSafeRelativePath("../outside.cab"));
    assert(!FolderScanner::isSafeRelativePath("/absolute/data.cab"));
    assert(!FolderScanner::isSafeRelativePath("Sound//data.cab"));
    assert(!FolderScanner::isSafeRelativePath("Sound/../data.cab"));
    assert(!FolderScanner::isSafeRelativePath(std::string("bad\npath")));

    const std::vector<Entry> rows = {
        {"setup.exe", 1024},
        {"launch.exe", 2048},
        {"setup.dll", 300},
        {"data1.cab", 598530000},
        {"data2.cab", 22930000},
        {"data1.hdr", 400},
        {"data1.hdr", 400}, // duplicate
        {"Sound/sound.big", 10},
        {"Sound/sound.fat", 5},
        {"../escape.cab", 7}, // invalid row must not abort the rest
        {"Video/intro.bik", 12},
    };

    FolderScanner scanner;
    tmnt::resources::ScanReport report;
    std::string error;
    assert(scanner.scanEntries(rows, report, error));
    assert(error.empty());
    assert(report.files.size() == 9); // invalid path + duplicate rejected
    assert(report.installerCount == 6); // setup/launch, DLL, two CABs, HDR
    assert(report.archiveCount == 0); // CAB is not a game archive candidate
    assert(report.bigCount == 1 && report.fatCount == 1 && report.hasPairedAudio());
    assert(report.issues.size() == 2);
    assert(report.files[3].kind == "installer_cab");
    assert(report.files[3].size == 598530000);
    assert(report.files[3].detail == "metadata-only");
    assert(report.files.back().extension == "bik");

    std::cout << "folder scanner metadata tests passed: " << report.summary() << '\n';
    return 0;
}
