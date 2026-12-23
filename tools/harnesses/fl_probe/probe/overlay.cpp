// overlay.cpp -- Run overlay.

#include "probe_internal.h"

namespace probe {

// ---------------------------------------------------------------------------
// Run overlay
// ---------------------------------------------------------------------------
// A layered window owned by the game's window shows what the run does: the scenario's title and
// purpose ([probe] title, purpose), the current step with a line about it ([step_N] info, or a
// text made from the step's keys) and its progress, the next steps, the run's progress, and in a
// multiplayer client the counts of chosen server events, read from the server's log
// (overlay_server_events). The window is not part of the back buffer, so screenshots, frame
// captures and videos leave it out; overlay_in_capture = true draws the same panel into
// screenshots and video frames. Drawn on the game thread at most five times a second, and only
// when its text changes.

namespace {

constexpr int kOverlayWidth = 480;

constexpr int kOverlayPad = 12;

constexpr int kOverlayNextSteps = 4;

constexpr ULONGLONG kOverlayUpdateMs = 200;

constexpr BYTE kOverlayAlpha = 225;

enum class OverlayStyle { Title, Purpose, Run, NowHead, Now, Detail, NextHead, Next, ServerHead, Server, Stop };

struct OverlayLine {
    std::wstring text;
    OverlayStyle style;
};

struct OverlayState {
    bool disabled = false;
    HWND hwnd = nullptr;
    HDC dc = nullptr;
    HBITMAP dib = nullptr;
    HGDIOBJ oldBitmap = nullptr;
    uint8_t* bits = nullptr;
    int width = 0;
    int height = 0;
    HFONT titleFont = nullptr;
    HFONT bodyFont = nullptr;
    HFONT boldFont = nullptr;
    HFONT monoFont = nullptr;
    ULONGLONG lastUpdateMs = 0;
    std::wstring lastContent;
    POINT lastPos = {LONG_MIN, LONG_MIN};
    bool shown = false;
    bool logged = false;
    // The server's log, read from where the last read ended.
    bool serverChecked = false;
    std::string serverLogPath;
    HANDLE serverLog = INVALID_HANDLE_VALUE;
    std::string serverPartial;
    // The log of the second player (second_player.exe), read in the same way.
    bool secondChecked = false;
    std::string secondLogPath;
    HANDLE secondLog = INVALID_HANDLE_VALUE;
    std::string secondPartial;
    std::map<std::string, int> serverCounts;
    std::string serverLast;
};

OverlayState g_Overlay;

std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) {
        return std::wstring();
    }
    const int len = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    if (len <= 0) {
        return std::wstring(s.begin(), s.end());
    }
    std::wstring out(static_cast<size_t>(len), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), &out[0], len);
    return out;
}

std::string FormatNumber(double value) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%g", value);
    return buf;
}

// The selector of a step as text: "Name (Class) in Parent [0x1234]".
std::string DescribeSelector(const ProbeStep& step) {
    std::string text = step.controlName;
    if (!step.controlClass.empty()) {
        text += (text.empty() ? "" : " ") + std::string("(") + step.controlClass + ")";
    }
    if (!step.controlParent.empty()) {
        text += (text.empty() ? "a control of " : " in ") + step.controlParent;
    }
    if (step.hasControlData) {
        char buf[32];
        std::snprintf(buf, sizeof(buf), " [0x%llx]", static_cast<unsigned long long>(step.controlData));
        text += buf;
    }
    if (!step.controlText.empty()) {
        text += " \"" + step.controlText + "\"";
    }
    if (step.controlGrey >= 0) {
        text += step.controlGrey == 1 ? " greyed out" : " not greyed out";
    }
    return text.empty() ? "a control" : text;
}

// The conditions of a wait_state step as text.
std::string DescribeWaitState(const ProbeStep& step) {
    std::vector<std::string> parts;
    if (step.waitNoAnimation) parts.push_back("no animation");
    if (step.waitHudPickFree) parts.push_back("HUD clicks taken");
    if (step.waitTarget == 1) parts.push_back("a target set");
    if (step.waitTarget == 0) parts.push_back("no target");
    if (step.waitNpcUnmuted) parts.push_back("NPC comm unmuted");
    if (step.speedBelow >= 0.0) parts.push_back("speed below " + FormatNumber(step.speedBelow) + " m/s");
    if (step.speedAbove >= 0.0) parts.push_back("speed above " + FormatNumber(step.speedAbove) + " m/s");
    if (step.hasNear) parts.push_back("within " + FormatNumber(step.nearPoint[3]) + " m of a point");
    if (step.moved >= 0.0) parts.push_back("flown " + FormatNumber(step.moved) + " m");
    std::string text;
    for (size_t i = 0; i < parts.size(); ++i) {
        text += (i == 0 ? "" : i + 1 == parts.size() ? " and " : ", ") + parts[i];
    }
    return text.empty() ? "the game's state" : text;
}

// The step's line: its info key, or a text made from its action and keys.
std::string DescribeStep(const ProbeStep& step) {
    if (!step.info.empty()) {
        return step.info;
    }
    switch (step.action) {
    case StepAction::Wait:
        if (step.seconds > 0.0) return "wait " + FormatNumber(step.seconds) + " s";
        if (step.frames > 0) return "wait " + std::to_string(step.frames) + " frames";
        return "wait for the 3D scene";
    case StepAction::FillMode: return "fill mode " + step.fillModeName;
    case StepAction::Screenshot: return "screenshot " + step.path;
    case StepAction::FrameDissect: return "dissect one frame";
    case StepAction::VideoStart: return "start the video " + step.path;
    case StepAction::VideoStop: return "stop the video";
    case StepAction::KeyDown: return "hold " + step.keySpec;
    case StepAction::KeyUp: return "release " + step.keySpec;
    case StepAction::KeyTap: return "press " + step.keySpec;
    case StepAction::MouseDown: return "hold the mouse button";
    case StepAction::MouseUp: return "release the mouse button";
    case StepAction::MouseClick:
        return step.hasSelector ? "click " + DescribeSelector(step) : "click";
    case StepAction::MouseMove: return "move the mouse";
    case StepAction::MouseWheel: return "turn the mouse wheel";
    case StepAction::WaitEvent:
        return "wait for " + step.eventName + (step.eventCount > 1 ? " (" + std::to_string(step.eventCount) + " times)" : "");
    case StepAction::DumpControls: return "list the interface controls";
    case StepAction::WaitControl:
        return "wait until " + DescribeSelector(step) + (step.expectAbsent ? " is gone" : " is there");
    case StepAction::TypeText: return "type \"" + step.text + "\"";
    case StepAction::WaitState: return "wait for " + DescribeWaitState(step);
    case StepAction::Scene: return step.sceneAction;
    case StepAction::Story: return step.sceneAction;
    case StepAction::Quit: return "quit the game";
    }
    return StepActionName(step.action);
}

