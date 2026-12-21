// scene_markers.cpp -- Scene tools: markers and annotations state, effects in view, system data.

#include "probe_internal.h"

enum VibeResult : int;

namespace probe {

// ---- Markers and annotations ----

namespace {

constexpr size_t kEffectBucketBytes = 12;  // EffectTypeBucket: Count, Head, Tail

constexpr size_t kEffectGetWorldPosSlot = 2;

constexpr int kEffectNodeLimit = 4096;

struct EffectAccess {
    bool resolved = false;
    bool ok = false;
    const uint8_t* buckets = nullptr;
    long flags = -1;
    long typeId = -1;
};

EffectAccess g_EffectAccess;

void ResolveEffectAccess() {
    EffectAccess& a = g_EffectAccess;
    if (a.resolved) {
        return;
    }
    a.resolved = true;
    HMODULE exe = GetModuleHandleA(nullptr);
    HANDLE symHandle = reinterpret_cast<HANDLE>(static_cast<uintptr_t>(0x0F1F1F71));
    if (SymInitialize(symHandle, GetExeDir().c_str(), FALSE)) {
        char path[MAX_PATH] = {};
        GetModuleFileNameA(exe, path, MAX_PATH);
        MODULEINFO info = {};
        K32GetModuleInformation(GetCurrentProcess(), exe, &info, sizeof(info));
        const DWORD64 base = SymLoadModuleEx(symHandle, nullptr, path, nullptr,
                                             static_cast<DWORD64>(reinterpret_cast<uintptr_t>(exe)),
                                             info.SizeOfImage, nullptr, 0);
        if (base != 0) {
            PdbGlobalSearch buckets = {"g_EffectTypeBuckets", 0};
            SymEnumSymbols(symHandle, base, "*g_EffectTypeBuckets", FindPdbGlobal, &buckets);
            a.buckets = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(buckets.address));
            std::vector<char> symBuffer(sizeof(SYMBOL_INFO) + 256);
            auto* sym = reinterpret_cast<SYMBOL_INFO*>(symBuffer.data());
            sym->SizeOfStruct = sizeof(SYMBOL_INFO);
            sym->MaxNameLen = 255;
            if (SymGetTypeFromName(symHandle, base, "CEffectBase", sym)) {
                a.flags = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"EffectFlags", 0);
                a.typeId = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"EffectTypeID", 0);
            }
            SymUnloadModule64(symHandle, base);
        }
        SymCleanup(symHandle);
    }
    a.ok = a.buckets != nullptr && a.flags >= 0 && a.typeId >= 0;
    char msg[200];
    std::snprintf(msg, sizeof(msg), "\"event\":\"effect_access\",\"ok\":%s,\"flags\":%ld,\"type_id\":%ld",
                  a.ok ? "true" : "false", a.flags, a.typeId);
    WriteLogLine(msg);
}

struct RawEffect {
    int type;
    float pos[3];
    float radius;
};

using FnEffectGetWorldPos = float(__thiscall*)(void* self, float* out);

