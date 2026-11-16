#include "testing/test_runner.h"

#include <cstdlib>
#include <cstring>
#include <cmath>
#include <sstream>

#include "audio/audio_engine.h"
#include "game/game_loop.h"
#include "game/gameplay.h"
#include "game/physics.h"
#include "game/save.h"
#include "input/input.h"
#include "perf/perf.h"
#include "renderer/renderer.h"
#include "resources/folder_scanner.h"
#include "resources/bf_reader.h"
#include "resources/virtus_reader.h"
#include "audio/sound_reader.h"

namespace tmnt::testing {

namespace {

bool testSceneCharacterCamera(std::string& detail) {
    tmnt::game::Scene sc; tmnt::game::SceneDiagnostics sd;
    sc.createSyntheticMenu(sd);
    if (sc.objectCount() != 3) { detail = "objectCount != 3"; return false; }
    tmnt::game::Character ch;
    ch.loadSynthetic(tmnt::game::Turtle::Leo);
    if (ch.boneCount() != 7) { detail = "boneCount != 7"; return false; }
    tmnt::game::Camera cam(tmnt::game::CameraConfig{});
    cam.update(0.1f);
    if (cam.fov() < 59.0f || cam.fov() > 60.0f) { detail = "fov out of range"; return false; }
    detail = "3 objects, 7 bones, fov " + std::to_string(cam.fov());
    return true;
}

bool testCollisionPhysics(std::string& detail) {
    tmnt::game::CollisionWorld world;
    world.setGround(0.0f);
    if (!world.isOnGround({0, 0, 0})) { detail = "ground check failed"; return false; }
    tmnt::game::PhysicsConfig cfg;
    tmnt::game::Physics phys(cfg, &world);
    tmnt::game::PhysicsState st;
    st.pos = {0, 1.87f, 0}; st.vel = {0, 0, 0};
    int landed = -1;
    for (int i = 0; i < 120; ++i) {
        phys.tick(0.016f, st);
        if (st.pos.y <= 0.0f && st.onGround) { landed = i; break; }
    }
    if (landed < 0 || st.pos.y != 0.0f) { detail = "never landed cleanly"; return false; }
    detail = "fall from 1.87m lands y=0 at frame " + std::to_string(landed);
    return true;
}

bool testSave(std::string& detail) {
    tmnt::game::SaveSystem ss;
    tmnt::game::SaveData d; d.levelId = "stage13"; d.pos[0] = 1.5f; d.pos[2] = 2.5f; d.turtle = 0;
    std::string err;
    if (!ss.save("/tmp/tmnt_stage13.bin", d, err)) { detail = "save failed: " + err; return false; }
    tmnt::game::SaveData d2;
    if (!ss.load("/tmp/tmnt_stage13.bin", d2, err)) { detail = "load failed: " + err; return false; }
    // load() already verifies the checksum internally — compare payload fields
    if (d2.levelId != d.levelId || d2.pos[0] != d.pos[0] || d2.pos[2] != d.pos[2]) {
        detail = "roundtrip mismatch"; return false;
    }
    detail = "save/load roundtrip levelId+pos ok, checksum verified by load";
    return true;
}

bool testGameplay(std::string& detail) {
    tmnt::game::Gameplay g(tmnt::input::InputConfig{}, tmnt::game::PhysicsConfig{}, tmnt::game::CameraConfig{});
    g.setTurtle(tmnt::game::Turtle::Leo);
    tmnt::game::Scene sc; tmnt::game::SceneDiagnostics sd; sc.createSyntheticMenu(sd); g.setScene(sc);
    tmnt::input::InputState in; in.move = {1, 0};
    g.tick(0.016f, in);
    if (g.playerPos().x <= 0) { detail = "move did not integrate"; return false; }
    in.jump = true; g.tick(0.016f, in);
    if (g.playerPos().y <= 0) { detail = "jump did not integrate"; return false; }
    in.jump = false;
    int landed = -1;
    for (int i = 0; i < 200; ++i) { g.tick(0.016f, in); if (g.playerPos().y <= 0) { landed = i; break; } }
    if (landed < 0) { detail = "never landed"; return false; }
    tmnt::game::Gameplay actionGame(tmnt::input::InputConfig{}, tmnt::game::PhysicsConfig{}, tmnt::game::CameraConfig{});
    tmnt::input::InputState action;
    action.move = {0.0f, -1.0f};
    action.camera = {1.0f, 0.0f};
    action.dodge = true;
    actionGame.tick(0.016f, action);
    if (!actionGame.dodging() || actionGame.cameraYaw() <= 0.0f || actionGame.playerPos().z <= 0.0f) {
        detail = "camera-relative dodge input did not affect gameplay"; return false;
    }
    action.dodge = false; action.special = true;
    actionGame.tick(0.016f, action);
    if (!actionGame.specialActive()) { detail = "special action did not start"; return false; }
    detail = "move+jump+land and camera-relative dodge/special ok, landed frame " + std::to_string(landed);
    return true;
}

bool testInput(std::string& detail) {
    tmnt::input::InputManager mgr(tmnt::input::InputConfig{});
    mgr.setScreenSize(400, 800); // portrait aspect correction
    mgr.onTouchDown(11, 0.33f, 0.78f); // fixed left stick, full right
    auto s = mgr.tick();
    if (s.move.x < 0.99f || std::fabs(s.move.y) > 0.01f) { detail = "portrait left-stick direction/range incorrect"; return false; }
    mgr.onTouchMove(11, 0.18f, 0.705f); // up in physical screen coordinates
    s = mgr.tick();
    if (std::fabs(s.move.y + 1.0f) > 0.01f) { detail = "portrait stick y/aspect correction incorrect"; return false; }

    // Finger identity stays attached to its initial role; releasing one action does not cancel another.
    mgr.onTouchDown(1, 0.87f, 0.78f); // attack
    mgr.onTouchDown(2, 0.66f, 0.78f); // jump
    s = mgr.tick();
    if (!s.attack || !s.jump) { detail = "simultaneous attack+jump touches not recognized"; return false; }
    mgr.onTouchUp(1);
    s = mgr.tick();
    if (s.attack || !s.jump) { detail = "releasing attack incorrectly cleared another held button"; return false; }
    mgr.onTouchUp(2);
    mgr.onTouchUp(11);
    s = mgr.tick();
    if (s.jump || s.move.x != 0.0f) { detail = "touch release did not clear owned inputs"; return false; }

    // Independent camera stick and all action buttons.
    mgr.onTouchDown(3, 0.90f, 0.36f);
    mgr.onTouchDown(4, 0.72f, 0.56f);
    mgr.onTouchDown(5, 0.91f, 0.56f);
    mgr.onTouchDown(6, 0.94f, 0.13f);
    s = mgr.tick();
    if (s.camera.x < 0.45f || !s.dodge || !s.special || !s.pause) { detail = "camera/dodge/special/pause controls not mapped"; return false; }
    mgr.resetTouches();

    // Gamepad sticks, diagonal clamp, d-pad and button coexistence.
    mgr.onGamepadStick(true, 1.0f, 1.0f);
    s = mgr.tick();
    if (std::sqrt(s.move.x*s.move.x + s.move.y*s.move.y) > 1.001f) { detail = "gamepad diagonal was not normalized"; return false; }
    mgr.onGamepadDpad(-1.0f, 0.0f);
    mgr.onGamepadStick(false, -1.0f, 0.5f);
    mgr.onGamepadButton(tmnt::input::Action::Jump, true);
    s = mgr.tick();
    if (!s.jump || s.move.x >= 0.0f || s.camera.x > -0.8f || s.camera.y < 0.3f) { detail = "gamepad d-pad/sticks/buttons mapping failed"; return false; }
    mgr.onGamepadButton(tmnt::input::Action::Jump, false);
    mgr.onGamepadStick(true, 0.03f, 0.0f);
    mgr.onGamepadDpad(0, 0);
    s = mgr.tick();
    if (s.jump || s.move.x != 0.0f) { detail = "gamepad release/deadzone not applied"; return false; }
    detail = "portrait-correct sticks, independent multitouch actions, camera, d-pad and gamepad edges pass";
    return true;
}

bool testAudio(std::string& detail) {
    tmnt::audio::AudioEngine eng;
    tmnt::audio::AudioConfig cfg;
    std::string err;
    if (!eng.init(cfg, nullptr, err)) { detail = "init failed: " + err; return false; }
    tmnt::audio::PcmSound bad; bad.id = 1; bad.sampleRate = 22050; bad.channelCount = 2; bad.pcm = {0, 0};
    if (eng.load(bad, err)) { detail = "bad-rate load should fail"; return false; }
    tmnt::audio::PcmSound s1; s1.id = 10; s1.sampleRate = 44100; s1.channelCount = 2; s1.pcm.assign(8820, 0);
    if (!eng.load(s1, err) || !eng.play(10, err) || !eng.isPlaying(10)) { detail = "load/play failed"; return false; }
    eng.pauseAll(); eng.resumeAll(); eng.stop(10);
    if (eng.isPlaying(10)) { detail = "stop failed"; return false; }
    detail = "init/load/play/stop/pause-resume ok (PCM s16le, no resampler)";
    return true;
}

bool testPerf(std::string& detail) {
    tmnt::perf::FrameSampler s;
    for (int i = 0; i < 100; ++i) { s.beginFrame(); s.endFrame(); }
    auto st = s.compute();
    if (st.frames != 100 || st.avgMs <= 0 || st.maxMs < st.minMs) { detail = "sampler stats bad"; return false; }
    detail = "100 frames sampled, avg " + std::to_string(st.avgMs) + "ms, fps " + std::to_string(st.fps);
    return true;
}

bool testGameLoop(std::string& detail) {
    tmnt::game::GameLoop loop;
    std::string err;
    tmnt::renderer::Renderer* stub = tmnt::renderer::createRenderer(tmnt::renderer::Backend::Stub);
    if (!stub || !stub->init(tmnt::renderer::Config{})) { detail = "stub renderer init failed"; return false; }
    if (!loop.init(stub, tmnt::input::InputConfig{}, tmnt::game::PhysicsConfig{}, tmnt::game::CameraConfig{}, err)) {
        detail = "loop init failed: " + err; return false;
    }
    for (int i = 0; i < 30; ++i) loop.input().onTouchDown(0, 0.33f, 0.78f);
    for (int i = 0; i < 30; ++i) loop.step();
    if (loop.gameplay().playerPos().x >= -0.1f) { detail = "screen-right loop movement failed"; return false; }
    loop.input().onTouchDown(1, 0.66f, 0.78f); loop.step(); loop.input().onTouchUp(1);
    int landed = -1;
    for (int i = 0; i < 200; ++i) { loop.step(); if (loop.gameplay().playerPos().y <= 0) { landed = i; break; } }
    if (landed < 0) { detail = "loop jump never landed"; return false; }
    auto p = loop.perf();
    if (p.frames < 30) { detail = "perf frames missing"; return false; }
    detail = "66 frames move+jump+land, perf sampled ok";
    delete stub;
    return true;
}

bool testFolderScanner(std::string& detail) {
    // Build a dummy TMNT folder with fake files (synthetic — no real data)
    const std::string dir = "/tmp/tmnt_scan_test";
    std::string mk = "rm -rf " + dir + " && mkdir -p " + dir +
                     " && printf 'MZ\\x00\\x00fake' > " + dir + "/setup.exe"
                     " && printf 'VIRTUSDATA' > " + dir + "/data.virtus"
                     " && printf 'BFARCHIVE' > " + dir + "/turtles.bf"
                     " && printf 'BIGBLOB' > " + dir + "/sound.big"
                     " && printf 'FATINDEX' > " + dir + "/sound.fat";
    if (system(mk.c_str()) != 0) { detail = "setup failed"; return false; }
    tmnt::resources::FolderScanner scanner;
    tmnt::resources::ScanReport rep;
    std::string err;
    if (!scanner.scan(dir, rep, err)) { detail = "scan failed: " + err; return false; }
    if (rep.exeCount != 1 || rep.virtusCount != 1 || rep.bfCount != 1 || rep.bigCount != 1 || rep.fatCount != 1) {
        detail = "counts wrong: " + rep.summary(); return false;
    }
    if (!rep.hasPairedAudio()) { detail = "paired audio not detected"; return false; }
    bool exeMagic = false, virtusFound = false;
    for (const auto& f : rep.files) {
        if (f.name == "setup.exe" && f.detail == "PE MZ") exeMagic = true;
        if (f.name == "data.virtus" && f.kind == "virtus") virtusFound = true;
    }
    if (!exeMagic) { detail = "PE MZ magic not probed"; return false; }
    if (!virtusFound) { detail = "data.virtus not detected"; return false; }
    detail = rep.summary() + ", PE magic + data.virtus probed";
    return true;
}

bool testVirtusReader(std::string& detail) {
    // Synthetic Virtus-like container (no proprietary data): first bytes "VIRTUS",
    // a fake index table, then payload. Probes must report size + signature.
    const std::string dir = "/tmp/tmnt_virtus_test";
    const std::string path = dir + "/synthetic.virtus";
    std::string mk = "rm -rf " + dir + " && mkdir -p " + dir;
    if (system(mk.c_str()) != 0) { detail = "setup failed"; return false; }
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) { detail = "cannot create fixture"; return false; }
    // Header: VIRTUS magic + a few LE ints, then some payload bytes
    const uint8_t head[] = {'V', 'I', 'R', 'T', 'U', 'S', 0, 0,
                            1, 0, 0, 0,  2, 0, 0, 0,  // entryCount=1, payloadLen=2
                            0xAA, 0xBB, 0xCC, 0xDD};
    fwrite(head, 1, sizeof(head), f);
    fwrite("payload-bytes", 1, 12, f);
    fclose(f);

