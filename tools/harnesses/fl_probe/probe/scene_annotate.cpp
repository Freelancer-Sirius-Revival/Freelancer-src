// scene_annotate.cpp -- Scene tools: collision hulls, drawing markers and annotations, contact sheets, before/after pairs.

#include "probe_internal.h"

namespace probe {

// ---- Collision hull (marker surface) ----
//
// A .sur file: "vers" and a version, then one record per part (the CRC of the part's name,
// SceneCrc32, the chunk count, chunks "exts", "!fxd", "hpid", "surf"). A surf chunk is an
// IVP_Compact_Surface: the ledge tree's root at +0x20, nodes of 28 bytes (offset of the right
// node, 0 for a terminal node, and of the compact ledge); a compact ledge has its point offset
// at +0, its client data (the CRC of the part or hardpoint the piece belongs to) at +4, the
// triangle count at +12 and the triangles from +16, 16 bytes each with three edges whose low 16
// bits are the start point's index; points are 16 bytes, three floats in the part's frame.

namespace {

struct SurfacePiece {
    unsigned int id = 0;
    int triangles = 0;
    std::vector<std::array<float, 6>> edges;  // start and end point of each edge, part frame
};

// The CRC the data files name parts and hardpoints by: DACOM's (DACOM_CRC::GetCRC32, its own table,
// case folded); an IEEE CRC-32 of the lower-case text when DACOM.dll does not export it.
uint32_t SceneCrc32(const std::string& text) {
    using FnGetCrc32 = unsigned long(__cdecl*)(const char*);
    static const FnGetCrc32 dacomCrc = reinterpret_cast<FnGetCrc32>(
        GetProcAddress(GetModuleHandleA("dacom.dll"), "?GetCRC32@DACOM_CRC@@YAKPBD@Z"));
    if (dacomCrc != nullptr) {
        return static_cast<uint32_t>(dacomCrc(text.c_str()));
    }
    static uint32_t table[256] = {};
    if (table[1] == 0) {
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            table[i] = c;
        }
    }
    uint32_t crc = 0xFFFFFFFFu;
    for (char ch : ToLower(text)) {
        crc = table[(crc ^ static_cast<uint8_t>(ch)) & 0xFF] ^ (crc >> 8);
    }
    return crc ^ 0xFFFFFFFFu;
}

// The pieces of the part `part` of the .sur file `file` (below DATA), read once per file and part.
const std::vector<SurfacePiece>& SceneSurfacePieces(const std::string& file, const std::string& part) {
    static std::map<std::string, std::vector<SurfacePiece>> cache;
    const std::string key = ToLower(file) + "|" + ToLower(part);
    const auto known = cache.find(key);
    if (known != cache.end()) {
        return known->second;
    }
    std::vector<SurfacePiece>& pieces = cache[key];
    std::vector<char> raw;
    const bool read = ReadSceneFile(GetExeDir() + "\\..\\DATA\\" + file, raw);
    const auto* d = reinterpret_cast<const uint8_t*>(raw.data());
    const size_t size = raw.size();
    const auto i32 = [&](size_t at) -> int32_t {
        int32_t v = 0;
        if (at + 4 <= size) std::memcpy(&v, d + at, 4);
        return v;
    };
    size_t pos = 8;
    const uint32_t want = SceneCrc32(part);
    bool found = false;
    while (read && !found && pos + 8 <= size) {
        const uint32_t partId = static_cast<uint32_t>(i32(pos));
        const int chunks = i32(pos + 4);
        pos += 8;
        for (int c = 0; c < chunks && pos + 4 <= size; ++c) {
            const std::string tag(reinterpret_cast<const char*>(d + pos), 4);
            pos += 4;
            if (tag == "exts") {
                pos += 24;
            } else if (tag == "hpid") {
                pos += 4 + 4 * static_cast<size_t>((std::max)(0, i32(pos)));
            } else if (tag == "surf") {
                const size_t bytes = static_cast<uint32_t>(i32(pos));
                const size_t s = pos + 4;
                pos = s + bytes;
                if (partId != want || s + bytes > size) continue;
                found = true;
                std::vector<size_t> stack = {s + static_cast<size_t>(i32(s + 0x20))};
                while (!stack.empty() && pieces.size() < 4096) {
                    const size_t node = stack.back();
                    stack.pop_back();
                    if (node + 28 > s + bytes) continue;
                    const int32_t right = i32(node);
                    if (right != 0) {
                        stack.push_back(node + static_cast<size_t>(right));
                        stack.push_back(node + 28);
                        continue;
                    }
                    const size_t ledge = node + static_cast<size_t>(i32(node + 4));
                    const size_t points = ledge + static_cast<size_t>(i32(ledge));
                    SurfacePiece piece;
                    piece.id = static_cast<uint32_t>(i32(ledge + 4));
                    int16_t triangles = 0;
                    if (ledge + 16 <= size) std::memcpy(&triangles, d + ledge + 12, 2);
                    piece.triangles = triangles;
                    for (int t = 0; t < triangles; ++t) {
                        const size_t tri = ledge + 16 + 16 * static_cast<size_t>(t);
                        size_t idx[3];
                        for (int e = 0; e < 3; ++e) idx[e] = static_cast<uint32_t>(i32(tri + 4 + 4 * e)) & 0xFFFF;
                        for (int e = 0; e < 3; ++e) {
                            const size_t a = points + 16 * idx[e];
                            const size_t b = points + 16 * idx[(e + 1) % 3];
                            if (a + 12 > size || b + 12 > size) continue;
                            std::array<float, 6> edge = {};
                            std::memcpy(edge.data(), d + a, 12);
                            std::memcpy(edge.data() + 3, d + b, 12);
                            piece.edges.push_back(edge);
                        }
                    }
                    pieces.push_back(piece);
                }
            }
        }
    }
    int triangles = 0;
    for (const SurfacePiece& piece : pieces) triangles += piece.triangles;
    char msg[400];
    std::snprintf(msg, sizeof(msg), "\"event\":\"scene_surface\",\"file\":\"%s\",\"part\":\"%s\",\"read\":%s,\"pieces\":%u,\"triangles\":%d",
                  JsonEscape(file).c_str(), JsonEscape(part).c_str(), read ? "true" : "false",
                  static_cast<unsigned>(pieces.size()), triangles);
    WriteLogLine(msg);
    return pieces;
}

// kind surface: the edges of every piece of the collision hull of `part` in `file`, placed with
// the position and rotation of the object `at`; a piece in color_<name> when its id is the CRC of
// that part or hardpoint name, else in `color`. `only = <name>, ...` draws those pieces alone.
// Counts {<id>} (pieces drawn) and {<id>_triangles}.
void DrawSceneSurface(ScenePainter& p, const SceneMarker& m) {
    double origin[3] = {};
    float rot[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
    if (!ScenePoint(m.at, origin, rot)) {
        return;
    }
    const std::vector<SurfacePiece>& pieces = SceneSurfacePieces(m.file, m.part);
    std::map<uint32_t, COLORREF> colors;
    for (const auto& kv : m.keyColors) {
        colors[SceneCrc32(kv.first)] = kv.second;
    }
    std::set<uint32_t> only;
    for (const std::string& name : m.hardpoints) {
        only.insert(SceneCrc32(name));
    }
    int drawn = 0;
    int triangles = 0;
    for (const SurfacePiece& piece : pieces) {
        if (!only.empty() && only.count(piece.id) == 0) continue;
        const auto c = colors.find(piece.id);
        const COLORREF color = c != colors.end() ? c->second : m.color;
        p.Pen(color, m.width);
        ++drawn;
        triangles += piece.triangles;
        for (const auto& e : piece.edges) {
            double ends[2][2];
            bool visible = true;
            for (int k = 0; k < 2 && visible; ++k) {
                double w[3];
                for (int i = 0; i < 3; ++i) {
                    w[i] = origin[i] + rot[i * 3 + 0] * e[k * 3 + 0] + rot[i * 3 + 1] * e[k * 3 + 1] + rot[i * 3 + 2] * e[k * 3 + 2];
                }
                visible = ProjectScenePoint(w, ends[k][0], ends[k][1]);
            }
            if (!visible) continue;
            MoveToEx(p.dc, static_cast<int>(std::lround(ends[0][0])), static_cast<int>(std::lround(ends[0][1])), nullptr);
            LineTo(p.dc, static_cast<int>(std::lround(ends[1][0])), static_cast<int>(std::lround(ends[1][1])));
        }
    }
    g_SceneCounts[m.id] = drawn;
    g_SceneCounts[m.id + "_triangles"] = triangles;
    static std::set<std::string> logged;
    const std::string logKey = m.id + "|" + std::to_string(colors.size()) + "|" + std::to_string(only.size());
    if (logged.insert(logKey).second) {
        int colored = 0;
        for (const SurfacePiece& piece : pieces) colored += colors.count(piece.id) != 0 ? 1 : 0;
        WriteLogLine("\"event\":\"scene_surface_draw\",\"id\":\"" + JsonEscape(m.id) + "\",\"colors\":" + std::to_string(colors.size()) +
                     ",\"pieces\":" + std::to_string(pieces.size()) + ",\"colored\":" + std::to_string(colored) +
                     ",\"drawn\":" + std::to_string(drawn));
    }
}

// "round:player" / "round:other": the gun round or missile of that owner in view nearest the
// middle of the screen (marker places only).
bool SceneRoundPoint(const std::string& spec, const ScenePainter& p, double out[3]) {
    const bool wantMine = ToLower(Trim(spec.substr(6))) == "player";
    const unsigned int player = ScenePlayerShip();
    double best = 1e30;
    bool found = false;
    for (const CommonObjectEntry& e : SceneRounds()) {
        const bool mine = player != 0 && e.owner == player;
        double x = 0.0, y = 0.0;
        const double w[3] = {e.pos[0], e.pos[1], e.pos[2]};
        if (mine != wantMine || !ProjectScenePoint(w, x, y) || !p.OnScreen(x, y)) continue;
        const double d = (x - p.width / 2.0) * (x - p.width / 2.0) + (y - p.height / 2.0) * (y - p.height / 2.0);
        if (d < best) {
            best = d;
            std::memcpy(out, w, sizeof(w));
            found = true;
        }
    }
    return found;
}

// A locator is an octahedron centred on a live model point. Project all six vertices
// through the capture camera so the facets turn with the ship.
void DrawSceneLocator(ScenePainter& p, const double world[3], const float rot[9], double radius, COLORREF color) {
    POINT vertices[6];
    double depth[6];
    for (int i = 0; i < 6; ++i) {
        const double offset = i % 2 ? -radius : radius;
        double v[3];
        for (int j = 0; j < 3; ++j) v[j] = world[j] + rot[3 * j + i / 2] * offset;
        double x, y;
        if (!ProjectScenePoint(v, x, y, &depth[i])) return;
        vertices[i] = {static_cast<LONG>(x), static_cast<LONG>(y)};
    }
    std::vector<std::pair<double, int>> order;
    for (int f = 0; f < 8; ++f)
        order.emplace_back(-(depth[f & 1] + depth[2 + ((f >> 1) & 1)] + depth[4 + (f >> 2)]), f);
    std::sort(order.begin(), order.end());
    p.Pen(RGB(9, 15, 26), 1);
    for (const auto& face : order) {
        const int f = face.second;
        POINT tri[] = {vertices[f & 1], vertices[2 + ((f >> 1) & 1)], vertices[4 + (f >> 2)]};
        const int light = (f & 2 ? -60 : 38) + (f & 1 ? -25 : 15) + (f & 4 ? -15 : 10);
        auto shade = [light](int c) { return (std::min)(255, (std::max)(0, c + light)); };
        HBRUSH brush = CreateSolidBrush(RGB(shade(GetRValue(color)), shade(GetGValue(color)), shade(GetBValue(color))));
        HGDIOBJ old = SelectObject(p.dc, brush);
        Polygon(p.dc, tri, 3);
        SelectObject(p.dc, old);
        DeleteObject(brush);
    }
}

void SceneTag(ScenePainter& p, int x, int y, const std::string& text, COLORREF accent) {
    SelectObject(p.dc, p.labelFont);
    const std::wstring w = SceneWide(text);
    SIZE size = {};
    GetTextExtentPoint32W(p.dc, w.c_str(), static_cast<int>(w.size()), &size);
    x = (std::max)(8, (std::min)(x, p.width - int(size.cx) - 36));
    y = (std::max)(8, (std::min)(y, p.height - int(size.cy) - 22));
    RECT r = {x, y, x + size.cx + 28, y + size.cy + 14};
    HBRUSH panel = CreateSolidBrush(RGB(9, 18, 30));
    FillRect(p.dc, &r, panel);
    DeleteObject(panel);
    r.right = r.left + 5;
    HBRUSH stripe = CreateSolidBrush(accent);
    FillRect(p.dc, &r, stripe);
    DeleteObject(stripe);
    p.Text(x + 16, y + 6, text, RGB(242, 248, 255), p.labelFont);
}

// Lay out each side as a group, including points from different marker steps.
void DrawModelPoints(ScenePainter& p, const std::vector<SceneMarker>& markers) {
    struct Anchor {
        double world[3], x, y;
        float rot[9];
        COLORREF color;
        std::string text;
        double radius;
    };
    std::vector<Anchor> sides[2];
    for (const SceneMarker& m : markers) {
        if (m.kind != "model_points") continue;
        for (const auto& name : m.hardpoints) {
            Anchor a = {};
            if (!ScenePoint(m.at + "@" + name, a.world, a.rot) || !ProjectScenePoint(a.world, a.x, a.y) ||
                !p.OnScreen(a.x, a.y)) continue;
            a.text = name;
            a.color = m.color;
            a.radius = m.radius > 0 ? m.radius : 0.25;
            sides[a.x >= p.width / 2].push_back(a);
        }
    }
    for (auto& side : sides) {
        std::sort(side.begin(), side.end(), [](const Anchor& a, const Anchor& b) { return a.y < b.y; });
        const bool right = &side == &sides[1];
        const int column = right ? p.width - 255 : 36;
        // A shorter assignment untangles intersecting leader lines. Both endpoints
        // stay in the same column so labels cannot cross the model.
        auto row = [&](size_t i) { return int((i + 1) * p.height / (side.size() + 1)); };
        const int elbow = right ? column - 45 : column + 265;
        auto length = [&](size_t i, size_t j) {
            return std::hypot(side[i].x - elbow, side[i].y - row(j));
        };
        for (size_t pass = 0; pass < side.size(); ++pass) {
            bool changed = false;
            for (size_t i = 0; i < side.size(); ++i) {
                for (size_t j = i + 1; j < side.size(); ++j) {
                    if (length(i, j) + length(j, i) + 0.01 < length(i, i) + length(j, j)) {
                        std::swap(side[i], side[j]);
                        changed = true;
                    }
                }
            }
            if (!changed) break;
        }
        for (size_t i = 0; i < side.size(); ++i) {
            const Anchor& a = side[i];
            const int y = row(i);
            const int end = right ? column : column + 220;
            p.Line(a.x, a.y, elbow, y, a.color, 2);
            p.Line(elbow, y, right ? end : column + 42, y, a.color, 2);
            SceneTag(p, column, y - 19, a.text, a.color);
        }
    }
    for (const auto& side : sides)
        for (const auto& a : side) DrawSceneLocator(p, a.world, a.rot, a.radius, a.color);
}

// Both endpoints describe the same ship at capture time. The screen-space gap
// depends on the camera, so measure the separation before projection.
void DrawPositionGap(ScenePainter& p, const double client[3], const double server[3]) {
    double x, y, sx, sy;
    if (!ProjectScenePoint(client, x, y) || !ProjectScenePoint(server, sx, sy)) return;
    const COLORREF local = RGB(70, 220, 255), remote = RGB(255, 176, 65);
    const double dx = server[0] - client[0], dy = server[1] - client[1], dz = server[2] - client[2];
    char distance[64];
    std::snprintf(distance, sizeof(distance), "Position gap   %.1f m", std::sqrt(dx*dx + dy*dy + dz*dz));
    const int sign = sx > p.width - 300 ? -1 : 1;
    const int cx = int(x) - 88, cy = int(y) + 84;
    const int rx = int(sx) + sign * 88, ry = int(sy) - 84;
    p.Line(x, y, sx, sy, RGB(255, 255, 255), 3);
    p.Line(x, y, cx, cy, local);
    p.Line(sx, sy, rx, ry, remote);
    p.Circle(x, y, 15, local, 3);
    p.Box(sx, sy, 9, remote);
    SceneTag(p, cx - 160, cy - 18, "Client position", local);
    SceneTag(p, rx - (sign < 0 ? 160 : 0), ry - 18, "Server position", remote);
    SceneTag(p, p.width / 2 - 120, p.height - 132, distance, RGB(255, 255, 255));
}

void DrawNpcRoute(ScenePainter& p, const SceneMarker& m) {
    if (!m.npcId || m.flightPath.empty()) return;
    const auto project = [](const std::array<float, 3>& point, double& x, double& y) {
        const double world[] = {point[0], point[1], point[2]};
        return ProjectScenePoint(world, x, y);
    };
    double x, y;
    std::vector<POINT> path;
    for (const auto& pos : m.flightPath) {
        if (project(pos, x, y)) path.push_back({LONG(x), LONG(y)});
    }
    if (path.size() >= 2) {
        p.Pen(RGB(0, 0, 0), m.width + 2);
        Polyline(p.dc, path.data(), int(path.size()));
        p.Pen(m.color, m.width);
        Polyline(p.dc, path.data(), int(path.size()));
        p.Dot(path.front().x, path.front().y, 6, m.color);
    }
    for (size_t i = 0; i < m.waypoints.size(); ++i) {
        if (!project(m.waypoints[i], x, y) || !p.OnScreen(x, y)) continue;
        const bool latest = i + 1 == m.waypoints.size();
        const COLORREF color = latest ? m.freshColor : RGB(205, 217, 230);
        p.Circle(x, y, 13, color, 3);
        p.Dot(x, y, 4, color);
        SceneTag(p, int(x) - 68, int(y) + (latest ? -70 : 23), "GotoVec " + std::to_string(i + 1), color);
    }

    // Read the active behavior separately: an accepted order doesn't prove
    // which behavior is currently flying the ship.
    using FnBehaviorId = int(__cdecl*)(unsigned int);
    using FnBehaviorName = const char*(__cdecl*)(int);
    const auto getId = reinterpret_cast<FnBehaviorId>(
        GetProcAddress(GetModuleHandleA("server.dll"), "?GetBehaviorID@AI@pub@@YAHI@Z"));
    const auto getName = reinterpret_cast<FnBehaviorName>(
        GetProcAddress(GetModuleHandleA("common.dll"), "?GetBehaviorName@BehaviorTypes@@YAPBDH@Z"));
    if (!getId || !getName || !project(m.flightPath.back(), x, y) || !p.OnScreen(x, y)) return;
    const int id = getId(m.npcId);
    const char* name = id >= 0 ? getName(id) : nullptr;
    if (!name) return;
    const int tx = int(x) + m.offsetX, ty = int(y) + m.offsetY;
    p.Line(x + m.offsetX * 0.25, y + m.offsetY * 0.25, tx, ty, m.color, 2);
    SceneTag(p, tx, ty - 19, (m.text.empty() ? "" : m.text + "   |   ") + "Behavior: " + name, m.color);
}

void DrawSceneMarker(ScenePainter& p, const SceneMarker& m) {
    const std::string kind = m.kind;
    if (kind == "npc_route") {
        DrawNpcRoute(p, m);
        return;
    }
    if (kind == "model_points") return;  // Drawn together by DrawModelPoints.
    if (kind == "position_gap") {
        double client[3], server[3];
        if (m.at == "camera_target") {
            const unsigned int id = SceneObjectOf(g_SceneCamera.target);
            if (id && ScenePoint(g_SceneCamera.target, client) && ScenePoint("server:" + std::to_string(id), server))
                DrawPositionGap(p, client, server);
        } else if (ScenePoint(m.at, client) && ScenePoint(m.to, server)) {
            DrawPositionGap(p, client, server);
        }
        return;
    }
    if (kind == "surface") {
        DrawSceneSurface(p, m);
        return;
    }
    double world[3] = {};
    double x = 0.0, y = 0.0;
    if (kind == "ships" || kind == "solars" || kind == "lanes" || kind == "loot" || kind == "missiles") {
        const unsigned int mask = kind == "ships"    ? 0x7f0000u
                                  : kind == "solars" ? SceneTypeMask("solar")
                                  : kind == "lanes"  ? 0x80u
                                  : kind == "loot"   ? 0x10000000u
                                                     : 0x1000000u;
        const unsigned int player = ScenePlayerShip();
        int shown = 0;
        int freshShown = 0;
        int npcShown = 0;
        // color_by = faction: the ships of each faction drawn, for the legend.
        std::map<unsigned int, std::pair<SceneFaction, int>> factions;
        int noFaction = 0;
        // The labels of the objects, drawn after the loop: the ships of a formation lie within
        // a few pixels of each other, and one label per group reads better than a stack.
        struct PendingLabel {
            double x, y;
            std::string prefix;  // the faction of labels = faction_type, else empty
            std::string name;    // the rest of the label
            COLORREF color;
            bool player;
        };
        std::vector<PendingLabel> pending;
        std::set<unsigned int> recent;
        if (m.newSeconds > 0.0) {
            const ULONGLONG now = ProbeClockMs();
            for (const NpcCreation& c : g_NpcCreations) {
                if (static_cast<double>(now - c.ms) <= m.newSeconds * 1000.0) recent.insert(c.id);
            }
        }
        for (unsigned int id : SceneScan(mask)) {
            float pos[3] = {};
            float rot[9] = {};
            if (!ObjectLocationGuarded(id, pos, rot)) {
                continue;
            }
            const double w[3] = {pos[0], pos[1], pos[2]};
            if (!ProjectScenePoint(w, x, y) || !p.OnScreen(x, y)) {
                continue;
            }
            if (!m.filter.empty() && !SceneNicknameMatches(m, NicknameForId(id))) {
                continue;
            }
            ++shown;
            if (kind == "lanes") {
                p.Circle(x, y, 4, m.color, 2);
                if (m.labels) {
                    // "ring <n>": the number at the end of the ring's nickname.
                    const std::string nickname = NicknameForId(id);
                    size_t digits = nickname.size();
                    while (digits > 0 && std::isdigit(static_cast<unsigned char>(nickname[digits - 1]))) --digits;
                    const std::string label = digits < nickname.size() ? "ring " + nickname.substr(digits) : nickname;
                    if (!label.empty()) {
                        p.Label(static_cast<int>(x) + 8, static_cast<int>(y) - 11, label, m.color, p.smallFont, x + 4, y);
                    }
                }
                continue;
            }
            const bool isPlayer = id == player;
            const bool isFresh = m.fresh && !isPlayer && m.baseline.count(id) == 0;
            const bool isNew = !isPlayer && recent.count(id) != 0;
            if (isFresh || isNew) {
                ++freshShown;
            }
            if (!isPlayer) {
                ++npcShown;
            }
            COLORREF color = isPlayer ? RGB(80, 230, 100) : isFresh ? m.freshColor : m.color;
            SceneFaction f;
            const bool hasFaction = !isPlayer && kind == "ships" && SceneShipFaction(id, f);
            if (!isPlayer && m.colorBy == "faction") {
                if (hasFaction) {
                    color = SceneFactionColor(m, f);
                    auto& entry = factions[f.group];
                    entry.first = f;
                    ++entry.second;
                } else {
                    ++noFaction;
                }
            }
            p.Box(x, y, isPlayer ? m.size / 2 + 3 : m.size / 2, color);
            if (isNew) {
                p.Circle(x, y, m.size / 2 + 7, m.newColor, 2);
            }
            std::string label;
            std::string prefix;
            if (isPlayer) {
                label = "you";
            } else if ((isFresh || isNew) && !m.labels) {
                label = "new";
            } else if (!m.labelMode.empty() && kind == "ships") {
                label = SceneShipTypeName(id);
                if (m.labelMode == "faction_type" && hasFaction) {
                    if (label.empty()) {
                        label = f.name;
                    } else {
                        prefix = f.name;
                    }
                }
            } else if (m.labels) {
                label = m.labelNames && kind == "solars" ? SceneObjectName(id) : NicknameForId(id);
                if (label.empty()) {
                    label = m.text.empty() ? std::to_string(id) : m.text + " " + std::to_string(id);
                }
            }
            const std::string whole = prefix.empty() ? label : prefix + " " + label;
            if (!label.empty() && !isPlayer && SceneLabelSkipped(m, NicknameForId(id), whole)) {
                label.clear();
            }
            if (!label.empty()) {
                pending.push_back({x, y, prefix, label, isNew && !m.labels ? m.newColor : color, isPlayer});
            }
        }
        // Labels of the same colour and faction whose objects lie within 1.5 boxes of each other
        // become one, "<faction>: <name>, 2 <name>" (the names in the order met, counted), at the
        // group's first object.
        std::vector<bool> used(pending.size(), false);
        for (size_t i = 0; i < pending.size(); ++i) {
            if (used[i]) continue;
            used[i] = true;
            std::vector<std::pair<std::string, int>> names = {{pending[i].name, 1}};
            std::vector<size_t> group = {i};
            for (size_t g = 0; g < group.size(); ++g) {
                for (size_t j = i + 1; j < pending.size(); ++j) {
                    if (used[j] || pending[j].player || pending[i].player || pending[j].color != pending[i].color ||
                        pending[j].prefix != pending[i].prefix) {
                        continue;
                    }
                    const double dx = pending[j].x - pending[group[g]].x, dy = pending[j].y - pending[group[g]].y;
                    if (dx * dx + dy * dy > 2.25 * m.size * m.size) continue;
                    used[j] = true;
                    group.push_back(j);
                    auto it = std::find_if(names.begin(), names.end(), [&](const auto& n) { return n.first == pending[j].name; });
                    if (it != names.end()) {
                        ++it->second;
                    } else {
                        names.push_back({pending[j].name, 1});
                    }
                }
            }
            std::string text = pending[i].prefix;
            for (size_t n = 0; n < names.size(); ++n) {
                text += n == 0 ? (text.empty() ? "" : ": ") : ", ";
                if (names[n].second > 1) text += std::to_string(names[n].second) + " ";
                text += names[n].first;
            }
            p.Label(static_cast<int>(pending[i].x) + m.size / 2 + 4, static_cast<int>(pending[i].y) - 11, text,
                    pending[i].color, p.smallFont, pending[i].x + m.size / 2, pending[i].y);
        }
        g_SceneCounts[kind] = shown;
        g_SceneCounts[m.id] = shown;
        g_SceneCounts[m.id + "_others"] = npcShown;
        if (m.fresh || m.newSeconds > 0.0) {
            g_SceneCounts[m.id + "_new"] = freshShown;
        }
        if (m.colorBy == "faction") {
            std::vector<std::pair<SceneFaction, int>> list;
            for (const auto& kv : factions) list.push_back(kv.second);
            std::sort(list.begin(), list.end(), [](const auto& a, const auto& b) {
                return a.second != b.second ? a.second > b.second : a.first.name < b.first.name;
            });
            for (const auto& item : list) {
                g_SceneMarkerLegend.push_back(
                    {SceneFactionColor(m, item.first), item.first.name + " (" + std::to_string(item.second) + ")"});
            }
            if (noFaction > 0) {
                g_SceneMarkerLegend.push_back({m.color, "no faction (" + std::to_string(noFaction) + ")"});
            }
        }
        return;
    }
    if (kind == "zones") {
        DrawSceneZones(p, m);
        return;
    }
    if (kind == "spawn_points") {
        // Where each NPC ship announced since the marker was set was created: a dot of `size`
        // pixels; counts {<id>} (in view) and {<id>_all}.
        int shown = 0;
        int all = 0;
        for (const NpcCreation& c : g_NpcCreations) {
            if (c.ms < m.setMs || !c.located) continue;
            ++all;
            const double w[3] = {c.pos[0], c.pos[1], c.pos[2]};
            if (!ProjectScenePoint(w, x, y) || !p.OnScreen(x, y)) continue;
            ++shown;
            p.Dot(x, y, (std::max)(2, m.size / 2), m.color);
        }
        g_SceneCounts[m.id] = shown;
        g_SceneCounts[m.id + "_all"] = all;
        return;
    }
    if (kind == "track" || kind == "camera_track") {
        const auto& track = kind == "track" ? g_PlayerTrack : m.cameraTrack;
        std::vector<POINT> line;
        int nextTick = 0;
        std::vector<std::pair<POINT, int>> ticks;
        for (const TrackPoint& t : track) {
            if (t.ms < m.setMs) continue;
            const double w[3] = {t.pos[0], t.pos[1], t.pos[2]};
            if (!ProjectScenePoint(w, x, y)) continue;
            line.push_back({static_cast<LONG>(x), static_cast<LONG>(y)});
            if (m.tickSeconds > 0 && t.ms - track.front().ms >= 1000ULL * nextTick) {
                ticks.emplace_back(line.back(), nextTick);
                nextTick += m.tickSeconds;
            }
        }
        if (line.size() >= 2) {
            const int style = kind == "track" ? PS_DOT : PS_SOLID;
            p.Pen(RGB(0, 0, 0), m.width + 2, style);
            Polyline(p.dc, line.data(), static_cast<int>(line.size()));
            p.Pen(m.color, m.width, style);
            Polyline(p.dc, line.data(), static_cast<int>(line.size()));
            for (const auto& tick : ticks) {
                const POINT& pt = tick.first;
                p.Dot(pt.x, pt.y, 6, m.color);
                p.Label(pt.x + m.offsetX, pt.y + m.offsetY, std::to_string(tick.second) + " s", m.color,
                        p.smallFont, pt.x, pt.y);
            }
            if (!m.text.empty()) {
                p.Label(line.front().x + 8, line.front().y - 10, ExpandSceneText(m.text), m.color, p.smallFont);
            }
        }
        return;
    }
    if (kind == "sent_updates") {
        // A multiplayer client: a dot where the client's ship was in each UPDATEOBJECT it sent
        // since the marker was set; with labels = true the seconds since the previous one.
        // Counts {<id>} (in view) and {<id>_all}.
        std::vector<SentUpdate> sent;
        AcquireSRWLockShared(&g_SentUpdatesLock);
        for (const SentUpdate& u : g_SentUpdates) {
            if (u.ms >= m.setMs) sent.push_back(u);
        }
        ReleaseSRWLockShared(&g_SentUpdatesLock);
        int shown = 0;
        const int r = (std::max)(2, m.size / 2);
        for (size_t i = 0; i < sent.size(); ++i) {
            const double w[3] = {sent[i].pos[0], sent[i].pos[1], sent[i].pos[2]};
            if (!ProjectScenePoint(w, x, y) || !p.OnScreen(x, y)) continue;
            ++shown;
            p.Dot(x, y, r, m.color);
            if (m.labels && i > 0) {
                char gap[32];
                std::snprintf(gap, sizeof(gap), "%.1f s", static_cast<double>(sent[i].ms - sent[i - 1].ms) / 1000.0);
                p.Label(static_cast<int>(x) + r + 3, static_cast<int>(y) - 8, gap, m.color, p.smallFont);
            }
        }
        g_SceneCounts[m.id] = shown;
        g_SceneCounts[m.id + "_all"] = static_cast<int>(sent.size());
        return;
    }
    if (kind == "server_ships") {
        // server_objects (a multiplayer client): a box of `size` at the position the server holds
        // for each of its ships (carried forward to this moment), the player's own ship only with
        // `player = true`. With `missing = true` only the ships the client does not have, with
        // `label`; otherwise, with `lines = true`, a line from where the client draws the ship to
        // the server's position, labelled with the distance in metres. Counts {<id>} (drawn),
        // {<id>_all} (the server's ships), {<id>_missing} (of them not on the client), {<id>_age}
        // (ms carried forward).
        const SharedServerObjects* s = ServerObjectsNow();
        if (s == nullptr) return;
        const unsigned int player = s->playerShip;
        int shown = 0;
        int all = 0;
        int missing = 0;
        double age = 0.0;
        for (int i = 0; i < s->count; ++i) {
            const unsigned int id = s->objects[i].id;
            if (id == player && !m.player) continue;
            float pos[3] = {};
            if (!ServerShipPosition(id, pos, &age)) continue;
            ++all;
            const CommonObjectEntry* client = FindClientObject(id);
            if (client == nullptr) ++missing;
            if (m.missing && client != nullptr) continue;
            const double w[3] = {pos[0], pos[1], pos[2]};
            if (!ProjectScenePoint(w, x, y) || !p.OnScreen(x, y)) continue;
            ++shown;
            p.Box(x, y, m.size / 2, m.color);
            if (m.missing) {
                if (!m.text.empty()) {
                    p.Label(static_cast<int>(x) + m.size / 2 + 4, static_cast<int>(y) - 9, ExpandSceneText(m.text), m.color,
                            p.smallFont);
                }
                continue;
            }
            double cx = 0.0, cy = 0.0;
            const double c[3] = {client != nullptr ? client->pos[0] : 0.0, client != nullptr ? client->pos[1] : 0.0,
                                 client != nullptr ? client->pos[2] : 0.0};
            if (m.lines && client != nullptr && ProjectScenePoint(c, cx, cy)) {
                const double d = std::sqrt((c[0] - w[0]) * (c[0] - w[0]) + (c[1] - w[1]) * (c[1] - w[1]) +
                                           (c[2] - w[2]) * (c[2] - w[2]));
                p.Line(cx, cy, x, y, m.color, 2);
                char text[32];
                std::snprintf(text, sizeof(text), d < 10.0 ? "%.1f m" : "%.0f m", d);
                p.Label(static_cast<int>((cx + x) / 2) + 6, static_cast<int>((cy + y) / 2) + 4, text, m.color, p.labelFont);
            }
        }
        g_SceneCounts[m.id] = shown;
        g_SceneCounts[m.id + "_all"] = all;
        g_SceneCounts[m.id + "_missing"] = missing;
        g_SceneCounts[m.id + "_age"] = static_cast<int>(age + 0.5);
        return;
    }
    if (kind == "rounds") {
        // Every gun round (CBeam) and missile (CGuided) of this process in view, by the owner
        // (CProjectile::GetOwner): the player's ship's in color_player (default green), any
        // other's in `color`; a dot of `size` pixels. Counts {<id>_player}, {<id>_other}.
        const unsigned int player = ScenePlayerShip();
        const auto own = m.keyColors.find("player");
        const COLORREF playerColor = own != m.keyColors.end() ? own->second : RGB(80, 230, 100);
        int ownShown = 0;
        int otherShown = 0;
        for (const CommonObjectEntry& e : SceneRounds()) {
            const double w[3] = {e.pos[0], e.pos[1], e.pos[2]};
            if (!ProjectScenePoint(w, x, y) || !p.OnScreen(x, y)) continue;
            const bool mine = player != 0 && e.owner == player;
            (mine ? ownShown : otherShown) += 1;
            p.Circle(x, y, (std::max)(3, m.size / 2), mine ? playerColor : m.color, 3);
        }
        g_SceneCounts[m.id + "_player"] = ownShown;
        g_SceneCounts[m.id + "_other"] = otherShown;
        return;
    }
    if (kind == "effects") {
        // Every live effect in view of the listed types (all types without a list): a circle of
        // `size` pixels, or with `scaled = true` of its radius on the screen (10 to 160 pixels),
        // and with `labels = true` its type or the marker's label.
        std::vector<SceneEffect> effects;
        CollectSceneEffects(effects);
        int shown = 0;
        for (const SceneEffect& e : effects) {
            if (!e.inView || (!m.types.empty() && !EffectTypeInList(e.type, m.types))) {
                continue;
            }
            ++shown;
            const double r = m.scaled ? (std::max)(10.0, (std::min)(160.0, std::fabs(g_SceneView.xScale) * e.radius / e.depth))
                                      : static_cast<double>(m.size);
            p.Circle(e.x, e.y, r, m.color, 2);
            if (m.labels) {
                std::string label = m.text;
                if (label.empty() && e.type >= 0 && e.type < kEffectTypeCount) {
                    label = ToLower(kEffectTypeNames[e.type] + 4);
                }
                p.Label(static_cast<int>(e.x + r * 0.7) + 4, static_cast<int>(e.y - r * 0.7) - 18, label, m.color,
                        p.smallFont);
            }
        }
        g_SceneCounts[m.id] = shown;
        return;
    }
    if (kind == "rm_offers") {
        // The objective zone of every random mission offer created so far (rm_create), or with
        // `picks = true` every zone picked for an offer (rm_objective_zone): a circle of `size`
        // pixels at the zone's centre (pub::Zone::GetPos) with the count; a zone whose nickname
        // holds "_exclusion" in alert_color with its nickname, the others with it when
        // labels = true.
        using FnZoneGetPos = SceneVec3(__cdecl*)(unsigned int zone);
        static const auto getPos = reinterpret_cast<FnZoneGetPos>(
            GetProcAddress(GetModuleHandleA("server.dll"), "?GetPos@Zone@pub@@YA?AVVector@@I@Z"));
        int shown = 0;
        int alerts = 0;
        const bool picks = m.picks;
        // The exclusion zones last, larger, so that a zone at the same place does not hide them.
        for (int pass = 0; pass < 2; ++pass) {
            for (const RmOfferZone& z : picks ? g_RmPickZones : g_RmOfferZones) {
                if (getPos == nullptr) break;
                const bool alert = ToLower(z.nickname).find("_exclusion") != std::string::npos;
                if (alert != (pass == 1)) continue;
                const SceneVec3 c = getPos(z.zone);
                const double w[3] = {c.x, c.y, c.z};
                if (!ProjectScenePoint(w, x, y) || !p.OnScreen(x, y)) continue;
                const COLORREF color = alert ? m.alertColor : m.color;
                const int size = alert ? m.size + 6 : m.size;
                ++shown;
                if (alert) ++alerts;
                p.Circle(x, y, size, color, 3);
                const char* noun = picks ? (z.offers > 1 ? " picks" : " pick") : (z.offers > 1 ? " offers" : " offer");
                std::string label = std::to_string(z.offers) + noun;
                if (alert || m.labels) label = z.nickname + ": " + label;
                const int ly = alert ? static_cast<int>(y) - size - 22 : static_cast<int>(y) - 9;
                p.Label(static_cast<int>(x) + size + 4, ly, label, color, p.smallFont);
            }
        }
        g_SceneCounts[m.id] = shown;
        g_SceneCounts[m.id + "_exclusion"] = alerts;
        return;
    }
    if (kind == "pop_spheres") {
        static PopSphere spheres[256];
        int count = 0;
        ReadPopSpheresGuarded(spheres, 256, count);
        const unsigned int system = ScenePlayerSystem();
        int shown = 0;
        for (int i = 0; i < count; ++i) {
            const PopSphere& s = spheres[i];
            const double c[3] = {s.x, s.y, s.z};
            double depth = 0.0;
            if (!ProjectScenePoint(c, x, y, &depth)) {
                continue;
            }
            ++shown;
            const double r = std::fabs(g_SceneView.xScale) * s.radius / depth;
            // A sphere recorded for another system is dashed and named; the decomp always
            // scopes random-mission spheres to their own system (GA-054).
            const bool otherSystem = s.system != 0 && s.system != system;
            const COLORREF color = m.color;
            p.Circle(x, y, r, color, 3, otherSystem ? PS_DASH : PS_SOLID);
            p.Circle(x, y, (std::max)(2.0, r - 8.0), color, 1, PS_DOT);
            std::string label = m.text.empty() ? "no random spawns" : m.text;
            label += " (" + FormatDistance(s.radius) + ")";
            if (otherSystem) {
                label += ", recorded for " + NicknameForId(s.system);
            } else if (s.system == 0 && g_PopSpheres.systemOffset >= 0) {
                label += ", every system";
            }
            p.Label(static_cast<int>(x - r * 0.7), static_cast<int>(y - r * 0.7) - 22, label, color, p.smallFont);
        }
        g_SceneCounts["spheres"] = shown;
        g_SceneCounts["spheres_all"] = count;
        return;
    }
    if (kind == "control") {
        std::vector<RegistryControl> controls;
        if (!CollectRegistryControls(controls)) {
            return;
        }
        for (const RegistryControl& rc : controls) {
            if (!rc.shown || !rc.onScreen || rc.info.name != m.control) {
                continue;
            }
            const int halfW = m.size > 0 ? m.size : 60;
            const int halfH = static_cast<int>(m.radius > 0 ? m.radius : 24);
            p.Rect(rc.x - halfW, rc.y - halfH, rc.x + halfW, rc.y + halfH, m.color, 3);
            if (!m.text.empty()) {
                // The callout leaves the top corner on the side of the offset; to the left the
                // text ends at the leader line.
                const bool left = m.offsetX < 0;
                const int ax = left ? rc.x - halfW : rc.x + halfW;
                const int ay = rc.y - halfH;
                const int lx = ax + m.offsetX;
                const int ly = ay + m.offsetY;
                p.Line(ax, ay, lx, ly, m.color, 2);
                const std::string text = ExpandSceneText(m.text);
                SelectObject(p.dc, p.labelFont);
                const std::wstring w = SceneWide(text);
                SIZE extent = {};
                GetTextExtentPoint32W(p.dc, w.c_str(), static_cast<int>(w.size()), &extent);
                p.Label(left ? lx - 6 - extent.cx : lx + 6, ly - extent.cy / 2, text, m.color, p.labelFont);
            }
            return;
        }
        return;
    }
    if (kind == "hardpoints") {
        // Each label on the side of the point away from the object's origin.
        double origin[3] = {};
        double ox = 0.0, oy = 0.0;
        const bool haveOrigin = ScenePoint(m.at, origin) && ProjectScenePoint(origin, ox, oy);
        for (const std::string& hp : m.hardpoints) {
            if (!ScenePoint(m.at + "@" + hp, world) || !ProjectScenePoint(world, x, y)) {
                continue;
            }
            const bool left = haveOrigin && x < ox;
            const double lx = left ? x - 30 : x + 30;
            p.Circle(x, y, 5, m.color, 2);
            p.Line(x, y, lx, y - 24, m.color, 1);
            SelectObject(p.dc, p.smallFont);
            const std::wstring w = SceneWide(hp);
            SIZE extent = {};
            GetTextExtentPoint32W(p.dc, w.c_str(), static_cast<int>(w.size()), &extent);
            p.Label(left ? static_cast<int>(lx) - 2 - extent.cx : static_cast<int>(lx) + 2, static_cast<int>(y) - 36, hp,
                    m.color, p.smallFont);
        }
        return;
    }
    const bool atRound = ToLower(Trim(m.at)).rfind("round:", 0) == 0;
    if (atRound ? !SceneRoundPoint(Trim(m.at), p, world) : !ScenePoint(m.at, world)) {
        return;
    }
    double depth = 0.0;
    if (!ProjectScenePoint(world, x, y, &depth)) {
        return;
    }
    if (kind == "dim") {
        // Everything outside a circle around the place darkened: of `size` pixels, or of `radius`
        // metres as a sphere of that radius has it on the screen.
        const double r = m.radius > 0.0 ? std::fabs(g_SceneView.xScale) * m.radius / depth : static_cast<double>(m.size);
        DimOutsideCircle(p.width, p.height, x, y, r, m.feather, m.dim);
        return;
    }
    if (kind == "box") {
        p.Box(x, y, m.size, m.color);
    } else if (kind == "circle") {
        p.Circle(x, y, m.size, m.color, 3);
    } else if (kind == "sphere") {
        const double r = std::fabs(g_SceneView.xScale) * m.radius / depth;
        p.Circle(x, y, r, m.color, 3, m.dashed.count("true") != 0 ? PS_DASH : PS_SOLID);
        if (!m.text.empty()) {
            // The label above the circle's top right.
            p.Label(static_cast<int>(x + r * 0.71) + 4, static_cast<int>(y - r * 0.71) - 22, ExpandSceneText(m.text),
                    m.color, p.smallFont);
        }
        return;
    } else if (kind == "line" || kind == "arrow") {
        double to[3] = {};
        double x1 = 0.0, y1 = 0.0;
        if (!ScenePoint(m.to, to) || !ProjectScenePoint(to, x1, y1)) {
            return;
        }
        if (kind == "arrow") {
            p.Arrow(x, y, x1, y1, m.color);
        } else {
            p.Line(x, y, x1, y1, m.color, 3);
        }
        if (!m.text.empty()) {
            // "{m}" in the label: the distance between the two places in metres.
            std::string text = m.text;
            const size_t metres = text.find("{m}");
            if (metres != std::string::npos) {
                const double d = std::sqrt((to[0] - world[0]) * (to[0] - world[0]) + (to[1] - world[1]) * (to[1] - world[1]) +
                                           (to[2] - world[2]) * (to[2] - world[2]));
                char value[32];
                std::snprintf(value, sizeof(value), d < 10.0 ? "%.1f" : "%.0f", d);
                text.replace(metres, 3, value);
            }
            p.Text(static_cast<int>((x + x1) / 2) + 8, static_cast<int>((y + y1) / 2) - 10, ExpandSceneText(text),
                   m.color, p.labelFont);
        }
        return;
    } else if (kind == "locator") {
        float rot[9] = {1,0,0,0,1,0,0,0,1};
        if (!ScenePoint(m.at, world, rot)) return;
        if (!m.text.empty()) {
            p.Line(x, y, x + m.offsetX, y + m.offsetY, m.color);
            SceneTag(p, int(x) + m.offsetX - 40, int(y) + m.offsetY - 18, m.text, m.color);
        }
        DrawSceneLocator(p, world, rot, m.radius > 0 ? m.radius : 0.65, m.color);
        return;
    } else if (kind != "label") {
        return;
    }
    if (!m.text.empty()) {
        // A callout: leader line from the point to the label.
        // The text is placed clear of other labels; the leader line ends at its near side.
        const std::string text = ExpandSceneText(m.text);
        SelectObject(p.dc, p.labelFont);
        const std::wstring w = SceneWide(text);
        SIZE extent = {};
        GetTextExtentPoint32W(p.dc, w.c_str(), static_cast<int>(w.size()), &extent);
        const int lx = static_cast<int>(x + m.offsetX);
        const int ly = static_cast<int>(y + m.offsetY);
        const bool left = m.offsetX < 0;
        RECT r = {};
        p.Circle(x, y, 4, m.color, 2);
        if (!p.Place(left ? lx - 4 - extent.cx : lx + 4, ly - extent.cy / 2, text, p.labelFont, r)) {
            // No free place: at the offset all the same (a callout is never left out).
            r = {left ? lx - 4 - extent.cx : lx + 4, ly - extent.cy / 2, 0, 0};
            r.right = r.left + extent.cx;
            r.bottom = r.top + extent.cy;
        }
        const int endX = left ? r.right + 4 : r.left - 4;
        p.Line(x, y, endX, (r.top + r.bottom) / 2, m.color, 2);
        p.Text(r.left, r.top, text, m.color, p.labelFont);
    }
}

bool LoadImageBgra(const std::string& path, uint32_t& width, uint32_t& height, std::vector<uint8_t>& bgra);

// A PNG (or any WIC format) as BGRA, top-down.
bool LoadImageBgra(const std::string& path, uint32_t& width, uint32_t& height, std::vector<uint8_t>& bgra) {
    const std::wstring wpath = ToWide(path);
    IWICImagingFactory* factory = nullptr;
    IWICBitmapDecoder* decoder = nullptr;
    IWICBitmapFrameDecode* frame = nullptr;
    IWICFormatConverter* converter = nullptr;
    bool ok = false;
    if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) &&
        SUCCEEDED(factory->CreateDecoderFromFilename(wpath.c_str(), nullptr, GENERIC_READ,
                                                     WICDecodeMetadataCacheOnDemand, &decoder)) &&
        SUCCEEDED(decoder->GetFrame(0, &frame)) && SUCCEEDED(factory->CreateFormatConverter(&converter)) &&
        SUCCEEDED(converter->Initialize(frame, GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0.0,
                                        WICBitmapPaletteTypeCustom)) &&
        SUCCEEDED(converter->GetSize(&width, &height))) {
        bgra.resize(static_cast<size_t>(width) * height * 4);
        ok = SUCCEEDED(converter->CopyPixels(nullptr, width * 4, static_cast<UINT>(bgra.size()), bgra.data()));
    }
    if (converter != nullptr) converter->Release();
    if (frame != nullptr) frame->Release();
    if (decoder != nullptr) decoder->Release();
    if (factory != nullptr) factory->Release();
    return ok;
}

