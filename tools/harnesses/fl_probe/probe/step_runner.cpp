// step_runner.cpp -- Scenario step runner.

#include "probe_internal.h"

namespace probe {

// ---------------------------------------------------------------------------
// Scenario step runner
// ---------------------------------------------------------------------------

namespace {

void StopScenarioOnFailure(const ProbeStep& step, const char* reason) {
    g_OverlayStopText = "Stopped at step " + std::to_string(step.order) + ": " + reason;
    char msg[640];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"scenario_stopped\",\"step\":%d,\"action\":\"%s\",\"reason\":\"%s\","
                  "\"control\":\"%s\",\"control_parent\":\"%s\",\"wait_for\":\"%s\",\"frame\":%d",
                  step.order, StepActionName(step.action), reason,
                  JsonEscape(step.controlName).c_str(), JsonEscape(step.controlParent).c_str(),
                  JsonEscape(step.eventName).c_str(), g_TotalFrames);
    WriteLogLine(msg);
    g_StepIndex = g_Config.steps.size();
    RequestCleanQuit("scenario_stopped");
}

// The holders of the key focus at a key step: `"command_focus"` (s_HUDCmdMode1Filter) and
// `"key_focus"` (s_KeyFocus) as class names, "" when not set, "?" when unknown.
std::string KeyFocusJson() {
    auto describe = [](void* const* global) -> std::string {
        if (global == nullptr) {
            return "?";
        }
        void* holder = nullptr;
        if (!ReadDwordsGuarded(global, reinterpret_cast<unsigned int*>(&holder), 1)) {
            return "?";
        }
        if (holder == nullptr) {
            return "";
        }
        char name[128];
        bool unused = false;
        return ReadRttiClassName(holder, name, sizeof(name), "", &unused) ? std::string(name) : std::string("?");
    };
    return ",\"command_focus\":\"" + JsonEscape(describe(g_GameState.commandFocus)) + "\",\"key_focus\":\"" +
           JsonEscape(describe(g_GameState.keyFocus)) + "\"";
}

// The time limit of a control lookup (mouse_click with a selector, wait_control) in seconds.
double ControlTimeout(const ProbeStep& step) {
    return step.hasTimeout ? step.timeout : kDefaultControlTimeout;
}

// Starts a lookup of the step's control: sub-phase 0 checks the hover at the direct or
// remembered point (after the move), sub-phase 10 runs the sweeps, sub-phase 12 handles a
// control that is not there.
void StartLookupAttempt(const ProbeStep& step, bool first) {
    const LookupStart start = BeginControlLookup(step, first);
    if (start == LookupStart::CheckPoint) {
        // The game picks the hover object on a mouse move only, so a repeated check at the point
        // the mouse is already at goes one pixel aside.
        if (g_Lookup.x == g_VirtMouseX && g_Lookup.y == g_VirtMouseY) {
            g_Lookup.x += g_Lookup.x + 1 < g_ClientWidth ? 1 : -1;
        }
        SetVirtualMousePosition(g_Lookup.x, g_Lookup.y, true);
        g_StepSubPhase = 0;
    } else {
        g_StepSubPhase = start == LookupStart::Sweeping ? 10 : 12;
    }
    g_StepFrames = 0;
}

// wait_state moved: the player's position when the step started.
bool g_StepHasStartPos = false;

float g_StepStartPos[3] = {};

// A prompt the scenario does not answer stops the run (`prompt_open` with the dialog's text,
// then scenario_stopped with reason prompt_open) once it has been open for kPromptHoldMs real
// milliseconds while a step runs that neither clicks nor waits for a control inside it. A step
// with retry_from is left alone: its retries answer prompts that come again.
constexpr ULONGLONG kPromptHoldMs = 5000;

constexpr int kPromptCheckFrames = 10;

ULONGLONG g_PromptSinceMs = 0;

int g_PromptCheckFrame = -kPromptCheckFrames;

bool StepTargetsPrompt(const ProbeStep& step, const std::vector<OpenPrompt>& prompts) {
    if (!step.hasSelector) {
        return false;
    }
    for (const char* promptName : kPromptNames) {
        if (step.controlParent == promptName || step.controlName == promptName) {
            return true;
        }
    }
    RegistryControl rc;
    if (FindRegistryControl(step, false, rc) != RegistryFind::Found) {
        return false;
    }
    for (const OpenPrompt& prompt : prompts) {
        int depth = 0;
        for (const void* walk = rc.info.object; walk != nullptr && depth < 32; walk = Win3DParentOf(walk), ++depth) {
            if (walk == prompt.object) {
                return true;
            }
        }
    }
    return false;
}

bool CheckPromptHold(const ProbeStep& step) {
    if (g_QuitPosted || g_ProbeRole == "server" || step.retryFrom >= 0 || step.action == StepAction::Quit) {
        g_PromptSinceMs = 0;
        return false;
    }
    if (g_TotalFrames - g_PromptCheckFrame < kPromptCheckFrames) {
        return false;
    }
    g_PromptCheckFrame = g_TotalFrames;
    ResolveWin3DAccess();
    const std::vector<OpenPrompt> prompts = g_Win3D.registryOk ? FindOpenPrompts() : std::vector<OpenPrompt>();
    if (prompts.empty() || StepTargetsPrompt(step, prompts)) {
        g_PromptSinceMs = 0;
        return false;
    }
    const ULONGLONG nowMs = GetTickCount64();
    if (g_PromptSinceMs == 0) {
        g_PromptSinceMs = nowMs;
        return false;
    }
    if (nowMs - g_PromptSinceMs < kPromptHoldMs) {
        return false;
    }
    StopScenarioOnFailure(step, "prompt_open");
    return true;
}

}  // namespace

const char* StepActionName(StepAction action) {
    switch (action) {
    case StepAction::Wait: return "wait";
    case StepAction::FillMode: return "fill_mode";
    case StepAction::Screenshot: return "screenshot";
    case StepAction::FrameDissect: return "frame_dissect";
    case StepAction::VideoStart: return "video_start";
    case StepAction::VideoStop: return "video_stop";
    case StepAction::KeyDown: return "key_down";
    case StepAction::KeyUp: return "key_up";
    case StepAction::KeyTap: return "key_tap";
    case StepAction::MouseDown: return "mouse_down";
    case StepAction::MouseUp: return "mouse_up";
    case StepAction::MouseClick: return "mouse_click";
    case StepAction::MouseWheel: return "mouse_wheel";
    case StepAction::MouseMove: return "mouse_move";
    case StepAction::WaitEvent: return "wait_event";
    case StepAction::DumpControls: return "dump_controls";
    case StepAction::WaitControl: return "wait_control";
    case StepAction::TypeText: return "type_text";
    case StepAction::WaitState: return "wait_state";
    case StepAction::Scene: return "scene";
    case StepAction::Story: return "story";
    case StepAction::Quit: return "quit";
    }
    return "unknown";
}

