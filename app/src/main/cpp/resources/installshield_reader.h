#pragma once
#include <cstddef>
#include <string>

namespace tmnt::resources {
// Read-only listing for a user-provided InstallShield data1.hdr/cabinet set.
// This does not extract files or execute installer payloads.
std::string inspectInstallShieldSet(const std::string& data1HeaderPath, size_t maxEntries = 2000);
}
