// scene_objects.cpp -- Scene tools: objects, camera override, population spheres, random mission zones.

#include "probe_internal.h"

namespace probe {

// ---------------------------------------------------------------------------
// Scene tools: cameras, markers, annotations, population spheres, objective zones
// ---------------------------------------------------------------------------
//
// Steps `camera`, `marker`, `annotate` and `pop_sphere` (StepAction::Scene) set state that the
// frames use:
// - A camera override: the active space camera's DrawScene (CGameCamera vtable slot 30, checked
//   against the DrawScene symbols of freelancer.pdb) is patched per camera class. While an
//   override is set, the hook writes the camera's WorldXform (rotation, then position) and marks
//   its view dirty before the original draws the scene; the HUD drawn after the scene uses the
//   same camera, and the probe puts the game's transform back after SwapBuffers, before the
//   camera's next Update. Modes: overview (from above, north up), free (position and target),
//   orbit (around an object, optionally turning), follow (behind an object along its heading).
// - Markers and annotations: drawn into captures only (screenshot `annotate`, video_start
//   `annotate`), never on the game's screen. World points are projected with the camera the
//   frame was drawn with: p = R^T (world - position), screen = (ScreenCenterX + XScale p.x / -p.z,
//   ScreenCenterY + YScale p.y / -p.z).
// - Objects come from Server.dll (pub::System::ScanObjects, pub::SpaceObj::GetLocation,
//   pub::SpaceObj::GetHardpoint), names from the nickname lines of DATA\UNIVERSE hashed with
//   Common.dll's CreateID. Single player only: a multiplayer client reaches its own ship.
// - pop_sphere calls Content.dll's SpacePopAddExclusionSphere / SpacePopRemoveExclusionSphere
//   (found in Content.pdb, with or without the systemID parameter of the build); the marker
//   `pop_spheres` reads s_SpacePopExclusionSpheres (g_ in version 1.2).
// - rm_objective_zone: Content.dll's import of pub::Zone::GetSystem is hooked; a call from the
//   last call site inside CRandomMissionLoader::PickObjectiveZone (Content.pdb) is the picked
//   zone of a random mission offer, the calls from its other site are the candidates.

namespace {

constexpr size_t kCameraDrawSceneSlot = 30;  // CGameCamera::DrawScene (vtable offset 0x78)

BOOL CALLBACK CollectDrawSceneSymbols(PSYMBOL_INFO sym, ULONG /*size*/, PVOID context) {
    auto* out = static_cast<std::vector<uintptr_t>*>(context);
    const size_t len = std::strlen(sym->Name);
    const char suffix[] = "::DrawScene";
    if (len >= sizeof(suffix) - 1 && std::strcmp(sym->Name + len - (sizeof(suffix) - 1), suffix) == 0) {
        out->push_back(static_cast<uintptr_t>(sym->Address));
    }
    return TRUE;
}

void ResolveSceneAccess() {
    SceneAccess& a = g_SceneAccess;
    if (a.resolved) {
        return;
    }
    a.resolved = true;
    HMODULE exe = GetModuleHandleA(nullptr);
    HANDLE symHandle = reinterpret_cast<HANDLE>(static_cast<uintptr_t>(0x0F1F1F6F));
    if (SymInitialize(symHandle, GetExeDir().c_str(), FALSE)) {
        char path[MAX_PATH] = {};
        GetModuleFileNameA(exe, path, MAX_PATH);
        MODULEINFO info = {};
        K32GetModuleInformation(GetCurrentProcess(), exe, &info, sizeof(info));
        const DWORD64 base = SymLoadModuleEx(symHandle, nullptr, path, nullptr,
                                             static_cast<DWORD64>(reinterpret_cast<uintptr_t>(exe)),
                                             info.SizeOfImage, nullptr, 0);
        if (base != 0) {
            PdbGlobalSearch app = {"g_SpaceApp", 0};
            SymEnumSymbols(symHandle, base, "*g_SpaceApp", FindPdbGlobal, &app);
            if (app.address != 0) {
                a.spaceApp = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(app.address));
                a.activeCamera = PdbMemberOffset(symHandle, base, app.typeIndex, L"m_ActiveCamera", 0);
            }
            std::vector<char> symBuffer(sizeof(SYMBOL_INFO) + 256);
            auto* sym = reinterpret_cast<SYMBOL_INFO*>(symBuffer.data());
            sym->SizeOfStruct = sizeof(SYMBOL_INFO);
            sym->MaxNameLen = 255;
            if (SymGetTypeFromName(symHandle, base, "CSpaceCamera", sym)) {
                const ULONG type = sym->TypeIndex;
                a.worldXform = PdbMemberOffset(symHandle, base, type, L"WorldXform", 0);
                a.viewDirty = PdbMemberOffset(symHandle, base, type, L"ViewDirty", 0);
                a.centerX = PdbMemberOffset(symHandle, base, type, L"ScreenCenterX", 0);
                a.centerY = PdbMemberOffset(symHandle, base, type, L"ScreenCenterY", 0);
                a.xScale = PdbMemberOffset(symHandle, base, type, L"XScale", 0);
                a.yScale = PdbMemberOffset(symHandle, base, type, L"YScale", 0);
                a.halfFovX = PdbMemberOffset(symHandle, base, type, L"HalfFovXDeg", 0);
            }
            SymEnumSymbols(symHandle, base, "*DrawScene", CollectDrawSceneSymbols, &a.drawSceneFns);
            SymUnloadModule64(symHandle, base);
        }
        SymCleanup(symHandle);
    }
    a.ok = a.spaceApp != nullptr && a.activeCamera >= 0 && a.worldXform >= 0 && a.viewDirty >= 0 &&
           a.centerX >= 0 && a.centerY >= 0 && a.xScale >= 0 && a.yScale >= 0 && a.halfFovX >= 0 &&
           !a.drawSceneFns.empty();
    char msg[200];
    std::snprintf(msg, sizeof(msg), "\"event\":\"scene_access\",\"source\":\"pdb\",\"ok\":%s,\"draw_scene_fns\":%u",
                  a.ok ? "true" : "false", static_cast<unsigned>(a.drawSceneFns.size()));
    WriteLogLine(msg);
}

using FnGetHardpoint = int(__cdecl*)(const unsigned int& obj, const char* name, float* position, float* orientation);

// Nickname of a hashed id: every `nickname = ` line of the ini files under DATA\UNIVERSE, read
// once.
std::unordered_map<unsigned int, std::string> g_SceneNicknames;

bool g_SceneNicknamesLoaded = false;

// The string values of every `nickname` entry of a BINI file: "BINI", version, offset of the
// string table; then sections (name offset u16, entry count u16), entries (name offset u16,
// value count u8) and values (type u8: 1 int, 2 float, 3 string offset; 4 bytes).
void ReadBiniNicknames(const std::vector<char>& data, std::vector<std::string>& out) {
    const size_t size = data.size();
    const auto u16 = [&](size_t at) { return static_cast<unsigned>(static_cast<uint8_t>(data[at])) |
                                             (static_cast<unsigned>(static_cast<uint8_t>(data[at + 1])) << 8); };
    uint32_t strings = 0;
    std::memcpy(&strings, data.data() + 8, 4);
    if (strings > size) {
        return;
    }
    const auto text = [&](size_t offset) -> std::string {
        const size_t at = strings + offset;
        if (at >= size) return std::string();
        const char* begin = data.data() + at;
        return std::string(begin, strnlen(begin, size - at));
    };
    size_t at = 12;
    while (at + 4 <= strings) {
        const unsigned entries = u16(at + 2);
        at += 4;
        for (unsigned e = 0; e < entries && at + 3 <= strings; ++e) {
            const std::string name = text(u16(at));
            const unsigned values = static_cast<uint8_t>(data[at + 2]);
            at += 3;
            for (unsigned v = 0; v < values && at + 5 <= strings; ++v) {
                uint32_t value = 0;
                std::memcpy(&value, data.data() + at + 1, 4);
                if (v == 0 && data[at] == 3 && _stricmp(name.c_str(), "nickname") == 0) {
                    out.push_back(text(value));
                }
                at += 5;
            }
        }
    }
}

void LoadNicknamesFrom(const std::string& dir, FnCreateId createId, int depth) {
    WIN32_FIND_DATAA fd = {};
    HANDLE find = FindFirstFileA((dir + "\\*").c_str(), &fd);
    if (find == INVALID_HANDLE_VALUE) {
        return;
    }
    do {
        const std::string name = fd.cFileName;
        if (name == "." || name == "..") {
            continue;
        }
        const std::string full = dir + "\\" + name;
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
            if (depth < 4) {
                LoadNicknamesFrom(full, createId, depth + 1);
            }
            continue;
        }
        if (ToLower(name).size() < 4 || ToLower(name).substr(name.size() - 4) != ".ini") {
            continue;
        }
        FILE* f = std::fopen(full.c_str(), "rb");
        if (f == nullptr) {
            continue;
        }
        std::vector<char> data;
        char chunk[65536];
        size_t got = 0;
        while ((got = std::fread(chunk, 1, sizeof(chunk), f)) > 0) {
            data.insert(data.end(), chunk, chunk + got);
        }
        std::fclose(f);
        std::vector<std::string> nicknames;
        if (data.size() >= 12 && std::memcmp(data.data(), "BINI", 4) == 0) {
            ReadBiniNicknames(data, nicknames);
        } else {
            data.push_back('\0');
            const char* at = data.data();
            while (*at != '\0') {
                const char* end = std::strchr(at, '\n');
                const std::string text = Trim(StripInlineComment(std::string(at, end == nullptr ? std::strlen(at) : end - at)));
                at = end == nullptr ? at + std::strlen(at) : end + 1;
                const size_t eq = text.find('=');
                if (eq != std::string::npos && ToLower(Trim(text.substr(0, eq))) == "nickname") {
                    nicknames.push_back(Trim(text.substr(eq + 1)));
                }
            }
        }
        for (const std::string& nick : nicknames) {
            if (!nick.empty()) {
                g_SceneNicknames.emplace(createId(nick.c_str()), nick);
            }
        }
    } while (FindNextFileA(find, &fd));
    FindClose(find);
}