// Ends the scenario at a failed step (on_failure = quit): logs `scenario_stopped` with the step
// and the reason, skips the remaining steps and closes the game.
// The overlay's line about a stopped scenario; the wait_state values of the current step.
std::string g_OverlayStopText;
std::string g_OverlayWaitStateText;

// Times a wait of order `order` went back to its retry_from step.
std::map<int, int> g_StepRetryCounts;

// Resets the per-step state and marks the step that starts now in the trace.
void BeginCurrentStep() {
    g_OverlayWaitStateText.clear();
    g_StepTimerStarted = false;
    g_StepStartMs = 0;
    g_StepFrames = 0;
    g_StepSceneFrames = 0;
    g_StepPhaseInitialized = false;
    g_StepSubPhase = 0;
    if (g_StepIndex < g_Config.steps.size()) {
        const ProbeStep& step = g_Config.steps[g_StepIndex];
        WriteTraceLine("\"event\":\"step\",\"step\":" + std::to_string(step.order) +
                       ",\"action\":\"" + StepActionName(step.action) + "\"");
    }
}

namespace {

// The text of type_text with the positions of the mission for `{objective}` and `{destination}`.
std::string WithMissionPositions(std::string text) {
    const auto replace = [&text](const std::string& placeholder, const float position[3]) {
        const size_t at = text.find(placeholder);
        if (at != std::string::npos) {
            text.replace(at, placeholder.size(), PositionText(position));
        }
    };
    replace("{objective}", g_ObjectivePosition);
    replace("{destination}", g_DestinationPosition);
    return text;
}

// True when the missed wait goes back to its retry_from step; counts the retry.
bool CountRetry(const ProbeStep& step) {
    if (step.retryFrom < 0 || g_StepRetryCounts[step.order] >= step.retries) {
        return false;
    }
    ++g_StepRetryCounts[step.order];
    return true;
}

void GoToRetryStep(const ProbeStep& step) {
    for (size_t i = 0; i < g_Config.steps.size(); ++i) {
        if (g_Config.steps[i].order == step.retryFrom) {
            g_StepIndex = i;
        }
    }
    BeginCurrentStep();
}

}  // namespace

