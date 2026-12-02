#include "resources/wavefront_obj_reader.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <iostream>
#include <string>
#include <unistd.h>

namespace {
bool writeTemp(const std::string& data, char path[]) {
    int fd = mkstemp(path);
    if (fd < 0) return false;
    size_t done = 0;
    while (done < data.size()) {
        const ssize_t n = write(fd, data.data() + done, data.size() - done);
        if (n <= 0) { close(fd); unlink(path); return false; }
        done += static_cast<size_t>(n);
    }
    close(fd);
    return true;
}
}

int main(int argc, char** argv) {
    char path[] = "/tmp/tmnt-obj-test-XXXXXX";
    const std::string valid = "# original-mesh sample\nv 0 0 0\nv 1 0 0\nv 0 1 0\nf 1/1/1 2/2/1 3/3/1\n";
    if (!writeTemp(valid, path)) return 1;
    int fd = open(path, O_RDONLY);
    tmnt::resources::ObjMesh mesh;
    std::string error;
    tmnt::resources::WavefrontObjReader reader;
    bool ok = reader.parseFd(fd, valid.size(), mesh, error);
    close(fd); unlink(path);
    if (!ok || mesh.sourceVertexCount != 3 || mesh.triangleCount != 1 || mesh.vertices.size() != 18) return 2;
    tmnt::resources::ObjMesh fromMemory;
    if (!reader.parseBytes(reinterpret_cast<const uint8_t*>(valid.data()), valid.size(), fromMemory, error) ||
        fromMemory.triangleCount != mesh.triangleCount || fromMemory.vertices != mesh.vertices) return 8;
    if (reader.parseBytes(nullptr, valid.size(), fromMemory, error) || error.empty()) return 9;
    if (std::fabs(mesh.vertices[5] - 1.0f) > 1e-6f || mesh.boundsMax[0] != 1.0f) return 3;

    const std::string invalid = "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 4\n";
    char path2[] = "/tmp/tmnt-obj-test-XXXXXX";
    if (!writeTemp(invalid, path2)) return 4;
    fd = open(path2, O_RDONLY);
    ok = reader.parseFd(fd, invalid.size(), mesh, error);
    close(fd); unlink(path2);
    if (ok || error.empty()) return 5;
    if (argc > 1) {
        fd = open(argv[1], O_RDONLY);
        struct stat st{};
        if (fd < 0 || fstat(fd, &st) != 0) return 6;
        ok = reader.parseFd(fd, static_cast<uint64_t>(st.st_size), mesh, error);
        close(fd);
        if (!ok || mesh.sourceVertexCount != 1669 || mesh.triangleCount != 2362) {
            std::cerr << "Recovered Black Gator OBJ validation failed: " << error << '\n';
            return 7;
        }
    }
    std::cout << "Wavefront OBJ reader tests passed: triangles, slash indices, normals and bounds\n";
    return 0;
}
