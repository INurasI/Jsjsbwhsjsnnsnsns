#include "game/ps2_scene_collision.h"
#include "game/physics.h"

#include <cmath>
#include <iostream>

namespace {
void addTwoSidedTriangle(tmnt::resources::ObjMesh& mesh,
                         const float a[3], const float b[3], const float c[3]) {
    const float points[6][3] = {
        {a[0],a[1],a[2]}, {b[0],b[1],b[2]}, {c[0],c[1],c[2]},
        {a[0],a[1],a[2]}, {c[0],c[1],c[2]}, {b[0],b[1],b[2]}
    };
    for (const auto& p : points) mesh.vertices.insert(mesh.vertices.end(),
        {p[0],p[1],p[2],0,0,1});
}
}

int main() {
    using namespace tmnt;
    resources::Ps2JadeScene scene;
    resources::ObjMesh floor;
    const float a[3] = {0,0,0};
    const float b[3] = {1,0,0};
    const float c[3] = {0,-1,0}; // reversed source winding, still floor after conversion
    addTwoSidedTriangle(floor, a, b, c);
    const float slopeA[3] = {1,0,0};
    const float slopeB[3] = {2,0,0.5f};
    const float slopeC[3] = {1,-1,0};
    addTwoSidedTriangle(floor, slopeA, slopeB, slopeC);
    resources::ObjMesh wall;
    const float wa[3] = {0,0,0};
    const float wb[3] = {0,0,1};
    const float wc[3] = {0,-1,0};
    addTwoSidedTriangle(wall, wa, wb, wc);
    scene.meshes.push_back({0x100, std::move(floor)});
    scene.meshes.push_back({0x200, std::move(wall)});
    std::array<float, 16> floorTransform{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,2,1};
    std::array<float, 16> lowerFloorTransform{1,0,0,0, 0,1,0,0, 0,0,1,0, 4,0,-2,1};
    std::array<float, 16> wallTransform{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
    scene.instances.push_back({"floor", 1, 0x100, 0, floorTransform, 0});
    scene.instances.push_back({"lower floor", 3, 0x100, 0, lowerFloorTransform, 0});
    scene.instances.push_back({"wall", 2, 0x200, 0, wallTransform, 1});

    const auto collisionBuild = game::buildPs2SceneGround(scene);
    if (collisionBuild.groundTriangles.size() != 4 ||
        collisionBuild.skippedNonWalkable != 1 || collisionBuild.truncated) {
        std::cerr << "PS2 walkable-triangle extraction failed\n";
        return 1;
    }
    game::CollisionWorld world;
    world.setGroundTriangles(collisionBuild.groundTriangles);
    float height = -1.0f;
    if (!world.groundHeightAt(0.2f, 0.2f, 1.9f, 2.1f, height) ||
        std::fabs(height - 2.0f) > 1e-5f ||
        world.groundHeightAt(4.0f, 4.0f, 0.0f, 3.0f, height)) {
        std::cerr << "world-space triangle height query failed\n";
        return 2;
    }

    game::Physics physics(game::PhysicsConfig{}, &world);
    game::PhysicsState player;
    player.pos = {0.2f, 2.4f, 0.2f};
    player.vel = {0,-5,0};
    player.onGround = false;
    physics.tick(0.1f, player);
    if (!player.onGround || std::fabs(player.pos.y - 2.0f) > 1e-5f || player.vel.y != 0.0f) {
        std::cerr << "falling player did not land on decoded PS2 level surface\n";
        return 3;
    }

    // Grounded movement follows a walkable rising ramp instead of falling off
    // because its next surface is more than the small landing tolerance above.
    player.pos = {1.1f, 2.05f, 0.1f};
    player.vel = {12.0f, 0.0f, 0.0f};
    player.onGround = true;
    physics.tick(0.05f, player);
    if (!player.onGround || std::fabs(player.pos.x - 1.7f) > 1e-5f ||
        std::fabs(player.pos.y - 2.35f) > 1e-5f) {
        std::cerr << "grounded player failed to step along a decoded sloped surface\n";
        return 4;
    }

    player.vel = {0, 6.0f, 0};
    player.onGround = false;
    physics.tick(0.1f, player);
    if (player.onGround || !(player.pos.y > 2.0f)) {
        std::cerr << "jump was incorrectly blocked by the floor mesh\n";
        return 5;
    }

    // A scene's valid floor may be below world Y=0; the preview fallback plane
    // must not intercept the player before the imported surface does.
    player.pos = {4.2f, -1.0f, 0.2f};
    player.vel = {0,-20.0f,0};
    player.onGround = false;
    physics.tick(0.1f, player);
    if (!player.onGround || std::fabs(player.pos.y + 2.0f) > 1e-5f || player.vel.y != 0.0f) {
        std::cerr << "world-origin fallback interfered with a below-origin PS2 floor\n";
        return 6;
    }
    std::cout << "PS2 scene collision tests passed: Z-up conversion, walkable filter, landing, slope, jump and below-origin floor\n";
    return 0;
}
