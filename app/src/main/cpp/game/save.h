#pragma once
// Stage 8.13 — Save/load (TMNTConfig.ini / Hardware.ini analogue on Android)
// Task: Android getExternalFilesDir + SharedPreferences

#include <string>
#include <cstdint>

namespace tmnt::game {

struct SaveData {
    std::string levelId = "synthetic_menu";
    float pos[3]={0,1,0};
    int turtle = 0; // Leo=0
    uint32_t checksum=0;
};

class SaveSystem {
public:
    // Host: file path; Android: externalFilesDir + jni helper
    static uint32_t checksum(const SaveData& d);
    bool save(const std::string& path, const SaveData& d, std::string& err);
    bool load(const std::string& path, SaveData& out, std::string& err);
};

} // namespace tmnt::game