// The live effects of every bucket into `out` (at most `capacity`); false on a fault.
bool ReadEffectsGuarded(RawEffect* out, int capacity, int& count) {
    const EffectAccess& a = g_EffectAccess;
    count = 0;
    __try {
        for (int t = 0; t < kEffectTypeCount; ++t) {
            const uint8_t* bucket = a.buckets + t * kEffectBucketBytes;
            const uint8_t* node = *reinterpret_cast<const uint8_t* const*>(bucket + 4);
            int guard = 0;
            while (node != nullptr && guard++ < kEffectNodeLimit && count < capacity) {
                uint8_t* effect = *reinterpret_cast<uint8_t* const*>(node + 8);
                node = *reinterpret_cast<const uint8_t* const*>(node + 4);
                if (effect == nullptr || (effect[a.flags] & 2) != 0) {
                    continue;
                }
                RawEffect& e = out[count];
                e.type = static_cast<int>(*reinterpret_cast<const unsigned*>(effect + a.typeId));
                void** vtbl = *reinterpret_cast<void***>(effect);
                const auto getWorldPos = reinterpret_cast<FnEffectGetWorldPos>(vtbl[kEffectGetWorldPosSlot]);
                e.radius = getWorldPos(effect, e.pos);
                ++count;
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Whether the effect type `type` matches `pattern`: a type name with or without EFT_, any case;
// a trailing * matches every name with that prefix.
bool EffectTypeMatches(int type, const std::string& pattern) {
    if (type < 0 || type >= kEffectTypeCount) {
        return false;
    }
    std::string want = ToLower(Trim(pattern));
    if (want.rfind("eft_", 0) != 0) {
        want = "eft_" + want;
    }
    const std::string name = ToLower(kEffectTypeNames[type]);
    if (!want.empty() && want.back() == '*') {
        want.pop_back();
        return name.rfind(want, 0) == 0;
    }
    return name == want;
}

// One section of an ini file (text or BINI): its name and entries, every value as text.
struct IniEntry {
    std::string key;
    std::vector<std::string> values;
};

struct IniSection {
    std::string name;
    std::vector<IniEntry> entries;

    const IniEntry* Find(const char* key) const {
        for (const IniEntry& e : entries) {
            if (_stricmp(e.key.c_str(), key) == 0) return &e;
        }
        return nullptr;
    }
    std::string Value(const char* key, size_t index = 0) const {
        const IniEntry* e = Find(key);
        return e != nullptr && index < e->values.size() ? e->values[index] : std::string();
    }
    double Number(const char* key, size_t index, double fallback) const {
        const std::string v = Value(key, index);
        return v.empty() ? fallback : std::atof(v.c_str());
    }
};

// Every section of an ini file, text or BINI (layout as in ReadBiniNicknames).
bool ReadIniSections(const std::string& path, std::vector<IniSection>& out) {
    std::vector<char> data;
    if (!ReadSceneFile(path, data)) {
        return false;
    }
    if (data.size() >= 12 && std::memcmp(data.data(), "BINI", 4) == 0) {
        const size_t size = data.size();
        const auto u16 = [&](size_t at) { return static_cast<unsigned>(static_cast<uint8_t>(data[at])) |
                                                 (static_cast<unsigned>(static_cast<uint8_t>(data[at + 1])) << 8); };
        uint32_t strings = 0;
        std::memcpy(&strings, data.data() + 8, 4);
        if (strings > size) {
            return false;
        }
        const auto text = [&](size_t offset) -> std::string {
            const size_t at = strings + offset;
            if (at >= size) return std::string();
            const char* begin = data.data() + at;
            return std::string(begin, strnlen(begin, size - at));
        };
        size_t at = 12;
        while (at + 4 <= strings) {
            IniSection section;
            section.name = text(u16(at));
            const unsigned entries = u16(at + 2);
            at += 4;
            for (unsigned e = 0; e < entries && at + 3 <= strings; ++e) {
                IniEntry entry;
                entry.key = text(u16(at));
                const unsigned values = static_cast<uint8_t>(data[at + 2]);
                at += 3;
                for (unsigned v = 0; v < values && at + 5 <= strings; ++v) {
                    const char type = data[at];
                    uint32_t raw = 0;
                    std::memcpy(&raw, data.data() + at + 1, 4);
                    if (type == 1) {
                        entry.values.push_back(std::to_string(static_cast<int32_t>(raw)));
                    } else if (type == 2) {
                        float f = 0.0f;
                        std::memcpy(&f, &raw, 4);
                        char number[32];
                        std::snprintf(number, sizeof(number), "%.9g", f);
                        entry.values.push_back(number);
                    } else {
                        entry.values.push_back(text(raw));
                    }
                    at += 5;
                }
                section.entries.push_back(entry);
            }
            out.push_back(section);
        }
        return true;
    }
    data.push_back('\0');
    const char* at = data.data();
    while (*at != '\0') {
        const char* end = std::strchr(at, '\n');
        const std::string line = Trim(StripInlineComment(std::string(at, end == nullptr ? std::strlen(at) : end - at)));
        at = end == nullptr ? at + std::strlen(at) : end + 1;
        if (line.size() >= 2 && line.front() == '[') {
            const size_t close = line.find(']');
            out.push_back({Trim(line.substr(1, close == std::string::npos ? std::string::npos : close - 1)), {}});
            continue;
        }
        const size_t eq = line.find('=');
        if (eq == std::string::npos || out.empty()) {
            continue;
        }
        IniEntry entry;
        entry.key = Trim(line.substr(0, eq));
        entry.values = SplitCommaList(line.substr(eq + 1));
        out.back().entries.push_back(entry);
    }
    return true;
}

// Text of a resource string id: the DLL is id >> 16 (0 resources.dll, then the [Resources] DLL
// lines of freelancer.ini in order), the string id & 0xFFFF.
std::string SceneIdsText(unsigned int ids) {
    static std::vector<HMODULE> dlls;
    static bool loaded = false;
    if (!loaded) {
        loaded = true;
        const std::string dir = GetExeDir();
        dlls.push_back(LoadLibraryExA((dir + "\\resources.dll").c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE));
        std::vector<IniSection> ini;
        ReadIniSections(dir + "\\freelancer.ini", ini);
        for (const IniSection& s : ini) {
            if (_stricmp(s.name.c_str(), "Resources") != 0) continue;
            for (const IniEntry& e : s.entries) {
                if (_stricmp(e.key.c_str(), "DLL") == 0 && !e.values.empty()) {
                    dlls.push_back(LoadLibraryExA((dir + "\\" + e.values[0]).c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE));
                }
            }
        }
    }
    const unsigned int index = ids >> 16;
    if (ids == 0 || index >= dlls.size() || dlls[index] == nullptr) {
        return std::string();
    }
    wchar_t buffer[512] = {};
    const int n = LoadStringW(dlls[index], ids & 0xFFFFu, buffer, 511);
    return n > 0 ? WideToUtf8(buffer) : std::string();
}

// A zone of the player's system as the system file gives it, with the kind the marker zones
// colours it by: path (path_label), field (named by an [Asteroids] or [Nebula] section),
// exclusion (property_flags 0x30000), mission (nickname with "vignette"), lane (nickname with
// "tradelane", a box), damage (damage key), population (encounter or density), other.
struct SceneZone {
    std::string nickname;
    std::string kind;
    std::string shape;
    double pos[3] = {};
    double rot[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};  // row-major, world = pos + rot * local
    double size[3] = {};
    int pathIndex = -1;
    std::string pathLabel;
};

struct SceneSystemData {
    unsigned int system = 0;
    bool loaded = false;
    std::vector<SceneZone> zones;
    std::unordered_map<unsigned int, unsigned int> objectNames;  // object id -> ids_name
};

SceneSystemData g_SceneSystem;

// The game's EulerMatrix (Common.dll, Csys.cpp) in double.
void SceneEulerMatrix(double pitchDeg, double yawDeg, double rollDeg, double m[9]) {
    const double k = 3.14159265358979 / 180.0;
    const double sp = std::sin(pitchDeg * k), cp = std::cos(pitchDeg * k);
    const double sy = std::sin(yawDeg * k), cy = std::cos(yawDeg * k);
    const double sr = std::sin(rollDeg * k), cr = std::cos(rollDeg * k);
    m[0] = cr * cy;
    m[1] = sy * sp * cr - sr * cp;
    m[2] = cr * cp * sy + sr * sp;
    m[3] = sr * cy;
    m[4] = sy * sp * sr + cr * cp;
    m[5] = sr * cp * sy - cr * sp;
    m[6] = -sy;
    m[7] = cy * sp;
    m[8] = cy * cp;
}

// The zones and object names of the player's system, read once per system from the file that
// DATA\UNIVERSE\universe.ini names for it.
const SceneSystemData& SceneSystem() {
    const unsigned int system = ScenePlayerSystem();
    SceneSystemData& d = g_SceneSystem;
    if (system == 0 || (d.loaded && d.system == system)) {
        return d;
    }
    d = SceneSystemData();
    d.system = system;
    d.loaded = true;
    const FnCreateId createId = SceneCreateId();
    const std::string universeDir = GetExeDir() + "\\..\\DATA\\UNIVERSE\\";
    std::vector<IniSection> universe;
    ReadIniSections(universeDir + "universe.ini", universe);
    std::string file;
    for (const IniSection& s : universe) {
        if (_stricmp(s.name.c_str(), "system") != 0 || createId == nullptr) continue;
        const std::string nickname = s.Value("nickname");
        if (!nickname.empty() && createId(nickname.c_str()) == system) {
            file = s.Value("file");
            break;
        }
    }
    std::vector<IniSection> sections;
    const bool read = !file.empty() && ReadIniSections(universeDir + file, sections);
    std::set<std::string> fieldZones;
    for (const IniSection& s : sections) {
        if (_stricmp(s.name.c_str(), "Asteroids") == 0 || _stricmp(s.name.c_str(), "Nebula") == 0) {
            fieldZones.insert(ToLower(s.Value("zone")));
        }
    }
    for (const IniSection& s : sections) {
        if (_stricmp(s.name.c_str(), "Object") == 0) {
            const std::string nickname = s.Value("nickname");
            const std::string idsName = s.Value("ids_name");
            if (!nickname.empty() && !idsName.empty() && createId != nullptr) {
                d.objectNames[createId(nickname.c_str())] = static_cast<unsigned int>(std::strtoul(idsName.c_str(), nullptr, 10));
            }
            continue;
        }
        if (_stricmp(s.name.c_str(), "zone") != 0) continue;
        SceneZone z;
        z.nickname = s.Value("nickname");
        z.shape = ToLower(s.Value("shape"));
        for (int i = 0; i < 3; ++i) {
            z.pos[i] = s.Number("pos", i, 0.0);
            z.size[i] = s.Number("size", i, 0.0);
        }
        SceneEulerMatrix(s.Number("rotate", 0, 0.0), s.Number("rotate", 1, 0.0), s.Number("rotate", 2, 0.0), z.rot);
        const std::string lower = ToLower(z.nickname);
        const unsigned long flags = std::strtoul(s.Value("property_flags").c_str(), nullptr, 10);
        if (s.Find("path_label") != nullptr) {
            z.kind = "path";
            z.pathLabel = ToLower(s.Value("path_label", 0));
            z.pathIndex = std::atoi(s.Value("path_label", 1).c_str());
        } else if (fieldZones.count(lower) != 0) {
            z.kind = "field";
        } else if ((flags & 0x30000u) != 0) {
            z.kind = "exclusion";
        } else if (lower.find("vignette") != std::string::npos) {
            z.kind = "mission";
        } else if (lower.find("tradelane") != std::string::npos && z.shape == "box") {
            z.kind = "lane";
        } else if (s.Find("damage") != nullptr) {
            z.kind = "damage";
        } else if (s.Find("encounter") != nullptr || s.Find("density") != nullptr) {
            z.kind = "population";
        } else {
            z.kind = "other";
        }
        d.zones.push_back(z);
    }
    char msg[400];
    std::snprintf(msg, sizeof(msg), "\"event\":\"scene_system\",\"system\":%u,\"file\":\"%s\",\"read\":%s,\"zones\":%u,\"objects\":%u",
                  system, JsonEscape(file).c_str(), read ? "true" : "false", static_cast<unsigned>(d.zones.size()),
                  static_cast<unsigned>(d.objectNames.size()));
    WriteLogLine(msg);
    return d;
}

using FnGetRep = int(__cdecl*)(unsigned int, int&);

using FnGetAffiliation = VibeResult(__cdecl*)(const int&, unsigned int&, bool);
using FnLegacyGetAffiliation = int(__cdecl*)(const int&, unsigned int&, bool);

using FnGetGroupName = unsigned int(__cdecl*)(unsigned int);

using FnGetNickname = int(__cdecl*)(void*, const unsigned int&);

bool SceneShipGroupGuarded(FnGetRep getRep, FnGetAffiliation getAffiliation, FnLegacyGetAffiliation getLegacyAffiliation,
                           unsigned int ship, unsigned int& group) {
    __try {
        int rep = 0;
        if (getRep(ship, rep) != 0 || rep == 0) {
            return false;
        }
        group = 0xffffffffu;
        const int result = getAffiliation != nullptr ? static_cast<int>(getAffiliation(rep, group, false))
                                                     : getLegacyAffiliation(rep, group, false);
        return result == 0 && group != 0xffffffffu && group != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// The group's nickname (Reputation::GetNickname into a FixedString<16>: length, 16 chars) and
// name id.
void SceneGroupInfoGuarded(FnGetNickname getNickname, FnGetGroupName getName, unsigned int group, char nickname[17],
                           unsigned int& ids) {
    struct {
        unsigned int length;
        char data[16];
    } text = {};
    __try {
        if (getNickname != nullptr && getNickname(&text, group) == 0) {
            std::memcpy(nickname, text.data, 16);
        }
        if (getName != nullptr) {
            ids = getName(group);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    nickname[16] = '\0';
}

// The name of a ship's archetype: CObject::Find (CLASS_SHIP), CObject::GetArchetype and the
// IDsName member of Archetype::CRootArchetype, its offset from Common.pdb; the text from the
// resource DLLs.
using FnObjectFind = void*(__cdecl*)(const unsigned int&, int);

using FnObjectMember = void*(__fastcall*)(void* self, void* edx);

struct ShipArchAccess {
    bool resolved = false;
    FnObjectFind find = nullptr;
    FnObjectMember getArchetype = nullptr;
    FnObjectMember release = nullptr;
    long idsName = -1;
};

ShipArchAccess g_ShipArch;

void ResolveShipArchAccess() {
    ShipArchAccess& a = g_ShipArch;
    if (a.resolved) {
        return;
    }
    a.resolved = true;
    HMODULE common = GetModuleHandleA("common.dll");
    if (common == nullptr) {
        return;
    }
    a.find = reinterpret_cast<FnObjectFind>(GetProcAddress(common, "?Find@CObject@@SAPAU1@ABIW4Class@1@@Z"));
    a.getArchetype = reinterpret_cast<FnObjectMember>(
        GetProcAddress(common, "?GetArchetype@CObject@@QBEPAUCRootArchetype@Archetype@@XZ"));
    a.release = reinterpret_cast<FnObjectMember>(GetProcAddress(common, "?Release@CObject@@QAEIXZ"));
    HANDLE symHandle = reinterpret_cast<HANDLE>(static_cast<uintptr_t>(0x0F1F1F75));
    if (SymInitialize(symHandle, GetExeDir().c_str(), FALSE)) {
        char path[MAX_PATH] = {};
        GetModuleFileNameA(common, path, MAX_PATH);
        MODULEINFO info = {};
        K32GetModuleInformation(GetCurrentProcess(), common, &info, sizeof(info));
        const DWORD64 base = SymLoadModuleEx(symHandle, nullptr, path, nullptr,
                                             static_cast<DWORD64>(reinterpret_cast<uintptr_t>(common)),
                                             info.SizeOfImage, nullptr, 0);
        if (base != 0) {
            std::vector<char> symBuffer(sizeof(SYMBOL_INFO) + 256);
            auto* sym = reinterpret_cast<SYMBOL_INFO*>(symBuffer.data());
            sym->SizeOfStruct = sizeof(SYMBOL_INFO);
            sym->MaxNameLen = 255;
            if (SymGetTypeFromName(symHandle, base, "Archetype::CRootArchetype", sym)) {
                a.idsName = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"IDsName", 0);
            }
            SymUnloadModule64(symHandle, base);
        }
        SymCleanup(symHandle);
    }
    char msg[200];
    std::snprintf(msg, sizeof(msg), "\"event\":\"ship_arch_access\",\"find\":%s,\"get_archetype\":%s,\"ids_name\":%ld",
                  a.find != nullptr ? "true" : "false", a.getArchetype != nullptr ? "true" : "false", a.idsName);
    WriteLogLine(msg);
}

unsigned int ShipArchIdsGuarded(unsigned int ship) {
    const ShipArchAccess& a = g_ShipArch;
    unsigned int ids = 0;
    __try {
        void* object = a.find(ship, 0x503);
        if (object == nullptr) {
            return 0;
        }
        const auto* arch = static_cast<const uint8_t*>(a.getArchetype(object, nullptr));
        if (arch != nullptr) {
            ids = *reinterpret_cast<const unsigned int*>(arch + a.idsName);
        }
        if (a.release != nullptr) {
            a.release(object, nullptr);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
    return ids;
}

// Colours for factions without a color_<nickname> key, in the order the factions are first
// drawn.
const COLORREF kFactionPalette[] = {RGB(80, 140, 255),  RGB(255, 70, 60),   RGB(255, 160, 40), RGB(255, 230, 60),
                                    RGB(255, 90, 230),  RGB(70, 220, 255),  RGB(170, 120, 255), RGB(160, 255, 120),
                                    RGB(255, 180, 180), RGB(200, 160, 90),  RGB(120, 200, 180), RGB(255, 255, 255)};

// The outline of a convex point set on the screen (Andrew's monotone chain).
std::vector<POINT> SceneConvexHull(std::vector<POINT> pts) {
    std::sort(pts.begin(), pts.end(), [](const POINT& a, const POINT& b) { return a.x < b.x || (a.x == b.x && a.y < b.y); });
    pts.erase(std::unique(pts.begin(), pts.end(), [](const POINT& a, const POINT& b) { return a.x == b.x && a.y == b.y; }),
              pts.end());
    if (pts.size() < 3) {
        return pts;
    }
    const auto cross = [](const POINT& o, const POINT& a, const POINT& b) {
        return static_cast<long long>(a.x - o.x) * (b.y - o.y) - static_cast<long long>(a.y - o.y) * (b.x - o.x);
    };
    std::vector<POINT> hull(2 * pts.size());
    size_t k = 0;
    for (size_t i = 0; i < pts.size(); ++i) {
        while (k >= 2 && cross(hull[k - 2], hull[k - 1], pts[i]) <= 0) --k;
        hull[k++] = pts[i];
    }
    for (size_t i = pts.size() - 1, t = k + 1; i > 0; --i) {
        while (k >= t && cross(hull[k - 2], hull[k - 1], pts[i - 1]) <= 0) --k;
        hull[k++] = pts[i - 1];
    }
    hull.resize(k - 1);
    return hull;
}

// The screen outline of a zone: the hull of points on its surface; false when a point lies
// behind the camera.
bool SceneZoneOutline(const SceneZone& z, std::vector<POINT>& outline, double& cx, double& cy) {
    std::vector<std::array<double, 3>> local;
    const double pi = 3.14159265358979;
    if (z.shape == "sphere" || z.shape == "ellipsoid") {
        const double a = z.size[0];
        const double b = z.shape == "sphere" ? a : z.size[1];
        const double c = z.shape == "sphere" ? a : z.size[2];
        for (int i = 1; i < 12; ++i) {
            const double t = pi * i / 12.0;
            for (int j = 0; j < 32; ++j) {
                const double u = 2.0 * pi * j / 32.0;
                local.push_back({a * std::sin(t) * std::cos(u), b * std::cos(t), c * std::sin(t) * std::sin(u)});
            }
        }
        local.push_back({0, b, 0});
        local.push_back({0, -b, 0});
    } else if (z.shape == "box") {
        for (int i = 0; i < 8; ++i) {
            local.push_back({(i & 1 ? 0.5 : -0.5) * z.size[0], (i & 2 ? 0.5 : -0.5) * z.size[1], (i & 4 ? 0.5 : -0.5) * z.size[2]});
        }
    } else if (z.shape == "cylinder" || z.shape == "ring") {
        const double r = z.size[0];
        const double h = 0.5 * (z.shape == "ring" ? z.size[2] : z.size[1]);
        for (int j = 0; j < 32; ++j) {
            const double u = 2.0 * pi * j / 32.0;
            local.push_back({r * std::cos(u), h, r * std::sin(u)});
            local.push_back({r * std::cos(u), -h, r * std::sin(u)});
        }
    } else {
        for (int j = 0; j < 16; ++j) {
            const double u = 2.0 * pi * j / 16.0;
            local.push_back({200.0 * std::cos(u), 0.0, 200.0 * std::sin(u)});
        }
    }
    std::vector<POINT> pts;
    for (const auto& l : local) {
        double w[3];
        for (int i = 0; i < 3; ++i) {
            w[i] = z.pos[i] + z.rot[i * 3 + 0] * l[0] + z.rot[i * 3 + 1] * l[1] + z.rot[i * 3 + 2] * l[2];
        }
        double x = 0.0, y = 0.0;
        if (!ProjectScenePoint(w, x, y)) {
            return false;
        }
        pts.push_back({static_cast<LONG>(std::lround(x)), static_cast<LONG>(std::lround(y))});
    }
    if (!ProjectScenePoint(z.pos, cx, cy)) {
        return false;
    }
    outline = SceneConvexHull(pts);
    return outline.size() >= 2;
}

const char* const kZoneKindOrder[] = {"path", "population", "field", "lane", "mission", "exclusion", "damage", "other"};

COLORREF SceneZoneColor(const SceneMarker& m, const std::string& kind) {
    const auto it = m.keyColors.find(kind);
    if (it != m.keyColors.end()) return it->second;
    if (kind == "path") return RGB(170, 170, 170);
    if (kind == "lane") return RGB(70, 220, 255);
    if (kind == "field") return RGB(255, 160, 40);
    if (kind == "exclusion") return RGB(255, 70, 60);
    if (kind == "mission") return RGB(255, 230, 60);
    if (kind == "damage") return RGB(255, 90, 230);
    if (kind == "population") return RGB(80, 230, 100);
    return RGB(255, 255, 255);
}

// Start at the first game camera frame inside the optional start sphere. The probe camera
// can then show the recorded path from outside without adding its own position to the trail.
void RecordCameraTrack(SceneMarker& marker) {
    if (g_SceneCamera.mode != "game") return;
    PatchActiveCamera();
    if (!g_SceneView.valid || g_TotalFrames - g_SceneView.frame > 1) return;
    const ULONGLONG now = ProbeClockMs();
    auto& track = marker.cameraTrack;
    if (track.size() >= 100000 || (!track.empty() && now - track.back().ms < 50)) return;
    const float* pos = g_SceneView.position;
    if (track.empty() && !marker.at.empty()) {
        double start[3];
        if (!ScenePoint(marker.at, start)) return;
        const double x = start[0] - pos[0], y = start[1] - pos[1], z = start[2] - pos[2];
        if (x * x + y * y + z * z > marker.radius * marker.radius) return;
    }
    track.push_back({now, {pos[0], pos[1], pos[2]}});
}

}  // namespace

// Clips (video_start progress = <seconds>): the bar at the bottom of an annotated frame, the
// recording's seconds so far against the planned length; off below 0.
double g_SceneProgressSeconds = -1.0;
double g_SceneProgressLength = 0.0;

SceneAnnotations g_SceneAnnotations;

void RecordNpcGoto(unsigned int ship, const float* destination) {
    bool recorded = false;
    for (SceneMarker& m : g_SceneAnnotations.markers) {
        if (m.npcId == ship && ship != 0 && m.waypoints.size() < 256) {
            m.waypoints.push_back({destination[0], destination[1], destination[2]});
            recorded = true;
        }
    }
    if (recorded) CountGameEvent("npc_goto");
}

bool g_VideoAnnotate = false;
// Legend entries a marker adds while it is drawn (ships with color_by = faction); they follow
// the annotation's own legend lines.
std::vector<SceneLegendItem> g_SceneMarkerLegend;

std::string StepValue(const ProbeStep& step, const char* key, const std::string& fallback) {
    for (auto it = step.rawKeys.rbegin(); it != step.rawKeys.rend(); ++it) {
        if (it->first == key) {
            return it->second;
        }
    }
    return fallback;
}

std::vector<std::string> StepValues(const ProbeStep& step, const char* key) {
    std::vector<std::string> out;
    for (const auto& kv : step.rawKeys) {
        if (kv.first == key) {
            out.push_back(kv.second);
        }
    }
    return out;
}

COLORREF ParseSceneColor(const std::string& text, COLORREF fallback) {
    const std::string c = ToLower(Trim(text));
    if (c.empty()) return fallback;
    if (c == "red") return RGB(255, 70, 60);
    if (c == "orange") return RGB(255, 160, 40);
    if (c == "yellow") return RGB(255, 230, 60);
    if (c == "green") return RGB(80, 230, 100);
    if (c == "cyan") return RGB(70, 220, 255);
    if (c == "blue") return RGB(80, 140, 255);
    if (c == "magenta") return RGB(255, 90, 230);
    if (c == "white") return RGB(255, 255, 255);
    if (c == "grey" || c == "gray") return RGB(170, 170, 170);
    int r = 0, g = 0, b = 0;
    if (std::sscanf(c.c_str(), "%d , %d , %d", &r, &g, &b) == 3) {
        return RGB(r & 0xFF, g & 0xFF, b & 0xFF);
    }
    return fallback;
}

std::vector<std::string> SplitCommaList(const std::string& text) {
    std::vector<std::string> out;
    size_t start = 0;
    while (start <= text.size()) {
        size_t comma = text.find(',', start);
        if (comma == std::string::npos) comma = text.size();
        const std::string item = Trim(text.substr(start, comma - start));
        if (!item.empty()) out.push_back(item);
        start = comma + 1;
    }
    return out;
}

bool ProjectScenePoint(const double world[3], double& x, double& y, double* depth) {
    const SceneView& v = g_SceneView;
    if (!v.valid) {
        return false;
    }
    const double d[3] = {world[0] - v.position[0], world[1] - v.position[1], world[2] - v.position[2]};
    double axes[3];
    for (int i = 0; i < 3; ++i) {
        axes[i] = v.rotation[i] * d[0] + v.rotation[3 + i] * d[1] + v.rotation[6 + i] * d[2];
    }
    if (!(axes[2] < -1e-3)) {
        return false;
    }
    x = v.centerX + v.xScale * axes[0] / -axes[2];
    y = v.centerY + v.yScale * axes[1] / -axes[2];
    if (depth != nullptr) {
        *depth = -axes[2];
    }
    return true;
}

// ---- Effects in view (wait_state effects, marker effects) ----
//
// The client's live effects are the lists g_EffectTypeBuckets[] of freelancer.exe, one per effect
// type (count, head, tail; each node prev, next and the effect). The address comes from
// freelancer.pdb, the offsets of CEffectBase::EffectFlags and EffectTypeID from its type
// information. An effect's position is its own GetWorldPos (vtable slot 2, thiscall, returns the
// radius); it is in view when its centre projects onto the screen with the camera of the last
// drawn frame. Dead effects (EffectFlags bit 1) are left out.

bool CollectSceneEffects(std::vector<SceneEffect>& out) {
    out.clear();
    ResolveEffectAccess();
    if (!g_EffectAccess.ok) {
        return false;
    }
    static RawEffect raw[kEffectNodeLimit];
    int count = 0;
    if (!ReadEffectsGuarded(raw, kEffectNodeLimit, count)) {
        return false;
    }
    const double width = 2.0 * g_SceneView.centerX;
    const double height = 2.0 * g_SceneView.centerY;
    for (int i = 0; i < count; ++i) {
        SceneEffect e;
        e.type = raw[i].type;
        e.radius = raw[i].radius;
        for (int k = 0; k < 3; ++k) e.world[k] = raw[i].pos[k];
        e.inView = ProjectScenePoint(e.world, e.x, e.y, &e.depth) && e.x >= 0.0 && e.y >= 0.0 && e.x < width &&
                   e.y < height;
        out.push_back(e);
    }
    return true;
}

bool EffectTypeInList(int type, const std::vector<std::string>& patterns) {
    for (const std::string& p : patterns) {
        if (EffectTypeMatches(type, p)) {
            return true;
        }
    }
    return false;
}

// wait_state effects: `<names> >= <n>` items separated by commas; `status` for the overlay,
// `countsJson` the in-view and live count of every type that has a live effect.
bool EvaluateEffectConditions(const std::string& spec, std::string& status, std::string& countsJson) {
    std::vector<SceneEffect> effects;
    if (!CollectSceneEffects(effects) || !g_SceneView.valid) {
        status = "effects unknown";
        return false;
    }
    int inView[kEffectTypeCount] = {};
    int live[kEffectTypeCount] = {};
    for (const SceneEffect& e : effects) {
        if (e.type < 0 || e.type >= kEffectTypeCount) continue;
        ++live[e.type];
        if (e.inView) ++inView[e.type];
    }
    countsJson.clear();
    for (int t = 0; t < kEffectTypeCount; ++t) {
        if (live[t] == 0) continue;
        if (!countsJson.empty()) countsJson += ",";
        countsJson += "\"" + std::string(kEffectTypeNames[t]) + "\":[" + std::to_string(inView[t]) + "," +
                      std::to_string(live[t]) + "]";
    }
    bool all = true;
    status.clear();
    for (const std::string& item : SplitCommaList(spec)) {
        const size_t op = item.find(">=");
        if (op == std::string::npos) continue;
        std::vector<std::string> names;
        std::string rest = item.substr(0, op);
        size_t start = 0;
        while (start <= rest.size()) {
            const size_t bar = rest.find('|', start);
            const std::string part = Trim(rest.substr(start, bar == std::string::npos ? std::string::npos : bar - start));
            if (!part.empty()) names.push_back(part);
            if (bar == std::string::npos) break;
            start = bar + 1;
        }
        const int want = std::atoi(item.substr(op + 2).c_str());
        int have = 0;
        for (int t = 0; t < kEffectTypeCount; ++t) {
            if (EffectTypeInList(t, names)) have += inView[t];
        }
        if (have < want) all = false;
        char part[160];
        std::snprintf(part, sizeof(part), "%s %d/%d", Trim(rest).c_str(), have, want);
        status += std::string(status.empty() ? "" : ", ") + part;
    }
    return all;
}

std::wstring SceneWide(const std::string& s) {
    if (s.empty()) return std::wstring();
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), &w[0], n);
    return w;
}

// The pixels of the section annotations are drawn into, and how many of its pixels make one
// pixel of the picture along each axis (SceneCanvas).
uint8_t* g_SceneBits = nullptr;
int g_SceneScale = 1;

// Multiplies the colour of every pixel of the rectangle (picture pixels, `width` x `height`)
// by `factor`.
void DarkenRect(int width, int height, int x0, int y0, int x1, int y1, double factor) {
    GdiFlush();
    const int s = g_SceneScale;
    const int sw = width * s;
    for (int y = (std::max)(0, y0 * s); y < (std::min)(height * s, y1 * s); ++y) {
        uint8_t* row = g_SceneBits + static_cast<size_t>(y) * sw * 4;
        for (int x = (std::max)(0, x0 * s); x < (std::min)(sw, x1 * s); ++x) {
            row[x * 4 + 0] = static_cast<uint8_t>(row[x * 4 + 0] * factor);
            row[x * 4 + 1] = static_cast<uint8_t>(row[x * 4 + 1] * factor);
            row[x * 4 + 2] = static_cast<uint8_t>(row[x * 4 + 2] * factor);
        }
    }
}

// Darkens every pixel farther than `radius` picture pixels from (cx, cy), with a soft edge of
// `feather` pixels (marker dim).
void DimOutsideCircle(int width, int height, double cx, double cy, double radius, double feather, double factor) {
    GdiFlush();
    const int s = g_SceneScale;
    const int sw = width * s;
    const int sh = height * s;
    const double inner = radius * s;
    const double outer = (radius + (std::max)(1.0, feather)) * s;
    for (int y = 0; y < sh; ++y) {
        uint8_t* row = g_SceneBits + static_cast<size_t>(y) * sw * 4;
        const double dy = (y + 0.5) - cy * s;
        for (int x = 0; x < sw; ++x) {
            const double dx = (x + 0.5) - cx * s;
            const double d = std::sqrt(dx * dx + dy * dy);
            if (d <= inner) continue;
            const double t = d >= outer ? 1.0 : (d - inner) / (outer - inner);
            const double f = 1.0 - t * (1.0 - factor);
            row[x * 4 + 0] = static_cast<uint8_t>(row[x * 4 + 0] * f);
            row[x * 4 + 1] = static_cast<uint8_t>(row[x * 4 + 1] * f);
            row[x * 4 + 2] = static_cast<uint8_t>(row[x * 4 + 2] * f);
        }
    }
}

// The fonts of annotations: Segoe UI, grey-scale anti-aliased (the canvas is averaged down, so
// ClearType's colour fringes would show).
HFONT SceneFont(int pixels, int weight) {
    return CreateFontW(-pixels, 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                       CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, L"Segoe UI");
}

std::string FormatDistance(double metres) {
    char text[32];
    if (metres >= 1000.0) {
        std::snprintf(text, sizeof(text), "%.0f km", metres / 1000.0);
    } else {
        std::snprintf(text, sizeof(text), "%.0f m", metres);
    }
    return text;
}

// Counts for the {placeholders} of title and caption.
std::map<std::string, int> g_SceneCounts;

std::string ExpandSceneText(const std::string& text) {
    std::string out = text;
    const std::string limitKey = "{report_limit}";
    if (const auto pos = out.find(limitKey); pos != std::string::npos) {
        char label[100] = "Normal client timing";
        if (g_Config.holdUpdatesSeconds > 0) {
            std::snprintf(label, sizeof(label), "Probe test limit: at most 1 report every %g s",
                          g_Config.holdUpdatesSeconds);
        }
        out.replace(pos, limitKey.size(), label);
    }
    const std::string ageKey = "{report_age}";
    if (const auto pos = out.find(ageKey); pos != std::string::npos) {
        AcquireSRWLockShared(&g_SentUpdatesLock);
        const ULONGLONG sent = g_SentUpdates.empty() ? 0 : g_SentUpdates.back().ms;
        ReleaseSRWLockShared(&g_SentUpdatesLock);
        const ULONGLONG now = ProbeClockMs();
        out.replace(pos, ageKey.size(), sent && now >= sent ? std::to_string(now - sent) + " ms" : "pending");
    }
    for (const auto& kv : g_SceneCounts) {
        const std::string key = "{" + kv.first + "}";
        size_t at = 0;
        while ((at = out.find(key, at)) != std::string::npos) {
            const std::string value = std::to_string(kv.second);
            out.replace(at, key.size(), value);
            at += value.size();
        }
    }
    return out;
}

// ---- System data for the markers zones, solars (names) and ships (factions) ----

bool ReadSceneFile(const std::string& path, std::vector<char>& data) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (f == nullptr) {
        return false;
    }
    char chunk[65536];
    size_t got = 0;
    while ((got = std::fread(chunk, 1, sizeof(chunk), f)) > 0) {
        data.insert(data.end(), chunk, chunk + got);
    }
    std::fclose(f);
    return true;
}

// The display name of a solar (its ids_name), else its nickname.
std::string SceneObjectName(unsigned int id) {
    const SceneSystemData& d = SceneSystem();
    const auto it = d.objectNames.find(id);
    if (it != d.objectNames.end()) {
        const std::string text = SceneIdsText(it->second);
        if (!text.empty()) return text;
    }
    return NicknameForId(id);
}

bool SceneShipFaction(unsigned int ship, SceneFaction& out) {
    static const HMODULE server = GetModuleHandleA("server.dll");
    static const HMODULE common = GetModuleHandleA("common.dll");
    static const auto getRep = reinterpret_cast<FnGetRep>(GetProcAddress(server, "?GetRep@SpaceObj@pub@@YAHIAAH@Z"));
    static const auto getAffiliation = reinterpret_cast<FnGetAffiliation>(
        GetProcAddress(common, "?GetAffiliation@Vibe@Reputation@@YA?AW4VibeResult@@ABHAAI_N@Z"));
    static const auto getLegacyAffiliation = getAffiliation == nullptr
        ? reinterpret_cast<FnLegacyGetAffiliation>(GetProcAddress(common, "?GetAffiliation@Vibe@Reputation@@YAHABHAAI_N@Z"))
        : nullptr;
    static const auto getName = reinterpret_cast<FnGetGroupName>(GetProcAddress(common, "?GetName@Reputation@@YAII@Z"));
    static auto getNickname =
        reinterpret_cast<FnGetNickname>(GetProcAddress(common, "?GetNickname@Reputation@@YAHAAU?$FixedString@$0BA@@@ABI@Z"));
    if (getNickname == nullptr) {
        getNickname = reinterpret_cast<FnGetNickname>(GetProcAddress(common, "?GetNickname@Reputation@@YAHAAV?$TString@$0BA@@@ABI@Z"));
    }
    if (getRep == nullptr || (getAffiliation == nullptr && getLegacyAffiliation == nullptr)) {
        return false;
    }
    static std::map<unsigned int, SceneFaction> known;
    unsigned int group = 0;
    if (!SceneShipGroupGuarded(getRep, getAffiliation, getLegacyAffiliation, ship, group)) {
        return false;
    }
    const auto it = known.find(group);
    if (it != known.end()) {
        out = it->second;
        return true;
    }
    out.group = group;
    char nickname[17] = {};
    unsigned int ids = 0;
    SceneGroupInfoGuarded(getNickname, getName, group, nickname, ids);
    out.nickname = nickname;
    out.name = SceneIdsText(ids);
    if (out.name.empty()) out.name = out.nickname;
    known[out.group] = out;
    return true;
}

std::string SceneShipTypeName(unsigned int ship) {
    ResolveShipArchAccess();
    const ShipArchAccess& a = g_ShipArch;
    if (a.find == nullptr || a.getArchetype == nullptr || a.idsName < 0) {
        return std::string();
    }
    return SceneIdsText(ShipArchIdsGuarded(ship));
}

bool SceneLabelSkipped(const SceneMarker& m, const std::string& nickname, const std::string& name) {
    if (m.labelsSkip.empty()) {
        return false;
    }
    try {
        const std::regex re(m.labelsSkip, std::regex::icase);
        return std::regex_search(nickname, re) || std::regex_search(name, re);
    } catch (const std::regex_error&) {
        return false;
    }
}

COLORREF SceneFactionColor(const SceneMarker& m, const SceneFaction& f) {
    const auto it = m.keyColors.find(ToLower(f.nickname));
    if (it != m.keyColors.end()) {
        return it->second;
    }
    static std::map<unsigned int, COLORREF> assigned;
    const auto known = assigned.find(f.group);
    if (known != assigned.end()) {
        return known->second;
    }
    const COLORREF color = kFactionPalette[assigned.size() % (sizeof(kFactionPalette) / sizeof(kFactionPalette[0]))];
    assigned[f.group] = color;
    return color;
}

bool SceneNicknameMatches(const SceneMarker& m, const std::string& nickname) {
    if (m.filter.empty()) {
        return true;
    }
    try {
        return std::regex_search(nickname, std::regex(m.filter, std::regex::icase));
    } catch (const std::regex_error&) {
        return false;
    }
}

// kind zones: every zone of the player's system that matches the filter, its area tinted with
// `fill` opacity and its outline drawn in the colour of its kind, the kinds of `dashed` dashed;
// `labels = true` names each, `numbers = path` gives a path zone its index. Counts {<id>} (zones
// drawn) and {<id>_<kind>} (zones of the kind that match the filter).
void DrawSceneZones(ScenePainter& p, const SceneMarker& m) {
    const SceneSystemData& d = SceneSystem();
    struct Drawn {
        const SceneZone* zone;
        std::vector<POINT> outline;
        double cx, cy;
    };
    std::vector<Drawn> drawn;
    std::map<std::string, int> perKind;
    for (const char* kind : kZoneKindOrder) {
        perKind[kind] = 0;
        for (const SceneZone& z : d.zones) {
            if (z.kind != kind || !SceneNicknameMatches(m, z.nickname)) continue;
            ++perKind[kind];
            Drawn item{&z, {}, 0.0, 0.0};
            if (!SceneZoneOutline(z, item.outline, item.cx, item.cy)) continue;
            bool onScreen = false;
            for (const POINT& pt : item.outline) {
                if (pt.x > -p.width && pt.x < 2 * p.width && pt.y > -p.height && pt.y < 2 * p.height) onScreen = true;
            }
            if (onScreen) drawn.push_back(item);
        }
    }
    if (m.fill > 0.0 && g_SceneBits != nullptr) {
        // The areas into a layer of their own at the picture's size (last drawn wins), then
        // blended into every canvas pixel of the picture pixel.
        const int s = g_SceneScale;
        BITMAPINFO bmi = {};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = p.width;
        bmi.bmiHeader.biHeight = -p.height;
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;
        void* bits = nullptr;
        HDC dc = CreateCompatibleDC(nullptr);
        HBITMAP layer = CreateDIBSection(dc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (layer != nullptr) {
            HGDIOBJ old = SelectObject(dc, layer);
            std::memset(bits, 0, static_cast<size_t>(p.width) * p.height * 4);
            SelectObject(dc, GetStockObject(NULL_PEN));
            for (const Drawn& item : drawn) {
                if (item.outline.size() < 3) continue;
                COLORREF color = SceneZoneColor(m, item.zone->kind);
                if (color == RGB(0, 0, 0)) color = RGB(1, 1, 1);
                HBRUSH brush = CreateSolidBrush(color);
                HGDIOBJ oldBrush = SelectObject(dc, brush);
                Polygon(dc, item.outline.data(), static_cast<int>(item.outline.size()));
                SelectObject(dc, oldBrush);
                DeleteObject(brush);
            }
            GdiFlush();
            const uint8_t* src = static_cast<const uint8_t*>(bits);
            const double a = (std::min)(1.0, m.fill);
            const int canvasW = p.width * s;
            for (int y = 0; y < p.height * s; ++y) {
                for (int x = 0; x < canvasW; ++x) {
                    const uint8_t* area = src + (static_cast<size_t>(y / s) * p.width + x / s) * 4;
                    if (area[0] == 0 && area[1] == 0 && area[2] == 0) continue;
                    uint8_t* t = g_SceneBits + (static_cast<size_t>(y) * canvasW + x) * 4;
                    for (int c = 0; c < 3; ++c) {
                        t[c] = static_cast<uint8_t>(t[c] * (1.0 - a) + area[c] * a);
                    }
                }
            }
            SelectObject(dc, old);
            DeleteObject(layer);
        }
        DeleteDC(dc);
    }
    for (const Drawn& item : drawn) {
        const COLORREF color = SceneZoneColor(m, item.zone->kind);
        const int style = m.dashed.count(item.zone->kind) != 0 ? PS_DASH : PS_SOLID;
        std::vector<POINT> closed = item.outline;
        closed.push_back(item.outline.front());
        p.Pen(RGB(0, 0, 0), m.width + 2, style);
        Polyline(p.dc, closed.data(), static_cast<int>(closed.size()));
        p.Pen(color, m.width, style);
        Polyline(p.dc, closed.data(), static_cast<int>(closed.size()));
    }
    for (const Drawn& item : drawn) {
        const COLORREF color = SceneZoneColor(m, item.zone->kind);
        if (m.numbers == "path" && item.zone->pathIndex >= 0) {
            // An arrow along the cylinder towards the end nearer the next zone of the path (the
            // first one after the last), so the arrows give the order of the indices.
            const SceneZone& z = *item.zone;
            const SceneZone* next = nullptr;
            const SceneZone* first = nullptr;
            for (const SceneZone& other : d.zones) {
                if (other.kind != "path" || other.pathLabel != z.pathLabel || &other == &z) continue;
                if (other.pathIndex == z.pathIndex + 1) next = &other;
                if (first == nullptr || other.pathIndex < first->pathIndex) first = &other;
            }
            if (next == nullptr) next = first;
            if (next != nullptr && z.shape == "cylinder") {
                const double h = 0.5 * z.size[1];
                double ends[2][3];
                for (int i = 0; i < 3; ++i) {
                    ends[0][i] = z.pos[i] + z.rot[i * 3 + 1] * h;
                    ends[1][i] = z.pos[i] - z.rot[i * 3 + 1] * h;
                }
                double dist[2];
                for (int e = 0; e < 2; ++e) {
                    const double dx = ends[e][0] - next->pos[0], dz = ends[e][2] - next->pos[2];
                    dist[e] = dx * dx + dz * dz;
                }
                const double* exit = dist[0] < dist[1] ? ends[0] : ends[1];
                double ex = 0.0, ey = 0.0;
                if (ProjectScenePoint(exit, ex, ey)) {
                    const double dx = ex - item.cx, dy = ey - item.cy;
                    const double len = std::sqrt(dx * dx + dy * dy);
                    if (len > 60.0) {
                        const double ux = dx / len, uy = dy / len;
                        p.Arrow(item.cx + ux * 22, item.cy + uy * 22, item.cx + ux * 60, item.cy + uy * 60, color);
                    }
                }
            }
            const std::string number = std::to_string(item.zone->pathIndex);
            p.Text(static_cast<int>(item.cx) - 5 * static_cast<int>(number.size()), static_cast<int>(item.cy) - 12, number,
                   color, p.labelFont);
        }
        if (m.labels) {
            p.Label(static_cast<int>(item.cx) + 6, static_cast<int>(item.cy) - 9, item.zone->nickname, color, p.smallFont);
        }
    }
    g_SceneCounts[m.id] = static_cast<int>(drawn.size());
    int all = 0;
    for (const auto& kv : perKind) {
        g_SceneCounts[m.id + "_" + kv.first] = kv.second;
        all += kv.second;
    }
    g_SceneCounts[m.id + "_all"] = all;
}

// The player's positions every half second since the first track marker was set.
std::vector<TrackPoint> g_PlayerTrack;
bool g_PlayerTrackOn = false;

// Per frame: the positions of newly announced NPC ships and flight tracks.
void SceneTrackTick() {
    for (SceneMarker& marker : g_SceneAnnotations.markers) {
        if (marker.kind == "camera_track") RecordCameraTrack(marker);
    }
    if (!ResolveTraceExports() || g_TraceFns.getLocation == nullptr) {
        return;
    }
    for (NpcCreation& c : g_NpcCreations) {
        if (c.located || c.tries >= 30) continue;
        ++c.tries;
        float rot[9] = {};
        c.located = ObjectLocationGuarded(c.id, c.pos, rot);
    }
    for (SceneMarker& m : g_SceneAnnotations.markers) {
        if (!m.npcId || m.flightPath.size() >= 10000) continue;
        std::array<float, 3> pos;
        float rot[9] = {};
        if (!ObjectLocationGuarded(m.npcId, pos.data(), rot)) continue;
        if (!m.flightPath.empty()) {
            const auto& last = m.flightPath.back();
            const float dx = pos[0] - last[0], dy = pos[1] - last[1], dz = pos[2] - last[2];
            if (dx * dx + dy * dy + dz * dz < 1.0f) continue;
        }
        m.flightPath.push_back(pos);
    }
    if (!g_PlayerTrackOn) {
        return;
    }
    const ULONGLONG now = ProbeClockMs();
    if (!g_PlayerTrack.empty() && now - g_PlayerTrack.back().ms < 500) {
        return;
    }
    const unsigned int ship = ScenePlayerShip();
    TrackPoint t = {now, {}};
    float rot[9] = {};
    if (ship != 0 && ObjectLocationGuarded(ship, t.pos, rot) && g_PlayerTrack.size() < 100000) {
        g_PlayerTrack.push_back(t);
    }
}

}  // namespace probe
