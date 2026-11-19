#include "game/training_turtle_mesh.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <vector>

namespace tmnt::game {
namespace {

using Color = std::array<float, 4>;
struct Point { float x, y, z; };

Point subtract(Point a, Point b) { return {a.x-b.x, a.y-b.y, a.z-b.z}; }
Point cross(Point a, Point b) {
    return {a.y*b.z-a.z*b.y, a.z*b.x-a.x*b.z, a.x*b.y-a.y*b.x};
}
float length(Point v) { return std::sqrt(v.x*v.x + v.y*v.y + v.z*v.z); }

class Builder {
public:
    void triangle(Point a, Point b, Point c, Color color) {
        // Source mesh coordinates are X/Z-up because the shared preview renderer
        // maps source Z-up into the native Y-up game world.
        const Point sa{a.x, -a.z, a.y};
        const Point sb{b.x, -b.z, b.y};
        const Point sc{c.x, -c.z, c.y};
        Point n = cross(subtract(sb, sa), subtract(sc, sa));
        const float magnitude = length(n);
        if (!std::isfinite(magnitude) || magnitude < 1.0e-7f) return;
        n = {n.x/magnitude, n.y/magnitude, n.z/magnitude};
        append(sa, n, color);
        append(sb, n, color);
        append(sc, n, color);
    }

    void ellipsoid(Point center, Point radius, Color color, unsigned slices=14, unsigned rings=9) {
        constexpr float pi = 3.14159265358979323846f;
        auto pointAt = [&](unsigned ring, unsigned slice) {
            const float phi = pi * static_cast<float>(ring) / static_cast<float>(rings);
            const float theta = 2.0f*pi * static_cast<float>(slice) / static_cast<float>(slices);
            return Point{center.x + radius.x*std::sin(phi)*std::cos(theta),
                         center.y + radius.y*std::cos(phi),
                         center.z + radius.z*std::sin(phi)*std::sin(theta)};
        };
        for (unsigned ring=0; ring<rings; ++ring) {
            for (unsigned slice=0; slice<slices; ++slice) {
                const Point a=pointAt(ring,slice);
                const Point b=pointAt(ring+1,slice);
                const Point c=pointAt(ring+1,slice+1);
                const Point d=pointAt(ring,slice+1);
                // Reverse the latitude/longitude winding so the triangles face out.
                triangle(a,c,b,color);
                triangle(a,d,c,color);
            }
        }
    }

