// scenario.cpp -- Scenario model and INI parser.

#include "probe_internal.h"

namespace probe {

// ---------------------------------------------------------------------------
// Scenario model & INI parser
// ---------------------------------------------------------------------------

namespace {

bool ParseBool(const std::string& val, bool fallback = false) {
    const std::string v = ToLower(Trim(val));
    if (v == "1" || v == "true" || v == "yes" || v == "on") {
        return true;
    }
    if (v == "0" || v == "false" || v == "no" || v == "off") {
        return false;
    }
    return fallback;
}

int ParseMouseButtonName(const std::string& val) {
    const std::string v = ToLower(Trim(val));
    if (v == "right" || v == "rmb" || v == "button1" || v == "1") {
        return 1;
    }
    if (v == "middle" || v == "mmb" || v == "button2" || v == "2") {
        return 2;
    }
    return 0;  // left / lmb / button0 / 0
}

bool ParseCoordPair(const std::string& raw, double& outX, double& outY, bool& outHasDecimal) {
    const size_t comma = raw.find(',');
    if (comma == std::string::npos) {
        return false;
    }
    const std::string sx = Trim(raw.substr(0, comma));
    const std::string sy = Trim(raw.substr(comma + 1));
    if (sx.empty() || sy.empty()) {
        return false;
    }
    char* ex = nullptr;
    char* ey = nullptr;
    const double vx = std::strtod(sx.c_str(), &ex);
    const double vy = std::strtod(sy.c_str(), &ey);
    if (ex == sx.c_str() || ey == sy.c_str()) {
        return false;
    }
    outHasDecimal = (sx.find('.') != std::string::npos) || (sy.find('.') != std::string::npos);
    outX = vx;
    outY = vy;
    return true;
}

int ParseSingleVirtualKey(const std::string& rawTok) {
    const std::string tok = ToLower(Trim(rawTok));
    if (tok.empty()) {
        return 0;
    }
    if (tok.size() == 1) {
        const unsigned char ch = static_cast<unsigned char>(tok[0]);
        if (ch >= 'a' && ch <= 'z') {
            return 'A' + (ch - 'a');
        }
        if (ch >= '0' && ch <= '9') {
            return ch;
        }
    }
    if (tok == "space" || tok == "spacebar") return VK_SPACE;
    if (tok == "tab") return VK_TAB;
    if (tok == "enter" || tok == "return") return VK_RETURN;
    if (tok == "esc" || tok == "escape") return VK_ESCAPE;
    if (tok == "back" || tok == "backspace") return VK_BACK;
    if (tok == "shift") return VK_SHIFT;
    if (tok == "lshift") return VK_LSHIFT;
    if (tok == "rshift") return VK_RSHIFT;
    if (tok == "ctrl" || tok == "control") return VK_CONTROL;
    if (tok == "lctrl" || tok == "lcontrol") return VK_LCONTROL;
    if (tok == "rctrl" || tok == "rcontrol") return VK_RCONTROL;
    if (tok == "alt" || tok == "menu") return VK_MENU;
    if (tok == "lalt") return VK_LMENU;
    if (tok == "ralt") return VK_RMENU;
    if (tok == "up") return VK_UP;
    if (tok == "down") return VK_DOWN;
    if (tok == "left") return VK_LEFT;
    if (tok == "right") return VK_RIGHT;
    if (tok == "home") return VK_HOME;
    if (tok == "end") return VK_END;
    if (tok == "pageup" || tok == "pgup" || tok == "prior") return VK_PRIOR;
    if (tok == "pagedown" || tok == "pgdn" || tok == "next") return VK_NEXT;
    if (tok == "insert" || tok == "ins") return VK_INSERT;
    if (tok == "delete" || tok == "del") return VK_DELETE;
    if (tok == "pause") return VK_PAUSE;
    if (tok == "printscreen" || tok == "snapshot" || tok == "prtsc") return VK_SNAPSHOT;
    if (tok == "apostrophe" || tok == "quote") return VK_OEM_7;
    if (tok[0] == 'f' && tok.size() <= 3) {
        const int fnum = std::atoi(tok.c_str() + 1);
        if (fnum >= 1 && fnum <= 12) {
            return VK_F1 + (fnum - 1);
        }
    }
    if (tok.rfind("vk_", 0) == 0) {
        const long v = std::strtol(tok.c_str() + 3, nullptr, 0);
        if (v > 0 && v < 256) return static_cast<int>(v);
    }
    if (tok.rfind("0x", 0) == 0 || std::isdigit(static_cast<unsigned char>(tok[0]))) {
        char* end = nullptr;
        const long v = std::strtol(tok.c_str(), &end, 0);
        if (end != tok.c_str() && *end == '\0' && v > 0 && v < 256) {
            return static_cast<int>(v);
        }
    }
    return 0;
}

std::vector<KeyCombo> ParseKeySpecList(const std::string& raw) {
    std::vector<KeyCombo> result;
    size_t start = 0;
    while (start <= raw.size()) {
        size_t comma = raw.find(',', start);
        if (comma == std::string::npos) {
            comma = raw.size();
        }
        std::string item = Trim(raw.substr(start, comma - start));
        if (!item.empty()) {
            KeyCombo combo;
            size_t pstart = 0;
            while (pstart <= item.size()) {
                size_t plus = item.find('+', pstart);
                if (plus == std::string::npos) {
                    plus = item.size();
                }
                const std::string part = ToLower(Trim(item.substr(pstart, plus - pstart)));
                if (plus < item.size()) {
                    if (part == "shift") combo.modifiers |= 1;
                    else if (part == "ctrl" || part == "control") combo.modifiers |= 2;
                    else if (part == "alt" || part == "menu") combo.modifiers |= 4;
                } else {
                    combo.vk = ParseSingleVirtualKey(part);
                }
                pstart = plus + 1;
            }
            if (combo.vk != 0) {
                result.push_back(combo);
            }
        }
        start = comma + 1;
    }
    return result;
}

bool ParseStepIndex(const std::string& sectionLower, int& outIdx) {
    if (sectionLower.rfind("step_", 0) != 0) {
        return false;
    }
    const char* p = sectionLower.c_str() + 5;
    if (*p == '\0') {
        return false;
    }
    char* end = nullptr;
    long v = std::strtol(p, &end, 10);
    if (end == p || *end != '\0' || v < 0) {
        return false;
    }
    outIdx = static_cast<int>(v);
    return true;
}

bool IsInputAction(StepAction act) {
    switch (act) {
    case StepAction::KeyDown:
    case StepAction::KeyUp:
    case StepAction::KeyTap:
    case StepAction::MouseDown:
    case StepAction::MouseUp:
    case StepAction::MouseClick:
    case StepAction::MouseMove:
    case StepAction::MouseWheel:
    case StepAction::DumpControls:
    case StepAction::WaitControl:
    case StepAction::TypeText:
        return true;
    default:
        return false;
    }
}

// One [probe] setting; also used for the FL_PROBE_SET overrides.
void ApplyProbeSetting(ProbeConfig& cfg, const std::string& key, const std::string& val) {
    if (key == "max_seconds") {
        cfg.maxSeconds = std::atof(val.c_str());
    } else if (key == "virtual_input") {
        cfg.virtualInput = ParseBool(val, true);
        cfg.virtualInputExplicit = true;
    } else if (key == "video_width") {
        const int w = std::atoi(val.c_str());
        if (w >= 64) cfg.videoWidth = static_cast<uint32_t>(w);
    } else if (key == "video_height") {
        const int h = std::atoi(val.c_str());
        if (h >= 64) cfg.videoHeight = static_cast<uint32_t>(h);
    } else if (key == "video_fps") {
        const int fps = std::atoi(val.c_str());
        if (fps >= 1 && fps <= 120) cfg.videoFps = static_cast<uint32_t>(fps);
    } else if (key == "video_bitrate") {
        const int br = std::atoi(val.c_str());
        if (br >= 100000) cfg.videoBitrate = static_cast<uint32_t>(br);
    } else if (key == "trace_positions") {
        cfg.tracePositionsSec = std::atof(val.c_str());
    } else if (key == "virtual_clock") {
        const double fps = std::atof(val.c_str());
        cfg.virtualClockFps = (fps >= 1.0 && fps <= 1000.0) ? fps : 0.0;
    } else if (key == "virtual_clock_pace") {
        cfg.virtualClockPaced = ToLower(val) != "none";
    } else if (key == "render_device") {
        cfg.forceNullDevice = ToLower(val) == "null";
    } else if (key == "control_lookup") {
        cfg.controlLookupFast = ToLower(val) != "full";
    } else if (key == "on_failure") {
        cfg.quitOnFailure = ToLower(val) != "continue";
    } else if (key == "stop_event") {
        cfg.stopEvent = val;
    } else if (key == "seed") {
        cfg.seedExplicit = true;
        if (ToLower(val) == "off") {
            cfg.seedFixed = false;
        } else {
            cfg.seedFixed = true;
            cfg.seed = static_cast<unsigned int>(std::strtoul(val.c_str(), nullptr, 0));
        }
    } else if (key == "trace") {
        cfg.trace = ParseBool(val, false);
    } else if (key == "local_packet_trace") {
        cfg.localPacketTrace = ParseBool(val, false);
    } else if (key == "local_packet_events") {
        cfg.localPacketEvents = SplitCommaList(ToLower(val));
    } else if (key == "audio_focus_test") {
        cfg.audioFocusTest = ParseBool(val, false);
    } else if (key == "lane_trace") {
        cfg.laneTrace = ParseBool(val, false);
    } else if (key == "channel_trace") {
        cfg.channelTrace = ParseBool(val, false);
    } else if (key == "joint_dump") {
        cfg.jointDump = ParseBool(val, false);
    } else if (key == "trace_interval") {
        const double sec = std::atof(val.c_str());
        if (sec > 0.0) cfg.traceInterval = sec;
    } else if (key == "trace_radius") {
        cfg.traceRadius = std::atof(val.c_str());
    } else if (key == "fault_log") {
        cfg.faultLog = ParseBool(val, false);
    } else if (key == "heap_check") {
        const int frames = std::atoi(val.c_str());
        cfg.heapCheckFrames = frames > 0 ? frames : 0;
    } else if (key == "input_isolation") {
        cfg.inputIsolation = ParseBool(val, true);
    } else if (key == "quit_grace") {
        const double sec = std::atof(val.c_str());
        if (sec >= 1.0) cfg.quitGraceSec = sec;
    } else if (key == "skip_animations") {
        cfg.skipAllAnimations = ToLower(val) == "all";
        cfg.skipAnimations = cfg.skipAllAnimations || ParseBool(val, false);
    } else if (key == "run_permission_wait") {
        cfg.runPermissionWait = ParseBool(val, true);
    } else if (key == "server_busy_ms") {
        cfg.serverBusyMs = std::atof(val.c_str());
    } else if (key == "missile_test") {
        const int launches = std::atoi(val.c_str());
        cfg.missileTestLaunches = launches > 0 ? launches : 0;
    } else if (key == "missile_trace") {
        cfg.missileTrace = ParseBool(val, false);
    } else if (key == "missile_test_range") {
        cfg.missileTestRange = std::atof(val.c_str());
    } else if (key == "missile_test_angle") {
        cfg.missileTestAngle = std::atof(val.c_str());
    } else if (key == "missile_test_target_speed") {
        cfg.missileTestTargetSpeed = std::atof(val.c_str());
    } else if (key == "light_count") {
        cfg.lightCount = ToLower(val) == "true";
    } else if (key == "missile_test_max_turn") {
        cfg.missileTestMaxTurn = std::atof(val.c_str());
    } else if (key == "missile_test_interval") {
        cfg.missileTestInterval = std::atof(val.c_str());
    } else if (key == "missile_test_delay") {
        cfg.missileTestDelay = std::atof(val.c_str());
    } else if (key == "missile_test_object") {
        cfg.missileTestObject = val;
    } else if (key == "missile_test_loadout") {
        cfg.missileTestLoadout = val;
    } else if (key == "missile_test_hardpoint") {
        cfg.missileTestHardpoint = val;
    } else if (key == "missile_test_launcher") {
        cfg.missileTestLauncher = val;
    } else if (key == "missile_test_ammo") {
        cfg.missileTestAmmo = val;
    } else if (key == "missile_test_ammo_count") {
        cfg.missileTestAmmoCount = std::atoi(val.c_str());
    } else if (key == "random_population") {
        cfg.randomPopulationOff = !ParseBool(val, true);
    } else if (key == "player_invulnerable") {
        cfg.playerInvulnerable = ParseBool(val, false);
    } else if (key == "log_throttle") {
        cfg.logThrottle = ParseBool(val, false);
    } else if (key == "log_window") {
        cfg.logWindow = ParseBool(val, false);
    } else if (key == "ship_position_log") {
        const int ms = std::atoi(val.c_str());
        cfg.shipPositionLogMs = ms > 0 ? ms : 0;
    } else if (key == "rc_trace") {
        cfg.rcTrace = ParseBool(val, false);
    } else if (key == "server_objects") {
        cfg.serverObjects = ParseBool(val, false);
    } else if (key == "hold_updates") {
        const double seconds = std::atof(val.c_str());
        cfg.holdUpdatesSeconds = seconds > 0.0 ? seconds : 0.0;
    } else if (key == "hold_player_stats") {
        cfg.holdPlayerStats = ParseBool(val);
    } else if (key == "receive_delay_ms") {
        const int ms = std::atoi(val.c_str());
        cfg.receiveDelayMs = ms > 0 ? ms : 0;
    } else if (key == "server_window_capture") {
        const double seconds = std::atof(val.c_str());
        cfg.serverWindowCaptureSeconds = seconds > 0.0 ? seconds : 0.0;
    } else if (key == "log_hover") {
        cfg.logHover = ParseBool(val, false);
    } else if (key == "log_present") {
        cfg.logPresent = ParseBool(val, false);
    } else if (key == "mp_connect_loopback") {
        cfg.mpConnectLoopback = ParseBool(val, false);
    } else if (key == "solar_spawn") {
        cfg.solarSpawn = ParseBool(val, false);
    } else if (key == "projectile_count") {
        cfg.projectileCount = ParseBool(val, false);
    } else if (key == "solar_spawn_arch") {
        cfg.solarSpawnArch = val;
    } else if (key == "solar_spawn_loadout") {
        cfg.solarSpawnLoadout = val;
    } else if (key == "solar_spawn_nickname") {
        cfg.solarSpawnNickname = val;
    } else if (key == "solar_spawn_faction") {
        cfg.solarSpawnFaction = val;
    } else if (key == "solar_spawn_hitpts") {
        cfg.solarSpawnHitPts = std::atoi(val.c_str());
    } else if (key == "solar_spawn_distance") {
        cfg.solarSpawnDistance = std::atof(val.c_str());
    } else if (key == "solar_spawn_side") {
        cfg.solarSpawnSide = std::atof(val.c_str());
    } else if (key == "solar_spawn_speed") {
        cfg.solarSpawnSpeed = std::atof(val.c_str());
    } else if (key == "solar_spawn_wait") {
        cfg.solarSpawnWait = std::atof(val.c_str());
    } else if (key == "solar_spawn_seconds") {
        cfg.solarSpawnSeconds = std::atof(val.c_str());
    } else if (key == "solar_spawn_attitude") {
        cfg.solarSpawnAttitude = std::atof(val.c_str());
    } else if (key == "solar_watch") {
        cfg.solarWatchSeconds = std::atof(val.c_str());
    } else if (key == "solar_spawn_at") {
        cfg.solarSpawnAtSet = std::sscanf(val.c_str(), " %f , %f , %f", &cfg.solarSpawnAt[0], &cfg.solarSpawnAt[1],
                                          &cfg.solarSpawnAt[2]) == 3;
    } else if (key == "group_feeling") {
        std::vector<std::string> parts;
        size_t start = 0;
        while (start <= val.size()) {
            const size_t comma = val.find(',', start);
            const size_t end = comma == std::string::npos ? val.size() : comma;
            parts.push_back(Trim(val.substr(start, end - start)));
            start = end + 1;
        }
        if (parts.size() == 3) {
            cfg.groupFeelings.push_back({parts[0], parts[1], parts[2]});
        }
    } else if (key == "watch_object") {
        const size_t comma = val.find(',');
        if (comma != std::string::npos) {
            cfg.watchObjects.push_back({Trim(val.substr(0, comma)), Trim(val.substr(comma + 1))});
        }
    } else if (key == "destroy_solar") {
        char system[64] = {};
        char solar[64] = {};
        char when[16] = {};
        ProbeConfig::DestroySolar spec;
        if (std::sscanf(val.c_str(), " %63[^, ] , %63[^, ] , %15[^, ] , %lf", system, solar, when, &spec.seconds) >= 3) {
            spec.system = system;
            spec.solar = solar;
            spec.when = ToLower(when);
            cfg.destroySolars.push_back(spec);
        }
    } else if (key == "destroy_group") {
        char system[64] = {};
        char solar[64] = {};
        char when[16] = {};
        ProbeConfig::DestroyGroup spec;
        if (std::sscanf(val.c_str(), " %63[^, ] , %63[^, ] , %d , %15[^, ] , %lf", system, solar, &spec.number, when,
                        &spec.at.seconds) >= 4) {
            spec.at.system = system;
            spec.at.solar = solar;
            spec.at.when = ToLower(when);
            cfg.destroyGroups.push_back(spec);
        }
    } else if (key == "dynamic_solar") {
        char system[64] = {};
        char nickname[64] = {};
        char archetype[64] = {};
        ProbeConfig::DynamicSolar spec;
        if (std::sscanf(val.c_str(), " %63[^, ] , %63[^, ] , %63[^, ] , %d , %f , %f , %f", system, nickname, archetype,
                        &spec.hitPts, &spec.pos[0], &spec.pos[1], &spec.pos[2]) == 7) {
            spec.system = system;
            spec.nickname = nickname;
            spec.archetype = archetype;
            cfg.dynamicSolars.push_back(spec);
        }
    } else if (key == "read_value") {
        std::vector<std::string> parts;
        size_t start = 0;
        while (start <= val.size()) {
            const size_t comma = val.find(',', start);
            const size_t end = comma == std::string::npos ? val.size() : comma;
            parts.push_back(Trim(val.substr(start, end - start)));
            start = end + 1;
        }
        if (parts.size() >= 3 && !parts[0].empty() && !parts[1].empty() && !parts[2].empty()) {
            ProbeConfig::ReadValue spec;
            spec.label = parts[0];
            spec.module = ToLower(parts[1]);
            spec.symbol = parts[2];
            spec.type = parts.size() >= 4 && !parts[3].empty() ? ToLower(parts[3]) : "float";
            cfg.readValues.push_back(spec);
        }
    } else if (key == "title") {
        cfg.title = val;
    } else if (key == "purpose") {
        cfg.purposeLines.push_back(val);
    } else if (key == "overlay") {
        cfg.overlay = ParseBool(val, true);
    } else if (key == "overlay_in_capture") {
        cfg.overlayInCapture = ParseBool(val, false);
    } else if (key == "overlay_position") {
        cfg.overlayPosition = ToLower(val);
    } else if (key == "overlay_server_events") {
        cfg.overlayServerEvents.clear();
        size_t start = 0;
        while (start <= val.size()) {
            const size_t comma = val.find(',', start);
            const size_t end = comma == std::string::npos ? val.size() : comma;
            const std::string name = Trim(val.substr(start, end - start));
            if (!name.empty()) {
                cfg.overlayServerEvents.push_back(name);
            }
            start = end + 1;
        }
    } else if (key == "trace_npc_comm" && ToLower(val) == "pdb") {
        cfg.npcCommOffsetsFromPdb = true;
    } else if (key == "trace_npc_comm") {
        const size_t comma = val.find(',');
        if (comma != std::string::npos) {
            cfg.npcCommMutedOffset = static_cast<uint32_t>(
                std::strtoul(Trim(val.substr(0, comma)).c_str(), nullptr, 0));
            cfg.npcCommLinesOffset = static_cast<uint32_t>(
                std::strtoul(Trim(val.substr(comma + 1)).c_str(), nullptr, 0));
        }
    }
}

}  // namespace

std::string Trim(const std::string& s) {
    size_t start = 0;
    while (start < s.size() &&
           (s[start] == ' ' || s[start] == '\t' || s[start] == '\r' || s[start] == '\n')) {
        ++start;
    }
    size_t end = s.size();
    while (end > start &&
           (s[end - 1] == ' ' || s[end - 1] == '\t' || s[end - 1] == '\r' || s[end - 1] == '\n')) {
        --end;
    }
    return s.substr(start, end - start);
}

std::string ToLower(std::string s) {
    for (char& c : s) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

std::string StripInlineComment(const std::string& s) {
    const size_t pos = s.find(';');
    if (pos == std::string::npos) {
        return s;
    }
    return s.substr(0, pos);
}

// The path without the extension of its file name; a dot in a folder name is not an extension.
std::string PathWithoutExtension(const std::string& path) {
    const size_t dot = path.find_last_of('.');
    const size_t slash = path.find_last_of("\\/");
    if (dot == std::string::npos || (slash != std::string::npos && dot < slash)) {
        return path;
    }
    return path.substr(0, dot);
}

bool IsAbsolutePath(const std::string& p) {
    if (p.size() >= 2 && std::isalpha(static_cast<unsigned char>(p[0])) && p[1] == ':') {
        return true;
    }
    if (p.size() >= 2 && ((p[0] == '\\' && p[1] == '\\') || (p[0] == '/' && p[1] == '/'))) {
        return true;
    }
    return !p.empty() && (p[0] == '\\' || p[0] == '/');
}

std::string GetExeDir() {
    char buf[MAX_PATH] = {};
    DWORD len = GetModuleFileNameA(nullptr, buf, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) {
        return ".";
    }
    std::string full(buf, len);
    const size_t slash = full.find_last_of("\\/");
    return (slash == std::string::npos) ? "." : full.substr(0, slash);
}

std::string GetEnvString(const char* name) {
    DWORD needed = GetEnvironmentVariableA(name, nullptr, 0);
    if (needed == 0) {
        return "";
    }
    std::string out(needed, '\0');
    DWORD written = GetEnvironmentVariableA(name, &out[0], needed);
    if (written == 0) {
        return "";
    }
    if (!out.empty() && out.back() == '\0') {
        out.pop_back();
    }
    out.resize(written);
    return out;
}

std::string JoinPath(const std::string& dir, const std::string& leaf) {
    if (dir.empty()) {
        return leaf;
    }
    if (dir.back() == '\\' || dir.back() == '/') {
        return dir + leaf;
    }
    return dir + "\\" + leaf;
}

void EnsureParentDirectories(const std::string& filePath) {
    std::string path = filePath;
    for (char& c : path) {
        if (c == '/') {
            c = '\\';
        }
    }
    size_t pos = 0;
    while ((pos = path.find('\\', pos)) != std::string::npos) {
        if (pos > 0 && !(pos == 2 && path[1] == ':')) {
            std::string sub = path.substr(0, pos);
            CreateDirectoryA(sub.c_str(), nullptr);
        }
        ++pos;
    }
}

ProbeConfig LoadScenario(const std::string& iniPath) {
    ProbeConfig cfg;
    FILE* f = std::fopen(iniPath.c_str(), "rb");
    if (!f) {
        return cfg;
    }

    std::string curSection;
    ProbeStep* curStep = nullptr;
    char lineBuf[2048];
    bool inHeader = true;
    while (std::fgets(lineBuf, sizeof(lineBuf), f)) {
        if (inHeader) {
            const std::string raw = Trim(lineBuf);
            if (!raw.empty() && raw[0] == ';') {
                const std::string text = Trim(raw.substr(1));
                if (!text.empty()) {
                    cfg.headerText += (cfg.headerText.empty() ? "" : " ") + text;
                }
                continue;
            }
            if (!raw.empty()) {
                inHeader = false;
            }
        }
        std::string line = Trim(StripInlineComment(lineBuf));
        if (line.empty() || line[0] == '#') {
            continue;
        }
        if (line.front() == '[' && line.back() == ']') {
            curSection = ToLower(Trim(line.substr(1, line.size() - 2)));
            curStep = nullptr;
            int stepIdx = -1;
            if (ParseStepIndex(curSection, stepIdx)) {
                ProbeStep st;
                st.order = stepIdx;
                cfg.steps.push_back(st);
                curStep = &cfg.steps.back();
            }
            continue;
        }
        const size_t eq = line.find('=');
        if (eq == std::string::npos) {
            continue;
        }
        std::string key = ToLower(Trim(line.substr(0, eq)));
        std::string val = Trim(line.substr(eq + 1));

        if (curSection == "probe") {
            ApplyProbeSetting(cfg, key, val);
        } else if (curStep != nullptr) {
            curStep->rawKeys.emplace_back(key, val);
            if (key == "action") {
                const std::string act = ToLower(val);
                if (act == "wait") curStep->action = StepAction::Wait;
                else if (act == "fill_mode") curStep->action = StepAction::FillMode;
                else if (act == "screenshot") curStep->action = StepAction::Screenshot;
                else if (act == "frame_dissect") curStep->action = StepAction::FrameDissect;
                else if (act == "video_start") curStep->action = StepAction::VideoStart;
                else if (act == "video_stop") curStep->action = StepAction::VideoStop;
                else if (act == "key_down") curStep->action = StepAction::KeyDown;
                else if (act == "key_up") curStep->action = StepAction::KeyUp;
                else if (act == "key_tap") curStep->action = StepAction::KeyTap;
                else if (act == "mouse_down") curStep->action = StepAction::MouseDown;
                else if (act == "mouse_up") curStep->action = StepAction::MouseUp;
                else if (act == "mouse_click") curStep->action = StepAction::MouseClick;
                else if (act == "mouse_move") curStep->action = StepAction::MouseMove;
                else if (act == "mouse_wheel") curStep->action = StepAction::MouseWheel;
                else if (act == "wait_event") curStep->action = StepAction::WaitEvent;
                else if (act == "dump_controls") curStep->action = StepAction::DumpControls;
                else if (act == "wait_control") curStep->action = StepAction::WaitControl;
                else if (act == "type_text") curStep->action = StepAction::TypeText;
                else if (act == "wait_state") curStep->action = StepAction::WaitState;
                else if (act == "quit") curStep->action = StepAction::Quit;
                else if (act == "camera" || act == "marker" || act == "annotate" || act == "pop_sphere" ||
                         act == "pair" || act == "client_report" || act == "window" || act == "ids_text" ||
                         act == "server_window" || act == "interface" || act == "receive_delay" ||
                         act == "player_stats" || act == "nav_zones" || act == "client_solar") {
                    curStep->action = StepAction::Scene;
                    curStep->sceneAction = act;
                } else if (act == "player_move" || act == "player_follow" || act == "player_fly" ||
                           act == "player_ring" || act == "player_target" || act == "player_shoot" ||
                           act == "protect" || act == "destroy" || act == "save_game") {
                    curStep->action = StepAction::Story;
                    curStep->sceneAction = act;
                    if (!curStep->hasTimeout) {
                        curStep->timeout = 10.0;
                    }
                }
            } else if (key == "info") {
                curStep->info = val;
            } else if (key == "label") {
                curStep->dumpLabel = val;
            } else if (key == "min_scene_frames") {
                curStep->minSceneFrames = std::atoi(val.c_str());
            } else if (key == "frames") {
                curStep->frames = std::atoi(val.c_str());
            } else if (key == "scene_frames") {
                curStep->sceneFrames = std::atoi(val.c_str());
            } else if (key == "seconds") {
                curStep->seconds = std::atof(val.c_str());
            } else if (key == "mode") {
                const std::string m = ToLower(val);
                if (m == "wireframe") {
                    curStep->fillMode = kD3dFillWireframe;
                    curStep->fillModeName = "wireframe";
                } else {
                    curStep->fillMode = kD3dFillSolid;
                    curStep->fillModeName = "solid";
                }
            } else if (key == "path") {
                curStep->path = val;
            } else if (key == "width" || key == "video_width") {
                const int w = std::atoi(val.c_str());
                if (w >= 64) curStep->videoWidth = static_cast<uint32_t>(w);
            } else if (key == "height" || key == "video_height") {
                const int h = std::atoi(val.c_str());
                if (h >= 64) curStep->videoHeight = static_cast<uint32_t>(h);
            } else if (key == "fps" || key == "video_fps") {
                const int fps = std::atoi(val.c_str());
                if (fps >= 1 && fps <= 120) curStep->videoFps = static_cast<uint32_t>(fps);
            } else if (key == "bitrate" || key == "video_bitrate") {
                const int br = std::atoi(val.c_str());
                if (br >= 100000) curStep->videoBitrate = static_cast<uint32_t>(br);
            } else if (key == "thumb_width") {
                const int tw = std::atoi(val.c_str());
                if (tw >= 64) curStep->thumbWidth = static_cast<uint32_t>(tw);
            } else if (key == "thumb_height") {
                const int th = std::atoi(val.c_str());
                if (th >= 64) curStep->thumbHeight = static_cast<uint32_t>(th);
            } else if (key == "thumb_quality") {
                const int tq = std::atoi(val.c_str());
                if (tq >= 10 && tq <= 100) curStep->thumbQuality = tq;
            } else if (key == "assembly_video" || key == "video") {
                curStep->assemblyVideo = ParseBool(val, true);
            } else if (key == "key" || key == "keys") {
                curStep->keySpec = val;
                curStep->keys = ParseKeySpecList(val);
            } else if (key == "button") {
                curStep->mouseButton = ParseMouseButtonName(val);
            } else if (key == "text") {
                curStep->text = val;
            } else if (key == "char_frames") {
                curStep->charFrames = (std::max)(1, std::atoi(val.c_str()));
            } else if (key == "from") {
                bool dec = false;
                if (ParseCoordPair(val, curStep->fromX, curStep->fromY, dec)) {
                    curStep->hasFrom = true;
                }
            } else if (key == "to" || key == "pos" || key == "at") {
                bool dec = false;
                if (ParseCoordPair(val, curStep->toX, curStep->toY, dec)) {
                    curStep->hasTo = true;
                }
            } else if (key == "coords") {
                const std::string cm = ToLower(val);
                if (cm == "pixel" || cm == "pixels") curStep->coordMode = CoordMode::Pixel;
                else if (cm == "norm" || cm == "normalized") curStep->coordMode = CoordMode::Normalized;
                else curStep->coordMode = CoordMode::Auto;
            } else if (key == "curve") {
                const std::string cv = ToLower(val);
                curStep->curve = (cv == "linear") ? MoveCurve::Linear : MoveCurve::Smoothstep;
            } else if (key == "event") {
                curStep->eventName = ToLower(val);
            } else if (key == "count") {
                const int n = std::atoi(val.c_str());
                if (n >= 1) curStep->eventCount = n;
            } else if (key == "timeout") {
                curStep->timeout = std::atof(val.c_str());
                curStep->hasTimeout = true;
            } else if (key == "state") {
                curStep->expectAbsent = ToLower(val) == "absent";
            } else if (key == "retry_from") {
                curStep->retryFrom = std::atoi(val.c_str());
            } else if (key == "retries") {
                curStep->retries = (std::max)(0, std::atoi(val.c_str()));
            } else if (key == "min_rows") {
                curStep->minRows = (std::max)(0, std::atoi(val.c_str()));
            } else if (key == "settle") {
                curStep->settle = ParseBool(val, true);
            } else if (key == "animation") {
                curStep->waitNoAnimation = ToLower(val) == "none";
            } else if (key == "hud_pick") {
                curStep->waitHudPickFree = ToLower(val) == "free";
            } else if (key == "on_timeout") {
                curStep->timeoutContinues = ToLower(val) == "continue";
            } else if (key == "npc_comm") {
                curStep->waitNpcUnmuted = ToLower(val) == "unmuted";
            } else if (key == "effects") {
                curStep->waitEffects = val;
            } else if (key == "target") {
                curStep->waitTarget = ToLower(val) == "none" ? 0 : 1;
            } else if (key == "speed_below") {
                curStep->speedBelow = std::atof(val.c_str());
            } else if (key == "speed_above") {
                curStep->speedAbove = std::atof(val.c_str());
            } else if (key == "moved") {
                curStep->moved = std::atof(val.c_str());
            } else if (key == "near" && std::sscanf(val.c_str(), "objective , %lf", &curStep->nearPoint[3]) == 1) {
                curStep->hasNear = true;
                curStep->nearMarker = g_ObjectivePosition;
            } else if (key == "near" && std::sscanf(val.c_str(), "destination , %lf", &curStep->nearPoint[3]) == 1) {
                curStep->hasNear = true;
                curStep->nearMarker = g_DestinationPosition;
            } else if (key == "near") {
                double p[4] = {};
                if (std::sscanf(val.c_str(), "%lf , %lf , %lf , %lf", &p[0], &p[1], &p[2], &p[3]) == 4) {
                    std::memcpy(curStep->nearPoint, p, sizeof(p));
                    curStep->hasNear = true;
                }
            } else if (key == "control") {
                curStep->controlName = val;
                curStep->hasSelector = true;
            } else if (key == "control_class") {
                curStep->controlClass = val;
                curStep->hasSelector = true;
            } else if (key == "control_parent") {
                curStep->controlParent = val;
                curStep->hasSelector = true;
            } else if (key == "control_data") {
                curStep->controlData = std::strtoll(val.c_str(), nullptr, 0);
                curStep->hasControlData = true;
                curStep->hasSelector = true;
            } else if (key == "control_text") {
                curStep->controlText = val;
                curStep->hasSelector = true;
            } else if (key == "control_grey") {
                curStep->controlGrey = ParseBool(val) ? 1 : 0;
                curStep->hasSelector = true;
            } else if (key == "region") {
                double r[4] = {0.0, 0.0, 1.0, 1.0};
                if (std::sscanf(val.c_str(), "%lf , %lf , %lf , %lf", &r[0], &r[1], &r[2], &r[3]) == 4) {
                    for (int i = 0; i < 4; ++i) {
                        curStep->region[i] = (std::max)(0.0, (std::min)(1.0, r[i]));
                    }
                }
            } else if (key == "grid") {
                const int g = std::atoi(val.c_str());
                if (g >= 2 && g <= 64) curStep->grid = g;
            }
        }
    }
    std::fclose(f);

    std::sort(cfg.steps.begin(), cfg.steps.end(), [](const ProbeStep& a, const ProbeStep& b) {
        return a.order < b.order;
    });
    // FL_PROBE_SET = "key=value;key=value": [probe] settings that replace the scenario's.
    const std::string overrides = GetEnvString("FL_PROBE_SET");
    size_t pos = 0;
    while (pos < overrides.size()) {
        size_t end = overrides.find(';', pos);
        if (end == std::string::npos) {
            end = overrides.size();
        }
        const std::string item = overrides.substr(pos, end - pos);
        const size_t eq = item.find('=');
        if (eq != std::string::npos) {
            ApplyProbeSetting(cfg, ToLower(Trim(item.substr(0, eq))), Trim(item.substr(eq + 1)));
        }
        pos = end + 1;
    }
    if (!cfg.seedExplicit && cfg.virtualClockFps > 0.0) {
        cfg.seedFixed = true;
        cfg.seed = 1;
    }
    if (!cfg.virtualInputExplicit) {
        for (const ProbeStep& st : cfg.steps) {
            if (IsInputAction(st.action)) {
                cfg.virtualInput = true;
                break;
            }
        }
    }
    cfg.valid = !cfg.steps.empty();
    return cfg;
}

}  // namespace probe