void AdvanceScenarioPreSwap(void* pipeline) {
    if (!g_Config.valid) {
        return;
    }

    const ULONGLONG now = ProbeClockMs();
    if (g_StepIndex < g_Config.steps.size() && CheckPromptHold(g_Config.steps[g_StepIndex])) {
        return;
    }
    if (g_StepIndex < g_Config.steps.size() && !g_Config.stopEvent.empty() &&
        GetGameEventCount(g_Config.stopEvent) > 0) {
        StopScenarioOnFailure(g_Config.steps[g_StepIndex], "stop_event");
        return;
    }

    while (g_StepIndex < g_Config.steps.size()) {
        const ProbeStep& step = g_Config.steps[g_StepIndex];

        if (step.action == StepAction::Wait) {
            if (g_SceneFrames < step.minSceneFrames) {
                return;
            }
            if (!g_StepTimerStarted) {
                g_StepTimerStarted = true;
                g_StepStartMs = now;
                g_StepFrames = 0;
                g_StepSceneFrames = 0;
                char msg[256];
                std::snprintf(msg, sizeof(msg),
                              "\"event\":\"wait_started\",\"step\":%d,\"frames\":%d,\"scene_frames\":%d",
                              step.order, g_TotalFrames, g_SceneFrames);
                WriteLogLine(msg);
            }
            const double waitedSec = static_cast<double>(now - g_StepStartMs) / 1000.0;
            if (waitedSec < step.seconds || g_StepFrames < step.frames ||
                g_StepSceneFrames < step.sceneFrames) {
                return;
            }
            char msg[256];
            std::snprintf(msg, sizeof(msg),
                          "\"event\":\"wait_done\",\"step\":%d,\"waited_s\":%.3f,\"step_frames\":%d,\"step_scene_frames\":%d",
                          step.order, waitedSec, g_StepFrames, g_StepSceneFrames);
            WriteLogLine(msg);
            ++g_StepIndex;
            BeginCurrentStep();
            continue;
        }

        if (g_NullRenderDevice &&
            (step.action == StepAction::Screenshot || step.action == StepAction::FrameDissect ||
             step.action == StepAction::VideoStart)) {
            const char* eventName = step.action == StepAction::Screenshot     ? "screenshot"
                                    : step.action == StepAction::FrameDissect ? "frame_dissect"
                                                                               : "video_start";
            const std::string msg =
                std::string("\"event\":\"") + eventName + "\",\"step\":" + std::to_string(step.order) +
                ",\"path\":\"" + JsonEscape(ResolveOutputPath(step.path)) +
                "\",\"ok\":false,\"error\":\"no_display_adapter\",\"detail\":\"" +
                kNoDisplayAdapterDetail + "\",\"frame\":" + std::to_string(g_TotalFrames);
            WriteLogLine(msg);
            ++g_StepIndex;
            BeginCurrentStep();
            continue;
        }

        if (step.action == StepAction::Screenshot) {
            const std::string resolved = ResolveOutputPath(step.path);
            std::string annotateMode;
            for (const auto& kv : step.rawKeys) {
                if (kv.first == "annotate") annotateMode = ToLower(kv.second);
            }
            const int annotate = annotateMode == "markers" ? 4
                                 : annotateMode == "all"    ? 3
                                 : annotateMode == "both" ? 2
                                 : (annotateMode == "only" || annotateMode == "true") ? 1
                                                                                      : 0;
            const CaptureStats stats = CaptureScreenshot(pipeline, resolved, annotate);
            if (g_Config.lightCount) {
                // The value of {lights} in this picture, so that the log and the summary hold it
                // even when no once-a-second line falls between the moment and the capture.
                char lightMsg[160];
                std::snprintf(lightMsg, sizeof(lightMsg),
                              "\"event\":\"light_count\",\"at\":\"screenshot\",\"max_on\":%d,\"step\":%d,\"frame\":%d",
                              g_LightsMaxSinceCapture, step.order, g_TotalFrames);
                WriteLogLine(lightMsg);
            }
            g_LightsMaxSinceCapture = 0;
            char msg[1024];
            std::snprintf(
                msg, sizeof(msg),
                "\"event\":\"screenshot\",\"step\":%d,\"path\":\"%s\",\"ok\":%s,\"width\":%u,\"height\":%u,\"pf_id\":%u,\"fill_mode\":\"%s\",\"frame\":%d,\"scene_frame\":%d,\"non_black_pixels\":%llu,\"total_pixels\":%llu,\"mean_luma\":%.2f,\"lock_gr\":%ld,\"wic_hr\":%ld",
                step.order, JsonEscape(resolved).c_str(), stats.ok ? "true" : "false", stats.width,
                stats.height, stats.pfId,
                g_CurrentFillMode == kD3dFillWireframe ? "wireframe" : "solid", g_TotalFrames,
                g_SceneFrames, static_cast<unsigned long long>(stats.nonBlackPixels),
                static_cast<unsigned long long>(stats.totalPixels), stats.meanLuma, stats.lockResult,
                stats.wicHr);
            WriteLogLine(msg);
            ++g_StepIndex;
            BeginCurrentStep();
            continue;
        }

        if (step.action == StepAction::FrameDissect) {
            if (g_DissectCompletedThisStep) {
                g_DissectCompletedThisStep = false;
                ++g_StepIndex;
                BeginCurrentStep();
                continue;
            }
            if (!g_DissectArmed) {
                const std::string bundleDir =
                    (step.path.empty() || step.path == ".")
                        ? ResolveOutputPath("")
                        : ResolveOutputPath(step.path);
                g_DissectBundleDir = bundleDir;
                while (!g_DissectBundleDir.empty() &&
                       (g_DissectBundleDir.back() == '\\' || g_DissectBundleDir.back() == '/')) {
                    g_DissectBundleDir.pop_back();
                }
                g_DissectTmpDir = JoinPath(g_DissectBundleDir, "_tmp_stages");
                // Clean any stale capture subdirectories/files so orphan files never linger across runs.
                RemoveDirectoryTree(JoinPath(g_DissectBundleDir, "stages"));
                RemoveDirectoryTree(JoinPath(g_DissectBundleDir, "thumbs"));
                RemoveDirectoryTree(JoinPath(g_DissectBundleDir, "masks"));
                RemoveDirectoryTree(g_DissectTmpDir);
                DeleteFileA(JoinPath(g_DissectBundleDir, "final.png").c_str());
                DeleteFileA(JoinPath(g_DissectBundleDir, "assembly.mp4").c_str());
                DeleteFileA(JoinPath(g_DissectBundleDir, "frame.json").c_str());

                g_DissectStepOrder = step.order;
                g_DissectThumbW = (step.thumbWidth > 0) ? step.thumbWidth : 384;
                g_DissectThumbH = (step.thumbHeight > 0) ? step.thumbHeight : 216;
                if (g_ClientWidth > 0 && g_ClientHeight > 0 && step.thumbWidth == 384 &&
                    step.thumbHeight == 216) {
                    const uint32_t aspectH =
                        static_cast<uint32_t>(std::lround(384.0 * g_ClientHeight / g_ClientWidth));
                    g_DissectThumbH = (std::max)(64u, aspectH & ~1u);
                }
                g_DissectThumbQuality = step.thumbQuality;
                g_DissectAssemblyVideo = step.assemblyVideo;
                g_DissectAnnotate = ToLower(StepValue(step, "annotate", "false")) == "true";
                g_DissectStageOverlays = ToLower(StepValue(step, "stage_overlays", "false")) == "true";
                RemoveDirectoryTree(JoinPath(g_DissectBundleDir, "overlays"));
                DeleteFileA(JoinPath(g_DissectBundleDir, "final_annotated.png").c_str());
                g_DissectVideoW = step.videoWidth ? step.videoWidth : g_Config.videoWidth;
                g_DissectVideoH = step.videoHeight ? step.videoHeight : g_Config.videoHeight;
                g_DissectVideoFps = step.videoFps ? step.videoFps : g_Config.videoFps;
                g_DissectVideoBitrate =
                    step.videoBitrate ? step.videoBitrate : 1000000u;
                g_DissectArmed = true;
                WriteLogLine("\"event\":\"frame_dissect_armed\"");
            }
            return;
        }

        if (step.action == StepAction::FillMode) {
            g_CurrentFillMode = step.fillMode;
            if (g_OrigSetRenderState) {
                g_OrigSetRenderState(pipeline, kD3dRsFillMode, g_CurrentFillMode);
            }
            char msg[256];
            std::snprintf(msg, sizeof(msg),
                          "\"event\":\"fill_mode\",\"step\":%d,\"mode\":\"%s\",\"frame\":%d,\"scene_frame\":%d",
                          step.order, step.fillModeName.c_str(), g_TotalFrames, g_SceneFrames);
            WriteLogLine(msg);
            ++g_StepIndex;
            BeginCurrentStep();
            continue;
        }

        if (step.action == StepAction::Scene) {
            if (step.sceneAction == "pair") {
                EnterCriticalSection(&g_VideoLock);
                g_PngQueue.Flush();
                LeaveCriticalSection(&g_VideoLock);
            }
            RunSceneStep(step);
            ++g_StepIndex;
            BeginCurrentStep();
            continue;
        }

        // player_move, player_follow, player_fly, player_ring, player_target, player_shoot, protect, destroy, save_game:
        // tried every frame until the game accepts the step; a timeout counts as wait_event_timeout.
        if (step.action == StepAction::Story) {
            if (!g_StepTimerStarted) {
                g_StepTimerStarted = true;
                g_StepStartMs = now;
            }
            const double waitedSec = static_cast<double>(now - g_StepStartMs) / 1000.0;
            const bool done = RunStoryStep(step);
            if (!done && waitedSec < step.timeout) {
                return;
            }
            const bool retrying = !done && CountRetry(step);
            const char* result = done ? "story_step" : retrying ? "wait_event_missed" : "wait_event_timeout";
            const std::string what = StepValue(step, "to", StepValue(step, "object", StepValue(step, "target")));
            WriteLogLine(std::string("\"event\":\"") + result + "\",\"step\":" + std::to_string(step.order) +
                         ",\"wait_for\":\"" + step.sceneAction + "\",\"object\":\"" + JsonEscape(what) +
                         "\",\"waited_s\":" + std::to_string(waitedSec) + ",\"frame\":" + std::to_string(g_TotalFrames));
            if (retrying) {
                GoToRetryStep(step);
                continue;
            }
            if (!done && g_Config.quitOnFailure) {
                StopScenarioOnFailure(step, "wait_event_timeout");
                return;
            }
            ++g_StepIndex;
            BeginCurrentStep();
            continue;
        }

        if (step.action == StepAction::VideoStart) {
            StopVideoCaptureIfActive("restarted", step.order);
            g_VideoFrameClock = false;
            g_VideoAnnotate = false;
            g_VideoSheet = false;
            g_VideoProgressLength = 0.0;
            bool framesOnly = false;
            for (const auto& kv : step.rawKeys) {
                if (kv.first == "clock") g_VideoFrameClock = ToLower(kv.second) == "frames";
                if (kv.first == "annotate") g_VideoAnnotate = ToLower(kv.second) == "true";
                if (kv.first == "progress") g_VideoProgressLength = std::atof(kv.second.c_str());
                if (kv.first == "contact_sheet") g_VideoSheet = ToLower(kv.second) == "true";
                if (kv.first == "format") framesOnly = ToLower(kv.second) == "frames";
            }
            const std::string resolved = ResolveOutputPath(step.path);
            const uint32_t vw = step.videoWidth ? step.videoWidth : g_Config.videoWidth;
            const uint32_t vh = step.videoHeight ? step.videoHeight : g_Config.videoHeight;
            const uint32_t vfps = step.videoFps ? step.videoFps : g_Config.videoFps;
            const uint32_t vbr = step.videoBitrate ? step.videoBitrate : g_Config.videoBitrate;
            if (g_VideoFrameClock && (!g_VirtualClock || g_Config.virtualClockFps < vfps)) {
                WriteLogLine("\"event\":\"video_start\",\"ok\":false,\"error\":\"clock=frames requires virtual_clock >= video fps\"");
                RequestCleanQuit("invalid_video_clock");
                return;
            }
            if (StartVideoCapture(resolved, vw, vh, vfps, vbr, step.order, framesOnly) &&
                g_VideoFrameClock && g_Config.virtualClockPaced) {
                // Initializing Media Foundation can take several simulation ticks.
                g_PaceLastQpc = RealQpcNow();
            }
            ++g_StepIndex;
            BeginCurrentStep();
            continue;
        }

        if (step.action == StepAction::VideoStop) {
            StopVideoCaptureIfActive("step", step.order);
            ++g_StepIndex;
            BeginCurrentStep();
            continue;
        }

        if (step.action == StepAction::KeyDown) {
            if (g_HudPick == HudPick::Free && g_TotalFrames - g_HudPickSinceFrame < kHudSettleFrames) {
                return;
            }
            ApplyKeyComboList(step.keys, true);
            char msg[320];
            std::snprintf(msg, sizeof(msg),
                          "\"event\":\"key_down\",\"step\":%d,\"key\":\"%s\",\"count\":%u,\"frame\":%d",
                          step.order, JsonEscape(step.keySpec).c_str(),
                          static_cast<unsigned int>(step.keys.size()), g_TotalFrames);
            WriteLogLine(msg + KeyFocusJson());
            ++g_StepIndex;
            BeginCurrentStep();
            continue;
        }

        if (step.action == StepAction::KeyUp) {
            ApplyKeyComboList(step.keys, false);
            char msg[320];
            std::snprintf(msg, sizeof(msg),
                          "\"event\":\"key_up\",\"step\":%d,\"key\":\"%s\",\"count\":%u,\"frame\":%d",
                          step.order, JsonEscape(step.keySpec).c_str(),
                          static_cast<unsigned int>(step.keys.size()), g_TotalFrames);
            WriteLogLine(msg + KeyFocusJson());
            ++g_StepIndex;
            BeginCurrentStep();
            continue;
        }

        if (step.action == StepAction::KeyTap) {
            if (!g_StepTimerStarted && g_HudPick == HudPick::Free &&
                g_TotalFrames - g_HudPickSinceFrame < kHudSettleFrames) {
                return;
            }
            if (!g_StepTimerStarted) {
                g_StepTimerStarted = true;
                g_StepStartMs = now;
                g_StepFrames = 0;
                g_StepSceneFrames = 0;
                ApplyKeyComboList(step.keys, true);
            }
            const int needFrames = (step.frames > 0) ? step.frames : 2;
            const double waitedSec = static_cast<double>(now - g_StepStartMs) / 1000.0;
            if (g_StepFrames < needFrames || waitedSec < step.seconds) {
                return;
            }
            ApplyKeyComboList(step.keys, false);
            char msg[320];
            std::snprintf(msg, sizeof(msg),
                          "\"event\":\"key_tap\",\"step\":%d,\"key\":\"%s\",\"frames\":%d,\"frame\":%d",
                          step.order, JsonEscape(step.keySpec).c_str(), g_StepFrames, g_TotalFrames);
            WriteLogLine(msg + KeyFocusJson());
            ++g_StepIndex;
            BeginCurrentStep();
            continue;
        }

        // type_text posts one WM_CHAR per character to the game window, as TranslateMessage does
        // for a key press; the game's message pump hands it to the focused control as a
        // character event. The sub-phase counts the characters posted, one every char_frames
        // frames; the step ends two frames after the last one.
        if (step.action == StepAction::TypeText) {
            if (!g_StepTimerStarted) {
                g_StepTimerStarted = true;
                g_StepStartMs = now;
                g_StepFrames = 0;
                g_StepSceneFrames = 0;
            }
            const std::string stepText = WithMissionPositions(step.text);
            const int posted = g_StepSubPhase;
            if (posted < static_cast<int>(stepText.size())) {
                if (g_StepFrames >= posted * step.charFrames) {
                    PostTypedCharacter(static_cast<unsigned char>(stepText[static_cast<size_t>(posted)]));
                    ++g_StepSubPhase;
                }
                return;
            }
            if (g_StepFrames < posted * step.charFrames + 2) {
                return;
            }
            char msg[320];
            std::snprintf(msg, sizeof(msg),
                          "\"event\":\"type_text\",\"step\":%d,\"text\":\"%s\",\"chars\":%d,\"frame\":%d",
                          step.order, JsonEscape(stepText).c_str(), posted, g_TotalFrames);
            WriteLogLine(msg);
            ++g_StepIndex;
            BeginCurrentStep();
            continue;
        }

        if (step.action == StepAction::MouseDown) {
            if (step.hasTo) {
                int px = g_VirtMouseX;
                int py = g_VirtMouseY;
                ResolveStepPoint(step.toX, step.toY, step.coordMode, px, py);
                SetVirtualMousePosition(px, py, true);
            }
            SetVirtualMouseButton(step.mouseButton, true);
            char msg[256];
            std::snprintf(msg, sizeof(msg),
                          "\"event\":\"mouse_down\",\"step\":%d,\"button\":%d,\"x\":%d,\"y\":%d,\"frame\":%d",
                          step.order, step.mouseButton, g_VirtMouseX, g_VirtMouseY, g_TotalFrames);
            WriteLogLine(msg);
            ++g_StepIndex;
            BeginCurrentStep();
            continue;
        }

        if (step.action == StepAction::MouseWheel) {
            const int notches = std::atoi(StepValue(step, "notches", "1").c_str());
            EnterCriticalSection(&g_InputLock);
            g_VirtWheel += notches * WHEEL_DELTA;
            LeaveCriticalSection(&g_InputLock);
            char msg[160];
            std::snprintf(msg, sizeof(msg), "\"event\":\"mouse_wheel\",\"step\":%d,\"notches\":%d,\"frame\":%d",
                          step.order, notches, g_TotalFrames);
            WriteLogLine(msg);
            ++g_StepIndex;
            BeginCurrentStep();
            continue;
        }

        if (step.action == StepAction::MouseUp) {
            SetVirtualMouseButton(step.mouseButton, false);
            char msg[256];
            std::snprintf(msg, sizeof(msg),
                          "\"event\":\"mouse_up\",\"step\":%d,\"button\":%d,\"frame\":%d",
                          step.order, step.mouseButton, g_TotalFrames);
            WriteLogLine(msg);
            ++g_StepIndex;
            BeginCurrentStep();
            continue;
        }

        if (step.action == StepAction::MouseClick) {
            // character = <name ids>: waits until the person of the room can be clicked.
            const std::string characterName = StepValue(step, "character");
            int characterX = 0;
            int characterY = 0;
            if (!g_StepPhaseInitialized && !characterName.empty()) {
                if (!g_StepTimerStarted) {
                    g_StepTimerStarted = true;
                    g_StepStartMs = now;
                }
                const unsigned int nameIds = std::strtoul(characterName.c_str(), nullptr, 0);
                if (AnimationBusy(g_Animation) || g_TotalFrames - g_AnimationBusyFrame < kAnimationQuietFrames ||
                    !FindCharacterPoint(nameIds, characterX, characterY)) {
                    const double waitedSec = static_cast<double>(now - g_StepStartMs) / 1000.0;
                    if (waitedSec < ControlTimeout(step)) {
                        return;
                    }
                    if (ToLower(StepValue(step, "if_absent")) == "skip") {
                        WriteLogLine("\"event\":\"control_absent_skipped\",\"step\":" + std::to_string(step.order) +
                                     ",\"character\":" + std::to_string(nameIds) + ",\"waited_s\":" +
                                     std::to_string(waitedSec) + ",\"frame\":" + std::to_string(g_TotalFrames));
                        CountGameEvent("control_absent_skipped");
                        ++g_StepIndex;
                        BeginCurrentStep();
                        continue;
                    }
                    LogControlNotFound(step, waitedSec, 0);
                    StopScenarioOnFailure(step, "character_not_found");
                    return;
                }
            }
            if (!g_StepPhaseInitialized) {
                g_StepPhaseInitialized = true;
                g_StepTimerStarted = true;
                g_StepStartMs = now;
                g_StepFrames = 0;
                g_Lookup.startFrame = g_TotalFrames;
                g_Lookup.startRealMs = GetTickCount64();
                if (step.hasSelector) {
                    // The control's point comes from the registry or a remembered click (hover
                    // checked in sub-phase 0) or from sweeps (sub-phase 10); a lookup without a
                    // match is repeated after a pause (sub-phases 12 and 11) until the step's
                    // time limit.
                    StartLookupAttempt(step, true);
                } else if (!characterName.empty()) {
                    SetVirtualMousePosition(characterX, characterY, true);
                    g_StepSubPhase = 0;
                } else if (step.hasTo) {
                    int px = g_VirtMouseX;
                    int py = g_VirtMouseY;
                    ResolveStepPoint(step.toX, step.toY, step.coordMode, px, py);
                    SetVirtualMousePosition(px, py, true);
                    g_StepSubPhase = 0;  // wait 2 frames so hover/ray updates before press
                } else {
                    SetVirtualMouseButton(step.mouseButton, true);
                    g_StepSubPhase = 1;
                    g_StepFrames = 0;
                }
            }
            // Sub-phase 11: the pause before the next lookup of a control not found.
            if (g_StepSubPhase == 11) {
                if (g_StepFrames < kLookupRetryFrames) {
                    return;
                }
                StartLookupAttempt(step, false);
                if (g_StepSubPhase != 12) {
                    return;
                }
            }
            if (g_StepSubPhase == 10) {
                if (!AdvanceHoverSweep()) {
                    return;
                }
                const LookupResult found = ContinueControlLookup(step);
                if (found == LookupResult::Sweeping) {
                    return;
                }
                if (found == LookupResult::Point) {
                    // A sweep ends with the mouse on the point and the hover read there: the
                    // press follows at once.
                    g_StepSubPhase = 0;
                    g_StepFrames = 2;
                } else {
                    g_StepSubPhase = 12;
                }
            }
            // Sub-phase 12: nothing found. The lookup is repeated until the time limit; then
            // control_not_found fails the run, and with on_failure = quit the scenario ends here,
            // otherwise the click is skipped.
            if (g_StepSubPhase == 12) {
                const double waitedSec = static_cast<double>(now - g_StepStartMs) / 1000.0;
                // absent_if = <control>: once this other control is shown the step's control
                // cannot come any more (the page that follows a prompt a setting can switch
                // off), so the step ends at once without a click. Needs the registry; without
                // it the time limit decides.
                const std::string absentIf = StepValue(step, "absent_if");
                bool cannotCome = false;
                if (!absentIf.empty()) {
                    ProbeStep other;
                    other.controlName = absentIf;
                    other.hasSelector = true;
                    RegistryControl shown;
                    cannotCome = FindRegistryControl(other, false, shown) == RegistryFind::Found;
                }
                if (!cannotCome && waitedSec < ControlTimeout(step)) {
                    g_StepSubPhase = 11;
                    g_StepFrames = 0;
                    return;
                }
                // if_absent = skip: a control that may not come (a prompt a setting can switch
                // off) is no failure; the step ends without a click.
                if (cannotCome || ToLower(StepValue(step, "if_absent")) == "skip") {
                    WriteLogLine("\"event\":\"control_absent_skipped\",\"step\":" + std::to_string(step.order) +
                                 ",\"control\":\"" + JsonEscape(step.controlName) + "\",\"waited_s\":" +
                                 std::to_string(waitedSec) + ",\"shown_instead\":\"" +
                                 JsonEscape(cannotCome ? absentIf : std::string()) + "\",\"frame\":" +
                                 std::to_string(g_TotalFrames));
                    CountGameEvent("control_absent_skipped");
                    ++g_StepIndex;
                    BeginCurrentStep();
                    continue;
                }
                LogControlNotFound(step, waitedSec, g_Lookup.attempt);
                if (g_Config.quitOnFailure) {
                    StopScenarioOnFailure(step, "control_not_found");
                    return;
                }
                ++g_StepIndex;
                BeginCurrentStep();
                continue;
            }
            if (g_StepSubPhase == 0) {
                if (g_StepFrames < 2) {
                    return;
                }
                const CheckResult check = step.hasSelector ? ConfirmControlLookup(step) : CheckResult::Press;
                if (check != CheckResult::Press) {
                    g_StepSubPhase = check == CheckResult::Sweeping ? 10 : 11;
                    g_StepFrames = 0;
                    return;
                }
                SetVirtualMousePosition(g_VirtMouseX, g_VirtMouseY, false);
                SetVirtualMouseButton(step.mouseButton, true);
                g_StepSubPhase = 1;
                g_StepFrames = 0;
                return;
            }
            const int holdFrames = (step.frames > 0) ? step.frames : 2;
            if (g_StepFrames < holdFrames) {
                return;
            }
            SetVirtualMouseButton(step.mouseButton, false);
            char msg[320];
            std::snprintf(msg, sizeof(msg),
                          "\"event\":\"mouse_click\",\"step\":%d,\"button\":%d,\"x\":%d,\"y\":%d,\"frame\":%d,"
                          "\"step_frames\":%d,\"step_ms\":%llu,\"lookups\":%d",
                          step.order, step.mouseButton, g_VirtMouseX, g_VirtMouseY, g_TotalFrames,
                          g_TotalFrames - g_Lookup.startFrame, GetTickCount64() - g_Lookup.startRealMs,
                          step.hasSelector ? g_Lookup.attempt : 0);
            WriteLogLine(msg);
            ++g_StepIndex;
            BeginCurrentStep();
            continue;
        }

        if (step.action == StepAction::MouseMove) {
            int tx = g_VirtMouseX;
            int ty = g_VirtMouseY;
            ResolveStepPoint(step.toX, step.toY, step.coordMode, tx, ty);

            if (!g_StepPhaseInitialized) {
                g_StepPhaseInitialized = true;
                g_StepTimerStarted = true;
                g_StepStartMs = now;
                g_StepFrames = 0;
                g_StepSceneFrames = 0;
                if (step.hasFrom) {
                    ResolveStepPoint(step.fromX, step.fromY, step.coordMode, g_StepStartMouseX,
                                     g_StepStartMouseY);
                    SetVirtualMousePosition(g_StepStartMouseX, g_StepStartMouseY, true);
                } else {
                    g_StepStartMouseX = g_VirtMouseX;
                    g_StepStartMouseY = g_VirtMouseY;
                }
                char msg[256];
                std::snprintf(msg, sizeof(msg),
                              "\"event\":\"mouse_move_start\",\"step\":%d,\"from\":[%d,%d],\"to\":[%d,%d],\"seconds\":%.2f,\"frames\":%d",
                              step.order, g_StepStartMouseX, g_StepStartMouseY, tx, ty,
                              step.seconds, step.frames);
                WriteLogLine(msg);
            }

            const int minFrames = (step.frames > 0) ? step.frames : 1;
            const double waitedSec = static_cast<double>(now - g_StepStartMs) / 1000.0;
            double t = 1.0;
            if (step.seconds > 0.0) {
                const double timeFrac = waitedSec / step.seconds;
                const double frameFrac =
                    (step.frames > 0) ? static_cast<double>(g_StepFrames) / minFrames : 1.0;
                t = (std::min)(timeFrac, frameFrac);
            } else if (minFrames > 0) {
                t = static_cast<double>(g_StepFrames) / static_cast<double>(minFrames);
            }
            t = (std::max)(0.0, (std::min)(1.0, t));
            const double u =
                (step.curve == MoveCurve::Smoothstep) ? (t * t * (3.0 - 2.0 * t)) : t;

            const int curX = static_cast<int>(
                std::lround(g_StepStartMouseX + (tx - g_StepStartMouseX) * u));
            const int curY = static_cast<int>(
                std::lround(g_StepStartMouseY + (ty - g_StepStartMouseY) * u));
            const bool done = (waitedSec >= step.seconds) && (g_StepFrames >= minFrames);
            SetVirtualMousePosition(curX, curY, done);

            if (!done) {
                return;
            }
            char msg[256];
            std::snprintf(msg, sizeof(msg),
                          "\"event\":\"mouse_move_done\",\"step\":%d,\"x\":%d,\"y\":%d,\"waited_s\":%.3f,\"step_frames\":%d",
                          step.order, g_VirtMouseX, g_VirtMouseY, waitedSec, g_StepFrames);
            WriteLogLine(msg);
            ++g_StepIndex;
            BeginCurrentStep();
            continue;
        }

        if (step.action == StepAction::WaitEvent) {
            // server.<event>: the events of the server's log (multiplayer client).
            if (step.eventName.rfind("server.", 0) == 0) {
                OverlayReadServerLog();
            }
            // second.<event>: the events of the second player's log.
            if (step.eventName.rfind("second.", 0) == 0) {
                OverlayReadSecondLog();
            }
            // since_step = true: the events counted from the start of this step.
            static int eventBase = 0;
            bool sinceStep = false;
            for (const auto& kv : step.rawKeys) {
                if (kv.first == "since_step") sinceStep = ToLower(kv.second) == "true";
            }
            if (!g_StepTimerStarted) {
                eventBase = sinceStep ? GetGameEventCount(step.eventName) : 0;
                g_StepTimerStarted = true;
                g_StepStartMs = now;
                g_StepFrames = 0;
                g_StepSceneFrames = 0;
                char msg[320];
                std::snprintf(msg, sizeof(msg),
                              "\"event\":\"wait_event_started\",\"step\":%d,\"wait_for\":\"%s\",\"count\":%d,\"timeout\":%.1f,\"seen\":%d",
                              step.order, JsonEscape(step.eventName).c_str(), step.eventCount,
                              step.timeout, GetGameEventCount(step.eventName));
                WriteLogLine(msg);
            }
            const double waitedSec = static_cast<double>(now - g_StepStartMs) / 1000.0;
            const int seen = GetGameEventCount(step.eventName) - eventBase;
            const bool reached = seen >= step.eventCount;
            if (!reached && waitedSec < step.timeout) {
                return;
            }
            // A timeout fails the run (wait_event_timeout); with on_failure = quit the scenario
            // ends here, otherwise the remaining steps still run. With on_timeout = continue it
            // ends the step (wait_event_elapsed).
            // With retry_from the scenario first goes back to that step (wait_event_missed).
            const bool retrying = !reached && CountRetry(step);
            char msg[320];
            std::snprintf(msg, sizeof(msg),
                          "\"event\":\"%s\",\"step\":%d,\"wait_for\":\"%s\",\"count\":%d,\"seen\":%d,\"since_step\":%s,\"waited_s\":%.3f,\"frame\":%d",
                          reached ? "wait_event_done" : retrying ? "wait_event_missed"
                          : step.timeoutContinues ? "wait_event_elapsed" : "wait_event_timeout",
                          step.order,
                          JsonEscape(step.eventName).c_str(), step.eventCount, seen, sinceStep ? "true" : "false",
                          waitedSec, g_TotalFrames);
            WriteLogLine(msg);
            if (retrying) {
                GoToRetryStep(step);
                continue;
            }
            if (!reached && !step.timeoutContinues && g_Config.quitOnFailure) {
                StopScenarioOnFailure(step, "wait_event_timeout");
                return;
            }
            ++g_StepIndex;
            BeginCurrentStep();
            continue;
        }

        // wait_state: until every condition of the step holds (animation = none, the player's
        // speed, position, distance flown), checked every frame; a timeout fails the run as
        // wait_event_timeout does.
        if (step.action == StepAction::WaitState) {
            float pos[3] = {};
            double speed = 0.0;
            const bool needShip = step.speedBelow >= 0.0 || step.speedAbove >= 0.0 || step.hasNear || step.moved >= 0.0;
            const bool haveShip = needShip && ReadPlayerMotion(pos, speed);
            if (!g_StepTimerStarted) {
                g_StepTimerStarted = true;
                g_StepStartMs = now;
                g_StepFrames = 0;
                g_StepHasStartPos = haveShip;
                std::memcpy(g_StepStartPos, pos, sizeof(pos));
                WriteLogLine("\"event\":\"wait_state_started\",\"step\":" + std::to_string(step.order) +
                             ",\"timeout\":" + std::to_string(step.timeout) + ",\"frame\":" + std::to_string(g_TotalFrames));
            }
            if (needShip && haveShip && !g_StepHasStartPos) {
                g_StepHasStartPos = true;
                std::memcpy(g_StepStartPos, pos, sizeof(pos));
            }
            double distance = -1.0;
            double moved = -1.0;
            if (haveShip && step.hasNear) {
                const float* marker = step.nearMarker;
                const double dx = pos[0] - (marker != nullptr ? marker[0] : step.nearPoint[0]);
                const double dy = pos[1] - (marker != nullptr ? marker[1] : step.nearPoint[1]);
                const double dz = pos[2] - (marker != nullptr ? marker[2] : step.nearPoint[2]);
                distance = std::sqrt(dx * dx + dy * dy + dz * dz);
            }
            if (haveShip && g_StepHasStartPos) {
                const double dx = pos[0] - g_StepStartPos[0];
                const double dy = pos[1] - g_StepStartPos[1];
                const double dz = pos[2] - g_StepStartPos[2];
                moved = std::sqrt(dx * dx + dy * dy + dz * dz);
            }
            const bool animationOk = !step.waitNoAnimation ||
                                     (!AnimationBusy(g_Animation) &&
                                      g_TotalFrames - g_AnimationBusyFrame >= kAnimationQuietFrames);
            bool npcMuted = false;
            const bool npcKnown = step.waitNpcUnmuted && ReadNpcCommMuted(npcMuted);
            const bool npcOk = !step.waitNpcUnmuted || (npcKnown && !npcMuted);
            const bool shipOk = !needShip ||
                                (haveShip && ((step.speedBelow < 0.0 && step.speedAbove < 0.0) || g_SpeedKnown) &&
                                 (step.speedBelow < 0.0 || speed < step.speedBelow) &&
                                 (step.speedAbove < 0.0 || speed > step.speedAbove) &&
                                 (!step.hasNear || distance <= step.nearPoint[3]) &&
                                 (step.moved < 0.0 || moved >= step.moved));
            const bool hudOk = !step.waitHudPickFree || g_HudPick != HudPick::Blocked;
            bool hasTarget = false;
            const bool targetKnown = step.waitTarget >= 0 && ReadClientShipTarget(hasTarget);
            const bool targetOk = step.waitTarget < 0 || (targetKnown && hasTarget == (step.waitTarget == 1));
            std::string effectsStatus;
            std::string effectsJson;
            bool effectsOk = true;
            if (!step.waitEffects.empty()) {
                PatchActiveCamera();
                effectsOk = EvaluateEffectConditions(step.waitEffects, effectsStatus, effectsJson);
                // Once a second while the step waits: what is on the screen.
                if (!effectsOk && g_TotalFrames % 60 == 0) {
                    WriteLogLine("\"event\":\"effects_waiting\",\"step\":" + std::to_string(step.order) +
                                 ",\"status\":\"" + JsonEscape(effectsStatus) + "\",\"frame\":" +
                                 std::to_string(g_TotalFrames));
                }
            }
            const bool reached = animationOk && shipOk && hudOk && targetOk && npcOk && effectsOk;
            const double waitedSec = static_cast<double>(now - g_StepStartMs) / 1000.0;
            {
                std::string status;
                char part[96];
                if (step.waitNoAnimation) {
                    status += animationOk ? "no animation" : "animation playing";
                }
                if (step.waitHudPickFree) {
                    status += std::string(status.empty() ? "" : ", ") + (hudOk ? "HUD clicks taken" : "HUD clicks blocked");
                }
                if (step.speedAbove >= 0.0 || step.speedBelow >= 0.0) {
                    std::snprintf(part, sizeof(part), "speed %.0f m/s", g_SpeedKnown ? speed : 0.0);
                    status += std::string(status.empty() ? "" : ", ") + part;
                }
                if (step.hasNear && distance >= 0.0) {
                    std::snprintf(part, sizeof(part), "%.0f m from the point", distance);
                    status += std::string(status.empty() ? "" : ", ") + part;
                }
                if (step.moved >= 0.0) {
                    std::snprintf(part, sizeof(part), "flown %.0f of %.0f m", moved < 0.0 ? 0.0 : moved, step.moved);
                    status += std::string(status.empty() ? "" : ", ") + part;
                }
                if (step.waitTarget >= 0) {
                    status += std::string(status.empty() ? "" : ", ") + (!targetKnown ? "target unknown" : hasTarget ? "target set" : "no target");
                }
                if (step.waitNpcUnmuted) {
                    status += std::string(status.empty() ? "" : ", ") + (npcOk ? "NPC comm unmuted" : "NPC comm muted");
                }
                if (!effectsStatus.empty()) {
                    status += std::string(status.empty() ? "" : ", ") + effectsStatus;
                }
                g_OverlayWaitStateText = status;
            }
            if (!reached && waitedSec < step.timeout) {
                return;
            }
            char msg[512];
            std::snprintf(msg, sizeof(msg),
                          "\"event\":\"%s\",\"step\":%d,\"waited_s\":%.3f,\"speed\":%.1f,\"distance\":%.0f,\"moved\":%.0f,"
                          "\"letterboxed\":%d,\"camera_moving\":%s,\"fading\":%s,\"ship\":%s,\"hud_pick\":\"%s\",\"target\":\"%s\","
                          "\"npc_comm\":\"%s\",\"frame\":%d",
                          reached ? "wait_state_done" : step.timeoutContinues ? "wait_state_elapsed" : "wait_state_timeout",
                          step.order, waitedSec, speed, distance,
                          moved, g_Animation.letterboxed, g_Animation.cameraMoving ? "true" : "false",
                          g_Animation.fading ? "true" : "false",
                          haveShip ? "true" : "false",
                          g_HudPick == HudPick::Free ? "free" : g_HudPick == HudPick::Blocked ? "blocked" : "unknown",
                          !targetKnown ? "-" : hasTarget ? "set" : "none",
                          !npcKnown ? "-" : npcMuted ? "muted" : "unmuted", g_TotalFrames);
            WriteLogLine(msg);
            if (!step.waitEffects.empty()) {
                WriteLogLine("\"event\":\"effects_in_view\",\"step\":" + std::to_string(step.order) + ",\"held\":" +
                             (effectsOk ? "true" : "false") + ",\"counts\":{" + effectsJson + "},\"frame\":" +
                             std::to_string(g_TotalFrames));
            }
            if (!reached && !step.timeoutContinues && g_Config.quitOnFailure) {
                StopScenarioOnFailure(step, "wait_state_timeout");
                return;
            }
            ++g_StepIndex;
            BeginCurrentStep();
            continue;
        }

        // wait_control: until the selected control is there (state = present: in the registry,
        // active and visible with every ancestor visible) or not (absent), the registry read
        // every frame. Without registry access lookups as mouse_click's (without the press)
        // decide, one after the other. After the time limit the step goes back to step
        // retry_from, at most `retries` times; then wait_control_timeout fails the run as
        // wait_event_timeout does.
        if (step.action == StepAction::WaitControl) {
            // Separate time spent animating from a long frame that delays the control.
            // Sample once per frame, even when a fallback lookup spans several frames.
            static LONGLONG previousQpc = 0;
            static double maxFrameMs = 0.0;
            const LONGLONG qpc = RealQpcNow();
            const double frameMs = g_StepPhaseInitialized
                ? static_cast<double>(qpc - previousQpc) * 1000.0 / g_QpcFrequency : 0.0;
            previousQpc = qpc;
            if (!g_StepPhaseInitialized) {
                maxFrameMs = 0.0;
                g_StepPhaseInitialized = true;
                g_StepTimerStarted = true;
                g_StepStartMs = now;
                g_Lookup = ControlLookup();
                ResolveGameCursor();
                ResolveWin3DAccess();
                g_StepSubPhase = g_Win3D.registryOk ? 20 : 0;
                if (!g_Win3D.registryOk) {
                    StartLookupAttempt(step, true);
                }
            }
            maxFrameMs = (std::max)(maxFrameMs, frameMs);
            bool present = false;
            if (g_StepSubPhase == 20) {
                RegistryControl rc;
                present = FindRegistryControl(step, false, rc) == RegistryFind::Found;
                ++g_Lookup.attempt;
            } else if (g_StepSubPhase == 11) {
                if (g_StepFrames >= kLookupRetryFrames) {
                    StartLookupAttempt(step, false);
                }
                return;
            } else if (g_StepSubPhase == 12) {
                present = false;
            } else if (g_StepSubPhase == 0) {
                if (g_StepFrames < 2) {
                    return;
                }
                const CheckResult check = ConfirmControlLookup(step);
                if (check != CheckResult::Press) {
                    g_StepSubPhase = check == CheckResult::Sweeping ? 10 : 11;
                    g_StepFrames = 0;
                    return;
                }
                present = true;
            } else {
                if (!AdvanceHoverSweep()) {
                    return;
                }
                const LookupResult found = ContinueControlLookup(step);
                if (found == LookupResult::Sweeping) {
                    return;
                }
                present = found == LookupResult::Point;
            }
            const double waitedSec = static_cast<double>(now - g_StepStartMs) / 1000.0;
            const bool done = present != step.expectAbsent;
            if (!done && waitedSec < ControlTimeout(step)) {
                // The registry is read again on the next frame; a lookup follows after a pause.
                if (g_StepSubPhase != 20) {
                    g_StepSubPhase = 11;
                    g_StepFrames = 0;
                }
                return;
            }
            // A miss that goes back to retry_from is logged as wait_control_missed.
            const bool retrying = !done && CountRetry(step);
            char msg[560];
            std::snprintf(msg, sizeof(msg),
                          "\"event\":\"%s\",\"step\":%d,\"state\":\"%s\",\"control\":\"%s\",\"control_parent\":\"%s\","
                          "\"waited_s\":%.3f,\"last_frame_ms\":%.3f,\"max_frame_ms\":%.3f,"
                          "\"lookups\":%d,\"retries\":%d,\"frame\":%d",
                          done ? "wait_control_done" : (retrying ? "wait_control_missed" : "wait_control_timeout"),
                          step.order, step.expectAbsent ? "absent" : "present",
                          JsonEscape(step.controlName).c_str(), JsonEscape(step.controlParent).c_str(), waitedSec,
                          frameMs, maxFrameMs, g_Lookup.attempt, g_StepRetryCounts[step.order], g_TotalFrames);
            WriteLogLine(msg);
            if (retrying) {
                GoToRetryStep(step);
                continue;
            }
            if (!done && g_Config.quitOnFailure) {
                StopScenarioOnFailure(step, "wait_control_timeout");
                return;
            }
            ++g_StepIndex;
            BeginCurrentStep();
            continue;
        }

        // dump_controls: the registry's shown objects; without registry access a sweep.
        if (step.action == StepAction::DumpControls) {
            if (!g_StepPhaseInitialized) {
                g_StepPhaseInitialized = true;
                ResolveGameCursor();
                ResolveWin3DAccess();
                std::vector<RegistryControl> controls;
                if (CollectRegistryControls(controls)) {
                    DumpRegistryControls(step, controls);
                    ++g_StepIndex;
                    BeginCurrentStep();
                    continue;
                }
                StartHoverSweep(step);
            }
            if (!AdvanceHoverSweep()) {
                return;
            }
            DumpSweptControls(step.order);
            ++g_StepIndex;
            BeginCurrentStep();
            continue;
        }

        if (step.action == StepAction::Quit) {
            RequestCleanQuit("scenario_complete");
            ++g_StepIndex;
            return;
        }
    }
}

}  // namespace probe