using FnObjectFindFirst = void*(__cdecl*)(int objectClass);

using FnObjectFindNext = void*(__cdecl*)();

using FnProjectileGetOwner = const unsigned int*(__fastcall*)(const void* self, void* edx);

using FnSimpleGetType = unsigned int(__fastcall*)(const void* self, void* edx);

struct CommonObjectAccess {
    bool resolved = false;
    FnObjectFindFirst findFirst = nullptr;
    FnObjectFindNext findNext = nullptr;
    FnProjectileGetOwner getOwner = nullptr;
    FnSimpleGetType getType = nullptr;
};

CommonObjectAccess g_CommonObjects;

constexpr unsigned int kClassShip = 0x503;

constexpr unsigned int kClassSolar = 0x303;

constexpr unsigned int kClassLoot = 0x803;

constexpr unsigned int kClassGuided = 0xa7;

constexpr unsigned int kClassBeam = 0x67;

void ResolveCommonObjectAccess() {
    CommonObjectAccess& a = g_CommonObjects;
    if (a.resolved) {
        return;
    }
    HMODULE common = GetModuleHandleA("common.dll");
    if (common == nullptr) {
        return;
    }
    a.resolved = true;
    a.findFirst = reinterpret_cast<FnObjectFindFirst>(FindExport(common, "?FindFirst@CObject@@SAPAU1@W4Class@1@@Z"));
    a.findNext = reinterpret_cast<FnObjectFindNext>(FindExport(common, "?FindNext@CObject@@SAPAU1@XZ"));
    a.getOwner = reinterpret_cast<FnProjectileGetOwner>(FindExport(common, "?GetOwner@CProjectile@@QBEABIXZ"));
    a.getType = reinterpret_cast<FnSimpleGetType>(FindExport(common, "?GetType@CSimple@@QBEIXZ"));
    WriteLogLine(std::string("\"event\":\"common_objects_access\",\"find_first\":") +
                 (a.findFirst != nullptr ? "true" : "false") + ",\"find_next\":" +
                 (a.findNext != nullptr ? "true" : "false") + ",\"get_owner\":" +
                 (a.getOwner != nullptr ? "true" : "false") + ",\"get_type\":" +
                 (a.getType != nullptr ? "true" : "false") + ",\"role\":\"" + g_ProbeRole + "\"");
}