// `pair` with `fit = height`: panels of different shapes side by side at one height, each keeping
// its shape (a game capture beside a server window, for example). Bands from the top: `title`,
// the panel labels (`<panel>_label` and a second line `<panel>_sublabel`), the panels with `gap`
// pixels between them, `legend` lines, `caption`. In each gap `gap_arrow = true` draws a
// double-headed arrow at mid-height with `gap_above` and `gap_below` wrapped above and below
// it. `box = <panel>, x0, y0, x1, y1, <n>` (repeatable) frames a rectangle given in the source
// picture's pixels and puts a numbered circle on its top-left corner. No text covers a panel.
void RunPairFitStep(const ProbeStep& step) {
    const char* names[3] = {"left", "middle", "right"};
    struct Panel {
        std::string name;
        uint32_t sw = 0, sh = 0, w = 0;
        std::vector<uint8_t> src;
        int x = 0;
    };
    std::vector<Panel> panels;
    bool loaded = true;
    for (const char* name : names) {
        const std::string spec = StepValue(step, name);
        if (spec.empty()) {
            continue;
        }
        Panel p;
        p.name = name;
        loaded = loaded && LoadImageBgra(ResolveOutputPath(spec), p.sw, p.sh, p.src);
        // crop = x0, y0, x1, y1: the same part of every panel, in source pixels.
        int c[4] = {};
        if (loaded && std::sscanf(StepValue(step, "crop").c_str(), "%d , %d , %d , %d", &c[0], &c[1], &c[2], &c[3]) == 4) {
            c[0] = (std::max)(0, c[0]);
            c[1] = (std::max)(0, c[1]);
            c[2] = (std::min)(static_cast<int>(p.sw), c[2]);
            c[3] = (std::min)(static_cast<int>(p.sh), c[3]);
            if (c[2] > c[0] && c[3] > c[1]) {
                const uint32_t cw = static_cast<uint32_t>(c[2] - c[0]), ch = static_cast<uint32_t>(c[3] - c[1]);
                std::vector<uint8_t> part(static_cast<size_t>(cw) * ch * 4);
                for (uint32_t y = 0; y < ch; ++y) {
                    std::memcpy(&part[static_cast<size_t>(y) * cw * 4],
                                &p.src[(static_cast<size_t>(y + c[1]) * p.sw + c[0]) * 4], static_cast<size_t>(cw) * 4);
                }
                p.src.swap(part);
                p.sw = cw;
                p.sh = ch;
            }
        }
        panels.push_back(std::move(p));
    }
    const std::string outPath = ResolveOutputPath(StepValue(step, "path", "pair.png"));
    bool ok = false;
    if (loaded && panels.size() >= 2) {
        uint32_t panelH = static_cast<uint32_t>(std::atoi(StepValue(step, "panel_height", "0").c_str()));
        if (panelH == 0) {
            panelH = panels[0].sh;
            for (const Panel& p : panels) panelH = (std::min)(panelH, p.sh);
        }
        const int gap = std::atoi(StepValue(step, "gap", "6").c_str());
        int width = 0;
        for (Panel& p : panels) {
            p.w = static_cast<uint32_t>(std::lround(static_cast<double>(p.sw) * panelH / p.sh));
            p.x = width;
            width += static_cast<int>(p.w) + gap;
        }
        width -= gap;
        const std::string title = StepValue(step, "title");
        const std::string caption = StepValue(step, "caption");
        const std::vector<std::string> legend = StepValues(step, "legend");
        bool sublabels = false;
        for (const Panel& p : panels) sublabels = sublabels || !StepValue(step, (p.name + "_sublabel").c_str()).empty();

        HDC dc = CreateCompatibleDC(nullptr);
        const auto makeFont = [](int size, int weight) {
            return CreateFontW(-size, 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                               CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, L"Segoe UI");
        };
        HFONT titleFont = makeFont(28, FW_BOLD);
        HFONT labelFont = makeFont(22, FW_BOLD);
        HFONT subFont = makeFont(17, FW_NORMAL);
        HFONT textFont = makeFont(18, FW_NORMAL);
        HFONT numberFont = makeFont(17, FW_BOLD);
        // The height a text takes when wrapped into a given width.
        const auto measure = [&](const std::string& text, HFONT font, int textWidth, UINT align) {
            if (text.empty()) return 0;
            SelectObject(dc, font);
            const std::wstring w = SceneWide(text);
            RECT r = {0, 0, textWidth, 0};
            DrawTextW(dc, w.c_str(), -1, &r, DT_WORDBREAK | DT_NOPREFIX | DT_CALCRECT | align);
            return static_cast<int>(r.bottom);
        };
        const int titleH = title.empty() ? 0 : 50;
        const int labelH = sublabels ? 66 : 40;
        int legendH = 0;
        for (const std::string& line : legend) legendH += measure(line, textFont, width - 32, DT_LEFT) + 4;
        if (legendH > 0) legendH += 16;
        const int captionH = caption.empty() ? 0 : measure(caption, textFont, width - 32, DT_LEFT) + 20;
        const int panelTop = titleH + labelH;
        const int height = panelTop + static_cast<int>(panelH) + legendH + captionH;

        std::vector<uint8_t> out(static_cast<size_t>(width) * height * 4, 0);
        for (size_t i = 0; i < out.size(); i += 4) {
            out[i] = 30;
            out[i + 1] = 26;
            out[i + 2] = 24;
        }
        std::vector<uint8_t> scaled;
        for (const Panel& p : panels) {
            scaled.assign(static_cast<size_t>(p.w) * panelH * 4, 0);
            DownscaleBgraBilinear(p.src.data(), p.sw, p.sh, scaled.data(), p.w, panelH);
            for (uint32_t y = 0; y < panelH; ++y) {
                std::memcpy(&out[(static_cast<size_t>(y + panelTop) * width + p.x) * 4], &scaled[static_cast<size_t>(y) * p.w * 4],
                            static_cast<size_t>(p.w) * 4);
            }
        }

        SceneCanvas canvas;
        if (canvas.Begin(out.data(), width, height, 3)) {
            HDC drawDc = canvas.dc;
            ScenePainter painter;
            painter.dc = drawDc;
            painter.width = width;
            painter.height = height;
            const auto wrapped = [&](const std::string& text, HFONT font, RECT r, COLORREF color, UINT align) {
                SelectObject(drawDc, font);
                SetTextColor(drawDc, color);
                const std::wstring w = SceneWide(text);
                DrawTextW(drawDc, w.c_str(), -1, &r, DT_WORDBREAK | DT_NOPREFIX | align);
            };
            if (!title.empty()) {
                wrapped(title, titleFont, RECT{16, 9, width - 16, titleH}, RGB(240, 240, 240), DT_LEFT);
            }
            const COLORREF labelColors[3] = {RGB(255, 200, 90), RGB(120, 200, 255), RGB(110, 230, 140)};
            for (size_t i = 0; i < panels.size(); ++i) {
                const Panel& p = panels[i];
                const int slot = p.name == "left" ? 0 : p.name == "middle" ? 1 : 2;
                const std::string label = StepValue(step, (p.name + "_label").c_str());
                const std::string sub = StepValue(step, (p.name + "_sublabel").c_str());
                // A label box over the panel.
                painter.Rect(p.x + 2, titleH + 3, p.x + static_cast<int>(p.w) - 2, panelTop - 4, labelColors[slot], 1);
                wrapped(label, labelFont, RECT{p.x + 12, titleH + 7, p.x + static_cast<int>(p.w) - 8, titleH + 36},
                        labelColors[slot], DT_LEFT | DT_SINGLELINE);
                if (!sub.empty()) {
                    wrapped(sub, subFont, RECT{p.x + 12, titleH + 36, p.x + static_cast<int>(p.w) - 8, panelTop - 6},
                            RGB(220, 220, 220), DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS);
                }
            }
            if (ToLower(StepValue(step, "gap_arrow")) == "true" && gap >= 40) {
                const std::string above = StepValue(step, "gap_above");
                const std::string below = StepValue(step, "gap_below");
                for (size_t i = 0; i + 1 < panels.size(); ++i) {
                    const int gx0 = panels[i].x + static_cast<int>(panels[i].w);
                    const int gx1 = panels[i + 1].x;
                    const int midY = panelTop + static_cast<int>(panelH) / 2;
                    painter.Arrow(gx0 + 10, midY, gx1 - 10, midY, RGB(120, 220, 255));
                    painter.Arrow(gx1 - 10, midY, gx0 + 10, midY, RGB(120, 220, 255));
                    const int textW = gx1 - gx0 - 12;
                    const int aboveH = measure(above, textFont, textW, DT_CENTER);
                    wrapped(above, textFont, RECT{gx0 + 6, midY - 14 - aboveH, gx1 - 6, midY - 14}, RGB(235, 235, 235),
                            DT_CENTER);
                    wrapped(below, textFont, RECT{gx0 + 6, midY + 16, gx1 - 6, panelTop + static_cast<int>(panelH)},
                            RGB(235, 235, 235), DT_CENTER);
                }
            }
            int boxes = 0;
            for (const std::string& spec : StepValues(step, "box")) {
                char panelName[16] = {};
                double x0 = 0, y0 = 0, x1 = 0, y1 = 0;
                char number[16] = {};
                if (std::sscanf(spec.c_str(), " %15[a-z] , %lf , %lf , %lf , %lf , %15s", panelName, &x0, &y0, &x1, &y1,
                                number) < 5) {
                    continue;
                }
                const auto it = std::find_if(panels.begin(), panels.end(), [&](const Panel& p) { return p.name == panelName; });
                if (it == panels.end()) continue;
                const double scale = static_cast<double>(panelH) / it->sh;
                const int bx0 = it->x + static_cast<int>(x0 * scale), by0 = panelTop + static_cast<int>(y0 * scale);
                const int bx1 = it->x + static_cast<int>(x1 * scale), by1 = panelTop + static_cast<int>(y1 * scale);
                painter.Rect(bx0, by0, bx1, by1, RGB(255, 220, 60), 2);
                if (number[0] != 0) {
                    const int r = 13;
                    const int cx = (std::max)(it->x + r + 2, (std::min)(bx0, it->x + static_cast<int>(it->w) - r - 2));
                    const int cy = (std::max)(panelTop + r + 2, by0);
                    HBRUSH fill = CreateSolidBrush(RGB(255, 220, 60));
                    HGDIOBJ oldBrush = SelectObject(drawDc, fill);
                    painter.Pen(RGB(0, 0, 0), 2);
                    Ellipse(drawDc, cx - r, cy - r, cx + r, cy + r);
                    SelectObject(drawDc, oldBrush);
                    DeleteObject(fill);
                    wrapped(number, numberFont, RECT{cx - r, cy - r, cx + r, cy + r}, RGB(0, 0, 0),
                            DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                }
                ++boxes;
            }
            int y = panelTop + static_cast<int>(panelH) + (legendH > 0 ? 10 : 0);
            for (const std::string& line : legend) {
                const int h = measure(line, textFont, width - 32, DT_LEFT);
                wrapped(line, textFont, RECT{16, y, width - 16, y + h}, RGB(255, 225, 120), DT_LEFT);
                y += h + 4;
            }
            if (!caption.empty()) {
                y = panelTop + static_cast<int>(panelH) + legendH + 10;
                wrapped(caption, textFont, RECT{16, y, width - 16, height - 4}, RGB(235, 235, 235), DT_LEFT);
            }
            canvas.End(out.data());
            ok = SUCCEEDED(SaveBgraPngWic(outPath, static_cast<uint32_t>(width), static_cast<uint32_t>(height), out.data()));
            WriteLogLine("\"event\":\"pair_fit\",\"step\":" + std::to_string(step.order) + ",\"width\":" +
                         std::to_string(width) + ",\"height\":" + std::to_string(height) + ",\"boxes\":" +
                         std::to_string(boxes));
        }
        for (HFONT f : {titleFont, labelFont, subFont, textFont, numberFont}) DeleteObject(f);
        DeleteDC(dc);
    }
    WriteLogLine("\"event\":\"pair\",\"step\":" + std::to_string(step.order) + ",\"path\":\"" + JsonEscape(outPath) +
                 "\",\"ok\":" + (ok ? "true" : "false") + ",\"loaded\":" + (loaded ? "true" : "false"));
}

// A rectangle in a picture's pixels, "x0, y0, x1, y1", clamped to the picture; false when it is
// empty or does not parse.
bool ParsePictureRect(const std::string& text, uint32_t width, uint32_t height, int r[4]) {
    double v[4] = {};
    if (std::sscanf(text.c_str(), "%lf , %lf , %lf , %lf", &v[0], &v[1], &v[2], &v[3]) != 4) {
        return false;
    }
    r[0] = (std::max)(0, static_cast<int>(v[0]));
    r[1] = (std::max)(0, static_cast<int>(v[1]));
    r[2] = (std::min)(static_cast<int>(width), static_cast<int>(v[2]));
    r[3] = (std::min)(static_cast<int>(height), static_cast<int>(v[3]));
    return r[2] > r[0] && r[3] > r[1];
}

}  // namespace