    tmnt::resources::ObjMesh finish() {
        tmnt::resources::ObjMesh mesh;
        mesh.vertices = std::move(vertices_);
        mesh.colors = std::move(colors_);
        mesh.hasVertexColors = true;
        mesh.sourceVertexCount = mesh.vertices.size()/6;
        mesh.triangleCount = mesh.vertices.size()/18;
        for (size_t axis=0; axis<3; ++axis) {
            mesh.boundsMin[axis] = std::numeric_limits<float>::max();
            mesh.boundsMax[axis] = std::numeric_limits<float>::lowest();
        }
        for (size_t i=0; i<mesh.vertices.size(); i+=6) {
            for (size_t axis=0; axis<3; ++axis) {
                mesh.boundsMin[axis] = std::min(mesh.boundsMin[axis], mesh.vertices[i+axis]);
                mesh.boundsMax[axis] = std::max(mesh.boundsMax[axis], mesh.vertices[i+axis]);
            }
        }
        return mesh;
    }
private:
    void append(Point sourcePoint, Point sourceNormal, Color color) {
        vertices_.insert(vertices_.end(), {sourcePoint.x, sourcePoint.y, sourcePoint.z,
                                            sourceNormal.x, sourceNormal.y, sourceNormal.z});
        colors_.push_back(color);
    }
    std::vector<float> vertices_;
    std::vector<Color> colors_;
};

} // namespace

bool buildTrainingTurtleMesh(uint32_t maskVariant,
                             tmnt::resources::ObjMesh& out,
                             std::string& error) {
    out = {};
    const Color shell{0.27f,0.12f,0.055f,1.0f};
    const Color shellRim{0.55f,0.30f,0.12f,1.0f};
    const Color skin{0.20f,0.62f,0.28f,1.0f};
    const Color skinLight{0.32f,0.78f,0.36f,1.0f};
    const Color belly{0.82f,0.66f,0.32f,1.0f};
    const Color belt{0.23f,0.13f,0.07f,1.0f};
    const Color gold{0.92f,0.68f,0.16f,1.0f};
    const Color eyeWhite{0.96f,0.94f,0.80f,1.0f};
    const Color pupil{0.045f,0.035f,0.025f,1.0f};
    static constexpr std::array<Color,4> masks{{
        Color{0.10f,0.38f,0.95f,1.0f}, Color{0.98f,0.48f,0.08f,1.0f},
        Color{0.56f,0.18f,0.82f,1.0f}, Color{0.88f,0.08f,0.10f,1.0f}
    }};
    const Color mask=masks[maskVariant % masks.size()];

    Builder b;
    // Torso, plastron and the layered shell silhouette.
    b.ellipsoid({0.0f,1.17f,0.0f},{0.43f,0.55f,0.34f},skin,16,10);
    b.ellipsoid({0.0f,1.19f,0.285f},{0.34f,0.44f,0.095f},belly,14,9);
    b.ellipsoid({0.0f,1.20f,-0.25f},{0.50f,0.53f,0.23f},shell,16,10);
    b.ellipsoid({0.0f,1.20f,-0.375f},{0.41f,0.43f,0.11f},shellRim,14,9);

    // Belt and buckle sit in front of the belly plate.
    b.ellipsoid({0.0f,0.91f,0.31f},{0.39f,0.065f,0.105f},belt,14,6);
    b.ellipsoid({0.0f,0.91f,0.405f},{0.095f,0.09f,0.035f},gold,10,6);

    // Head, mask, trailing cloth, eyes and pupils.
    b.ellipsoid({0.0f,1.93f,0.04f},{0.34f,0.34f,0.31f},skinLight,16,10);
    b.ellipsoid({0.0f,2.04f,0.205f},{0.37f,0.105f,0.19f},mask,16,7);
    b.ellipsoid({-0.37f,2.09f,-0.015f},{0.23f,0.055f,0.075f},mask,10,5);
    b.ellipsoid({ 0.37f,2.09f,-0.015f},{0.23f,0.055f,0.075f},mask,10,5);
    b.ellipsoid({-0.13f,2.00f,0.337f},{0.105f,0.085f,0.060f},eyeWhite,10,6);
    b.ellipsoid({ 0.13f,2.00f,0.337f},{0.105f,0.085f,0.060f},eyeWhite,10,6);
    b.ellipsoid({-0.115f,1.99f,0.389f},{0.035f,0.055f,0.027f},pupil,8,5);
    b.ellipsoid({ 0.145f,1.99f,0.389f},{0.035f,0.055f,0.027f},pupil,8,5);

    // Arms, wrist wraps, legs and pads. The asymmetric pads give the simple
    // silhouette a readable action-game character shape at phone resolution.
    b.ellipsoid({-0.51f,1.35f,0.01f},{0.19f,0.36f,0.20f},skin,12,8);
    b.ellipsoid({ 0.51f,1.35f,0.01f},{0.19f,0.36f,0.20f},skin,12,8);
    b.ellipsoid({-0.60f,1.10f,0.04f},{0.21f,0.13f,0.21f},belt,10,6);
    b.ellipsoid({ 0.60f,1.10f,0.04f},{0.21f,0.13f,0.21f},belt,10,6);
    b.ellipsoid({-0.22f,0.48f,0.01f},{0.22f,0.29f,0.23f},skin,12,8);
    b.ellipsoid({ 0.22f,0.48f,0.01f},{0.22f,0.29f,0.23f},skin,12,8);
    b.ellipsoid({-0.22f,0.25f,0.12f},{0.27f,0.13f,0.31f},belt,12,7);
    b.ellipsoid({ 0.22f,0.25f,0.12f},{0.27f,0.13f,0.31f},belt,12,7);
    b.ellipsoid({-0.31f,1.53f,0.14f},{0.15f,0.17f,0.12f},gold,10,6);
    b.ellipsoid({ 0.31f,1.53f,0.14f},{0.15f,0.17f,0.12f},gold,10,6);

    out=b.finish();
    if (out.triangleCount < 500 || out.vertices.size()%18 != 0 ||
        out.colors.size() != out.vertices.size()/6 || !out.hasVertexColors) {
        out={};
        error="training character mesh failed its geometry invariants";
        return false;
    }
    error.clear();
    return true;
}

} // namespace tmnt::game
