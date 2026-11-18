#include "wavefront_obj_reader.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cerrno>
#include <cstdlib>
#include <limits>
#include <sstream>
#include <string_view>
#include <unistd.h>

namespace tmnt::resources {
namespace {

bool parseIndex(std::string_view token, size_t vertexCount, size_t& index) {
    const size_t slash = token.find('/');
    token = token.substr(0, slash);
    if (token.empty()) return false;
    std::string copy(token);
    char* end = nullptr;
    errno = 0;
    const long value = std::strtol(copy.c_str(), &end, 10);
    if (errno || end == copy.c_str() || *end != '\0' || value == 0) return false;
    const long resolved = value > 0 ? value - 1 : static_cast<long>(vertexCount) + value;
    if (resolved < 0 || static_cast<size_t>(resolved) >= vertexCount) return false;
    index = static_cast<size_t>(resolved);
    return true;
}

bool readAll(int fd, uint64_t size, std::string& data, std::string& error) {
    if (fd < 0) { error = "invalid OBJ file descriptor"; return false; }
    if (size == 0 || size > WavefrontObjReader::kMaxFileBytes) {
        error = "OBJ file size is empty or exceeds the 32 MiB safety limit";
        return false;
    }
    data.resize(static_cast<size_t>(size));
    uint64_t done = 0;
    while (done < size) {
        const size_t want = static_cast<size_t>(std::min<uint64_t>(size - done, 1u << 20));
        const ssize_t got = pread(fd, data.data() + done, want, static_cast<off_t>(done));
        if (got < 0 && errno == EINTR) continue;
        if (got <= 0) { error = "short read while loading OBJ"; return false; }
        done += static_cast<uint64_t>(got);
    }
    return true;
}

} // namespace

bool WavefrontObjReader::parseFd(int fd, uint64_t fileBytes, ObjMesh& out, std::string& error) const {
    out = {};
    std::string data;
    if (!readAll(fd, fileBytes, data, error)) return false;
    return parseBytes(reinterpret_cast<const uint8_t*>(data.data()), data.size(), out, error);
}

bool WavefrontObjReader::parseBytes(const uint8_t* bytes, uint64_t fileBytes,
                                    ObjMesh& out, std::string& error) const {
    out = {};
    if (!bytes) { error = "null OBJ byte buffer"; return false; }
    if (fileBytes == 0 || fileBytes > kMaxFileBytes) {
        error = "OBJ file size is empty or exceeds the 32 MiB safety limit";
        return false;
    }
    const std::string_view data(reinterpret_cast<const char*>(bytes), static_cast<size_t>(fileBytes));

    std::vector<std::array<float, 3>> positions;
    std::vector<std::array<size_t, 3>> faces;
    size_t lineNumber = 0;
    size_t pos = 0;
    while (pos < data.size()) {
        const size_t end = data.find('\n', pos);
        const size_t lineEnd = end == std::string::npos ? data.size() : end;
        std::string_view line(data.data() + pos, lineEnd - pos);
        pos = end == std::string::npos ? data.size() : end + 1;
        ++lineNumber;
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        size_t cursor = 0;
        while (cursor < line.size() && (line[cursor] == ' ' || line[cursor] == '\t')) ++cursor;
        if (cursor == line.size() || line[cursor] == '#') continue;
        const size_t wordEnd = line.find_first_of(" \t", cursor);
        const std::string_view tag = line.substr(cursor, wordEnd == std::string_view::npos ? line.size() - cursor : wordEnd - cursor);
        cursor = wordEnd == std::string_view::npos ? line.size() : wordEnd;
        while (cursor < line.size() && (line[cursor] == ' ' || line[cursor] == '\t')) ++cursor;
        if (tag == "v") {
            if (positions.size() >= kMaxSourceVertices) { error = "OBJ vertex limit exceeded"; return false; }
            std::istringstream values(std::string(line.substr(cursor)));
            std::array<float, 3> v{};
            if (!(values >> v[0] >> v[1] >> v[2]) || !std::isfinite(v[0]) || !std::isfinite(v[1]) || !std::isfinite(v[2])) {
                error = "invalid position at OBJ line " + std::to_string(lineNumber); return false;
            }
            positions.push_back(v);
        } else if (tag == "f") {
            if (faces.size() >= kMaxTriangles) { error = "OBJ triangle limit exceeded"; return false; }
            std::array<size_t, 3> face{};
            size_t count = 0;
            while (cursor < line.size()) {
                while (cursor < line.size() && (line[cursor] == ' ' || line[cursor] == '\t')) ++cursor;
                if (cursor == line.size() || line[cursor] == '#') break;
                const size_t tokenEnd = line.find_first_of(" \t", cursor);
                const std::string_view token = line.substr(cursor, tokenEnd == std::string_view::npos ? line.size() - cursor : tokenEnd - cursor);
                if (count >= 3 || !parseIndex(token, positions.size(), face[count])) {
                    error = "only valid triangles are supported (OBJ line " + std::to_string(lineNumber) + ")"; return false;
                }
                ++count;
                cursor = tokenEnd == std::string_view::npos ? line.size() : tokenEnd;
            }
            if (count != 3) { error = "expected triangular face at OBJ line " + std::to_string(lineNumber); return false; }
            faces.push_back(face);
        }
    }
    if (positions.empty() || faces.empty()) { error = "OBJ contains no positions or triangles"; return false; }

    for (size_t axis = 0; axis < 3; ++axis) {
        out.boundsMin[axis] = std::numeric_limits<float>::max();
        out.boundsMax[axis] = std::numeric_limits<float>::lowest();
    }
    for (const auto& v : positions) for (size_t axis = 0; axis < 3; ++axis) {
        out.boundsMin[axis] = std::min(out.boundsMin[axis], v[axis]);
        out.boundsMax[axis] = std::max(out.boundsMax[axis], v[axis]);
    }

    out.vertices.reserve(faces.size() * 18);
    for (const auto& face : faces) {
        const auto& a = positions[face[0]];
        const auto& b = positions[face[1]];
        const auto& c = positions[face[2]];
        const float ux=b[0]-a[0], uy=b[1]-a[1], uz=b[2]-a[2];
        const float vx=c[0]-a[0], vy=c[1]-a[1], vz=c[2]-a[2];
        float nx=uy*vz-uz*vy, ny=uz*vx-ux*vz, nz=ux*vy-uy*vx;
        const float length=std::sqrt(nx*nx+ny*ny+nz*nz);
        if (!std::isfinite(length) || length < 1e-12f) { error = "OBJ contains degenerate triangle"; out={}; return false; }
        nx/=length; ny/=length; nz/=length;
        for (size_t vertex : face) {
            const auto& p = positions[vertex];
            out.vertices.insert(out.vertices.end(), {p[0], p[1], p[2], nx, ny, nz});
        }
    }
    out.sourceVertexCount = positions.size();
    out.triangleCount = faces.size();
    return true;
}

} // namespace tmnt::resources