// Draws the markers and annotations into a captured frame (BGRA, top-down); with `markersOnly`
// the markers and the scale bar only (title, legend and caption go into a margin).
void ComposeAnnotationsInto(uint8_t* bgra, uint32_t width, uint32_t height, bool markersOnly, int scale) {
    const SceneAnnotations& a = g_SceneAnnotations;
    if (a.markers.empty() && a.title.empty() && a.caption.empty() && a.legend.empty() && !g_SceneView.overview &&
        g_SceneProgressSeconds < 0.0) {
        return;
    }
    SceneCanvas canvas;
    if (!canvas.Begin(bgra, static_cast<int>(width), static_cast<int>(height), scale)) {
        return;
    }
    HDC dc = canvas.dc;
    ScenePainter p;
    p.dc = dc;
    p.width = static_cast<int>(width);
    p.height = static_cast<int>(height);
    p.labelFont = SceneFont(kSceneLabelPx, FW_SEMIBOLD);
    p.smallFont = SceneFont(kSceneSmallPx, FW_SEMIBOLD);
    p.titleFont = SceneFont(kSceneTitlePx, FW_BOLD);
    p.captionFont = SceneFont(kSceneCaptionPx, FW_NORMAL);
    g_SceneCounts["lights"] = g_LightsMaxSinceCapture;
    // The legend lines markers added in the last composition give the legend box's size before
    // this one's markers are drawn.
    const std::vector<SceneLegendItem> previousMarkerLegend = g_SceneMarkerLegend;
    g_SceneMarkerLegend.clear();
    const bool inPicture = !markersOnly;

    const int legendLinePx = kSceneSmallPx + 10;
    // Overview: the scale bar and north arrow at the top left.
    RECT scaleBox = {};
    int scalePx = 0;
    double scaleMetres = 0.0;
    if (g_SceneView.overview && a.scaleBar && g_SceneView.xScale != 0.0f) {
        const double camHeight = g_SceneView.overviewRadius /
                                 std::tan((std::max)(5.0, static_cast<double>(g_SceneView.halfFovX)) * 3.14159265358979 / 180.0);
        const double metresPerPixel = camHeight / std::fabs(g_SceneView.xScale);
        scaleMetres = 1000.0;
        const double steps[] = {100, 200, 500, 1000, 2000, 5000, 10000, 20000, 50000, 100000};
        for (double s : steps) {
            if (s / metresPerPixel <= width * 0.2) scaleMetres = s;
        }
        scalePx = static_cast<int>(scaleMetres / metresPerPixel);
        const int x0 = 30;
        const int y0 = inPicture && !a.title.empty() ? kSceneTitleBandPx + 100 : 100;
        scaleBox = {x0 - 12, y0 - 74, x0 + scalePx + 120, y0 + 30};
        p.reserved.push_back(scaleBox);
    }
    // Legend box at the top right, title band and caption band: reserved before the markers.
    const auto legendLines = [&](const std::vector<SceneLegendItem>& fromMarkers) {
        std::vector<SceneLegendItem> lines = a.legend;
        lines.insert(lines.end(), fromMarkers.begin(), fromMarkers.end());
        return lines;
    };
    const auto legendBox = [&](const std::vector<SceneLegendItem>& lines) {
        int widest = 0;
        SelectObject(dc, p.smallFont);
        for (const SceneLegendItem& item : lines) {
            const std::wstring w = SceneWide(ExpandSceneText(item.text));
            SIZE extent = {};
            GetTextExtentPoint32W(dc, w.c_str(), static_cast<int>(w.size()), &extent);
            widest = (std::max)(widest, static_cast<int>(extent.cx));
        }
        const int boxW = widest + 60;
        const int boxH = static_cast<int>(lines.size()) * legendLinePx + 16;
        const int x0 = p.width - boxW - 20;
        const int y0 = a.title.empty() ? 20 : kSceneTitleBandPx + 18;
        return RECT{x0, y0, x0 + boxW, y0 + boxH};
    };
    int captionHeight = 0;
    if (inPicture) {
        if (!a.title.empty()) {
            p.reserved.push_back({0, 0, p.width, kSceneTitleBandPx});
        }
        const std::vector<SceneLegendItem> estimate = legendLines(previousMarkerLegend);
        if (!estimate.empty()) {
            p.reserved.push_back(legendBox(estimate));
        }
        if (!a.caption.empty()) {
            const std::wstring w = SceneWide(ExpandSceneText(a.caption));
            RECT r = {24, 0, p.width - 24, 0};
            SelectObject(dc, p.captionFont);
            DrawTextW(dc, w.c_str(), -1, &r, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
            captionHeight = r.bottom - r.top;
            p.reserved.push_back({0, p.height - captionHeight - 36, p.width, p.height});
        }
    }

    // A dim marker darkens the picture under the other markers: drawn first.
    for (const SceneMarker& m : a.markers) {
        if (m.kind == "dim") DrawSceneMarker(p, m);
    }
    for (const SceneMarker& m : a.markers) {
        if (m.kind != "dim") DrawSceneMarker(p, m);
    }
    DrawModelPoints(p, a.markers);
    if (scalePx > 0) {
        const int x0 = scaleBox.left + 12;
        const int y0 = scaleBox.bottom - 30;
        DarkenRect(p.width, p.height, scaleBox.left, scaleBox.top, scaleBox.right, scaleBox.bottom);
        p.Line(x0, y0, x0 + scalePx, y0, RGB(255, 255, 255), 3);
        p.Line(x0, y0 - 8, x0, y0 + 8, RGB(255, 255, 255), 3);
        p.Line(x0 + scalePx, y0 - 8, x0 + scalePx, y0 + 8, RGB(255, 255, 255), 3);
        p.Text(x0 + scalePx + 12, y0 - 14, FormatDistance(scaleMetres), RGB(255, 255, 255), p.smallFont);
        p.Arrow(x0 + 10, y0 - 20, x0 + 10, y0 - 64, RGB(255, 255, 255));
        p.Text(x0 + 26, y0 - 64, "north (-z)", RGB(255, 255, 255), p.smallFont);
    }
    const std::vector<SceneLegendItem> legend = legendLines(g_SceneMarkerLegend);
    if (inPicture && !legend.empty()) {
        const RECT box = legendBox(legend);
        DarkenRect(p.width, p.height, box.left, box.top, box.right, box.bottom, 0.3);
        int y = box.top + 10;
        for (const SceneLegendItem& item : legend) {
            p.Box(box.left + 20, y + legendLinePx / 2 - 2, 8, item.color);
            p.Text(box.left + 38, y, ExpandSceneText(item.text), RGB(235, 235, 235), p.smallFont);
            y += legendLinePx;
        }
    }
    if (inPicture && !a.title.empty()) {
        const std::string text = ExpandSceneText(a.title);
        DarkenRect(p.width, p.height, 0, 0, p.width, kSceneTitleBandPx, 0.3);
        p.Text(20, (kSceneTitleBandPx - kSceneTitlePx) / 2 - 3, text, RGB(255, 255, 255), p.titleFont);
    }
    if (inPicture && !a.caption.empty()) {
        const std::wstring w = SceneWide(ExpandSceneText(a.caption));
        SelectObject(dc, p.captionFont);
        const int top = p.height - captionHeight - 24;
        DarkenRect(p.width, p.height, 0, top - 12, p.width, p.height);
        RECT r = {24, top, p.width - 24, top + captionHeight};
        SetTextColor(dc, RGB(255, 255, 255));
        SetBkMode(dc, TRANSPARENT);
        DrawTextW(dc, w.c_str(), -1, &r, DT_WORDBREAK | DT_NOPREFIX);
    }
    if (g_SceneProgressSeconds >= 0.0) {
        // Clips: a bar along the bottom edge, filled to the share of the planned length, and the
        // seconds at its right end.
        const double share = g_SceneProgressLength > 0.0 ? (std::min)(1.0, g_SceneProgressSeconds / g_SceneProgressLength) : 0.0;
        const int barTop = p.height - 8;
        DarkenRect(p.width, p.height, 0, barTop, p.width, p.height, 0.3);
        HBRUSH fill = CreateSolidBrush(RGB(255, 220, 60));
        const RECT done = {0, barTop + 2, static_cast<LONG>(share * p.width), p.height - 1};
        FillRect(dc, &done, fill);
        DeleteObject(fill);
        char text[48];
        std::snprintf(text, sizeof(text), "%.1f s / %.0f s", g_SceneProgressSeconds, g_SceneProgressLength);
        SelectObject(dc, p.smallFont);
        const std::wstring w = SceneWide(text);
        SIZE extent = {};
        GetTextExtentPoint32W(dc, w.c_str(), static_cast<int>(w.size()), &extent);
        const int captionTop = a.caption.empty() || !inPicture ? barTop : p.height - captionHeight - 36;
        p.Text(p.width - extent.cx - 16, captionTop - extent.cy - 8, text, RGB(255, 255, 255), p.smallFont);
    }
    canvas.End(bgra);
    DeleteObject(p.labelFont);
    DeleteObject(p.smallFont);
    DeleteObject(p.titleFont);
    DeleteObject(p.captionFont);
}

bool SceneAnnotationMargin() {
    return g_SceneAnnotations.margin;
}

// annotate margin = true: the frame with its markers and scale bar, a band above it with the
// title and a band below it with the legend (items side by side, wrapped into rows) and the
// caption. The picture grows by the bands; its width stays the frame's.
void ComposeMarginPicture(const std::vector<uint8_t>& frame, uint32_t width, uint32_t height, std::vector<uint8_t>& out,
                          uint32_t& outWidth, uint32_t& outHeight) {
    const SceneAnnotations& a = g_SceneAnnotations;
    std::vector<uint8_t> marked = frame;
    ComposeAnnotationsInto(marked.data(), width, height, true);
    std::vector<SceneLegendItem> legend = a.legend;
    legend.insert(legend.end(), g_SceneMarkerLegend.begin(), g_SceneMarkerLegend.end());

    HDC dc = CreateCompatibleDC(nullptr);
    HFONT titleFont = SceneFont(kSceneTitlePx, FW_BOLD);
    HFONT legendFont = SceneFont(kSceneLegendPx, FW_SEMIBOLD);
    HFONT captionFont = SceneFont(kSceneCaptionPx, FW_NORMAL);
    const int pad = 24;
    const int titleH = a.title.empty() ? 0 : kSceneTitleBandPx;
    // Legend items: a colour box and the text, laid out left to right and wrapped.
    struct Item {
        int x, y;
        std::string text;
        COLORREF color;
    };
    std::vector<Item> items;
    int legendH = 0;
    if (!legend.empty()) {
        SelectObject(dc, legendFont);
        int x = pad;
        int row = 0;
        for (const SceneLegendItem& item : legend) {
            const std::string text = ExpandSceneText(item.text);
            const std::wstring w = SceneWide(text);
            SIZE extent = {};
            GetTextExtentPoint32W(dc, w.c_str(), static_cast<int>(w.size()), &extent);
            const int itemW = 26 + extent.cx + 34;
            if (x > pad && x + itemW > static_cast<int>(width) - pad) {
                x = pad;
                ++row;
            }
            items.push_back({x, row * 34, text, item.color});
            x += itemW;
        }
        legendH = (row + 1) * 34 + 14;
    }
    int captionH = 0;
    std::wstring caption;
    if (!a.caption.empty()) {
        caption = SceneWide(ExpandSceneText(a.caption));
        RECT r = {pad, 0, static_cast<LONG>(width) - pad, 0};
        SelectObject(dc, captionFont);
        DrawTextW(dc, caption.c_str(), -1, &r, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
        captionH = r.bottom - r.top + 20;
    }
    const int bottomH = legendH + captionH + ((legendH + captionH) > 0 ? 12 : 0);
    outWidth = width;
    outHeight = height + titleH + bottomH;

    BITMAPINFO bmi = {};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = static_cast<LONG>(outWidth);
    bmi.bmiHeader.biHeight = -static_cast<LONG>(outHeight);
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP dib = CreateDIBSection(dc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    out.assign(static_cast<size_t>(outWidth) * outHeight * 4, 0);
    if (dib == nullptr) {
        out = marked;
        outWidth = width;
        outHeight = height;
    } else {
        HGDIOBJ oldBitmap = SelectObject(dc, dib);
        HGDIOBJ oldPen = SelectObject(dc, GetStockObject(BLACK_PEN));
        auto* px = static_cast<uint8_t*>(bits);
        for (size_t i = 0; i < out.size(); i += 4) {
            px[i + 0] = 30;
            px[i + 1] = 26;
            px[i + 2] = 24;
            px[i + 3] = 0xFF;
        }
        for (uint32_t y = 0; y < height; ++y) {
            std::memcpy(px + (static_cast<size_t>(y + titleH) * outWidth) * 4, marked.data() + static_cast<size_t>(y) * width * 4,
                        static_cast<size_t>(width) * 4);
        }
        ScenePainter p;
        p.dc = dc;
        p.width = static_cast<int>(outWidth);
        p.height = static_cast<int>(outHeight);
        if (titleH > 0) {
            p.Text(pad - 4, (kSceneTitleBandPx - kSceneTitlePx) / 2 - 3, ExpandSceneText(a.title), RGB(255, 255, 255), titleFont);
        }
        const int legendTop = titleH + static_cast<int>(height) + 14;
        for (const Item& item : items) {
            p.Box(item.x + 8, legendTop + item.y + 14, 8, item.color);
            p.Text(item.x + 26, legendTop + item.y, item.text, RGB(235, 235, 235), legendFont);
        }
        if (!caption.empty()) {
            const int top = legendTop + legendH;
            RECT r = {pad, top, static_cast<LONG>(outWidth) - pad, static_cast<LONG>(outHeight) - 8};
            SelectObject(dc, captionFont);
            SetTextColor(dc, RGB(235, 235, 235));
            SetBkMode(dc, TRANSPARENT);
            DrawTextW(dc, caption.c_str(), -1, &r, DT_WORDBREAK | DT_NOPREFIX);
        }
        GdiFlush();
        std::memcpy(out.data(), bits, out.size());
        for (size_t i = 3; i < out.size(); i += 4) {
            out[i] = 0xFF;
        }
        DeleteObject(SelectObject(dc, oldPen));
        SelectObject(dc, oldBitmap);
        DeleteObject(dib);
    }
    DeleteObject(titleFont);
    DeleteObject(legendFont);
    DeleteObject(captionFont);
    DeleteDC(dc);
}

// The annotated final picture and the stage overlays of a frame dissection (frame_dissect
// annotate, stage_overlays). Called once the stages are known.
void WriteDissectExtras(const std::vector<DissectStageRecord>& stages) {
    const uint32_t w = g_DissectWidth;
    const uint32_t h = g_DissectHeight;
    if (g_DissectPrevBgra.size() < static_cast<size_t>(w) * h * 4) {
        return;
    }
    IWICImagingFactory* factory = EnsureDissectWicFactory();
    if (g_DissectAnnotate) {
        std::vector<uint8_t> annotated(g_DissectPrevBgra.begin(), g_DissectPrevBgra.begin() + static_cast<size_t>(w) * h * 4);
        ComposeAnnotationsInto(annotated.data(), w, h);
        SaveBgraPngWicFast(factory, JoinPath(g_DissectBundleDir, "final_annotated.png"), w, h, annotated.data(), true);
    }
    if (!g_DissectStageOverlays) {
        return;
    }
    EnsureParentDirectories(JoinPath(g_DissectBundleDir, "overlays\\placeholder"));
    const uint32_t tw = g_DissectThumbW;
    const uint32_t th = g_DissectThumbH;
    std::vector<uint8_t> unionMask;
    std::vector<uint8_t> out;
    std::vector<uint8_t> scratch;
    for (const DissectStageRecord& st : stages) {
        unionMask.assign(static_cast<size_t>(tw) * th, 0);
        for (int d = st.firstDraw; d <= st.lastDraw; ++d) {
            const DissectDrawRecord& rec = g_DissectDraws[static_cast<size_t>(d - 1)];
            if (rec.changedPixels == 0) continue;
            uint32_t mw = 0, mh = 0;
            std::vector<uint8_t> mask;
            if (!LoadImageBgra(JoinPath(g_DissectBundleDir, rec.maskRel), mw, mh, mask) || mw != tw || mh != th) {
                continue;
            }
            for (size_t i = 0; i < unionMask.size(); ++i) {
                if (mask[i * 4 + 1] > 0) unionMask[i] = 1;
            }
        }
        out.assign(g_DissectPrevBgra.begin(), g_DissectPrevBgra.begin() + static_cast<size_t>(w) * h * 4);
        for (uint32_t y = 0; y < h; ++y) {
            const uint32_t my = (std::min)(th - 1, static_cast<uint32_t>(static_cast<uint64_t>(y) * th / h));
            for (uint32_t x = 0; x < w; ++x) {
                const uint32_t mx = (std::min)(tw - 1, static_cast<uint32_t>(static_cast<uint64_t>(x) * tw / w));
                const size_t mi = static_cast<size_t>(my) * tw + mx;
                uint8_t* px = &out[(static_cast<size_t>(y) * w + x) * 4];
                if (unionMask[mi] == 0) {
                    px[0] = static_cast<uint8_t>(px[0] * 0.22);
                    px[1] = static_cast<uint8_t>(px[1] * 0.22);
                    px[2] = static_cast<uint8_t>(px[2] * 0.22);
                    continue;
                }
                const bool edge = mx == 0 || my == 0 || mx + 1 == tw || my + 1 == th || unionMask[mi - 1] == 0 ||
                                  unionMask[mi + 1] == 0 || unionMask[mi - tw] == 0 || unionMask[mi + tw] == 0;
                if (edge) {
                    px[0] = 255;
                    px[1] = 220;
                    px[2] = 40;
                }
            }
        }
        SceneAnnotations saved = g_SceneAnnotations;
        g_SceneAnnotations = SceneAnnotations();
        char title[400];
        std::snprintf(title, sizeof(title), "%s  draws %d-%d  %s", st.id.c_str(), st.firstDraw, st.lastDraw,
                      st.label.c_str());
        g_SceneAnnotations.title = title;
        const bool overview = g_SceneView.overview;
        g_SceneView.overview = false;
        ComposeAnnotationsInto(out.data(), w, h);
        g_SceneView.overview = overview;
        g_SceneAnnotations = saved;
        char leaf[64];
        std::snprintf(leaf, sizeof(leaf), "overlays\\%s.jpg", st.id.c_str());
        SaveBgraJpegWicFast(factory, JoinPath(g_DissectBundleDir, leaf), w, h, out.data(), scratch, 85);
    }
}

// ---- Contact sheet of a clip ----

// Eight frames of the clip, evenly spaced from the first to the last, in a 4 x 2 grid with the
// time of each.
bool ComposeContactSheet(const std::string& path, const std::vector<std::vector<uint8_t>>& frames,
                         const std::vector<double>& times, uint32_t tw, uint32_t th) {
    if (frames.empty() || tw == 0 || th == 0) {
        return false;
    }
    const int columns = 4;
    const int rows = 2;
    const int gap = 4;
    const int width = columns * static_cast<int>(tw) + (columns - 1) * gap;
    const int height = rows * static_cast<int>(th) + (rows - 1) * gap;
    std::vector<uint8_t> out(static_cast<size_t>(width) * height * 4, 0);
    const int count = columns * rows;
    std::vector<double> shownTimes;
    for (int i = 0; i < count; ++i) {
        const size_t index = frames.size() == 1 ? 0 : static_cast<size_t>(i) * (frames.size() - 1) / (count - 1);
        const int x0 = (i % columns) * (static_cast<int>(tw) + gap);
        const int y0 = (i / columns) * (static_cast<int>(th) + gap);
        for (uint32_t y = 0; y < th; ++y) {
            std::memcpy(&out[(static_cast<size_t>(y0 + y) * width + x0) * 4], &frames[index][static_cast<size_t>(y) * tw * 4],
                        static_cast<size_t>(tw) * 4);
        }
        shownTimes.push_back(times[index]);
    }
    BITMAPINFO bmi = {};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = width;
    bmi.bmiHeader.biHeight = -height;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HDC dc = CreateCompatibleDC(nullptr);
    HBITMAP dib = CreateDIBSection(dc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (dib != nullptr) {
        HGDIOBJ oldBitmap = SelectObject(dc, dib);
        HGDIOBJ oldPen = SelectObject(dc, GetStockObject(BLACK_PEN));
        std::memcpy(bits, out.data(), out.size());
        ScenePainter painter;
        painter.dc = dc;
        painter.width = width;
        painter.height = height;
        HFONT font = SceneFont(18, FW_SEMIBOLD);
        for (int i = 0; i < count; ++i) {
            char label[32];
            std::snprintf(label, sizeof(label), "%d   t = %.1f s", i + 1, shownTimes[static_cast<size_t>(i)]);
            painter.Text((i % columns) * (static_cast<int>(tw) + gap) + 6, (i / columns) * (static_cast<int>(th) + gap) + 4,
                         label, RGB(255, 255, 255), font);
        }
        GdiFlush();
        std::memcpy(out.data(), bits, out.size());
        DeleteObject(SelectObject(dc, oldPen));
        SelectObject(dc, oldBitmap);
        DeleteObject(dib);
        DeleteObject(font);
    }
    DeleteDC(dc);
    for (size_t i = 3; i < out.size(); i += 4) {
        out[i] = 0xFF;
    }
    return SUCCEEDED(SaveBgraPngWic(path, static_cast<uint32_t>(width), static_cast<uint32_t>(height), out.data()));
}

// ---- Before/after pairs ----

// pair: `left` and `right` (paths as for screenshot) side by side at half size (with `middle`,
// three panels at a third), each under a band with `left_label` / `middle_label` /
// `right_label`; `title` in a band above, `legend = <color>: <text>` lines (repeatable) and
// `caption` in bands below. `zoom = x0, y0, x1, y1` (repeatable; pixels of the source pictures)
// frames that region in every panel with its number and adds a row under the panels with the
// region of each panel magnified to the panel's width, under a band with the number, the
// magnification and `zoom_label`; `zoom_<panel>` gives one panel another region for the first
// row (the same object at another place of the screen). `difference = <gain>` adds a third panel
// with the difference of the two pictures times the gain (`difference_label`). No text covers a
// panel.
void RunPairStep(const ProbeStep& step) {
    if (ToLower(StepValue(step, "fit")) == "height") {
        RunPairFitStep(step);
        return;
    }
    struct Panel {
        std::string name;
        uint32_t sw = 0, sh = 0;
        std::vector<uint8_t> src;
        int x = 0;
    };
    std::vector<Panel> panels;
    bool loaded = true;
    for (const char* name : {"left", "middle", "right"}) {
        const std::string spec = StepValue(step, name);
        if (spec.empty()) continue;
        Panel p;
        p.name = name;
        loaded = loaded && LoadImageBgra(ResolveOutputPath(spec), p.sw, p.sh, p.src);
        panels.push_back(std::move(p));
    }
    // difference = <gain>: a third panel, the difference of right and left per pixel and colour
    // channel times the gain (pictures of one size).
    const double gain = std::atof(StepValue(step, "difference", "0").c_str());
    if (loaded && gain > 0.0 && panels.size() == 2 && panels[0].sw == panels[1].sw && panels[0].sh == panels[1].sh) {
        Panel d;
        d.name = "difference";
        d.sw = panels[0].sw;
        d.sh = panels[0].sh;
        d.src.resize(panels[0].src.size());
        for (size_t i = 0; i < d.src.size(); ++i) {
            if (i % 4 == 3) {
                d.src[i] = 0xFF;
                continue;
            }
            const double v = std::fabs(static_cast<double>(panels[1].src[i]) - panels[0].src[i]) * gain;
            d.src[i] = static_cast<uint8_t>((std::min)(255.0, v));
        }
        panels.push_back(std::move(d));
    }
    const std::string outPath = ResolveOutputPath(StepValue(step, "path", "pair.png"));
    bool ok = false;
    int zoomRows = 0;
    if (loaded && panels.size() >= 2) {
        const uint32_t count = static_cast<uint32_t>(panels.size());
        uint32_t maxW = 0, maxH = 0;
        for (const Panel& p : panels) {
            maxW = (std::max)(maxW, p.sw);
            maxH = (std::max)(maxH, p.sh);
        }
        const int panelW = static_cast<int>(maxW / count);
        const int panelH = static_cast<int>(maxH / count);
        const int gap = 6;
        const int width = panelW * static_cast<int>(count) + gap * (static_cast<int>(count) - 1);
        for (uint32_t i = 0; i < count; ++i) panels[i].x = static_cast<int>(i) * (panelW + gap);

        // The zoom rows: per row the region of every panel.
        struct ZoomRow {
            std::vector<std::array<int, 4>> regions;  // per panel, in source pixels
            int height = 0;
            double magnification = 0.0;
        };
        std::vector<ZoomRow> rows;
        const std::vector<std::string> zooms = StepValues(step, "zoom");
        for (size_t z = 0; z < zooms.size(); ++z) {
            ZoomRow row;
            bool valid = true;
            for (const Panel& p : panels) {
                std::string spec = zooms[z];
                const std::string own = StepValue(step, ("zoom_" + p.name).c_str());
                if (z == 0 && !own.empty()) spec = own;
                int r[4] = {};
                if (!ParsePictureRect(spec, p.sw, p.sh, r)) {
                    valid = false;
                    break;
                }
                row.regions.push_back({r[0], r[1], r[2], r[3]});
            }
            if (!valid) continue;
            const std::array<int, 4>& first = row.regions[0];
            const int cw = first[2] - first[0];
            const int ch = first[3] - first[1];
            row.height = static_cast<int>(std::lround(static_cast<double>(panelW) * ch / cw));
            // Against the panels above, which show the whole picture at the panel's width.
            row.magnification = static_cast<double>(panels[0].sw) / cw;
            rows.push_back(row);
        }
        zoomRows = static_cast<int>(rows.size());

        const std::string title = StepValue(step, "title");
        const std::string caption = StepValue(step, "caption");
        const std::string zoomLabel = StepValue(step, "zoom_label");
        std::vector<SceneLegendItem> legend;
        for (const std::string& entry : StepValues(step, "legend")) {
            const size_t colon = entry.find(':');
            if (colon == std::string::npos) continue;
            legend.push_back({ParseSceneColor(entry.substr(0, colon), RGB(255, 255, 255)), Trim(entry.substr(colon + 1))});
        }
        HFONT titleFont = SceneFont(kSceneTitlePx, FW_BOLD);
        HFONT labelFont = SceneFont(kSceneLabelPx + 2, FW_BOLD);
        HFONT bandFont = SceneFont(kSceneLegendPx, FW_SEMIBOLD);
        HFONT captionFont = SceneFont(kSceneCaptionPx - 2, FW_NORMAL);
        HDC measureDc = CreateCompatibleDC(nullptr);
        const auto textHeight = [&](const std::string& text, HFONT font, int textWidth) {
            if (text.empty()) return 0;
            SelectObject(measureDc, font);
            const std::wstring w = SceneWide(text);
            RECT r = {0, 0, textWidth, 0};
            DrawTextW(measureDc, w.c_str(), -1, &r, DT_WORDBREAK | DT_NOPREFIX | DT_CALCRECT);
            return static_cast<int>(r.bottom);
        };
        // Legend items left to right, wrapped into rows.
        struct LegendPlace {
            int x, row;
        };
        std::vector<LegendPlace> legendPlaces;
        int legendRows = 0;
        {
            SelectObject(measureDc, bandFont);
            int x = 16;
            for (const SceneLegendItem& item : legend) {
                const std::wstring w = SceneWide(item.text);
                SIZE extent = {};
                GetTextExtentPoint32W(measureDc, w.c_str(), static_cast<int>(w.size()), &extent);
                const int itemW = 26 + extent.cx + 34;
                if (x > 16 && x + itemW > width - 16) {
                    x = 16;
                    ++legendRows;
                }
                legendPlaces.push_back({x, legendRows});
                x += itemW;
            }
            if (!legend.empty()) ++legendRows;
        }
        const int titleH = title.empty() ? 0 : kSceneTitleBandPx;
        const int labelH = 44;
        const int panelTop = titleH + labelH;
        const int zoomBandH = 38;
        int y = panelTop + panelH;
        std::vector<int> rowTops;
        for (const ZoomRow& row : rows) {
            rowTops.push_back(y + gap + zoomBandH);
            y += gap + zoomBandH + row.height;
        }
        const int legendTop = y + (legendRows > 0 ? 12 : 0);
        const int legendH = legendRows * 34;
        const int captionTop = legendTop + legendH + (caption.empty() ? 0 : 10);
        const int captionH = textHeight(caption, captionFont, width - 32);
        const int height = captionTop + captionH + (caption.empty() && legendRows == 0 ? 0 : 14);
        DeleteDC(measureDc);

        std::vector<uint8_t> out(static_cast<size_t>(width) * height * 4, 0);
        for (size_t i = 0; i < out.size(); i += 4) {
            out[i] = 30;
            out[i + 1] = 26;
            out[i + 2] = 24;
            out[i + 3] = 0xFF;
        }
        const auto blit = [&](const std::vector<uint8_t>& src, int sw, const int* crop, int dx, int dy, int dw, int dh) {
            const int cw = crop[2] - crop[0], ch = crop[3] - crop[1];
            std::vector<uint8_t> part(static_cast<size_t>(cw) * ch * 4);
            for (int r = 0; r < ch; ++r) {
                std::memcpy(&part[static_cast<size_t>(r) * cw * 4], &src[(static_cast<size_t>(r + crop[1]) * sw + crop[0]) * 4],
                            static_cast<size_t>(cw) * 4);
            }
            std::vector<uint8_t> scaled(static_cast<size_t>(dw) * dh * 4);
            DownscaleBgraBilinear(part.data(), static_cast<uint32_t>(cw), static_cast<uint32_t>(ch), scaled.data(),
                                  static_cast<uint32_t>(dw), static_cast<uint32_t>(dh));
            for (int r = 0; r < dh && dy + r < height; ++r) {
                std::memcpy(&out[(static_cast<size_t>(dy + r) * width + dx) * 4], &scaled[static_cast<size_t>(r) * dw * 4],
                            static_cast<size_t>(dw) * 4);
            }
        };
        for (size_t i = 0; i < panels.size(); ++i) {
            const Panel& p = panels[i];
            const int whole[4] = {0, 0, static_cast<int>(p.sw), static_cast<int>(p.sh)};
            blit(p.src, static_cast<int>(p.sw), whole, p.x, panelTop, panelW, panelH);
            for (size_t r = 0; r < rows.size(); ++r) {
                blit(p.src, static_cast<int>(p.sw), rows[r].regions[i].data(), p.x, rowTops[r], panelW, rows[r].height);
            }
        }

        SceneCanvas canvas;
        if (canvas.Begin(out.data(), width, height, 3)) {
            HDC dc = canvas.dc;
            ScenePainter painter;
            painter.dc = dc;
            painter.width = width;
            painter.height = height;
            const auto wrapped = [&](const std::string& text, HFONT font, RECT r, COLORREF color, UINT format) {
                SelectObject(dc, font);
                SetTextColor(dc, color);
                const std::wstring w = SceneWide(text);
                DrawTextW(dc, w.c_str(), -1, &r, format | DT_NOPREFIX);
            };
            if (!title.empty()) {
                wrapped(title, titleFont, RECT{16, 0, width - 16, titleH}, RGB(245, 245, 245), DT_SINGLELINE | DT_VCENTER);
            }
            const COLORREF labelColors[3] = {RGB(255, 200, 90), RGB(120, 200, 255), RGB(110, 230, 140)};
            const COLORREF zoomColor = RGB(255, 220, 60);
            for (size_t i = 0; i < panels.size(); ++i) {
                const Panel& p = panels[i];
                const int slot = p.name == "left" ? 0 : p.name == "right" ? 2 : 1;
                char differenceLabel[48];
                std::snprintf(differenceLabel, sizeof(differenceLabel), "difference x%g", gain);
                const std::string fallback = p.name == "left"         ? "before"
                                             : p.name == "right"      ? "after"
                                             : p.name == "difference" ? differenceLabel
                                                                      : "";
                wrapped(StepValue(step, (p.name + "_label").c_str(), fallback), labelFont,
                        RECT{p.x + 12, titleH, p.x + panelW - 8, panelTop}, labelColors[slot],
                        DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
                // The zoom regions framed in the panel, numbered when there are several rows.
                const double s = static_cast<double>(panelW) / p.sw;
                for (size_t r = 0; r < rows.size(); ++r) {
                    const std::array<int, 4>& g = rows[r].regions[i];
                    const int x0 = p.x + static_cast<int>(g[0] * s), y0 = panelTop + static_cast<int>(g[1] * s);
                    const int x1 = p.x + static_cast<int>(g[2] * s), y1 = panelTop + static_cast<int>(g[3] * s);
                    painter.Rect(x0, y0, x1, y1, zoomColor, 2);
                    if (rows.size() > 1) {
                        painter.Text(x0 + 4, y0 + 2, std::to_string(r + 1), zoomColor, bandFont);
                    }
                }
            }
            for (size_t r = 0; r < rows.size(); ++r) {
                char text[300];
                std::snprintf(text, sizeof(text), "%s%smagnified %.1fx%s%s", rows.size() > 1 ? std::to_string(r + 1).c_str() : "",
                              rows.size() > 1 ? ": " : "", rows[r].magnification, zoomLabel.empty() ? "" : ": ",
                              zoomLabel.c_str());
                const int bandTop = rowTops[r] - zoomBandH;
                painter.Box(20, bandTop + zoomBandH / 2, 8, zoomColor);
                wrapped(text, bandFont, RECT{38, bandTop, width - 16, rowTops[r]}, RGB(235, 235, 235),
                        DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
                for (const Panel& p : panels) {
                    painter.Rect(p.x + 1, rowTops[r] + 1, p.x + panelW - 1, rowTops[r] + rows[r].height - 1, zoomColor, 2);
                }
            }
            for (size_t i = 0; i < legend.size(); ++i) {
                const int ly = legendTop + legendPlaces[i].row * 34;
                painter.Box(legendPlaces[i].x + 8, ly + 16, 8, legend[i].color);
                wrapped(legend[i].text, bandFont, RECT{legendPlaces[i].x + 26, ly, width - 8, ly + 32}, RGB(235, 235, 235),
                        DT_SINGLELINE | DT_VCENTER);
            }
            if (!caption.empty()) {
                wrapped(caption, captionFont, RECT{16, captionTop, width - 16, captionTop + captionH + 4}, RGB(235, 235, 235),
                        DT_WORDBREAK);
            }
            canvas.End(out.data());
        }
        for (HFONT f : {titleFont, labelFont, bandFont, captionFont}) DeleteObject(f);
        ok = SUCCEEDED(SaveBgraPngWic(outPath, static_cast<uint32_t>(width), static_cast<uint32_t>(height), out.data()));
    }
    WriteLogLine("\"event\":\"pair\",\"step\":" + std::to_string(step.order) + ",\"path\":\"" + JsonEscape(outPath) +
                 "\",\"ok\":" + (ok ? "true" : "false") + ",\"loaded\":" + (loaded ? "true" : "false") +
                 ",\"zoom_rows\":" + std::to_string(zoomRows));
}

}  // namespace probe