// The current step's progress: time against its limit, events seen, the wait_state values.
std::string StepProgressText(const ProbeStep& step) {
    const double waited =
        g_StepTimerStarted ? static_cast<double>(ProbeClockMs() - g_StepStartMs) / 1000.0 : 0.0;
    char buf[256];
    switch (step.action) {
    case StepAction::Wait:
        if (step.seconds > 0.0) {
            std::snprintf(buf, sizeof(buf), "%.1f of %.1f s", waited, step.seconds);
            return buf;
        }
        if (step.frames > 0) {
            std::snprintf(buf, sizeof(buf), "frame %d of %d", g_StepFrames, step.frames);
            return buf;
        }
        return "";
    case StepAction::WaitEvent:
        std::snprintf(buf, sizeof(buf), "seen %d of %d, %.0f of %.0f s", GetGameEventCount(step.eventName),
                      step.eventCount, waited, step.timeout);
        return buf;
    case StepAction::WaitState:
        std::snprintf(buf, sizeof(buf), "%.0f of %.0f s", waited, step.timeout);
        return g_OverlayWaitStateText.empty() ? std::string(buf) : g_OverlayWaitStateText + "; " + buf;
    case StepAction::WaitControl:
    case StepAction::MouseClick:
        if (!step.hasSelector) {
            return "";
        }
        std::snprintf(buf, sizeof(buf), "%.0f of %.0f s", waited, step.timeout);
        if (step.retryFrom >= 0) {
            const auto it = g_StepRetryCounts.find(step.order);
            const int used = it == g_StepRetryCounts.end() ? 0 : it->second;
            return std::string(buf) + ", retry " + std::to_string(used) + " of " + std::to_string(step.retries);
        }
        return buf;
    default:
        return "";
    }
}

std::string ScenarioStem() {
    std::string name = g_ScenarioPath;
    const size_t slash = name.find_last_of("\\/");
    if (slash != std::string::npos) {
        name = name.substr(slash + 1);
    }
    const size_t dot = name.rfind('.');
    return dot == std::string::npos ? name : name.substr(0, dot);
}

std::vector<OverlayLine> BuildOverlayLines(double& runFraction) {
    std::vector<OverlayLine> lines;
    const std::string stem = ScenarioStem();
    lines.push_back({Utf8ToWide(g_Config.title.empty() ? stem : g_Config.title), OverlayStyle::Title});
    for (const std::string& purpose : g_Config.purposeLines) {
        lines.push_back({Utf8ToWide(purpose), OverlayStyle::Purpose});
    }
    if (g_Config.purposeLines.empty() && !g_Config.headerText.empty()) {
        std::string first = g_Config.headerText;
        const size_t end = first.find(". ");
        if (end != std::string::npos) {
            first = first.substr(0, end + 1);
        }
        if (first.size() > 300) {
            first = first.substr(0, 300) + "...";
        }
        lines.push_back({Utf8ToWide(first), OverlayStyle::Purpose});
    }
    const size_t total = g_Config.steps.size();
    const size_t current = (std::min)(g_StepIndex, total);
    const double elapsed = ElapsedSec();
    char run[256];
    std::snprintf(run, sizeof(run), "%s: %zu of %zu steps done, %d:%02d of %d:%02d", stem.c_str(),
                  current, total, static_cast<int>(elapsed) / 60,
                  static_cast<int>(elapsed) % 60, static_cast<int>(g_Config.maxSeconds) / 60,
                  static_cast<int>(g_Config.maxSeconds) % 60);
    lines.push_back({Utf8ToWide(run), OverlayStyle::Run});
    runFraction = total == 0 ? 1.0 : static_cast<double>(current) / static_cast<double>(total);

    if (!g_OverlayStopText.empty()) {
        lines.push_back({Utf8ToWide(g_OverlayStopText), OverlayStyle::Stop});
    } else if (current >= total) {
        lines.push_back({L"All steps done; the game quits.", OverlayStyle::NowHead});
    } else {
        const ProbeStep& step = g_Config.steps[current];
        lines.push_back({L"Now: step " + std::to_wstring(step.order), OverlayStyle::NowHead});
        lines.push_back({Utf8ToWide(DescribeStep(step)), OverlayStyle::Now});
        const std::string progress = StepProgressText(step);
        if (!progress.empty()) {
            lines.push_back({Utf8ToWide(progress), OverlayStyle::Detail});
        }
        if (current + 1 < total) {
            lines.push_back({L"Next:", OverlayStyle::NextHead});
            for (size_t i = current + 1; i < total && i <= current + kOverlayNextSteps; ++i) {
                lines.push_back({L"step " + std::to_wstring(g_Config.steps[i].order) + L": " +
                                     Utf8ToWide(DescribeStep(g_Config.steps[i])),
                                 OverlayStyle::Next});
            }
        }
    }
    if (!g_Overlay.serverLogPath.empty()) {
        std::string counts = "Server:";
        for (const std::string& name : g_Config.overlayServerEvents) {
            const auto it = g_Overlay.serverCounts.find(name);
            counts += " " + name + " " + std::to_string(it == g_Overlay.serverCounts.end() ? 0 : it->second) + ",";
        }
        counts.pop_back();
        lines.push_back({Utf8ToWide(counts), OverlayStyle::ServerHead});
        if (!g_Overlay.serverLast.empty()) {
            lines.push_back({Utf8ToWide("last: " + g_Overlay.serverLast), OverlayStyle::Server});
        }
    }
    return lines;
}