    tmnt::resources::VirtusReader reader;
    std::string err;
    if (!reader.open(path, err)) { detail = "open failed: " + err; return false; }
    tmnt::resources::VirtusHeader h;
    tmnt::resources::VirtusDiagnostics dg;
    if (!reader.probeHeader(h, dg)) { detail = "probe failed"; return false; }
    if (h.fileSize != sizeof(head) + 12) { detail = "fileSize wrong: " + std::to_string(h.fileSize); return false; }
    if (h.magicHex.rfind("564952545553", 0) != 0) { detail = "magic hex wrong: " + h.magicHex; return false; }
    bool sig = false, sizeOk = false, hexOk = false;
    for (const auto& p : h.probes) {
        if (p.field == "signature" && p.value == "VIRTUS") sig = true;
        if (p.field == "file_size" && p.value == std::to_string(h.fileSize)) sizeOk = true;
        if (p.field == "header_hex") hexOk = true;
    }
    if (!sig) { detail = "VIRTUS signature not detected"; return false; }
    if (!sizeOk) { detail = "size probe missing"; return false; }
    if (!hexOk) { detail = "hex probe missing"; return false; }
    if (h.hasKnownSignature != true) { detail = "hasKnownSignature not set"; return false; }
    if (!dg.notes.empty() && dg.errors.empty()) { /* ok — diagnostics captured */ }
    detail = "VIRTUS header probed, size=" + std::to_string(h.fileSize) + ", sig=VIRTUS, hex=" + h.magicHex;
    return true;
}

bool testBfReader(std::string& detail) {
    // Build a synthetic BIG v37 file (no proprietary data)
    const std::string dir = "/tmp/tmnt_bf_test";
    const std::string path = dir + "/synthetic.bf";
    std::string mk = "rm -rf " + dir + " && mkdir -p " + dir;
    if (system(mk.c_str()) != 0) { detail = "setup failed"; return false; }
    // Write via Python one-liner: BIG\0 ver37, 3 entries, 84-byte metadata
    std::string py =
        "python3 -c \""
        "import struct;N=3;io=68;mo=io+N*8;po=mo+N*84;"
        "pl=[b'PAYLOAD0',b'PAYLOAD1',b'PAYLOAD2'];nm=[b'ground_mesh',b'sky_box',b'player_turtle'];"
        "off=[po+i*(4+len(pl[i])) for i in range(N)];sz=po+sum(4+len(p) for p in pl);"
        "b=bytearray(sz);b[0:4]=b'BIG\\0';"
        "struct.pack_into('<I',b,4,37);struct.pack_into('<I',b,8,N);"
        "struct.pack_into('<I',b,32,N);struct.pack_into('<I',b,36,1);"
        "struct.pack_into('<I',b,52,68);"
        "[struct.pack_into('<II',b,io+i*8,off[i],i) for i in range(N)];"
        "[struct.pack_into('<I',b,mo+i*84,len(pl[i])) for i in range(N)];"
        "[b.__setitem__(slice(mo+i*84+20,mo+i*84+20+len(nm[i])),nm[i]) for i in range(N)];"
        "[struct.pack_into('<I',b,off[i],len(pl[i])) for i in range(N)];"
        "[b.__setitem__(slice(off[i]+4,off[i]+4+len(pl[i])),pl[i]) for i in range(N)];"
        "open('/tmp/tmnt_bf_test/synthetic.bf','wb').write(b)\"";
    if (system(py.c_str()) != 0) { detail = "python bf setup failed"; return false; }

    tmnt::resources::BfReader r;
    std::string err;
    if (!r.open(path, err)) { detail = "open failed: " + err; return false; }
    tmnt::resources::BfHeader hdr;
    tmnt::resources::BfDiagnostics dg;
    if (!r.parseHeader(hdr, dg)) { detail = "header parse failed"; return false; }
    if (hdr.type != tmnt::resources::BfType::BigV37 || hdr.version != 37) {
        detail = "not BIG v37"; return false;
    }
    if (hdr.entryCount != 3 || hdr.w36 != 1 || hdr.indexOffset != 68) {
        detail = "header fields wrong"; return false;
    }
    std::vector<tmnt::resources::BfEntry> entries;
    if (!r.listEntries(entries, 100, dg) || entries.size() != 3) {
        detail = "listEntries failed"; return false;
    }
    if (!r.readMetadata(entries, dg)) { detail = "readMetadata failed"; return false; }
    if (!entries[0].hasName || entries[0].name != "ground_mesh") {
        detail = "metadata name not parsed"; return false;
    }
    detail = "BIG v37 header + 3 entries + metadata names ok";
    return true;
}

bool testGameLoopAudioAttack(std::string& detail) {
    tmnt::audio::AudioEngine audio;
    tmnt::audio::AudioConfig acfg;
    acfg.sampleRate = 44100; acfg.channelCount = 2;
    std::string err;
    if (!audio.init(acfg, nullptr, err)) { detail = "audio init failed"; return false; }
    tmnt::audio::PcmSound jump;
    jump.id = 5; jump.sampleRate = 44100; jump.channelCount = 2;
    jump.pcm.assign(4410, 0);
    if (!audio.load(jump, err)) { detail = "jump sound load failed"; return false; }
    tmnt::audio::PcmSound attack;
    attack.id = 6; attack.sampleRate = 44100; attack.channelCount = 2;
    attack.pcm.assign(4410, 0);
    if (!audio.load(attack, err)) { detail = "attack sound load failed"; return false; }

    tmnt::game::GameLoop loop;
    tmnt::renderer::Renderer* stub = tmnt::renderer::createRenderer(tmnt::renderer::Backend::Stub);
    if (!stub || !stub->init(tmnt::renderer::Config{})) { detail = "stub renderer failed"; return false; }
    if (!loop.init(stub, tmnt::input::InputConfig{}, tmnt::game::PhysicsConfig{}, tmnt::game::CameraConfig{}, err)) {
        detail = "loop init failed"; return false;
    }
    loop.setAudio(&audio, 5, 6);

    // no input → no audio
    for (int i = 0; i < 5; ++i) loop.step();
    if (audio.activeCount() != 0) { detail = "audio active without input"; return false; }
    // attack edge → sound plays
    loop.input().onTouchDown(0, 0.87f, 0.78f);
    loop.step();
    if (audio.activeCount() != 1) { detail = "attack edge did not trigger"; return false; }
    // attack held → no repeat (one-shot)
    loop.step();
    if (audio.activeCount() != 1) { detail = "held attack repeated sound"; return false; }
    // jump also triggers alongside attack
    loop.input().onTouchUp(0);
    loop.input().onTouchDown(0, 0.66f, 0.78f); // jump zone
    loop.step();
    if (audio.activeCount() != 2) { detail = "jump+attack not both active"; return false; }
    delete stub;
    detail = "attack edge triggers, held no repeat, combines with jump";
    return true;
}

bool testGameLoopAudioJump(std::string& detail) {
    tmnt::audio::AudioEngine audio;
    tmnt::audio::AudioConfig acfg;
    acfg.sampleRate = 44100; acfg.channelCount = 2;
    std::string err;
    if (!audio.init(acfg, nullptr, err)) { detail = "audio init failed"; return false; }
    tmnt::audio::PcmSound jump;
    jump.id = 5; jump.sampleRate = 44100; jump.channelCount = 2;
    jump.pcm.assign(4410, 0);
    if (!audio.load(jump, err)) { detail = "audio load failed"; return false; }

    tmnt::game::GameLoop loop;
    tmnt::renderer::Renderer* stub = tmnt::renderer::createRenderer(tmnt::renderer::Backend::Stub);
    if (!stub || !stub->init(tmnt::renderer::Config{})) { detail = "stub renderer failed"; return false; }
    if (!loop.init(stub, tmnt::input::InputConfig{}, tmnt::game::PhysicsConfig{}, tmnt::game::CameraConfig{}, err)) {
        detail = "loop init failed"; return false;
    }
    loop.setAudio(&audio, 5);

    // no jump → no audio
    for (int i = 0; i < 5; ++i) loop.step();
    if (audio.activeCount() != 0) { detail = "audio active without jump"; return false; }
    // jump edge → audio plays
    loop.input().onTouchDown(0, 0.66f, 0.78f);
    loop.step();
    if (audio.activeCount() != 1) { detail = "jump edge did not trigger audio"; return false; }
    // jump held → no repeat
    loop.step();
    if (audio.activeCount() != 1) { detail = "held jump repeated audio"; return false; }
    // jump released → audio stops
    loop.input().onTouchUp(0);
    loop.step();
    if (audio.activeCount() != 0) { detail = "audio not stopped on release"; return false; }
    // re-jump → new edge
    loop.input().onTouchDown(0, 0.66f, 0.78f);
    loop.step();
    if (audio.activeCount() != 1) { detail = "re-jump edge did not trigger"; return false; }
    delete stub;
    detail = "jump edge triggers audio, held no repeat, release stops, re-jump works";
    return true;
}

bool testGameLoopLoadSave(std::string& detail) {
    const std::string savePath = "/tmp/tmnt_loadsave_test.bin";
    tmnt::game::GameLoopConfig cfg;
    cfg.savePath = savePath;
    cfg.saveLevelId = "load_test";
    cfg.saveIntervalFrames = 0;
    tmnt::game::GameLoop loop(cfg);
    std::string err;
    tmnt::renderer::Renderer* stub = tmnt::renderer::createRenderer(tmnt::renderer::Backend::Stub);
    if (!stub || !stub->init(tmnt::renderer::Config{})) { detail = "stub renderer failed"; return false; }
    if (!loop.init(stub, tmnt::input::InputConfig{}, tmnt::game::PhysicsConfig{}, tmnt::game::CameraConfig{}, err)) {
        detail = "loop init failed"; return false;
    }
    // move right, force save
    for (int i = 0; i < 50; ++i) {
        loop.input().onTouchDown(0, 0.33f, 0.78f);
        loop.step();
    }
    float savedX = loop.gameplay().playerPos().x;
    if (savedX < 0.5f) { detail = "did not move"; return false; }
    if (!loop.saveNow(err)) { detail = "force save failed"; return false; }
    // new loop, load save
    tmnt::game::GameLoop loop2;
    if (!loop2.init(stub, tmnt::input::InputConfig{}, tmnt::game::PhysicsConfig{}, tmnt::game::CameraConfig{}, err)) {
        detail = "loop2 init failed"; return false;
    }
    if (!loop2.loadSave(savePath, err)) { detail = "loadSave failed: " + err; return false; }
    if (loop2.gameplay().playerPos().x != savedX) { detail = "position not restored"; return false; }
    // missing file → false
    std::string merr;
    if (loop2.loadSave("/tmp/tmnt_no_such_save.bin", merr)) { detail = "missing file should fail"; return false; }
    // empty path → false
    if (loop2.loadSave("", merr)) { detail = "empty path should fail"; return false; }
    delete stub;
    detail = "position restored (" + std::to_string(savedX) + "), missing file + empty path error handled";
    return true;
}

bool testGameLoopAutoSave(std::string& detail) {
    tmnt::game::GameLoopConfig cfg;
    cfg.savePath = "/tmp/tmnt_autosave_test.bin";
    cfg.saveIntervalFrames = 30;
    cfg.saveLevelId = "auto_test";
    tmnt::game::GameLoop loop(cfg);
    std::string err;
    tmnt::renderer::Renderer* stub = tmnt::renderer::createRenderer(tmnt::renderer::Backend::Stub);
    if (!stub || !stub->init(tmnt::renderer::Config{})) { detail = "stub renderer failed"; return false; }
    if (!loop.init(stub, tmnt::input::InputConfig{}, tmnt::game::PhysicsConfig{}, tmnt::game::CameraConfig{}, err)) {
        detail = "loop init failed: " + err; return false;
    }
    for (int i = 0; i < 65; ++i) {
        loop.input().onTouchDown(0, 0.33f, 0.78f);
        loop.step();
    }
    uint32_t saves = loop.totalSaves();
    if (saves != 2) { detail = "expected 2 auto-saves, got " + std::to_string(saves); return false; }
    // verify saved file loads with correct position
    tmnt::game::SaveData d;
    if (!tmnt::game::SaveSystem{}.load(cfg.savePath, d, err)) { detail = "saved file unreadable"; return false; }
    if (d.levelId != "auto_test" || d.pos[0] < 0.5f) { detail = "saved data wrong"; return false; }
    // force save
    std::string ferr;
    if (!loop.saveNow(ferr)) { detail = "force save failed"; return false; }
    if (loop.totalSaves() != 3) { detail = "force save not counted"; return false; }
    // no path → error
    tmnt::game::GameLoop loop2;
    if (!loop2.init(stub, tmnt::input::InputConfig{}, tmnt::game::PhysicsConfig{}, tmnt::game::CameraConfig{}, err)) {
        detail = "loop2 init failed"; return false;
    }
    if (loop2.saveNow(ferr)) { detail = "save without path should fail"; return false; }
    delete stub;
    detail = "3 saves (2 auto + 1 force), position verified, no-path error handled";
    return true;
}

bool testSoundReader(std::string& detail) {
    // Build synthetic sound.big + sound.fat pair (no proprietary data)
    const std::string dir = "/tmp/tmnt_sound_test";
    std::string mk = "rm -rf " + dir + " && mkdir -p " + dir;
    if (system(mk.c_str()) != 0) { detail = "setup failed"; return false; }
    std::string py =
        "python3 -c \""
        "import struct;N=4;es=16;"
        "fat=bytearray(4+N*es);struct.pack_into('<I',fat,0,N);"
        "[struct.pack_into('<IIII',fat,4+i*es,100+i*50,32,i,0) for i in range(N)];"
        "big=bytearray(100+N*50+100);"
        "[big.__setitem__(slice(100+i*50,100+i*50+32),b'SOUNDPAYLOAD'+bytes([i])*20) for i in range(N)];"
        "open('/tmp/tmnt_sound_test/sound.fat','wb').write(fat);"
        "open('/tmp/tmnt_sound_test/sound.big','wb').write(big)\"";
    if (system(py.c_str()) != 0) { detail = "python sound setup failed"; return false; }

    tmnt::audio::SoundReader r;
    std::string err;
    if (!r.openPair(dir + "/sound.big", dir + "/sound.fat", err)) {
        detail = "openPair failed: " + err; return false;
    }
    tmnt::audio::SoundFatHeader hdr;
    tmnt::audio::SoundDiagnostics dg;
    if (!r.parseFatHeader(hdr, dg)) { detail = "parseFatHeader failed"; return false; }
    if (hdr.entryCount != 4 || hdr.entrySize != 16 || !hdr.littleEndian) {
        detail = "header wrong: count=" + std::to_string(hdr.entryCount)
                 + " es=" + std::to_string(hdr.entrySize);
        return false;
    }
    std::vector<tmnt::audio::SoundEntry> entries;
    if (!r.listEntries(entries, 100, dg) || entries.size() != 4) {
        detail = "listEntries failed"; return false;
    }
    if (entries[0].offset != 100 || entries[0].size != 32) {
        detail = "entry fields wrong"; return false;
    }
    std::string hex;
    if (!r.probeBig(entries[0].offset, entries[0].size, hex, dg)) {
        detail = "probeBig failed"; return false;
    }
    detail = "sound.big/.fat pair: 4 entries, entrySize 16 LE, probe ok";
    return true;
}

bool testFullPipeline(std::string& detail) {
    // End-to-end: scan folder → BF → sound → loop → audio → save → load
    const std::string dir = "/tmp/tmnt_pipeline";
    std::string mk = "rm -rf " + dir + " && mkdir -p " + dir;
    if (system(mk.c_str()) != 0) { detail = "setup failed"; return false; }

    // Build synthetic files in C++ (avoids shell escaping issues with \0)
    {
        // BIG v37 with 3 entries + 84-byte metadata
        const int N = 3;
        const uint32_t io = 68, mo = io + N * 8, po = mo + N * 84;
        std::vector<uint8_t> payloads[3] = {{'P','0'}, {'P','1'}, {'P','2'}};
        std::vector<uint8_t> names[3] = {{'n','0'}, {'n','1'}, {'n','2'}};
        uint32_t offs[3];
        uint32_t cursor = po;
        for (int i = 0; i < N; ++i) { offs[i] = cursor; cursor += 4 + payloads[i].size(); }
        size_t sz = cursor;
        std::vector<uint8_t> b(sz, 0);
        memcpy(b.data(), "BIG\0", 4);
        auto pk = [&](size_t pos, uint32_t v) {
            b[pos] = v & 0xFF; b[pos+1] = (v>>8)&0xFF; b[pos+2] = (v>>16)&0xFF; b[pos+3] = (v>>24)&0xFF;
        };
        pk(4, 37); pk(8, N); pk(32, N); pk(36, 1); pk(52, 68);
        for (int i = 0; i < N; ++i) {
            pk(io + i*8, offs[i]); pk(io + i*8 + 4, (uint32_t)i);
            pk(mo + i*84, (uint32_t)payloads[i].size());
            memcpy(b.data() + mo + i*84 + 20, names[i].data(), names[i].size());
            pk(offs[i], (uint32_t)payloads[i].size());
            memcpy(b.data() + offs[i] + 4, payloads[i].data(), payloads[i].size());
        }
        FILE* f = fopen((dir + "/turtles.bf").c_str(), "wb");
        fwrite(b.data(), 1, sz, f); fclose(f);
    }
    {
        // sound.big + sound.fat (4 entries, 16-byte)
        const int N = 4;
        std::vector<uint8_t> fat(4 + N * 16, 0);
        fat[0] = N & 0xFF; fat[1] = 0; fat[2] = 0; fat[3] = 0;
        for (int i = 0; i < N; ++i) {
            size_t rec = 4 + i * 16;
            uint32_t off = 100 + i * 50;
            fat[rec] = off & 0xFF; fat[rec+1] = (off>>8)&0xFF; fat[rec+2] = (off>>16)&0xFF; fat[rec+3] = (off>>24)&0xFF;
            fat[rec+4] = 32; fat[rec+5] = 0; fat[rec+6] = 0; fat[rec+7] = 0;
            fat[rec+8] = (uint32_t)i; fat[rec+9] = 0; fat[rec+10] = 0; fat[rec+11] = 0;
        }
        std::vector<uint8_t> big(100 + N * 50 + 100, 0);
        for (int i = 0; i < N; ++i) {
            memcpy(big.data() + 100 + i*50, "SND", 3);
            big[100 + i*50 + 3] = (uint8_t)i;
        }
        FILE* f1 = fopen((dir + "/sound.fat").c_str(), "wb");
        fwrite(fat.data(), 1, fat.size(), f1); fclose(f1);
        FILE* f2 = fopen((dir + "/sound.big").c_str(), "wb");
        fwrite(big.data(), 1, big.size(), f2); fclose(f2);
    }

    // 1. Folder scanner
    tmnt::resources::FolderScanner scanner;
    tmnt::resources::ScanReport rep;
    std::string err;
    if (!scanner.scan(dir, rep, err)) { detail = "scanner failed"; return false; }
    if (rep.bfCount != 1 || rep.bigCount != 1 || rep.fatCount != 1) {
        detail = "scanner counts wrong: " + rep.summary(); return false;
    }
    // 2. BF reader
    std::string bfPath = dir + "/turtles.bf";
    tmnt::resources::BfReader bf;
    if (!bf.open(bfPath, err)) { detail = "bf open failed"; return false; }
    tmnt::resources::BfHeader bh;
    tmnt::resources::BfDiagnostics bd;
    bf.parseHeader(bh, bd);
    if (bh.type != tmnt::resources::BfType::BigV37 || bh.entryCount != 3) {
        detail = "bf header wrong"; return false;
    }
    // 3. Sound reader
    tmnt::audio::SoundReader sr;
    if (!sr.openPair(dir + "/sound.big", dir + "/sound.fat", err)) { detail = "sound open failed"; return false; }
    tmnt::audio::SoundFatHeader sh;
    tmnt::audio::SoundDiagnostics sd;
    sr.parseFatHeader(sh, sd);
    if (sh.entryCount != 4) { detail = "sound header wrong"; return false; }
    // 4. Game loop with audio + save
    tmnt::audio::AudioEngine audio;
    tmnt::audio::AudioConfig acfg; acfg.sampleRate = 44100; acfg.channelCount = 2;
    if (!audio.init(acfg, nullptr, err)) { detail = "audio init failed"; return false; }
    tmnt::audio::PcmSound jump; jump.id = 1; jump.sampleRate = 44100; jump.channelCount = 2; jump.pcm.assign(4410, 0);
    if (!audio.load(jump, err)) { detail = "audio load failed"; return false; }
    tmnt::game::GameLoopConfig gcfg;
    gcfg.savePath = "/tmp/tmnt_pipeline_save.bin";
    gcfg.saveLevelId = "pipeline";
    gcfg.saveIntervalFrames = 0;
    tmnt::game::GameLoop loop(gcfg);
    tmnt::renderer::Renderer* stub = tmnt::renderer::createRenderer(tmnt::renderer::Backend::Stub);
    if (!stub || !stub->init(tmnt::renderer::Config{})) { detail = "stub renderer failed"; return false; }
    if (!loop.init(stub, tmnt::input::InputConfig{}, tmnt::game::PhysicsConfig{}, tmnt::game::CameraConfig{}, err)) {
        detail = "loop init failed"; return false;
    }
    loop.setAudio(&audio, 1, -1);
    // 5. Step + move + jump
    for (int i = 0; i < 40; ++i) { loop.input().onTouchDown(0, 0.33f, 0.78f); loop.step(); }
    loop.input().onTouchDown(1, 0.66f, 0.78f); // jump
    loop.step();
    loop.input().onTouchUp(1);
    loop.step(); // process the release edge → audio stop
    if (audio.activeCount() > 0) { detail = "audio not stopped after jump release"; return false; }
    // 6. Save
    if (!loop.saveNow(err)) { detail = "save failed"; return false; }
    // 7. Load in new loop
    tmnt::game::GameLoop loop2;
    if (!loop2.init(stub, tmnt::input::InputConfig{}, tmnt::game::PhysicsConfig{}, tmnt::game::CameraConfig{}, err)) {
        detail = "loop2 init failed"; return false;
    }
    if (!loop2.loadSave(gcfg.savePath, err)) { detail = "load failed"; return false; }
    float restoredX = loop2.gameplay().playerPos().x;
    if (restoredX < 0.5f) { detail = "position not restored"; return false; }
    delete stub;
    detail = "scanner+bf+sound+loop+audio+save+load — full pipeline ok, x=" + std::to_string(restoredX);
    return true;
}

} // namespace