int ListCommonObjectsGuarded(unsigned int objectClass, const uint8_t** out, int max) {
    const CommonObjectAccess& a = g_CommonObjects;
    int count = 0;
    __try {
        for (void* object = a.findFirst(static_cast<int>(objectClass)); object != nullptr && count < max;
             object = a.findNext()) {
            out[count++] = static_cast<const uint8_t*>(object);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return count;
}

bool ReadCommonObjectGuarded(const uint8_t* object, unsigned int objectClass, CommonObjectEntry& e) {
    __try {
        e.objectClass = objectClass;
        std::memcpy(e.rot, object + 0x08, sizeof(e.rot));
        std::memcpy(e.pos, object + 0x2c, sizeof(e.pos));
        e.id = *reinterpret_cast<const unsigned int*>(object + 0xb0);
        e.typeBits = g_CommonObjects.getType != nullptr ? g_CommonObjects.getType(object, nullptr) : 0;
        e.owner = 0;
        if ((objectClass == kClassBeam || objectClass == kClassGuided) && g_CommonObjects.getOwner != nullptr) {
            const unsigned int* owner = g_CommonObjects.getOwner(object, nullptr);
            e.owner = owner != nullptr ? *owner : 0;
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void CollectCommonObjects(unsigned int objectClass, std::vector<CommonObjectEntry>& out) {
    ResolveCommonObjectAccess();
    if (g_CommonObjects.findFirst == nullptr || g_CommonObjects.findNext == nullptr) {
        return;
    }
    static const uint8_t* s_Objects[8192];
    const int count = ListCommonObjectsGuarded(objectClass, s_Objects, 8192);
    for (int i = 0; i < count; ++i) {
        CommonObjectEntry e = {};
        if (ReadCommonObjectGuarded(s_Objects[i], objectClass, e)) {
            out.push_back(e);
        }
    }
}

// A multiplayer client's ships, solars, loot, missiles and gun rounds, read once per frame.
const std::vector<CommonObjectEntry>& ClientObjects() {
    static std::vector<CommonObjectEntry> s_Objects;
    static int s_Frame = -1;
    if (s_Frame != g_TotalFrames) {
        s_Frame = g_TotalFrames;
        s_Objects.clear();
        for (unsigned int objectClass : {kClassShip, kClassSolar, kClassLoot, kClassGuided, kClassBeam}) {
            CollectCommonObjects(objectClass, s_Objects);
        }
    }
    return s_Objects;
}

bool ObjectMotionGuarded(unsigned int id, float vel[3], float angular[3]) {
    __try {
        return g_TraceFns.getMotion != nullptr && g_TraceFns.getMotion(id, vel, angular) == 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// server_objects (a multiplayer client): the newest block of the server's ships, read once per
// frame (in the frame's SwapBuffers before the scenario's captures), and the wall clock of the
// read.
double g_ServerObjectsReadWallMs = 0.0;

unsigned int ScanObjectsGuarded(unsigned int system, unsigned int mask, unsigned int* buffer, unsigned int size) {
    unsigned int count = 0;
    const float origin[3] = {0.0f, 0.0f, 0.0f};
    __try {
        if (g_TraceFns.scanObjects(system, buffer, size, origin, -1.0f, mask, count) != 0) {
            count = 0;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        count = 0;
    }
    return count;
}

bool HardpointGuarded(FnGetHardpoint fn, unsigned int id, const char* name, float pos[3], float rot[9]) {
    __try {
        return fn(id, name, pos, rot) == 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

using FnCameraDrawScene = void(__fastcall*)(void* self, void* edx, unsigned int layers, unsigned int param);

std::map<void**, FnCameraDrawScene> g_CameraDrawSceneOrig;

uint8_t* g_CameraRestore = nullptr;

float g_CameraRestoreXform[12] = {};

float g_CameraRestoreHalfFov = 0.0f;  // the camera's half angle while a camera step's fov is set

// The camera's SetProperty (ICamera vtable slot 19) with "fovx" and the full angle.
using FnCameraSetProperty = bool(__fastcall*)(void* self, void* edx, const char* key, const char* value);

void SetCameraHalfFovGuarded(void* camera, float halfFovDeg) {
    char value[32];
    std::snprintf(value, sizeof(value), "%.6f", 2.0 * halfFovDeg);
    __try {
        void** vtbl = *static_cast<void***>(camera);
        reinterpret_cast<FnCameraSetProperty>(vtbl[19])(camera, nullptr, "fovx", value);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void Normalize3(double v[3]) {
    const double len = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (len > 1e-9) {
        v[0] /= len;
        v[1] /= len;
        v[2] /= len;
    }
}

}  // namespace

// Rotation rows with the camera axes as columns: right, up, back (= -forward).
void LookRotation(const double from[3], const double to[3], float rot[9]) {
    double f[3] = {to[0] - from[0], to[1] - from[1], to[2] - from[2]};
    Normalize3(f);
    double r[3] = {f[1] * 0.0 - f[2] * 1.0, f[2] * 0.0 - f[0] * 0.0, f[0] * 1.0 - f[1] * 0.0};  // f x (0,1,0)
    if (r[0] * r[0] + r[1] * r[1] + r[2] * r[2] < 1e-9) {
        r[0] = 1.0;
        r[1] = 0.0;
        r[2] = 0.0;
    }
    Normalize3(r);
    const double u[3] = {r[1] * f[2] - r[2] * f[1], r[2] * f[0] - r[0] * f[2], r[0] * f[1] - r[1] * f[0]};
    for (int i = 0; i < 3; ++i) {
        rot[i * 3 + 0] = static_cast<float>(r[i]);
        rot[i * 3 + 1] = static_cast<float>(u[i]);
        rot[i * 3 + 2] = static_cast<float>(-f[i]);
    }
}

namespace {

// The override camera of this frame; false for mode game or a target that is not there.
bool SceneCameraTransform(float halfFovXDeg, float rot[9], float pos[3]) {
    SceneCameraSpec& c = g_SceneCamera;
    if (c.mode == "game") {
        return false;
    }
    double target[3] = {};
    float targetRot[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
    const bool hasTarget = !c.target.empty() && ScenePoint(c.target, target, targetRot);
    if (c.mode == "overview") {
        const double* center = c.hasCenter ? c.center : (hasTarget ? target : nullptr);
        if (center == nullptr) {
            return false;
        }
        const double tanHalf = std::tan((std::max)(5.0, static_cast<double>(halfFovXDeg)) * 3.14159265358979 / 180.0);
        const double height = c.radius / tanHalf;
        pos[0] = static_cast<float>(center[0]);
        pos[1] = static_cast<float>(center[1] + height);
        pos[2] = static_cast<float>(center[2]);
        const float top[9] = {1, 0, 0, 0, 0, 1, 0, -1, 0};
        std::memcpy(rot, top, sizeof(top));
        return true;
    }
    if (c.mode == "free") {
        const double seconds = static_cast<double>(ProbeClockMs() - c.startMs) / 1000.0;
        double from[3], to[3];
        for (int i = 0; i < 3; ++i) {
            const double offset = c.velocity[i] * seconds;
            from[i] = c.pos[i] + offset;
            to[i] = hasTarget ? target[i] : c.lookAt[i] + offset;
            pos[i] = static_cast<float>(from[i]);
        }
        LookRotation(from, to, rot);
        return true;
    }
    if (!hasTarget) {
        return false;
    }
    double from[3] = {};
    if (c.mode == "orbit") {
        const double seconds = static_cast<double>(ProbeClockMs() - c.startMs) / 1000.0;
        const double yaw = (c.yaw + c.spin * seconds) * 3.14159265358979 / 180.0;
        const double pitch = c.pitch * 3.14159265358979 / 180.0;
        const double offset[3] = {c.distance * std::cos(pitch) * std::sin(yaw), c.distance * std::sin(pitch),
                                  c.distance * std::cos(pitch) * std::cos(yaw)};
        for (int i = 0; i < 3; ++i) {
            from[i] = target[i] + (c.targetFrame ? targetRot[i * 3 + 0] * offset[0] + targetRot[i * 3 + 1] * offset[1] +
                                                       targetRot[i * 3 + 2] * offset[2]
                                                 : offset[i]);
        }
    } else if (c.mode == "follow") {
        // Behind the object (its +z) and above it (its +y), looking at a point ahead of it.
        double ahead[3] = {};
        for (int i = 0; i < 3; ++i) {
            from[i] = target[i] + targetRot[i * 3 + 1] * c.height + targetRot[i * 3 + 2] * c.distance;
            ahead[i] = target[i] - targetRot[i * 3 + 2] * c.distance;
        }
        LookRotation(from, ahead, rot);
        pos[0] = static_cast<float>(from[0]);
        pos[1] = static_cast<float>(from[1]);
        pos[2] = static_cast<float>(from[2]);
        return true;
    } else {
        return false;
    }
    LookRotation(from, target, rot);
    pos[0] = static_cast<float>(from[0]);
    pos[1] = static_cast<float>(from[1]);
    pos[2] = static_cast<float>(from[2]);
    return true;
}

void RecordSceneViewGuarded(const uint8_t* cam) {
    const SceneAccess& a = g_SceneAccess;
    __try {
        std::memcpy(g_SceneView.rotation, cam + a.worldXform, sizeof(g_SceneView.rotation));
        std::memcpy(g_SceneView.position, cam + a.worldXform + 36, sizeof(g_SceneView.position));
        g_SceneView.centerX = *reinterpret_cast<const float*>(cam + a.centerX);
        g_SceneView.centerY = *reinterpret_cast<const float*>(cam + a.centerY);
        g_SceneView.xScale = *reinterpret_cast<const float*>(cam + a.xScale);
        g_SceneView.yScale = *reinterpret_cast<const float*>(cam + a.yScale);
        g_SceneView.halfFovX = *reinterpret_cast<const float*>(cam + a.halfFovX);
        g_SceneView.valid = true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_SceneView.valid = false;
    }
}

void __fastcall HookCameraDrawScene(void* self, void* edx, unsigned int layers, unsigned int param) {
    void** vtbl = *static_cast<void***>(self);
    const auto it = g_CameraDrawSceneOrig.find(vtbl);
    if (it == g_CameraDrawSceneOrig.end()) {
        return;
    }
    const FnCameraDrawScene original = it->second;
    auto* cam = static_cast<uint8_t*>(self);
    const SceneAccess& a = g_SceneAccess;
    float rot[9] = {};
    float pos[3] = {};
    const float halfFov = *reinterpret_cast<const float*>(cam + a.halfFovX);
    if (g_CameraRestore == nullptr && SceneCameraTransform(halfFov, rot, pos)) {
        std::memcpy(g_CameraRestoreXform, cam + a.worldXform, sizeof(g_CameraRestoreXform));
        g_CameraRestore = cam;
        std::memcpy(cam + a.worldXform, rot, sizeof(rot));
        std::memcpy(cam + a.worldXform + 36, pos, sizeof(pos));
        cam[a.viewDirty] = 1;
        if (g_SceneCamera.fov > 0.0) {
            g_CameraRestoreHalfFov = halfFov;
            SetCameraHalfFovGuarded(cam, static_cast<float>(g_SceneCamera.fov));
        }
    }
    RecordSceneViewGuarded(cam);
    g_SceneView.overview = g_CameraRestore != nullptr && g_SceneCamera.mode == "overview";
    g_SceneView.overviewRadius = g_SceneCamera.radius;
    g_SceneView.frame = g_TotalFrames;
    original(self, edx, layers, param);
}

void* ActiveSpaceCameraGuarded() {
    __try {
        return *reinterpret_cast<void* const*>(g_SceneAccess.spaceApp + g_SceneAccess.activeCamera);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

// The target of a relative jump (E9) at `code`, else `code`.
uintptr_t FollowJumpThunkGuarded(uintptr_t code) {
    __try {
        const auto* bytes = reinterpret_cast<const uint8_t*>(code);
        if (bytes[0] == 0xE9) {
            return code + 5 + *reinterpret_cast<const int32_t*>(bytes + 1);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return code;
}

struct PdbFunctionSearch {
    const char* name;
    DWORD64 address = 0;
    ULONG size = 0;
    ULONG typeIndex = 0;
};

BOOL CALLBACK FindPdbFunction(PSYMBOL_INFO sym, ULONG /*size*/, PVOID context) {
    auto* search = static_cast<PdbFunctionSearch*>(context);
    const size_t nameLen = std::strlen(search->name);
    const size_t symLen = std::strlen(sym->Name);
    if (symLen < nameLen || std::strcmp(sym->Name + symLen - nameLen, search->name) != 0) {
        return TRUE;
    }
    if (symLen > nameLen && sym->Name[symLen - nameLen - 1] != ':') {
        return TRUE;
    }
    search->address = sym->Address;
    search->size = sym->Size;
    search->typeIndex = sym->TypeIndex;
    return FALSE;
}

// The caller removes the arguments in every form, so a call in the wrong form leaves the stack
// as it was. ECX holds the system in every form, so a call in the wrong form stores the same
// values each time and a second call in that form finds them again.
bool CallPopSphereGuarded(uintptr_t fn, PopSphereCall call, unsigned int system, float x, float y, float z,
                          float radius) {
    __try {
        if (call == PopSphereCall::Floats) {
            reinterpret_cast<void(__cdecl*)(float, float, float, float)>(fn)(x, y, z, radius);
        } else if (call == PopSphereCall::SystemStack) {
            __asm {
                push radius
                push z
                push y
                push x
                push system
                mov ecx, system
                mov eax, fn
                call eax
                add esp, 20
            }
        } else {
            __asm {
                push radius
                push z
                push y
                push x
                mov ecx, system
                mov eax, fn
                call eax
                add esp, 16
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// The spheres that hold x, y, z and the radius (each within 0.01; the radius within 1).
int CountPopSpheresAt(float x, float y, float z, float radius) {
    static PopSphere spheres[256];
    int count = 0;
    ReadPopSpheresGuarded(spheres, 256, count);
    int found = 0;
    for (int i = 0; i < count; ++i) {
        if (std::fabs(spheres[i].x - x) <= 0.01f && std::fabs(spheres[i].y - y) <= 0.01f &&
            std::fabs(spheres[i].z - z) <= 0.01f && std::fabs(spheres[i].radius - radius) < 1.0f) {
            ++found;
        }
    }
    return found;
}

using FnZoneGetSystem = unsigned int(__cdecl*)(unsigned int zone);

FnZoneGetSystem g_OrigZoneGetSystem = nullptr;

uintptr_t g_PickZoneLastSite = 0;  // the last call site of PickObjectiveZone seen so far

int g_PickZoneCandidates = 0;      // calls from the other site since the last pick

void CountRmZone(std::vector<RmOfferZone>& list, unsigned int zone, const std::string& nickname) {
    auto it = std::find_if(list.begin(), list.end(), [&](const RmOfferZone& z) { return z.zone == zone; });
    if (it == list.end()) {
        list.push_back({zone, nickname, 0});
        it = list.end() - 1;
    }
    ++it->offers;
}

unsigned int __cdecl HookZoneGetSystem(unsigned int zone) {
    const unsigned int system = g_OrigZoneGetSystem(zone);
    const uintptr_t site = reinterpret_cast<uintptr_t>(_ReturnAddress());
    const PopSphereAccess& p = g_PopSpheres;
    if (p.pickStart == 0 || site < p.pickStart || site >= p.pickEnd) {
        return system;
    }
    if (site > g_PickZoneLastSite) {
        g_PickZoneLastSite = site;
    }
    if (site < g_PickZoneLastSite) {
        ++g_PickZoneCandidates;
        return system;
    }
    const std::string zoneName = NicknameForId(zone);
    const std::string systemName = NicknameForId(system);
    CountRmZone(g_RmPickZones, zone, zoneName);
    char msg[512];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"rm_objective_zone\",\"frame\":%d,\"zone\":%u,\"nickname\":\"%s\",\"system\":\"%s\","
                  "\"exclusion\":%s,\"candidates\":%d,\"site\":\"0x%x\"",
                  g_TotalFrames, zone, JsonEscape(zoneName).c_str(), JsonEscape(systemName).c_str(),
                  ToLower(zoneName).find("_exclusion") != std::string::npos ? "true" : "false", g_PickZoneCandidates,
                  static_cast<unsigned int>(site - p.pickStart));
    WriteGameEvent(msg);
    CountGameEvent("rm_objective_zone");
    if (ToLower(zoneName).find("_exclusion") != std::string::npos) {
        CountGameEvent("rm_objective_zone.exclusion");
    }
    g_PickZoneCandidates = 0;
    return system;
}

using FnCreateMission = int(__fastcall*)(void* self, void* edx, const void* request, void** outMission);

FnCreateMission g_OrigCreateMission = nullptr;

int g_RmCreateLogged = 0;

bool ReadRmMissionGuarded(const uint8_t* mission, unsigned& zone, unsigned& system, unsigned& group) {
    const PopSphereAccess& p = g_PopSpheres;
    __try {
        zone = p.objectiveZoneOffset >= 0 ? *reinterpret_cast<const unsigned*>(mission + p.objectiveZoneOffset) : 0;
        system = p.destSysOffset >= 0 ? *reinterpret_cast<const unsigned*>(mission + p.destSysOffset) : 0;
        group = p.enemyGroupOffset >= 0 ? *reinterpret_cast<const unsigned*>(mission + p.enemyGroupOffset) : 0;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// While a CreateMission runs, Content.dll's calls of pub::Zone::GetPopulation (the zone's
// population size and first groups) and of the group/group pub::Reputation::GetReputation
// (result and feeling) are logged as rm_population and rm_reputation, at most 200 each.
bool g_InRmCreate = false;

int g_RmPopulationLogged = 0;

int g_RmReputationLogged = 0;

using FnZoneGetPopulation = int(__cdecl*)(unsigned int zone, const void*& population);

using FnGroupReputation = int(__cdecl*)(const unsigned int& groupA, const unsigned int& groupB, float& value);

FnZoneGetPopulation g_OrigZoneGetPopulation = nullptr;

FnGroupReputation g_OrigGroupReputation = nullptr;

bool ReadPopulationGuarded(const void* population, int& count, unsigned groups[3], float weights[3]) {
    __try {
        const auto* items = static_cast<const uint8_t* const*>(population);
        const uint8_t* first = items[0];
        const uint8_t* last = items[1];
        count = first == nullptr ? 0 : static_cast<int>((last - first) / 8);
        for (int i = 0; i < 3 && i < count; ++i) {
            groups[i] = *reinterpret_cast<const unsigned*>(first + i * 8);
            weights[i] = *reinterpret_cast<const float*>(first + i * 8 + 4);
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

int __cdecl HookZoneGetPopulation(unsigned int zone, const void*& population) {
    const int result = g_OrigZoneGetPopulation(zone, population);
    if (g_InRmCreate && g_RmPopulationLogged < 200) {
        ++g_RmPopulationLogged;
        int count = -1;
        unsigned groups[3] = {};
        float weights[3] = {};
        if (population != nullptr) ReadPopulationGuarded(population, count, groups, weights);
        char msg[320];
        std::snprintf(msg, sizeof(msg),
                      "\"event\":\"rm_population\",\"zone\":\"%s\",\"result\":%d,\"groups\":%d,"
                      "\"first\":[%u,%u,%u],\"frame\":%d",
                      JsonEscape(NicknameForId(zone)).c_str(), result, count, groups[0], groups[1], groups[2],
                      g_TotalFrames);
        WriteLogLine(msg);
    }
    return result;
}

int __cdecl HookGroupReputation(const unsigned int& groupA, const unsigned int& groupB, float& value) {
    const int result = g_OrigGroupReputation(groupA, groupB, value);
    if (g_InRmCreate && g_RmReputationLogged < 200) {
        ++g_RmReputationLogged;
        char msg[200];
        std::snprintf(msg, sizeof(msg),
                      "\"event\":\"rm_reputation\",\"a\":%u,\"b\":%u,\"result\":%d,\"value\":%.3f,\"frame\":%d",
                      groupA, groupB, result, static_cast<double>(value), g_TotalFrames);
        WriteLogLine(msg);
    }
    return result;
}

int __fastcall HookCreateMission(void* self, void* edx, const void* request, void** outMission) {
    g_InRmCreate = true;
    const int result = g_OrigCreateMission(self, edx, request, outMission);
    g_InRmCreate = false;
    if (result == 0 && outMission != nullptr && *outMission != nullptr) {
        unsigned zone = 0, system = 0, group = 0;
        if (ReadRmMissionGuarded(static_cast<const uint8_t*>(*outMission), zone, system, group) && zone != 0) {
            CountRmZone(g_RmOfferZones, zone, NicknameForId(zone));
        }
    }
    CountGameEvent("rm_create." + std::to_string(result));
    if (g_RmCreateLogged < 60) {
        ++g_RmCreateLogged;
        unsigned zone = 0, system = 0, group = 0;
        const uint8_t* mission = outMission != nullptr ? static_cast<const uint8_t*>(*outMission) : nullptr;
        if (mission != nullptr) {
            ReadRmMissionGuarded(mission, zone, system, group);
        }
        const auto* req = static_cast<const uint8_t*>(request);
        char msg[320];
        std::snprintf(msg, sizeof(msg),
                      "\"event\":\"rm_create\",\"result\":%d,\"difficulty\":%.3f,\"offer_group\":%d,\"zone\":\"%s\","
                      "\"dest_system\":\"%s\",\"enemy_group\":\"0x%08x\",\"frame\":%d",
                      result, static_cast<double>(*reinterpret_cast<const float*>(req + 12)),
                      *reinterpret_cast<const int*>(req + 8), JsonEscape(NicknameForId(zone)).c_str(),
                      JsonEscape(NicknameForId(system)).c_str(), group, g_TotalFrames);
        WriteLogLine(msg);
    }
    return result;
}

void HookRmCreateMission() {
    const PopSphereAccess& p = g_PopSpheres;
    if (p.loaderVtable == 0 || p.createMission == 0) {
        WriteLogLine("\"event\":\"rm_create_hook\",\"ok\":false,\"detail\":\"no vftable or CreateMission in Content.pdb\"");
        return;
    }
    void** vtbl = reinterpret_cast<void**>(p.loaderVtable);
    for (int slot = 0; slot < 16; ++slot) {
        const uintptr_t target = FollowJumpThunkGuarded(reinterpret_cast<uintptr_t>(vtbl[slot]));
        if (target != p.createMission) {
            continue;
        }
        DWORD oldProtect = 0;
        if (!VirtualProtect(&vtbl[slot], sizeof(void*), PAGE_READWRITE, &oldProtect)) {
            break;
        }
        g_OrigCreateMission = reinterpret_cast<FnCreateMission>(vtbl[slot]);
        vtbl[slot] = reinterpret_cast<void*>(&HookCreateMission);
        DWORD dummy = 0;
        VirtualProtect(&vtbl[slot], sizeof(void*), oldProtect, &dummy);
        WriteLogLine("\"event\":\"rm_create_hook\",\"ok\":true,\"slot\":" + std::to_string(slot));
        return;
    }
    WriteLogLine("\"event\":\"rm_create_hook\",\"ok\":false,\"detail\":\"CreateMission not in the first 16 slots\"");
}

}  // namespace

SceneAccess g_SceneAccess;

// ---- Points, objects, names ----

FnCreateId SceneCreateId() {
    static FnCreateId fn = nullptr;
    static bool looked = false;
    if (!looked) {
        looked = true;
        HMODULE common = GetModuleHandleA("common.dll");
        if (common != nullptr) {
            fn = reinterpret_cast<FnCreateId>(GetProcAddress(common, "CreateID"));
            if (fn == nullptr) {
                fn = reinterpret_cast<FnCreateId>(FindExport(common, "?CreateID@@YAIPBD@Z"));
            }
        }
    }
    return fn;
}

std::string NicknameForId(unsigned int id) {
    if (!g_SceneNicknamesLoaded) {
        g_SceneNicknamesLoaded = true;
        const FnCreateId createId = SceneCreateId();
        if (createId != nullptr) {
            LoadNicknamesFrom(GetExeDir() + "\\..\\DATA\\UNIVERSE", createId, 0);
        }
        char msg[120];
        std::snprintf(msg, sizeof(msg), "\"event\":\"scene_nicknames\",\"create_id\":%s,\"count\":%u",
                      createId != nullptr ? "true" : "false", static_cast<unsigned>(g_SceneNicknames.size()));
        WriteLogLine(msg);
    }
    const auto it = g_SceneNicknames.find(id);
    return it == g_SceneNicknames.end() ? std::string() : it->second;
}

// ---- Objects of Common.dll (a multiplayer client's own objects; the server's ships) ----

bool IsMultiplayerClient() {
    return g_ProbeRole == "client";
}

// The gun rounds and missiles of this process (any role), read once per frame.
const std::vector<CommonObjectEntry>& SceneRounds() {
    static std::vector<CommonObjectEntry> s_Rounds;
    static int s_Frame = -1;
    if (s_Frame != g_TotalFrames) {
        s_Frame = g_TotalFrames;
        s_Rounds.clear();
        CollectCommonObjects(kClassBeam, s_Rounds);
        CollectCommonObjects(kClassGuided, s_Rounds);
    }
    return s_Rounds;
}

const CommonObjectEntry* FindClientObject(unsigned int id) {
    if (id == 0) {
        return nullptr;
    }
    for (const CommonObjectEntry& e : ClientObjects()) {
        if (e.id == id) {
            return &e;
        }
    }
    return nullptr;
}

const SharedServerObjects* ServerObjectsNow() {
    static SharedServerObjects s_Copy;
    static int s_Frame = -1;
    static bool s_Valid = false;
    if (s_Frame != g_TotalFrames) {
        s_Frame = g_TotalFrames;
        s_Valid = ReadSharedServerObjects(s_Copy);
        g_ServerObjectsReadWallMs = WallClockMs();
    }
    return s_Valid ? &s_Copy : nullptr;
}

// The server's position of a ship (id 0: the server's first player's ship), carried forward along
// the ship's velocity from the server's tick to the moment of the frame's read; `ageMs` is the
// time carried (at most 250 ms).
bool ServerShipPosition(unsigned int id, float pos[3], double* ageMs) {
    const SharedServerObjects* s = ServerObjectsNow();
    if (s == nullptr) {
        return false;
    }
    if (id == 0) {
        id = s->playerShip;
    }
    for (int i = 0; i < s->count; ++i) {
        const SharedServerObject& o = s->objects[i];
        if (o.id != id) {
            continue;
        }
        const double age = (std::max)(0.0, (std::min)(250.0, g_ServerObjectsReadWallMs - s->wallMs));
        for (int k = 0; k < 3; ++k) {
            pos[k] = o.pos[k] + o.vel[k] * static_cast<float>(age / 1000.0);
        }
        if (ageMs != nullptr) {
            *ageMs = age;
        }
        return true;
    }
    return false;
}

// server_objects = true, the server's process, every tick: every ship of the server with its
// position and velocity, and the first player's ship, into the shared block.
void ServerObjectsTick() {
    if (!g_Config.serverObjects || g_ProbeRole != "server") {
        return;
    }
    SharedServerObjects* view = OpenSharedServerObjects(true);
    if (view == nullptr) {
        return;
    }
    static std::vector<CommonObjectEntry> s_Ships;
    s_Ships.clear();
    CollectCommonObjects(kClassShip, s_Ships);
    unsigned int player = 0;
    const bool haveExports = ResolveTraceExports();
    if (haveExports && g_TraceFns.getShip(GamePlayerId(), player) != 0) {
        player = 0;
    }
    InterlockedIncrement(&view->seq);
    MemoryBarrier();
    const int count = (std::min)(static_cast<int>(s_Ships.size()), kSharedServerObjectsMax);
    for (int i = 0; i < count; ++i) {
        SharedServerObject& o = view->objects[i];
        o.id = s_Ships[i].id;
        o.typeBits = s_Ships[i].typeBits;
        std::memcpy(o.pos, s_Ships[i].pos, sizeof(o.pos));
        float angular[3] = {};
        if (!haveExports || !ObjectMotionGuarded(o.id, o.vel, angular)) {
            o.vel[0] = o.vel[1] = o.vel[2] = 0.0f;
        }
    }
    view->count = count;
    view->playerShip = player;
    view->tick = static_cast<unsigned int>(g_TotalFrames);
    view->wallMs = WallClockMs();
    MemoryBarrier();
    InterlockedIncrement(&view->seq);
    static bool s_Logged = false;
    if (!s_Logged && count > 0) {
        s_Logged = true;
        WriteLogLine("\"event\":\"server_objects\",\"ships\":" + std::to_string(count) + ",\"player\":" +
                     std::to_string(player));
    }
}

bool ObjectLocationGuarded(unsigned int id, float pos[3], float rot[9]) {
    if (IsMultiplayerClient()) {
        const CommonObjectEntry* e = FindClientObject(id);
        if (e == nullptr) {
            return false;
        }
        std::memcpy(pos, e->pos, sizeof(e->pos));
        std::memcpy(rot, e->rot, sizeof(e->rot));
        return true;
    }
    __try {
        return g_TraceFns.getLocation(id, pos, rot) == 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

unsigned int ScenePlayerShip() {
    if (IsMultiplayerClient()) {
        return g_ClientOwnShip;
    }
    if (!ResolveTraceExports()) {
        return 0;
    }
    unsigned int ship = 0;
    __try {
        if (g_TraceFns.getShip(GamePlayerId(), ship) != 0) {
            ship = 0;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        ship = 0;
    }
    return ship;
}

unsigned int ScenePlayerSystem() {
    if (!ResolveTraceExports()) {
        return 0;
    }
    unsigned int system = 0;
    __try {
        if (g_TraceFns.getSystem(GamePlayerId(), system) != 0) {
            system = 0;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        system = 0;
    }
    return system;
}

// The objects of the player's system whose type has a bit of mask (pub::System::ScanObjects).
std::vector<unsigned int> SceneScan(unsigned int mask) {
    std::vector<unsigned int> ids;
    if (IsMultiplayerClient()) {
        // A multiplayer client: the objects the client has.
        for (const CommonObjectEntry& e : ClientObjects()) {
            if ((e.typeBits & mask) != 0) {
                ids.push_back(e.id);
            }
        }
        return ids;
    }
    const unsigned int system = ScenePlayerSystem();
    if (system == 0 || g_TraceFns.scanObjects == nullptr) {
        return ids;
    }
    static unsigned int buffer[4096];
    const unsigned int count = ScanObjectsGuarded(system, mask, buffer, 4096);
    ids.assign(buffer, buffer + (std::min)(count, 4096u));
    return ids;
}

unsigned int SceneTypeMask(const std::string& name) {
    const std::string n = ToLower(name);
    if (n == "ship" || n == "ships") return 0x7f0000u;
    if (n == "guided" || n == "missile") return 0x1000000u;
    if (n == "loot") return 0x10000000u;
    if (n == "station" || n == "base") return 0x100u;
    if (n == "planet") return 0x3u;
    if (n == "solar") return 0x1 | 0x2 | 0x4 | 0x8 | 0x40 | 0x100 | 0x800;
    if (n == "lane") return 0x80u;
    return 0;
}

bool ParseTriple(const std::string& text, double out[3]) {
    double v[3] = {};
    char rest = 0;
    if (std::sscanf(text.c_str(), " %lf , %lf , %lf %c", &v[0], &v[1], &v[2], &rest) != 3) {
        return false;
    }
    out[0] = v[0];
    out[1] = v[1];
    out[2] = v[2];
    return true;
}

// The object id of a spec: player, ship:<id>, obj:<id>, object:<nickname>, label:<mission label>
// (story.cpp), nearest:<type>.
unsigned int SceneObjectOf(const std::string& spec) {
    const std::string s = ToLower(Trim(spec));
    if (s == "player") {
        return ScenePlayerShip();
    }
    const size_t colon = s.find(':');
    if (colon == std::string::npos) {
        return 0;
    }
    const std::string kind = s.substr(0, colon);
    const std::string value = Trim(spec.substr(colon + 1));
    if (kind == "ship" || kind == "obj") {
        return static_cast<unsigned int>(std::strtoul(value.c_str(), nullptr, 0));
    }
    if (kind == "object") {
        const FnCreateId createId = SceneCreateId();
        return createId != nullptr ? createId(value.c_str()) : 0;
    }
    if (kind == "label") {
        return StoryObjectOf(value);
    }
    if (kind == "nearest") {
        const unsigned int mask = SceneTypeMask(value);
        const unsigned int player = ScenePlayerShip();
        float origin[3] = {};
        float rot[9] = {};
        if (mask == 0 || player == 0 || !ObjectLocationGuarded(player, origin, rot)) {
            return 0;
        }
        unsigned int best = 0;
        double bestDist = 1e30;
        for (unsigned int id : SceneScan(mask)) {
            float p[3] = {};
            if (id == player || !ObjectLocationGuarded(id, p, rot)) {
                continue;
            }
            const double d = (p[0] - origin[0]) * (p[0] - origin[0]) + (p[1] - origin[1]) * (p[1] - origin[1]) +
                             (p[2] - origin[2]) * (p[2] - origin[2]);
            if (d < bestDist) {
                bestDist = d;
                best = id;
            }
        }
        return best;
    }
    return 0;
}

// A world point (and the object's rotation when the spec names an object): numbers "x, y, z",
// an object spec, or "<object spec>@<hardpoint>". pub::SpaceObj::GetHardpoint answers a point
// on the object; a point within 300 m of the object's origin, or nearer to it than to the
// system's origin (the outer berth points of a large station), is taken as world, any other as
// the object's local frame.
bool ScenePoint(const std::string& spec, double out[3], float* rotOut) {
    double v[3] = {};
    if (ParseTriple(spec, v)) {
        std::memcpy(out, v, sizeof(v));
        return true;
    }
    // "<place>+local:x,y,z": the offset in the frame of the place's object (x right, y up,
    // z back).
    const size_t local = ToLower(spec).find("+local:");
    if (local != std::string::npos) {
        double offset[3] = {};
        float rot[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
        if (!ParseTriple(spec.substr(local + 7), offset) || !ScenePoint(spec.substr(0, local), out, rot)) {
            return false;
        }
        for (int i = 0; i < 3; ++i) {
            out[i] += rot[i * 3 + 0] * offset[0] + rot[i * 3 + 1] * offset[1] + rot[i * 3 + 2] * offset[2];
        }
        if (rotOut != nullptr) {
            std::memcpy(rotOut, rot, sizeof(rot));
        }
        return true;
    }
    // "server:player" / "server:<id>": the position the server holds (server_objects).
    const std::string lower = ToLower(Trim(spec));
    if (lower.rfind("server:", 0) == 0) {
        const std::string which = Trim(lower.substr(7));
        const unsigned int id =
            which == "player" ? 0u : static_cast<unsigned int>(std::strtoul(which.c_str(), nullptr, 0));
        float pos[3] = {};
        if (!ServerShipPosition(id, pos)) {
            return false;
        }
        out[0] = pos[0];
        out[1] = pos[1];
        out[2] = pos[2];
        return true;
    }
    std::string objectSpec = spec;
    std::string hardpoint;
    const size_t at = spec.find('@');
    if (at != std::string::npos) {
        objectSpec = spec.substr(0, at);
        hardpoint = Trim(spec.substr(at + 1));
    }
    const unsigned int id = SceneObjectOf(objectSpec);
    float pos[3] = {};
    float rot[9] = {};
    if (id == 0 || (!IsMultiplayerClient() && g_TraceFns.getLocation == nullptr) ||
        !ObjectLocationGuarded(id, pos, rot)) {
        // A multiplayer client: its own ship from the ship object.
        if (ToLower(Trim(objectSpec)) == "player" && hardpoint.empty() && ReadClientShipPosition(pos)) {
            out[0] = pos[0];
            out[1] = pos[1];
            out[2] = pos[2];
            return true;
        }
        return false;
    }
    if (rotOut != nullptr) {
        std::memcpy(rotOut, rot, sizeof(rot));
    }
    out[0] = pos[0];
    out[1] = pos[1];
    out[2] = pos[2];
    if (hardpoint.empty()) {
        return true;
    }
    const auto getHardpoint = reinterpret_cast<FnGetHardpoint>(
        FindExport(GetModuleHandleA("server.dll"), "?GetHardpoint@SpaceObj@pub@@YAHABIPBDPAVVector@@PAVMatrix@@@Z"));
    float hp[3] = {};
    float hpRot[9] = {};
    if (getHardpoint == nullptr || !HardpointGuarded(getHardpoint, id, hardpoint.c_str(), hp, hpRot)) {
        return false;
    }
    const double dx = hp[0] - pos[0];
    const double dy = hp[1] - pos[1];
    const double dz = hp[2] - pos[2];
    const double hpFromOrigin = static_cast<double>(hp[0]) * hp[0] + static_cast<double>(hp[1]) * hp[1] +
                                static_cast<double>(hp[2]) * hp[2];
    if (dx * dx + dy * dy + dz * dz < 300.0 * 300.0 || dx * dx + dy * dy + dz * dz < hpFromOrigin) {
        out[0] = hp[0];
        out[1] = hp[1];
        out[2] = hp[2];
    } else {
        for (int i = 0; i < 3; ++i) {
            out[i] = pos[i] + rot[i * 3 + 0] * hp[0] + rot[i * 3 + 1] * hp[1] + rot[i * 3 + 2] * hp[2];
        }
    }
    return true;
}

// ---- Camera override ----

SceneCameraSpec g_SceneCamera;

SceneView g_SceneView;

// The game's camera transform back, after the frame (before the camera's next Update).
void RestoreSceneCamera() {
    if (g_CameraRestore == nullptr) {
        return;
    }
    std::memcpy(g_CameraRestore + g_SceneAccess.worldXform, g_CameraRestoreXform, sizeof(g_CameraRestoreXform));
    g_CameraRestore[g_SceneAccess.viewDirty] = 1;
    if (g_CameraRestoreHalfFov > 0.0f) {
        SetCameraHalfFovGuarded(g_CameraRestore, g_CameraRestoreHalfFov);
        g_CameraRestoreHalfFov = 0.0f;
    }
    g_CameraRestore = nullptr;
}

// Patches the DrawScene slot of the active camera's class once.
void PatchActiveCamera() {
    if (g_ProbeRole == "server") {
        return;
    }
    ResolveSceneAccess();
    if (!g_SceneAccess.ok) {
        return;
    }
    void* cam = ActiveSpaceCameraGuarded();
    if (cam == nullptr) {
        return;
    }
    void** vtbl = *static_cast<void***>(cam);
    if (g_CameraDrawSceneOrig.count(vtbl) != 0) {
        return;
    }
    void* slot = vtbl[kCameraDrawSceneSlot];
    // An incrementally linked (Debug) build puts a jump thunk in the vtable; its target is the
    // function the PDB names.
    const uintptr_t target = FollowJumpThunkGuarded(reinterpret_cast<uintptr_t>(slot));
    const bool known = std::find(g_SceneAccess.drawSceneFns.begin(), g_SceneAccess.drawSceneFns.end(),
                                 target) != g_SceneAccess.drawSceneFns.end();
    if (!known) {
        g_CameraDrawSceneOrig[vtbl] = nullptr;
        WriteLogLine("\"event\":\"camera_hook\",\"ok\":false,\"detail\":\"slot 30 is not a DrawScene\"");
        return;
    }
    DWORD oldProtect = 0;
    if (!VirtualProtect(&vtbl[kCameraDrawSceneSlot], sizeof(void*), PAGE_READWRITE, &oldProtect)) {
        return;
    }
    g_CameraDrawSceneOrig[vtbl] = reinterpret_cast<FnCameraDrawScene>(slot);
    vtbl[kCameraDrawSceneSlot] = reinterpret_cast<void*>(&HookCameraDrawScene);
    DWORD dummy = 0;
    VirtualProtect(&vtbl[kCameraDrawSceneSlot], sizeof(void*), oldProtect, &dummy);
    char msg[160];
    std::snprintf(msg, sizeof(msg), "\"event\":\"camera_hook\",\"ok\":true,\"vtable\":\"0x%p\",\"frame\":%d",
                  static_cast<void*>(vtbl), g_TotalFrames);
    WriteLogLine(msg);
}

// ---- Population spheres (Content.dll) ----

PopSphereAccess g_PopSpheres;

// A game that is loaded loads Content.dll again, which can come to another address.
void ResolvePopSpheres(HMODULE content) {
    PopSphereAccess& p = g_PopSpheres;
    if (p.content == content) {
        return;
    }
    p = PopSphereAccess();
    p.content = content;
    HANDLE symHandle = reinterpret_cast<HANDLE>(static_cast<uintptr_t>(0x0F1F1F7F));
    if (!SymInitialize(symHandle, GetExeDir().c_str(), FALSE)) {
        return;
    }
    char path[MAX_PATH] = {};
    GetModuleFileNameA(content, path, MAX_PATH);
    MODULEINFO info = {};
    K32GetModuleInformation(GetCurrentProcess(), content, &info, sizeof(info));
    const DWORD64 base = SymLoadModuleEx(symHandle, nullptr, path, nullptr,
                                         static_cast<DWORD64>(reinterpret_cast<uintptr_t>(content)), info.SizeOfImage,
                                         nullptr, 0);
    if (base != 0) {
        PdbFunctionSearch add = {"SpacePopAddExclusionSphere"};
        PdbFunctionSearch remove = {"SpacePopRemoveExclusionSphere"};
        PdbFunctionSearch pick = {"CRandomMissionLoader::PickObjectiveZone"};
        SymEnumSymbols(symHandle, base, "*SpacePopAddExclusionSphere", FindPdbFunction, &add);
        SymEnumSymbols(symHandle, base, "*SpacePopRemoveExclusionSphere", FindPdbFunction, &remove);
        SymEnumSymbols(symHandle, base, "*PickObjectiveZone", FindPdbFunction, &pick);
        p.add = static_cast<uintptr_t>(add.address);
        p.remove = static_cast<uintptr_t>(remove.address);
        DWORD children = 0;
        if (add.typeIndex != 0 &&
            SymGetTypeInfo(symHandle, base, add.typeIndex, TI_GET_CHILDRENCOUNT, &children)) {
            p.params = static_cast<int>(children);
        }
        p.pickStart = static_cast<uintptr_t>(pick.address);
        p.pickEnd = p.pickStart + pick.size;
        PdbFunctionSearch create = {"CRandomMissionLoader::CreateMission"};
        SymEnumSymbols(symHandle, base, "*CreateMission", FindPdbFunction, &create);
        p.createMission = static_cast<uintptr_t>(create.address);
        PdbGlobalSearch vtable = {"CRandomMissionLoader::`vftable'", 0};
        SymEnumSymbols(symHandle, base, "*CRandomMissionLoader::`vftable'", FindPdbGlobal, &vtable);
        p.loaderVtable = static_cast<uintptr_t>(vtable.address);
        PdbGlobalSearch spheres = {"s_SpacePopExclusionSpheres", 0};
        SymEnumSymbols(symHandle, base, "*s_SpacePopExclusionSpheres", FindPdbGlobal, &spheres);
        if (spheres.address == 0) {
            spheres = {"g_SpacePopExclusionSpheres", 0};  // up to version 1.2
            SymEnumSymbols(symHandle, base, "*g_SpacePopExclusionSpheres", FindPdbGlobal, &spheres);
        }
        p.vector = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(spheres.address));
        p.firstOffset = -1;
        if (spheres.typeIndex != 0) {
            p.firstOffset = PdbMemberOffset(symHandle, base, spheres.typeIndex, L"_First", 0);
            if (p.firstOffset < 0) {
                p.firstOffset = PdbMemberOffset(symHandle, base, spheres.typeIndex, L"_Myfirst", 0);
            }
        }
        std::vector<char> symBuffer(sizeof(SYMBOL_INFO) + 256);
        auto* sym = reinterpret_cast<SYMBOL_INFO*>(symBuffer.data());
        sym->SizeOfStruct = sizeof(SYMBOL_INFO);
        sym->MaxNameLen = 255;
        if (SymGetTypeFromName(symHandle, base, "CRandomMissionData", sym)) {
            p.enemyGroupOffset = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"EnemyGroup", 0);
            p.destSysOffset = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"DestSys", 0);
            p.objectiveZoneOffset = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"ObjectiveZone", 0);
            p.difficultyOffset = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"Difficulty", 0);
        }
        if (SymGetTypeFromName(symHandle, base, "SpacePopExclusionSphere", sym)) {
            ULONG64 length = 0;
            SymGetTypeInfo(symHandle, base, sym->TypeIndex, TI_GET_LENGTH, &length);
            p.size = static_cast<long>(length);
            p.systemOffset = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"SystemID", 0);
            p.radiusOffset = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"Radius", 0);
            const long x = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"x", 0);
            const long y = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"y", 0);
            const long z = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"z", 0);
            if (x >= 0 && y >= 0 && z >= 0) {
                p.xOffset = x;
                p.yOffset = y;
                p.zOffset = z;
            }
        }
        SymUnloadModule64(symHandle, base);
    }
    SymCleanup(symHandle);
    char msg[300];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"pop_sphere_access\",\"add\":%s,\"remove\":%s,\"params\":%d,\"spheres\":%s,"
                  "\"record_size\":%ld,\"first_offset\":%ld,\"fields\":[%ld,%ld,%ld,%ld,%ld],\"system_field\":%s,\"pick_objective_zone\":%s",
                  p.add != 0 ? "true" : "false", p.remove != 0 ? "true" : "false", p.params,
                  p.vector != nullptr ? "true" : "false", p.size, p.firstOffset, p.xOffset, p.yOffset, p.zOffset,
                  p.radiusOffset, p.systemOffset, p.systemOffset >= 0 ? "true" : "false",
                  p.pickStart != 0 ? "true" : "false");
    WriteLogLine(msg);
}

bool ReadPopSpheresGuarded(PopSphere* out, int maxCount, int& count) {
    const PopSphereAccess& p = g_PopSpheres;
    count = 0;
    if (p.vector == nullptr || p.size < 16 || p.radiusOffset < 0) {
        return false;
    }
    __try {
        // Without the member in the PDB: the first of offsets 0 and 4 where first <= last <= end
        // and both spans hold whole records, at most 4096 (an allocator word may come before the
        // pointers).
        long offset = p.firstOffset;
        for (long k = 0; offset < 0 && k <= 4; k += 4) {
            const uintptr_t* w = reinterpret_cast<const uintptr_t*>(p.vector + k);
            if (w[0] <= w[1] && w[1] <= w[2] && (w[1] - w[0]) % p.size == 0 && (w[2] - w[0]) % p.size == 0 &&
                (w[2] - w[0]) / p.size <= 4096 && (w[0] != 0 || w[2] == 0)) {
                offset = k;
            }
        }
        if (offset < 0) {
            return false;
        }
        const uint8_t* first = *reinterpret_cast<const uint8_t* const*>(p.vector + offset);
        const uint8_t* last = *reinterpret_cast<const uint8_t* const*>(p.vector + offset + 4);
        for (const uint8_t* at = first; at != nullptr && at < last && count < maxCount; at += p.size) {
            PopSphere& s = out[count++];
            s.x = *reinterpret_cast<const float*>(at + p.xOffset);
            s.y = *reinterpret_cast<const float*>(at + p.yOffset);
            s.z = *reinterpret_cast<const float*>(at + p.zOffset);
            s.radius = *reinterpret_cast<const float*>(at + p.radiusOffset);
            s.system = p.systemOffset >= 0 ? *reinterpret_cast<const unsigned int*>(at + p.systemOffset) : 0;
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

PopSphereCall g_PopSphereCall = PopSphereCall::Unknown;

const char* PopSphereCallName(PopSphereCall call) {
    switch (call) {
        case PopSphereCall::Floats: return "floats";
        case PopSphereCall::SystemStack: return "system_stack";
        case PopSphereCall::SystemInEcx: return "system_in_ecx";
        default: return "unknown";
    }
}

// Adds or removes a sphere. A build with the system parameter is called in the stack form first;
// when the sphere list does not show the change, that call is undone with the opposite function
// in the same form, and the ECX form follows. The form that works is kept for the run.
bool PopSphereChange(bool add, unsigned int system, float x, float y, float z, float radius) {
    const PopSphereAccess& p = g_PopSpheres;
    const uintptr_t fn = add ? p.add : p.remove;
    const uintptr_t undo = add ? p.remove : p.add;
    if (fn == 0 || (p.params != 4 && p.params != 5)) {
        return false;
    }
    if (p.params == 4) {
        g_PopSphereCall = PopSphereCall::Floats;
    }
    if (g_PopSphereCall != PopSphereCall::Unknown) {
        return CallPopSphereGuarded(fn, g_PopSphereCall, system, x, y, z, radius);
    }
    const int before = CountPopSpheresAt(x, y, z, radius);
    for (PopSphereCall call : {PopSphereCall::SystemStack, PopSphereCall::SystemInEcx}) {
        if (!CallPopSphereGuarded(fn, call, system, x, y, z, radius)) {
            return false;
        }
        const int after = CountPopSpheresAt(x, y, z, radius);
        // An add leaves the sphere in the list; a remove takes one away (or finds none to take).
        const bool took = add ? after > 0 : (after < before || before == 0);
        if (took) {
            g_PopSphereCall = call;
            WriteLogLine(std::string("\"event\":\"pop_sphere_call\",\"form\":\"") + PopSphereCallName(call) + "\"");
            return true;
        }
        if (undo != 0) {
            CallPopSphereGuarded(undo, call, system, x, y, z, radius);
        }
    }
    return false;
}

// ---- rm_objective_zone (Content.dll's import of pub::Zone::GetSystem) ----

std::vector<RmOfferZone> g_RmOfferZones;
std::vector<RmOfferZone> g_RmPickZones;

// Content.dll is loaded: the population spheres and the objective zone hook.
// ---- rm_create (CRandomMissionLoader::CreateMission, a virtual of the loader) ----
//
// The vftable slot of CRandomMissionLoader that holds CreateMission (both from Content.pdb) is
// replaced; the hook calls the original and logs `rm_create` with the result code
// (RM_CREATE_OK 0, NO_ENEMY_GROUP 1, NO_OFFER 2, NO_OBJECTIVE 3), the request's difficulty and
// offer group, and the mission's objective zone, system and enemy group (counted as
// rm_create.<code>; the first 60 logged).

void SceneOnContentLoaded(HMODULE content) {
    ResolvePopSpheres(content);
    HookRmCreateMission();
    // The addresses belong to the Server.dll that was loaded with an earlier Content.dll.
    g_OrigZoneGetPopulation = nullptr;
    g_OrigGroupReputation = nullptr;
    g_OrigZoneGetSystem = nullptr;
    const bool population = PatchModuleIat(content, "Server.dll", "?GetPopulation@Zone@pub@@YAHIAAPBV?$WeightedVector@I@@@Z",
                                           reinterpret_cast<void*>(&HookZoneGetPopulation),
                                           reinterpret_cast<void**>(&g_OrigZoneGetPopulation));
    const bool reputation = PatchModuleIat(content, "Server.dll", "?GetReputation@Reputation@pub@@YAHABI0AAM@Z",
                                           reinterpret_cast<void*>(&HookGroupReputation),
                                           reinterpret_cast<void**>(&g_OrigGroupReputation));
    WriteLogLine(std::string("\"event\":\"rm_trace_hooks\",\"population\":") + (population ? "true" : "false") +
                 ",\"reputation\":" + (reputation ? "true" : "false"));
    if (g_PopSpheres.pickStart != 0) {
        const bool hooked = PatchModuleIat(content, "Server.dll", "?GetSystem@Zone@pub@@YAII@Z",
                                           reinterpret_cast<void*>(&HookZoneGetSystem),
                                           reinterpret_cast<void**>(&g_OrigZoneGetSystem));
        WriteLogLine(std::string("\"event\":\"rm_zone_hook\",\"ok\":") + (hooked ? "true" : "false"));
    }
}

}  // namespace probe