LRESULT CALLBACK OverlayWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_NCHITTEST) {
        return HTTRANSPARENT;
    }
    if (msg == WM_MOUSEACTIVATE) {
        return MA_NOACTIVATE;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

HFONT MakeOverlayFont(int height, int weight, const wchar_t* face) {
    return CreateFontW(-height, 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                       CLIP_DEFAULT_PRECIS, CLEARTYPE_NATURAL_QUALITY, DEFAULT_PITCH, face);
}

bool EnsureOverlayResources() {
    OverlayState& o = g_Overlay;
    if (o.dc != nullptr) {
        return true;
    }
    o.dc = CreateCompatibleDC(nullptr);
    if (o.dc == nullptr) {
        return false;
    }
    o.titleFont = MakeOverlayFont(20, FW_BOLD, L"Segoe UI");
    o.bodyFont = MakeOverlayFont(16, FW_NORMAL, L"Segoe UI");
    o.boldFont = MakeOverlayFont(16, FW_SEMIBOLD, L"Segoe UI");
    o.monoFont = MakeOverlayFont(14, FW_NORMAL, L"Consolas");
    return true;
}

bool EnsureOverlayDib(int width, int height) {
    OverlayState& o = g_Overlay;
    if (o.dib != nullptr && o.width == width && o.height == height) {
        return true;
    }
    if (o.dib != nullptr) {
        SelectObject(o.dc, o.oldBitmap);
        DeleteObject(o.dib);
        o.dib = nullptr;
        o.bits = nullptr;
    }
    BITMAPINFO bmi = {};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = width;
    bmi.bmiHeader.biHeight = -height;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    o.dib = CreateDIBSection(o.dc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (o.dib == nullptr) {
        return false;
    }
    o.bits = static_cast<uint8_t*>(bits);
    o.oldBitmap = SelectObject(o.dc, o.dib);
    o.width = width;
    o.height = height;
    return true;
}

HFONT OverlayFont(OverlayStyle style) {
    switch (style) {
    case OverlayStyle::Title: return g_Overlay.titleFont;
    case OverlayStyle::NowHead:
    case OverlayStyle::Now:
    case OverlayStyle::Stop: return g_Overlay.boldFont;
    case OverlayStyle::Run:
    case OverlayStyle::Detail:
    case OverlayStyle::ServerHead:
    case OverlayStyle::Server: return g_Overlay.monoFont;
    default: return g_Overlay.bodyFont;
    }
}

COLORREF OverlayColor(OverlayStyle style) {
    switch (style) {
    case OverlayStyle::Title: return RGB(255, 255, 255);
    case OverlayStyle::Purpose: return RGB(170, 195, 220);
    case OverlayStyle::Run: return RGB(210, 210, 210);
    case OverlayStyle::NowHead: return RGB(255, 205, 80);
    case OverlayStyle::Now: return RGB(255, 255, 255);
    case OverlayStyle::Detail: return RGB(140, 225, 140);
    case OverlayStyle::NextHead: return RGB(150, 150, 150);
    case OverlayStyle::Next: return RGB(185, 185, 185);
    case OverlayStyle::ServerHead:
    case OverlayStyle::Server: return RGB(120, 200, 255);
    case OverlayStyle::Stop: return RGB(255, 110, 90);
    }
    return RGB(255, 255, 255);
}

// Draws the lines into the panel bitmap (premultiplied BGRA, the panel's alpha everywhere).
bool RenderOverlay(const std::vector<OverlayLine>& lines, double runFraction, int maxHeight) {
    OverlayState& o = g_Overlay;
    const int inner = kOverlayWidth - 2 * kOverlayPad;
    std::vector<int> heights;
    int total = kOverlayPad;
    for (const OverlayLine& line : lines) {
        SelectObject(o.dc, OverlayFont(line.style));
        RECT r = {0, 0, inner, 0};
        DrawTextW(o.dc, line.text.c_str(), -1, &r, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
        int h = r.bottom - r.top;
        if (line.style == OverlayStyle::Run) h += 8;
        if (line.style == OverlayStyle::Title || line.style == OverlayStyle::NowHead || line.style == OverlayStyle::NextHead ||
            line.style == OverlayStyle::Run || line.style == OverlayStyle::Stop || line.style == OverlayStyle::ServerHead) {
            total += 4;
        }
        heights.push_back(h);
        total += h + 2;
    }
    total += kOverlayPad;
    total = (std::min)(total, (std::max)(120, maxHeight));
    if (!EnsureOverlayDib(kOverlayWidth, total)) {
        return false;
    }
    const uint32_t background = 0x00161B24;  // B, G, R = 0x24, 0x1B, 0x16
    uint32_t* px = reinterpret_cast<uint32_t*>(o.bits);
    for (int i = 0; i < o.width * o.height; ++i) {
        px[i] = background;
    }
    SetBkMode(o.dc, TRANSPARENT);
    int y = kOverlayPad;
    for (size_t i = 0; i < lines.size() && y < total; ++i) {
        const OverlayLine& line = lines[i];
        if (line.style == OverlayStyle::Title || line.style == OverlayStyle::NowHead || line.style == OverlayStyle::NextHead ||
            line.style == OverlayStyle::Run || line.style == OverlayStyle::Stop || line.style == OverlayStyle::ServerHead) {
            y += 4;
        }
        SelectObject(o.dc, OverlayFont(line.style));
        SetTextColor(o.dc, OverlayColor(line.style));
        RECT r = {kOverlayPad, y, kOverlayPad + inner, y + heights[i]};
        DrawTextW(o.dc, line.text.c_str(), -1, &r, DT_WORDBREAK | DT_NOPREFIX);
        if (line.style == OverlayStyle::Run) {
            const int barTop = y + heights[i] - 6;
            RECT back = {kOverlayPad, barTop, kOverlayPad + inner, barTop + 4};
            HBRUSH backBrush = CreateSolidBrush(RGB(60, 66, 80));
            FillRect(o.dc, &back, backBrush);
            DeleteObject(backBrush);
            RECT done = back;
            done.right = kOverlayPad + static_cast<int>(inner * (std::min)(1.0, (std::max)(0.0, runFraction)));
            HBRUSH doneBrush = CreateSolidBrush(RGB(255, 205, 80));
            FillRect(o.dc, &done, doneBrush);
            DeleteObject(doneBrush);
        }
        y += heights[i] + 2;
    }
    GdiFlush();
    for (int i = 0; i < o.width * o.height; ++i) {
        uint8_t* p = o.bits + static_cast<size_t>(i) * 4;
        p[0] = static_cast<uint8_t>(p[0] * kOverlayAlpha / 255);
        p[1] = static_cast<uint8_t>(p[1] * kOverlayAlpha / 255);
        p[2] = static_cast<uint8_t>(p[2] * kOverlayAlpha / 255);
        p[3] = kOverlayAlpha;
    }
    return true;
}

// The window's place: right of the game's window when the screen has room there
// (overlay_position = auto, right), else left of it, else inside its client area at the left
// edge (inside).
bool OverlayScreenPosition(int width, int height, POINT& out) {
    if (!IsWindow(g_Hwnd) || !IsWindowVisible(g_Hwnd) || IsIconic(g_Hwnd)) {
        return false;
    }
    RECT client = {};
    GetClientRect(g_Hwnd, &client);
    POINT origin = {0, 0};
    ClientToScreen(g_Hwnd, &origin);
    RECT frame = {};
    GetWindowRect(g_Hwnd, &frame);
    MONITORINFO mi = {};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(MonitorFromWindow(g_Hwnd, MONITOR_DEFAULTTONEAREST), &mi);
    const std::string& where = g_Config.overlayPosition;
    const int y = (std::max)(static_cast<int>(mi.rcWork.top), (std::min)(static_cast<int>(origin.y),
                                                                         static_cast<int>(mi.rcWork.bottom) - height));
    if (where != "inside") {
        if (frame.right + 4 + width <= mi.rcWork.right) {
            out = {frame.right + 4, y};
            return true;
        }
        if (where == "auto" && frame.left - 4 - width >= mi.rcWork.left) {
            out = {frame.left - 4 - width, y};
            return true;
        }
    }
    out = {origin.x + 12, origin.y + (client.bottom - client.top) * 14 / 100};
    return true;
}

// Builds the overlay's lines and draws the panel when they changed; true when it was drawn.
bool RefreshOverlayPanel() {
    OverlayState& o = g_Overlay;
    if (!EnsureOverlayResources()) {
        return false;
    }
    double runFraction = 0.0;
    const std::vector<OverlayLine> lines = BuildOverlayLines(runFraction);
    std::wstring content;
    for (const OverlayLine& line : lines) {
        content += line.text + L"\n";
    }
    content += std::to_wstring(static_cast<int>(runFraction * 400.0));
    if (content == o.lastContent && o.bits != nullptr) {
        return false;
    }
    RECT client = {};
    if (g_Hwnd != nullptr) {
        GetClientRect(g_Hwnd, &client);
    }
    if (!RenderOverlay(lines, runFraction, client.bottom > 0 ? client.bottom - client.top : 900)) {
        return false;
    }
    o.lastContent = content;
    return true;
}

void OverlayTick() {
    OverlayState& o = g_Overlay;
    if (o.disabled || !g_Config.valid || !g_Config.overlay || g_ProbeRole == "server" || g_Hwnd == nullptr) {
        return;
    }
    const ULONGLONG nowMs = GetTickCount64();
    if (o.lastUpdateMs != 0 && nowMs - o.lastUpdateMs < kOverlayUpdateMs) {
        return;
    }
    o.lastUpdateMs = nowMs;
    OverlayReadServerLog();
    if (!EnsureOverlayResources()) {
        o.disabled = true;
        return;
    }
    if (o.hwnd == nullptr) {
        WNDCLASSEXW wc = {};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = &OverlayWndProc;
        wc.hInstance = g_SelfModule;
        wc.lpszClassName = L"fl_probe_overlay";
        RegisterClassExW(&wc);
        o.hwnd = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW,
                                 L"fl_probe_overlay", L"fl_probe", WS_POPUP, 0, 0, kOverlayWidth, 100, g_Hwnd,
                                 nullptr, g_SelfModule, nullptr);
        WriteLogLine(std::string("\"event\":\"overlay\",\"ok\":") + (o.hwnd != nullptr ? "true" : "false") +
                     ",\"in_capture\":" + (g_Config.overlayInCapture ? "true" : "false") + ",\"frame\":" +
                     std::to_string(g_TotalFrames));
        if (o.hwnd == nullptr) {
            o.disabled = true;
            return;
        }
    }
    const bool contentChanged = RefreshOverlayPanel();
    if (o.bits == nullptr) {
        return;
    }
    POINT pos = {};
    if (!OverlayScreenPosition(o.width, o.height, pos)) {
        if (o.shown) {
            ShowWindow(o.hwnd, SW_HIDE);
            o.shown = false;
        }
        return;
    }
    if (!contentChanged && pos.x == o.lastPos.x && pos.y == o.lastPos.y && o.shown) {
        return;
    }
    o.lastPos = pos;
    SIZE size = {o.width, o.height};
    POINT source = {0, 0};
    BLENDFUNCTION blend = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    UpdateLayeredWindow(o.hwnd, nullptr, &pos, &size, o.dc, &source, 0, &blend, ULW_ALPHA);
    if (!o.shown) {
        ShowWindow(o.hwnd, SW_SHOWNOACTIVATE);
        o.shown = true;
        if (!o.logged) {
            o.logged = true;
            RECT frame = {};
            GetWindowRect(g_Hwnd, &frame);
            const char* place = pos.x >= frame.right ? "right" : pos.x + o.width <= frame.left ? "left" : "inside";
            WriteLogLine(std::string("\"event\":\"overlay_shown\",\"place\":\"") + place + "\",\"x\":" +
                         std::to_string(pos.x) + ",\"y\":" + std::to_string(pos.y) + ",\"frame\":" +
                         std::to_string(g_TotalFrames));
        }
    }
}

Genresult __stdcall HookSwapBuffers(void* self) {
    ++g_TotalFrames;
    MaybeCheckHeaps();
    StepVirtualClock();
    EnsureWindowSubclassAndFocus(true);
    if (g_StepTimerStarted) {
        ++g_StepFrames;
    }
    if (g_DrewPerspectiveThisFrame) {
        ++g_SceneFrames;
        if (g_StepTimerStarted) {
            ++g_StepSceneFrames;
        }
        if (g_SceneFrames == 1) {
            char msg[160];
            std::snprintf(msg, sizeof(msg),
                          "\"event\":\"first_3d_scene_frame\",\"frame\":%d", g_TotalFrames);
            WriteGameEvent(msg);
        }
    }

    if (g_DissectActive) {
        g_DissectActive = false;
        if (g_DrewPerspectiveThisFrame && !g_DissectDraws.empty()) {
            g_DissectArmed = false;
            FinalizeFrameDissect();
            g_DissectCompletedThisStep = true;
        } else {
            RemoveDirectoryTree(g_DissectTmpDir);
            ResetDissectFrameState();
        }
    }

    NoteForegroundChange();
    // A character TranslateMessage made of a probe key press is taken within the frame.
    InterlockedExchange(&g_TranslatedChars, 0);
    PatchGameModules();
    InstallContentHooks();
    InstallLocalPacketHooks();
    MaybeTracePositions();
    TraceTick();
    ServerSideTick();
    TickClientState();
    if (g_Config.serverObjects && IsMultiplayerClient()) {
        // The server's ships as of this frame, before a capture takes its time.
        ServerObjectsNow();
    }
    AdvanceScenarioPreSwap(self);
    OverlayTick();
    MaybeCaptureVideoFrame(self);
    SceneTick();

    const Genresult gr = g_OrigSwapBuffers(self);
    RestoreSceneCamera();
    g_DrewPerspectiveThisFrame = false;
    // Present results other than GR_OK (occluded, device lost) are logged when they change.
    static Genresult lastSwapResult = kGrOk;
    if (gr != lastSwapResult) {
        lastSwapResult = gr;
        char swapMsg[128];
        std::snprintf(swapMsg, sizeof(swapMsg),
                      "\"event\":\"swap_result\",\"frame\":%d,\"gr\":%ld,\"gr_hex\":\"0x%08lX\"",
                      g_TotalFrames, gr, static_cast<unsigned long>(gr));
        WriteLogLine(swapMsg);
    }
    // RenderMgr tests `SwapBuffers() == 0` strictly; S_PRESENT_OCCLUDED (>0) is a
    // success code on non-interactive desktops and must not trigger device-loss reset.
    return (gr > 0) ? kGrOk : gr;
}

// The complete lines that another process has added to its log since the last read. `partial`
// keeps the start of a line that is not complete yet.
std::vector<std::string> ReadNewLogLines(const std::string& path, HANDLE& file, std::string& partial) {
    std::vector<std::string> lines;
    if (file == INVALID_HANDLE_VALUE) {
        file = CreateFileA(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) {
            return lines;
        }
    }
    char chunk[16384];
    DWORD got = 0;
    while (ReadFile(file, chunk, sizeof(chunk), &got, nullptr) && got > 0) {
        partial.append(chunk, got);
        size_t lineEnd = 0;
        while ((lineEnd = partial.find('\n')) != std::string::npos) {
            lines.push_back(partial.substr(0, lineEnd));
            partial.erase(0, lineEnd + 1);
        }
    }
    return lines;
}

// Counts the event of a log line as <prefix><event> and, when it has a kind, as
// <prefix><event>.<kind> (server.connection_limit.unblocked). Returns the event's name, empty
// for a line without one; nameEnd is the place behind it.
std::string CountLogLineEvent(const std::string& prefix, const std::string& line, size_t& nameEnd) {
    const size_t at = line.find("\"event\":\"");
    if (at == std::string::npos) {
        return std::string();
    }
    const size_t nameStart = at + 9;
    nameEnd = line.find('"', nameStart);
    if (nameEnd == std::string::npos) {
        return std::string();
    }
    const std::string name = line.substr(nameStart, nameEnd - nameStart);
    CountGameEvent(prefix + name);
    const size_t kindAt = line.find("\"kind\":\"", nameEnd);
    if (kindAt != std::string::npos) {
        const size_t kindStart = kindAt + 8;
        const size_t kindEnd = line.find('"', kindStart);
        if (kindEnd != std::string::npos) {
            CountGameEvent(prefix + name + "." + line.substr(kindStart, kindEnd - kindStart));
        }
    }
    return name;
}

}  // namespace

// New lines of the second player's log since the last read: every event counted as
// second.<event> (and second.<event>.<kind>) for wait_event.
void OverlayReadSecondLog() {
    OverlayState& o = g_Overlay;
    if (!o.secondChecked) {
        o.secondChecked = true;
        o.secondLogPath = GetEnvString("FL_PROBE_SECOND_LOG");
    }
    if (o.secondLogPath.empty()) {
        return;
    }
    for (const std::string& line : ReadNewLogLines(o.secondLogPath, o.secondLog, o.secondPartial)) {
        size_t nameEnd = 0;
        CountLogLineEvent("second.", line, nameEnd);
    }
}

// New lines of the server's log since the last read: every event counted as server.<event>
// (and server.<event>.<kind>) for wait_event, counts of the chosen events and the last of them.
void OverlayReadServerLog() {
    OverlayState& o = g_Overlay;
    if (!o.serverChecked) {
        o.serverChecked = true;
        o.serverLogPath = GetEnvString("FL_PROBE_SERVER_LOG");
    }
    if (o.serverLogPath.empty()) {
        return;
    }
    const std::vector<std::string>& wanted = g_Config.overlayServerEvents;
    for (const std::string& line : ReadNewLogLines(o.serverLogPath, o.serverLog, o.serverPartial)) {
        size_t nameEnd = 0;
        const std::string name = CountLogLineEvent("server.", line, nameEnd);
        if (name.empty() || std::find(wanted.begin(), wanted.end(), name) == wanted.end()) {
            continue;
        }
        ++o.serverCounts[name];
        // The event's short fields: no frame or time, no hash ids (more than six digits),
        // no lists.
        std::string rest = line.substr(nameEnd + 1);
        rest.erase(std::remove_if(rest.begin(), rest.end(), [](char c) { return c == '"' || c == '{' || c == '}'; }),
                   rest.end());
        std::string shown;
        size_t start = 0;
        while (start < rest.size()) {
            size_t comma = rest.find(',', start);
            if (comma == std::string::npos) {
                comma = rest.size();
            }
            const std::string field = rest.substr(start, comma - start);
            start = comma + 1;
            const size_t colon = field.find(':');
            if (field.empty() || colon == std::string::npos || field.find('[') != std::string::npos ||
                field.find(']') != std::string::npos) {
                continue;
            }
            const std::string key = field.substr(0, colon);
            const std::string value = field.substr(colon + 1);
            if (key == "frame" || key == "t_s" || key == "f" || key == "t" || value.size() > 6) {
                continue;
            }
            shown += (shown.empty() ? "" : ", ") + key + " " + value;
        }
        if (shown.size() > 70) {
            shown = shown.substr(0, 70) + "...";
        }
        o.serverLast = name + (shown.empty() ? "" : " (" + shown + ")");
    }
}

// overlay_in_capture = true: the panel drawn into a captured frame at the left edge, as the
// inside position on the screen.
void ComposeOverlayInto(uint8_t* bgra, uint32_t width, uint32_t height) {
    const OverlayState& o = g_Overlay;
    if (!g_Config.overlayInCapture) {
        return;
    }
    RefreshOverlayPanel();
    if (o.bits == nullptr) {
        return;
    }
    const int left = 12;
    const int top = static_cast<int>(height) * 14 / 100;
    for (int y = 0; y < o.height; ++y) {
        const int dy = top + y;
        if (dy < 0 || dy >= static_cast<int>(height)) {
            continue;
        }
        for (int x = 0; x < o.width; ++x) {
            const int dx = left + x;
            if (dx < 0 || dx >= static_cast<int>(width)) {
                continue;
            }
            const uint8_t* s = o.bits + (static_cast<size_t>(y) * o.width + x) * 4;
            uint8_t* d = bgra + (static_cast<size_t>(dy) * width + dx) * 4;
            const int inv = 255 - s[3];
            d[0] = static_cast<uint8_t>(s[0] + d[0] * inv / 255);
            d[1] = static_cast<uint8_t>(s[1] + d[1] * inv / 255);
            d[2] = static_cast<uint8_t>(s[2] + d[2] * inv / 255);
        }
    }
}

void InstallSubInterfaceVtableHooks(void* pipelineInstance) {
    if (g_SubVtablesHooked || !pipelineInstance || g_OriginalClient) {
        return;
    }
    auto* comp = static_cast<IDAComponent*>(pipelineInstance);
    void* rpDraw = nullptr;
    if (comp->QueryInterface("1.11_IRPDraw", &rpDraw) == kGrOk && rpDraw) {
        const ptrdiff_t diff = static_cast<ptrdiff_t>(
            reinterpret_cast<uintptr_t>(rpDraw) - reinterpret_cast<uintptr_t>(pipelineInstance));
        if (diff >= 0 && diff < 4096) {
            g_RpDrawOffset = diff;
        }
        void** vtbl = *reinterpret_cast<void***>(rpDraw);
        if (vtbl && vtbl[kRpDrawSlotDrawIndexedPrimitive] !=
                        reinterpret_cast<void*>(&HookRpDraw_DrawIndexedPrimitive)) {
            g_OrigRpDraw_DrawIndexedPrimitive = reinterpret_cast<FnRpDraw_DrawIndexedPrimitive>(
                vtbl[kRpDrawSlotDrawIndexedPrimitive]);
            DWORD oldProt = 0;
            const size_t patchBytes = (kRpDrawSlotDrawIndexedPrimitive + 1) * sizeof(void*);
            if (VirtualProtect(vtbl, patchBytes, PAGE_READWRITE, &oldProt)) {
                vtbl[kRpDrawSlotDrawIndexedPrimitive] =
                    reinterpret_cast<void*>(&HookRpDraw_DrawIndexedPrimitive);
                DWORD dummy = 0;
                VirtualProtect(vtbl, patchBytes, oldProt, &dummy);
            }
        }
        static_cast<IDAComponent*>(rpDraw)->Release();
    }

    void* rpVb = nullptr;
    if (comp->QueryInterface("1.11_IRPVertexBuffer", &rpVb) == kGrOk && rpVb) {
        const ptrdiff_t diff = static_cast<ptrdiff_t>(
            reinterpret_cast<uintptr_t>(rpVb) - reinterpret_cast<uintptr_t>(pipelineInstance));
        if (diff >= 0 && diff < 4096) {
            g_RpVbOffset = diff;
        }
        void** vtbl = *reinterpret_cast<void***>(rpVb);
        if (vtbl && vtbl[kRpVbSlotSelectVB] != reinterpret_cast<void*>(&HookRpVb_SelectVB)) {
            g_OrigRpVb_CreateVB = reinterpret_cast<FnRpVb_CreateVB>(vtbl[kRpVbSlotCreateVB]);
            g_OrigRpVb_DestroyVB = reinterpret_cast<FnRpVb_DestroyVB>(vtbl[kRpVbSlotDestroyVB]);
            g_OrigRpVb_CopyVertices =
                reinterpret_cast<FnRpVb_CopyVertices>(vtbl[kRpVbSlotCopyVertices]);
            g_OrigRpVb_SelectVB = reinterpret_cast<FnRpVb_SelectVB>(vtbl[kRpVbSlotSelectVB]);
            g_OrigRpVb_GetVBInfo = reinterpret_cast<FnRpVb_GetVBInfo>(vtbl[kRpVbSlotGetVBInfo]);
            DWORD oldProt = 0;
            const size_t patchBytes = (kRpVbSlotGetVBInfo + 1) * sizeof(void*);
            if (VirtualProtect(vtbl, patchBytes, PAGE_READWRITE, &oldProt)) {
                vtbl[kRpVbSlotCreateVB] = reinterpret_cast<void*>(&HookRpVb_CreateVB);
                vtbl[kRpVbSlotDestroyVB] = reinterpret_cast<void*>(&HookRpVb_DestroyVB);
                vtbl[kRpVbSlotCopyVertices] = reinterpret_cast<void*>(&HookRpVb_CopyVertices);
                vtbl[kRpVbSlotSelectVB] = reinterpret_cast<void*>(&HookRpVb_SelectVB);
                DWORD dummy = 0;
                VirtualProtect(vtbl, patchBytes, oldProt, &dummy);
            }
        }
        static_cast<IDAComponent*>(rpVb)->Release();
    }
    g_SubVtablesHooked = true;
}

// The original's RP8.dll has the same functions as RP9.dll in the same order, with two more ahead of
// SetViewportRect and three more ahead of BeginScene. Only the frame, the scene and the camera are
// hooked: enough for steps, waits and screenshots, not for frame dissections.
bool InstallOriginalPipelineHooks(void* pipelineInstance) {
    constexpr size_t kExtraFromViewport = 2;
    constexpr size_t kExtraFromScene = 5;
    g_PipelineSelf = pipelineInstance;
    void** const vtbl = *reinterpret_cast<void***>(pipelineInstance);
    g_OrigGetPipelineState = reinterpret_cast<FnGetPipelineState>(vtbl[kSlotGetPipelineState]);
    g_OrigLockBuffer = reinterpret_cast<FnLockBuffer>(vtbl[kSlotLockBuffer]);
    g_OrigUnlockBuffer = reinterpret_cast<FnUnlockBuffer>(vtbl[kSlotUnlockBuffer]);
    ReplaceVtableSlot(pipelineInstance, kSlotCreateBuffers, reinterpret_cast<void*>(&HookCreateBuffers),
                      reinterpret_cast<void**>(&g_OrigCreateBuffers));
    ReplaceVtableSlot(pipelineInstance, kSlotSwapBuffers, reinterpret_cast<void*>(&HookSwapBuffers),
                      reinterpret_cast<void**>(&g_OrigSwapBuffers));
    ReplaceVtableSlot(pipelineInstance, kSlotSetPerspective + kExtraFromViewport,
                      reinterpret_cast<void*>(&HookSetPerspective), reinterpret_cast<void**>(&g_OrigSetPerspective));
    ReplaceVtableSlot(pipelineInstance, kSlotBeginScene + kExtraFromScene, reinterpret_cast<void*>(&HookBeginScene),
                      reinterpret_cast<void**>(&g_OrigBeginScene));
    ReplaceVtableSlot(pipelineInstance, kSlotEndScene + kExtraFromScene, reinterpret_cast<void*>(&HookEndScene),
                      reinterpret_cast<void**>(&g_OrigEndScene));
    g_VtableHooked = g_OrigCreateBuffers != nullptr && g_OrigSwapBuffers != nullptr;
    WriteLogLine(std::string("\"event\":\"vtable_hooked\",\"source\":\"original\",\"ok\":") +
                 (g_VtableHooked ? "true" : "false"));
    return g_VtableHooked;
}

bool InstallPipelineVtableHooks(void* pipelineInstance) {
    if (g_VtableHooked || !pipelineInstance) {
        return g_VtableHooked;
    }
    if (g_OriginalClient) {
        return InstallOriginalPipelineHooks(pipelineInstance);
    }
    g_PipelineSelf = pipelineInstance;
    void** vtbl = *reinterpret_cast<void***>(pipelineInstance);
    if (!vtbl) {
        return false;
    }

    g_HookedVtable = vtbl;
    g_OrigGetPipelineState = reinterpret_cast<FnGetPipelineState>(vtbl[kSlotGetPipelineState]);
    g_OrigCreateBuffers = reinterpret_cast<FnCreateBuffers>(vtbl[kSlotCreateBuffers]);
    g_OrigDestroyGpuResources =
        reinterpret_cast<FnDestroyGpuResources>(vtbl[kSlotDestroyGpuResources]);
    g_OrigClearBuffers = reinterpret_cast<FnClearBuffers>(vtbl[kSlotClearBuffers]);
    g_OrigSwapBuffers = reinterpret_cast<FnSwapBuffers>(vtbl[kSlotSwapBuffers]);
    g_OrigLockBuffer = reinterpret_cast<FnLockBuffer>(vtbl[kSlotLockBuffer]);
    g_OrigUnlockBuffer = reinterpret_cast<FnUnlockBuffer>(vtbl[kSlotUnlockBuffer]);
    g_OrigSetViewportRect = reinterpret_cast<FnSetViewportRect>(vtbl[kSlotSetViewportRect]);
    g_OrigGetViewportRect = reinterpret_cast<FnGetViewportRect>(vtbl[kSlotGetViewportRect]);
    g_OrigSetDepthRange = reinterpret_cast<FnSetDepthRange>(vtbl[kSlotSetDepthRange]);
    g_OrigGetDepthRange = reinterpret_cast<FnGetDepthRange>(vtbl[kSlotGetDepthRange]);
    g_OrigSetWorld = reinterpret_cast<FnSetWorld>(vtbl[kSlotSetWorld]);
    g_OrigGetWorld = reinterpret_cast<FnGetWorld>(vtbl[kSlotGetWorld]);
    g_OrigSetView = reinterpret_cast<FnSetView>(vtbl[kSlotSetView]);
    g_OrigGetView = reinterpret_cast<FnGetView>(vtbl[kSlotGetView]);
    g_OrigSetModelview = reinterpret_cast<FnSetModelview>(vtbl[kSlotSetModelview]);
    g_OrigSetProjection = reinterpret_cast<FnSetProjection>(vtbl[kSlotSetProjection]);
    g_OrigGetProjection = reinterpret_cast<FnGetProjection>(vtbl[kSlotGetProjection]);
    g_OrigSetLookat = reinterpret_cast<FnSetLookat>(vtbl[kSlotSetLookat]);
    g_OrigSetOrtho = reinterpret_cast<FnSetOrtho>(vtbl[kSlotSetOrtho]);
    g_OrigSetPerspective = reinterpret_cast<FnSetPerspective>(vtbl[kSlotSetPerspective]);
    g_OrigDestroyTexture = reinterpret_cast<FnDestroyTexture>(vtbl[kSlotDestroyTexture]);
    g_OrigGetTextureFormat = reinterpret_cast<FnGetTextureFormat>(vtbl[kSlotGetTextureFormat]);
    g_OrigGetTextureDim = reinterpret_cast<FnGetTextureDim>(vtbl[kSlotGetTextureDim]);
    g_OrigBeginScene = reinterpret_cast<FnBeginScene>(vtbl[kSlotBeginScene]);
    g_OrigEndScene = reinterpret_cast<FnEndScene>(vtbl[kSlotEndScene]);
    g_OrigResetRenderStates = reinterpret_cast<FnResetRenderStates>(vtbl[kSlotResetRenderStates]);
    g_OrigSetRenderState = reinterpret_cast<FnSetRenderState>(vtbl[kSlotSetRenderState]);
    g_OrigGetRenderState = reinterpret_cast<FnGetRenderState>(vtbl[kSlotGetRenderState]);
    g_OrigSetTextureStageState =
        reinterpret_cast<FnSetTextureStageState>(vtbl[kSlotSetTextureStageState]);
    g_OrigGetTextureStageState =
        reinterpret_cast<FnGetTextureStageState>(vtbl[kSlotGetTextureStageState]);
    g_OrigSetTextureStageTexture =
        reinterpret_cast<FnSetTextureStageTexture>(vtbl[kSlotSetTextureStageTexture]);
    g_OrigGetTextureStageTexture =
        reinterpret_cast<FnGetTextureStageTexture>(vtbl[kSlotGetTextureStageTexture]);
    g_OrigDrawPrimitive = reinterpret_cast<FnDrawPrimitive>(vtbl[kSlotDrawPrimitive]);
    g_OrigDrawIndexedPrimitiveUp =
        reinterpret_cast<FnDrawIndexedPrimitiveUp>(vtbl[kSlotDrawIndexedPrimitiveUp]);
    g_OrigDrawPrimitiveVB = reinterpret_cast<FnDrawPrimitiveVB>(vtbl[kSlotDrawPrimitiveVB]);
    g_OrigDrawIndexedPrimitiveVB =
        reinterpret_cast<FnDrawIndexedPrimitiveVB>(vtbl[kSlotDrawIndexedPrimitiveVB]);
    g_OrigSetWorldN = reinterpret_cast<FnSetWorldN>(vtbl[kSlotSetWorldN]);
    g_OrigSetLightEnable = reinterpret_cast<FnSetLightEnable>(vtbl[kSlotSetLightEnable]);
    g_OrigDestroyLight = reinterpret_cast<FnDestroyLight>(vtbl[kSlotDestroyLight]);

    DWORD oldProtect = 0;
    const size_t patchBytes = (kSlotSetWorldN + 1) * sizeof(void*);
    if (!VirtualProtect(vtbl, patchBytes, PAGE_READWRITE, &oldProtect)) {
        return false;
    }

    vtbl[kSlotCreateBuffers] = reinterpret_cast<void*>(&HookCreateBuffers);
    vtbl[kSlotDestroyGpuResources] = reinterpret_cast<void*>(&HookDestroyGpuResources);
    vtbl[kSlotClearBuffers] = reinterpret_cast<void*>(&HookClearBuffers);
    vtbl[kSlotSwapBuffers] = reinterpret_cast<void*>(&HookSwapBuffers);
    vtbl[kSlotSetViewportRect] = reinterpret_cast<void*>(&HookSetViewportRect);
    vtbl[kSlotSetDepthRange] = reinterpret_cast<void*>(&HookSetDepthRange);
    vtbl[kSlotSetWorld] = reinterpret_cast<void*>(&HookSetWorld);
    vtbl[kSlotSetView] = reinterpret_cast<void*>(&HookSetView);
    vtbl[kSlotSetModelview] = reinterpret_cast<void*>(&HookSetModelview);
    vtbl[kSlotSetProjection] = reinterpret_cast<void*>(&HookSetProjection);
    vtbl[kSlotSetLookat] = reinterpret_cast<void*>(&HookSetLookat);
    vtbl[kSlotSetOrtho] = reinterpret_cast<void*>(&HookSetOrtho);
    vtbl[kSlotSetPerspective] = reinterpret_cast<void*>(&HookSetPerspective);
    vtbl[kSlotDestroyTexture] = reinterpret_cast<void*>(&HookDestroyTexture);
    vtbl[kSlotBeginScene] = reinterpret_cast<void*>(&HookBeginScene);
    vtbl[kSlotEndScene] = reinterpret_cast<void*>(&HookEndScene);
    vtbl[kSlotResetRenderStates] = reinterpret_cast<void*>(&HookResetRenderStates);
    vtbl[kSlotSetRenderState] = reinterpret_cast<void*>(&HookSetRenderState);
    vtbl[kSlotSetTextureStageState] = reinterpret_cast<void*>(&HookSetTextureStageState);
    vtbl[kSlotSetTextureStageTexture] = reinterpret_cast<void*>(&HookSetTextureStageTexture);
    vtbl[kSlotDrawPrimitive] = reinterpret_cast<void*>(&HookDrawPrimitive);
    vtbl[kSlotDrawIndexedPrimitiveUp] = reinterpret_cast<void*>(&HookDrawIndexedPrimitiveUp);
    vtbl[kSlotDrawPrimitiveVB] = reinterpret_cast<void*>(&HookDrawPrimitiveVB);
    vtbl[kSlotDrawIndexedPrimitiveVB] = reinterpret_cast<void*>(&HookDrawIndexedPrimitiveVB);
    vtbl[kSlotSetWorldN] = reinterpret_cast<void*>(&HookSetWorldN);
    vtbl[kSlotSetLightEnable] = reinterpret_cast<void*>(&HookSetLightEnable);
    vtbl[kSlotDestroyLight] = reinterpret_cast<void*>(&HookDestroyLight);

    DWORD dummy = 0;
    VirtualProtect(vtbl, patchBytes, oldProtect, &dummy);
    g_VtableHooked = true;
    WriteLogLine(
        "\"event\":\"vtable_hooked\",\"slots\":[12,14,15,16,19,21,25,27,29,31,33,34,35,37,39,44,52,53,54,55,57,61,64,65,66,67,71]");
    return true;
}

}  // namespace probe