std::vector<TestResult> runAllStages() {
    std::vector<TestResult> results;
    struct Case { const char* name; bool (*fn)(std::string&); };
    const Case cases[] = {
        {"stage7/scene_character_camera", testSceneCharacterCamera},
        {"stage8/collision_physics", testCollisionPhysics},
        {"stage8/save_system", testSave},
        {"stage8/gameplay_loop", testGameplay},
        {"stage10/input_manager", testInput},
        {"stage9/audio_engine", testAudio},
        {"stage11/perf_sampler", testPerf},
        {"stage12/game_loop", testGameLoop},
        {"stage12/game_loop_audio_jump", testGameLoopAudioJump},
        {"stage12/game_loop_audio_attack", testGameLoopAudioAttack},
        {"stage12/game_loop_autosave", testGameLoopAutoSave},
        {"stage12/game_loop_loadsave", testGameLoopLoadSave},
        {"resources/folder_scanner", testFolderScanner},
        {"resources/virtus_reader", testVirtusReader},
        {"stage5/bf_reader", testBfReader},
        {"stage5.2/sound_reader", testSoundReader},
        {"pipeline/full_integration", testFullPipeline},
    };
    for (const auto& c : cases) {
        TestResult r;
        r.name = c.name;
        r.passed = c.fn(r.detail);
        results.push_back(r);
    }
    return results;
}

std::string formatLog(const std::vector<TestResult>& results) {
    std::ostringstream oss;
    oss << "=== TMNT2007 stage smoke tests ===\n";
    int pass = 0, fail = 0;
    for (const auto& r : results) {
        oss << (r.passed ? "[PASS] " : "[FAIL] ") << r.name << " — " << r.detail << "\n";
        if (r.passed) ++pass; else ++fail;
    }
    oss << "=== summary: " << pass << " pass, " << fail << " fail, " << results.size() << " total ===\n";
    return oss.str();
}

} // namespace tmnt::testing
