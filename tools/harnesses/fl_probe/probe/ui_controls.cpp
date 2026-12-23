// ui_controls.cpp -- Interface controls: hover, Win3D registry lookup, open prompts, control lookup of mouse_click and wait_control.

#include "probe_internal.h"

namespace probe {

// ---------------------------------------------------------------------------
// Interface controls through the game's own hover
// ---------------------------------------------------------------------------
//
// The interface (nav bar, dealer windows, dialogs) is a tree of Win3D objects in a 3D
// interface scene. On every mouse move the game builds the cursor ray and picks the object
// under the cursor into its hover (s_Hover in Win3D.cpp). The probe sweeps the virtual mouse
// over a grid, one point per frame, and reads the hover after each move, so it sees exactly
// what a click at that point would hit. The hover address and the member offsets it reads
// (CWin3D name and parent, CWinControl user data) come from freelancer.pdb; the class name
// comes from the object's RTTI. The game's own pick functions are not called: link-time code
// generation gives them a register calling convention that differs between builds.

Win3DAccess g_Win3D;

void ResolveWin3DAccess() {
    if (g_Win3D.resolved) {
        return;
    }
    g_Win3D.resolved = true;
    if (g_OriginalClient) {
        ResolveOriginalWin3D();
        return;
    }
    HMODULE exe = GetModuleHandleA(nullptr);
    HANDLE symHandle = reinterpret_cast<HANDLE>(static_cast<uintptr_t>(0x0F1F1F3F));
    if (SymInitialize(symHandle, GetExeDir().c_str(), FALSE)) {
        char path[MAX_PATH] = {};
        GetModuleFileNameA(exe, path, MAX_PATH);
        MODULEINFO info = {};
        K32GetModuleInformation(GetCurrentProcess(), exe, &info, sizeof(info));
        const DWORD64 base = SymLoadModuleEx(symHandle, nullptr, path, nullptr,
                                             static_cast<DWORD64>(reinterpret_cast<uintptr_t>(exe)),
                                             info.SizeOfImage, nullptr, 0);
        if (base != 0) {
            PdbGlobalSearch hover = {"s_Hover", 0};
            SymEnumSymbols(symHandle, base, "*s_Hover", FindPdbGlobal, &hover);
            g_Win3D.hover = reinterpret_cast<void* const*>(static_cast<uintptr_t>(hover.address));
            std::vector<char> symBuffer(sizeof(SYMBOL_INFO) + 256);
            auto* sym = reinterpret_cast<SYMBOL_INFO*>(symBuffer.data());
            sym->SizeOfStruct = sizeof(SYMBOL_INFO);
            sym->MaxNameLen = 255;
            if (SymGetTypeFromName(symHandle, base, "CWin3D", sym)) {
                g_Win3D.nameOffset = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"Name", 0);
                g_Win3D.parentOffset = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"m_Parent", 0);
                g_Win3D.flagsOffset = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"Flags", 0);
                g_Win3D.placementOffset = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"Placement", 0);
            }
            sym->SizeOfStruct = sizeof(SYMBOL_INFO);
            sym->MaxNameLen = 255;
            if (SymGetTypeFromName(symHandle, base, "CWinControl", sym)) {
                g_Win3D.userDataOffset =
                    PdbMemberOffset(symHandle, base, sym->TypeIndex, L"m_UserData", 0);
                g_Win3D.controlOffsetOffset = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"Offset", 0);
                g_Win3D.hitOffsetOffset = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"m_HitOffset", 0);
            }
            sym->SizeOfStruct = sizeof(SYMBOL_INFO);
            sym->MaxNameLen = 255;
            if (SymGetTypeFromName(symHandle, base, "CTextWin", sym)) {
                g_Win3D.textWidthOffset = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"m_Width", 0);
                g_Win3D.textHeightOffset = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"m_Height", 0);
            }
            sym->SizeOfStruct = sizeof(SYMBOL_INFO);
            sym->MaxNameLen = 255;
            if (SymGetTypeFromName(symHandle, base, "CBaseRichTextWin", sym)) {
                g_Win3D.richRectOffset = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"m_WorldRect", 0);
            }
            sym->SizeOfStruct = sizeof(SYMBOL_INFO);
            sym->MaxNameLen = 255;
            if (SymGetTypeFromName(symHandle, base, "CNNTextControl", sym)) {
                g_Win3D.nnTextWidthOffset = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"m_Width", 0);
                g_Win3D.nnTextHeightOffset = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"m_Height", 0);
                g_Win3D.nnTextFontStringOffset = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"m_FontString", 0);
                g_Win3D.nnTextColourOverrideOffset =
                    PdbMemberOffset(symHandle, base, sym->TypeIndex, L"m_ColourOverride", 0);
            }
            sym->SizeOfStruct = sizeof(SYMBOL_INFO);
            sym->MaxNameLen = 255;
            if (SymGetTypeFromName(symHandle, base, "CNNNavMap", sym)) {
                const long vertices = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"m_ShadeVertices", 0);
                const long winControl = PdbBaseClassOffset(symHandle, base, sym->TypeIndex, L"CWinControl");
                if (vertices >= 0 && winControl >= 0) {
                    g_Win3D.navShadeVerticesOffset = vertices - winControl;
                }
                const long items = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"m_Items", 0);
                if (items >= 0 && winControl >= 0) {
                    g_Win3D.navItemsOffset = items - winControl;
                }
            }
            sym->SizeOfStruct = sizeof(SYMBOL_INFO);
            sym->MaxNameLen = 255;
            if (SymGetTypeFromName(symHandle, base, "NavMapItem", sym)) {
                g_Win3D.navItemIdOffset = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"ID", 0);
                g_Win3D.navItemShownOffset = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"Shown", 0);
            }
            const struct {
                const char* type;
                const wchar_t* member;
                long* offset;
            } textMembers[] = {
                {"CRichTextWin", L"m_Content", &g_Win3D.richContentOffset},
                {"CTextNode", L"m_Text", &g_Win3D.textNodeTextOffset},
                {"CTextPtrNode", L"m_TextPtr", &g_Win3D.textPtrNodePtrOffset},
                {"CTextPtrNode", L"m_TextLen", &g_Win3D.textPtrNodeLenOffset},
            };
            for (const auto& member : textMembers) {
                sym->SizeOfStruct = sizeof(SYMBOL_INFO);
                sym->MaxNameLen = 255;
                if (SymGetTypeFromName(symHandle, base, member.type, sym)) {
                    *member.offset = PdbMemberOffset(symHandle, base, sym->TypeIndex, member.member, 0);
                }
            }
            sym->SizeOfStruct = sizeof(SYMBOL_INFO);
            sym->MaxNameLen = 255;
            if (SymGetTypeFromName(symHandle, base, "CHUD_ContactList", sym)) {
                // The registry holds the CWinControl part of the list, which is not its first base.
                const long labels = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"m_RowLabels", 0);
                const long winControl = PdbBaseClassOffset(symHandle, base, sym->TypeIndex, L"CWinControl");
                if (labels >= 0 && winControl >= 0) {
                    g_Win3D.contactRowLabelsOffset = labels - winControl;
                    g_Win3D.contactRowLabelsKnown = true;
                }
            }
            sym->SizeOfStruct = sizeof(SYMBOL_INFO);
            sym->MaxNameLen = 255;
            if (SymGetTypeFromName(symHandle, base, "CNNMainButton", sym)) {
                const ULONG mainType = sym->TypeIndex;
                g_Win3D.nnMainOpenOffset = PdbMemberOffset(symHandle, base, mainType, L"m_OpenButton", 0);
                g_Win3D.nnMainClosingOffset = PdbMemberOffset(symHandle, base, mainType, L"m_ClosingButton", 0);
                const long moverBase = PdbBaseClassOffset(symHandle, base, mainType, L"CButtonMover");
                sym->SizeOfStruct = sizeof(SYMBOL_INFO);
                sym->MaxNameLen = 255;
                if (moverBase >= 0 && SymGetTypeFromName(symHandle, base, "CButtonMover", sym)) {
                    const long active = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"m_Active", 0);
                    const long elapsed = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"m_Elapsed", 0);
                    const long duration = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"m_Duration", 0);
                    if (active >= 0 && elapsed >= 0 && duration >= 0) {
                        g_Win3D.nnMainMoverActiveOffset = moverBase + active;
                        g_Win3D.nnMainMoverElapsedOffset = moverBase + elapsed;
                        g_Win3D.nnMainMoverDurationOffset = moverBase + duration;
                    }
                }
            }
            sym->SizeOfStruct = sizeof(SYMBOL_INFO);
            sym->MaxNameLen = 255;
            if (SymGetTypeFromName(symHandle, base, "CSpaceCamera", sym)) {
                g_Win3D.camRotationOffset = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"WorldXform", 0);
                g_Win3D.camCenterXOffset = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"ScreenCenterX", 0);
                g_Win3D.camCenterYOffset = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"ScreenCenterY", 0);
                g_Win3D.camXScaleOffset = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"XScale", 0);
                g_Win3D.camYScaleOffset = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"YScale", 0);
            }
            PdbGlobalSearch registry = {"s_Registry", 0};
            SymEnumSymbols(symHandle, base, "*s_Registry", FindPdbGlobal, &registry);
            g_Win3D.registry = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(registry.address));
            DWORD64 camera = PdbGlobalAddress(symHandle, base, "s_Win3DSceneCamera");
            if (camera == 0) {
                camera = PdbGlobalAddress(symHandle, base, "g_Win3DSceneCamera");  // up to version 1.2
            }
            g_Win3D.camera = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(camera));
            SymUnloadModule64(symHandle, base);
        }
        SymCleanup(symHandle);
    }
    g_Win3D.ok = g_Win3D.hover != nullptr && g_Win3D.nameOffset >= 0 && g_Win3D.parentOffset >= 0;
    g_Win3D.registryOk = g_Win3D.ok && g_Win3D.registry != nullptr && g_Win3D.camera != nullptr &&
                         g_Win3D.flagsOffset >= 0 && g_Win3D.placementOffset >= 0 &&
                         g_Win3D.camRotationOffset >= 0 && g_Win3D.camCenterXOffset >= 0 &&
                         g_Win3D.camCenterYOffset >= 0 && g_Win3D.camXScaleOffset >= 0 &&
                         g_Win3D.camYScaleOffset >= 0 && g_Win3D.controlOffsetOffset >= 0 &&
                         g_Win3D.hitOffsetOffset >= 0;
    char msg[400];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"win3d_access\",\"source\":\"pdb\",\"ok\":%s,\"name\":\"0x%lx\","
                  "\"parent\":\"0x%lx\",\"user_data\":\"0x%lx\",\"registry\":%s,\"camera\":%s,"
                  "\"flags\":\"0x%lx\",\"placement\":\"0x%lx\",\"direct_lookup\":%s",
                  g_Win3D.ok ? "true" : "false", static_cast<unsigned long>(g_Win3D.nameOffset),
                  static_cast<unsigned long>(g_Win3D.parentOffset),
                  static_cast<unsigned long>(g_Win3D.userDataOffset),
                  g_Win3D.registry != nullptr ? "true" : "false", g_Win3D.camera != nullptr ? "true" : "false",
                  static_cast<unsigned long>(g_Win3D.flagsOffset),
                  static_cast<unsigned long>(g_Win3D.placementOffset), g_Win3D.registryOk ? "true" : "false");
    WriteLogLine(msg);
    // CTextNode (Common.dll) has no data before m_Text but its vtable pointer; its members are
    // not in every freelancer.pdb.
    if (g_Win3D.textNodeTextOffset < 0) {
        g_Win3D.textNodeTextOffset = 4;
    }
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"win3d_text_access\",\"nn_text_font_string\":%ld,\"rich_content\":%ld,"
                  "\"text_node_text\":%ld,\"text_ptr_node\":[%ld,%ld]",
                  g_Win3D.nnTextFontStringOffset, g_Win3D.richContentOffset, g_Win3D.textNodeTextOffset,
                  g_Win3D.textPtrNodePtrOffset, g_Win3D.textPtrNodeLenOffset);
    WriteLogLine(msg);
}

// ---------------------------------------------------------------------------
// Direct lookup through the Win3D registry
// ---------------------------------------------------------------------------
//
// Win3D keeps every interface object in a registry list (s_Registry in Win3D.cpp: a reference to a
// std::list<CWin3D*>, whose nodes are {next +0, previous +4, element +8} in a ring through the
// list's head node), which Win3DPick walks. The probe reads that list (data only; the addresses and member offsets come from
// freelancer.pdb), takes the objects that are active and visible with every ancestor visible
// (and pickable for a click), and projects each one's position (Placement.translation) to the
// screen with the interface camera s_Win3DSceneCamera. The cursor ray is the camera rotation
// times CSpaceCamera::ScreenToNearPlane's point, so a position p in camera axes lies under the
// screen point (ScreenCenterX + XScale * p.x / -p.z, ScreenCenterY + YScale * p.y / -p.z).

namespace {

constexpr unsigned char kWin3DActive = 0x01;

constexpr unsigned char kWin3DVisible = 0x02;

constexpr unsigned char kWin3DPickable = 0x08;

constexpr long kTransformTranslation = 0x24;  // Transform: rotation (3 x 3 floats), translation

constexpr int kRegistryMaxObjects = 4096;

// The probe is built with the game's _ITERATOR_DEBUG_LEVEL, so its own std::list has the same
// layout: a container proxy pointer when the level is above 0, then the head node and the size.
constexpr int kListProxyWords = static_cast<int>((sizeof(std::list<void*>) - 8) / sizeof(void*));

// The registry's objects in list order; false when the list cannot be read.
bool ReadRegistryObjects(void** out, int& count) {
    count = 0;
    __try {
        if (g_OriginalClient) {
            // The first entry is at +4 of the registry; an entry has the next one at +4, 0 at the end.
            const uint8_t* entry = *reinterpret_cast<const uint8_t* const*>(g_Win3D.registry + 4);
            while (entry != nullptr && count < kRegistryMaxObjects) {
                out[count++] = *reinterpret_cast<void* const*>(entry + 8);
                entry = *reinterpret_cast<const uint8_t* const*>(entry + 4);
            }
            return true;
        }
        const auto* list = *reinterpret_cast<const uint8_t* const* const*>(g_Win3D.registry);
        const uint8_t* const head = list[kListProxyWords];
        const uint8_t* node = *reinterpret_cast<const uint8_t* const*>(head);
        while (node != head && count < kRegistryMaxObjects) {
            out[count++] = *reinterpret_cast<void* const*>(node + 8);
            node = *reinterpret_cast<const uint8_t* const*>(node);
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

struct Win3DCameraView {
    float rotation[9];
    float centerX;
    float centerY;
    float xScale;
    float yScale;
};

bool ReadWin3DCamera(Win3DCameraView& view) {
    __try {
        std::memcpy(view.rotation, g_Win3D.camera + g_Win3D.camRotationOffset, sizeof(view.rotation));
        view.centerX = *reinterpret_cast<const float*>(g_Win3D.camera + g_Win3D.camCenterXOffset);
        view.centerY = *reinterpret_cast<const float*>(g_Win3D.camera + g_Win3D.camCenterYOffset);
        view.xScale = *reinterpret_cast<const float*>(g_Win3D.camera + g_Win3D.camXScaleOffset);
        view.yScale = *reinterpret_cast<const float*>(g_Win3D.camera + g_Win3D.camYScaleOffset);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// The screen point of an interface position; false behind the camera.
bool ProjectWin3DPoint(const Win3DCameraView& view, const float position[3], int& x, int& y) {
    double axes[3];
    for (int i = 0; i < 3; ++i) {
        axes[i] = static_cast<double>(view.rotation[i]) * position[0] +
                  static_cast<double>(view.rotation[3 + i]) * position[1] +
                  static_cast<double>(view.rotation[6 + i]) * position[2];
    }
    if (!(axes[2] < -1e-6)) {
        return false;
    }
    x = static_cast<int>(std::lround(view.centerX + view.xScale * axes[0] / -axes[2]));
    y = static_cast<int>(std::lround(view.centerY + view.yScale * axes[1] / -axes[2]));
    return true;
}

// The step's control in the registry: shown (and pickable for a click) and matching the selector.
// Of several, the first in registry order whose screen point lies within the step's region, else
// the first at most kRegionMargin pixels outside it, else the one nearest to the region's centre
// (a text button's point lies off its text while its width is not yet measured).
constexpr int kRegionMargin = 64;

// The point the mouse goes to for a registry object: its screen point, or, when that lies outside
// the step's region (the middle of a whole table, of which the region picks one row), the
// region's centre.
void DirectClickPoint(const ProbeStep& step, const RegistryControl& rc, int& x, int& y) {
    const PixelRect region = StepRegionPixels(step);
    x = rc.x;
    y = rc.y;
    if (rc.onScreen && x >= region.x0 && x < region.x1 && y >= region.y0 && y < region.y1) {
        return;
    }
    x = (region.x0 + region.x1) / 2;
    y = (region.y0 + region.y1) / 2;
}

}  // namespace

// The registry's objects; false without registry access.
bool CollectRegistryControls(std::vector<RegistryControl>& out) {
    out.clear();
    if (!g_Win3D.registryOk) {
        return false;
    }
    static void* objects[kRegistryMaxObjects];
    int count = 0;
    if (!ReadRegistryObjects(objects, count)) {
        return false;
    }
    Win3DCameraView view = {};
    const bool haveView = ReadWin3DCamera(view);
    out.reserve(static_cast<size_t>(count));
    for (int i = 0; i < count; ++i) {
        if (objects[i] == nullptr) {
            continue;
        }
        RegistryControl rc;
        rc.info.object = objects[i];
        const auto* base = static_cast<const uint8_t*>(objects[i]);
        rc.flags = base[g_Win3D.flagsOffset];
        bool chainVisible = true;
        const void* walk = objects[i];
        for (int depth = 0; walk != nullptr && depth < 32; ++depth) {
            if ((static_cast<const uint8_t*>(walk)[g_Win3D.flagsOffset] & kWin3DVisible) == 0) {
                chainVisible = false;
                break;
            }
            walk = Win3DParentOf(walk);
        }
        rc.shown = (rc.flags & kWin3DActive) != 0 && chainVisible;
        if (rc.shown && haveView) {
            float position[3];
            std::memcpy(position, base + g_Win3D.placementOffset + kTransformTranslation, sizeof(position));
            DescribeControl(rc.info);
            if (g_Win3D.richRectOffset >= 0 && RttiHasBase(objects[i], ".?AVCBaseRichTextWin@@")) {
                float rect[4];
                std::memcpy(rect, base + g_Win3D.richRectOffset, sizeof(rect));
                position[0] += (rect[2] - rect[0]) / 2.0f;
                position[1] -= (rect[1] - rect[3]) / 2.0f;
            } else if (g_Win3D.nnTextWidthOffset >= 0 && g_Win3D.nnTextHeightOffset >= 0 &&
                       RttiHasBase(objects[i], ".?AVCNNTextControl@@")) {
                float offset[3];
                std::memcpy(offset, base + g_Win3D.controlOffsetOffset, sizeof(offset));
                position[0] += offset[0] + *reinterpret_cast<const float*>(base + g_Win3D.nnTextWidthOffset) / 2.0f;
                position[1] += offset[1] - *reinterpret_cast<const float*>(base + g_Win3D.nnTextHeightOffset) / 2.0f;
                position[2] += offset[2];
            } else if (g_Win3D.textWidthOffset >= 0 && g_Win3D.textHeightOffset >= 0 &&
                       RttiHasBase(objects[i], ".?AVCTextWin@@")) {
                position[0] += *reinterpret_cast<const float*>(base + g_Win3D.textWidthOffset) / 2.0f;
                position[1] -= *reinterpret_cast<const float*>(base + g_Win3D.textHeightOffset) / 2.0f;
            } else if (rc.info.isWinControl) {
                float offset[3];
                float hitOffset[3];
                std::memcpy(offset, base + g_Win3D.controlOffsetOffset, sizeof(offset));
                std::memcpy(hitOffset, base + g_Win3D.hitOffsetOffset, sizeof(hitOffset));
                for (int axis = 0; axis < 3; ++axis) {
                    position[axis] += offset[axis] + hitOffset[axis];
                }
            }
            rc.onScreen = ProjectWin3DPoint(view, position, rc.x, rc.y);
            rc.x += HudShiftPixels(objects[i]);
        }
        out.push_back(rc);
    }
    return true;
}

RegistryFind FindRegistryControl(const ProbeStep& step, bool pickable, RegistryControl& found) {
    std::vector<RegistryControl> controls;
    if (!CollectRegistryControls(controls)) {
        return RegistryFind::Unavailable;
    }
    const PixelRect region = StepRegionPixels(step);
    auto within = [&region](const RegistryControl& rc, int margin) {
        return rc.onScreen && rc.x >= region.x0 - margin && rc.x < region.x1 + margin && rc.y >= region.y0 - margin &&
               rc.y < region.y1 + margin;
    };
    auto distance = [&region](const RegistryControl& rc) {
        const double dx = rc.x - (region.x0 + region.x1) / 2.0;
        const double dy = rc.y - (region.y0 + region.y1) / 2.0;
        return dx * dx + dy * dy;
    };
    const RegistryControl* best = nullptr;
    int bestRank = 3;
    for (const RegistryControl& rc : controls) {
        if (!rc.shown || (pickable && (rc.flags & kWin3DPickable) == 0) || !ControlMatches(rc.info, step)) {
            continue;
        }
        // A table counts once it holds min_rows entries (a server list filled by the enumeration).
        if (step.minRows > 0 && ReadTableEntryRows(rc.info.object) < step.minRows) {
            continue;
        }
        const int rank = within(rc, 0) ? 0 : within(rc, kRegionMargin) ? 1 : 2;
        if (rank < bestRank || (rank == 2 && bestRank == 2 && distance(rc) < distance(*best))) {
            best = &rc;
            bestRank = rank;
            if (rank == 0) {
                break;
            }
        }
    }
    if (best == nullptr) {
        return RegistryFind::Absent;
    }
    found = *best;
    return RegistryFind::Found;
}

// dump_controls from the registry: every object with its flags, screen point and text. With a
// selector (control, control_class, control_parent, control_data) only the matching objects;
// the head has their number (`matched`) and the shown ones among them (`matched_shown`). The label
// of the step is the `kind` of its `control` lines; a table also has its number of entries (`rows`).
void DumpRegistryControls(const ProbeStep& step, const std::vector<RegistryControl>& controls) {
    Win3DCameraView view = {};
    ReadWin3DCamera(view);
    const bool selective = !step.controlName.empty() || !step.controlClass.empty() ||
                           !step.controlParent.empty() || step.hasControlData ||
                           !step.controlText.empty() || step.controlGrey >= 0;
    int shown = 0;
    int matched = 0;
    int matchedShown = 0;
    std::vector<ControlInfo> infos;
    std::vector<const RegistryControl*> listed;
    for (const RegistryControl& rc : controls) {
        shown += rc.shown ? 1 : 0;
        ControlInfo info = rc.info;
        DescribeControl(info);
        if (selective && !ControlMatches(info, step)) {
            continue;
        }
        ++matched;
        matchedShown += rc.shown ? 1 : 0;
        infos.push_back(info);
        listed.push_back(&rc);
    }
    char head[480];
    std::snprintf(head, sizeof(head),
                  "\"event\":\"dump_controls\",\"step\":%d,\"source\":\"registry\",\"ok\":true,\"count\":%d,"
                  "\"matched\":%d,\"matched_shown\":%d,"
                  "\"registry_objects\":%u,\"camera\":{\"center\":[%.1f,%.1f],\"scale\":[%.2f,%.2f],"
                  "\"rotation_diagonal\":[%.3f,%.3f,%.3f]},\"frame\":%d",
                  step.order, shown, matched, matchedShown, static_cast<unsigned>(controls.size()), view.centerX,
                  view.centerY, view.xScale, view.yScale, view.rotation[0], view.rotation[4], view.rotation[8],
                  g_TotalFrames);
    WriteLogLine(head);
    const std::string kind = step.dumpLabel.empty() ? "" : "\"kind\":\"" + JsonEscape(step.dumpLabel) + "\",";
    for (size_t i = 0; i < listed.size(); ++i) {
        const RegistryControl& rc = *listed[i];
        ControlInfo& info = infos[i];
        info.minX = info.maxX = rc.x;
        info.minY = info.maxY = rc.y;
        info.hits = 0;
        const std::string text = rc.info.object != nullptr ? ControlText(rc.info.object) : std::string();
        const int rows = info.className == "CUIFastTable" ? ReadTableEntryRows(rc.info.object) : -1;
        const std::string entries = rows >= 0 ? ",\"rows\":" + std::to_string(rows) : "";
        WriteLogLine("\"event\":\"control\",\"step\":" + std::to_string(step.order) + "," + kind +
                     ControlJson(info, rc.x, rc.y) + ",\"flags\":" + std::to_string(rc.flags) +
                     ",\"shown\":" + (rc.shown ? "true" : "false") + ",\"on_screen\":" +
                     (rc.onScreen ? "true" : "false") + ",\"grey\":" +
                     (ControlGrey(rc.info.object) == 1 ? "true" : "false") + ",\"text\":\"" + JsonEscape(text) + "\"" + entries);
    }
}

// ---------------------------------------------------------------------------
// Open prompts
// ---------------------------------------------------------------------------
namespace {

constexpr size_t kPromptTextMaxChars = 400;

// Whether size bytes at address lie in committed, readable memory (a check before a read of a
// pointer that may be stale, so that the fault log is not woken).
bool IsCommittedReadable(uintptr_t address, size_t size) {
    if (address < 0x10000) {
        return false;
    }
    MEMORY_BASIC_INFORMATION mbi = {};
    if (VirtualQuery(reinterpret_cast<const void*>(address), &mbi, sizeof(mbi)) == 0 || mbi.State != MEM_COMMIT ||
        (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) != 0) {
        return false;
    }
    const uintptr_t end = reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
    return address + size <= end;
}

// Copies at most limit characters of a wide text into buffer (terminated); false when unreadable.
bool CopyWideTextGuarded(const wchar_t* text, wchar_t* buffer, size_t limit) {
    buffer[0] = L'\0';
    __try {
        size_t i = 0;
        for (; i < limit && text != nullptr && text[i] != L'\0'; ++i) {
            buffer[i] = text[i];
        }
        buffer[i] = L'\0';
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        buffer[0] = L'\0';
        return false;
    }
}

// At most maxChars characters of a wide text, as UTF-8; "" when unreadable.
std::string ReadWideTextGuarded(const wchar_t* text, size_t maxChars) {
    wchar_t buffer[kPromptTextMaxChars + 1] = {};
    if (!CopyWideTextGuarded(text, buffer, (std::min)(maxChars, kPromptTextMaxChars))) {
        return std::string();
    }
    return WideToUtf8(buffer);
}

// The characters of a game std::wstring. The probe is built with the game's
// _ITERATOR_DEBUG_LEVEL, so its own std::wstring has the same layout: a container proxy pointer
// when the level is above 0, then 8 inline characters or a pointer, the size and the capacity.
constexpr int kWstringProxyWords = static_cast<int>((sizeof(std::wstring) - 24) / sizeof(void*));

std::string ReadStdWstring(const uint8_t* str) {
    unsigned int words[7] = {};
    if (str == nullptr || !ReadDwordsGuarded(str, words, 6 + kWstringProxyWords)) {
        return std::string();
    }
    const unsigned int* body = words + kWstringProxyWords;
    const size_t size = body[4];
    const size_t capacity = body[5];
    const wchar_t* chars = capacity >= 8 ? reinterpret_cast<const wchar_t*>(static_cast<uintptr_t>(body[0]))
                                         : reinterpret_cast<const wchar_t*>(str + kWstringProxyWords * 4);
    return ReadWideTextGuarded(chars, (std::min)(size, kPromptTextMaxChars));
}

}  // namespace

// Whether a text control is drawn in an override colour: 1 or 0, -1 for any other control.
int ControlGrey(const void* object) {
    if (object == nullptr || g_Win3D.nnTextColourOverrideOffset < 0 || !RttiHasBase(object, ".?AVCNNTextControl@@")) {
        return -1;
    }
    return *(static_cast<const uint8_t*>(object) + g_Win3D.nnTextColourOverrideOffset) != 0 ? 1 : 0;
}

// The text of a control: a CNNTextControl's, or the text nodes of a CRichTextWin's content.
std::string ControlText(const void* object) {
    const auto* base = static_cast<const uint8_t*>(object);
    if (g_Win3D.nnTextFontStringOffset >= 0 && RttiHasBase(object, ".?AVCNNTextControl@@")) {
        // The text is the first member of a FontString.
        unsigned int fontString = 0;
        // A contact row's name text shows the list's row label (CHUD_ContactList::m_RowLabels).
        const std::string name = Win3DNameOf(object);
        const void* list = Win3DParentOf(object);
        if (g_Win3D.contactRowLabelsKnown && name.rfind("ContactListNameText", 0) == 0 && list != nullptr &&
            RttiHasBase(list, ".?AVCHUD_ContactList@@")) {
            const int row = std::atoi(name.c_str() + 19);
            unsigned int label = 0;
            if (row >= 0 && row < 8 &&
                ReadDwordsGuarded(static_cast<const uint8_t*>(list) + g_Win3D.contactRowLabelsOffset + row * 4, &label, 1) &&
                IsCommittedReadable(label, sizeof(std::wstring))) {
                return ReadStdWstring(reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(label)));
            }
        }
        if (ReadDwordsGuarded(base + g_Win3D.nnTextFontStringOffset, &fontString, 1)) {
            return ReadStdWstring(reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(fontString)));
        }
        return std::string();
    }
    if (g_Win3D.richContentOffset < 0 || !RttiHasBase(object, ".?AVCRichTextWin@@")) {
        return std::string();
    }
    std::string out;
    unsigned int head = 0;
    if (!ReadDwordsGuarded(base + g_Win3D.richContentOffset + 4, &head, 1) || head == 0) {
        return out;
    }
    // The cells from the one after the head round to the head.
    unsigned int at = 0;
    ReadDwordsGuarded(reinterpret_cast<const void*>(static_cast<uintptr_t>(head)), &at, 1);
    for (int i = 0; i < 256 && at != 0 && at != head; ++i) {
        unsigned int cell[3] = {};  // next, previous, node
        if (!ReadDwordsGuarded(reinterpret_cast<const void*>(static_cast<uintptr_t>(at)), cell, 3)) {
            break;
        }
        at = cell[0];
        if (cell[2] == 0) {
            continue;
        }
        const auto* node = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(cell[2]));
        if (RttiHasBase(node, ".?AVCParagraphNode@@")) {
            out += out.empty() || out.back() == ' ' ? "" : " ";
        } else if (g_Win3D.textNodeTextOffset >= 0 && RttiHasBase(node, ".?AVCTextNode@@")) {
            out += ReadStdWstring(node + g_Win3D.textNodeTextOffset);
        } else if (g_Win3D.textPtrNodePtrOffset >= 0 && g_Win3D.textPtrNodeLenOffset >= 0 &&
                   RttiHasBase(node, ".?AVCTextPtrNode@@")) {
            unsigned int words[2] = {};
            ReadDwordsGuarded(node + g_Win3D.textPtrNodePtrOffset, &words[0], 1);
            ReadDwordsGuarded(node + g_Win3D.textPtrNodeLenOffset, &words[1], 1);
            const int len = static_cast<int>(words[1]);
            out += ReadWideTextGuarded(reinterpret_cast<const wchar_t*>(static_cast<uintptr_t>(words[0])),
                                       len < 0 ? kPromptTextMaxChars : static_cast<size_t>(len));
        }
        if (out.size() >= kPromptTextMaxChars) {
            break;
        }
    }
    return out;
}

namespace {

}  // namespace

// The shown prompts with the texts of their visible controls (" | " between controls).
std::vector<OpenPrompt> FindOpenPrompts() {
    std::vector<OpenPrompt> prompts;
    ResolveWin3DAccess();
    std::vector<RegistryControl> controls;
    if (!CollectRegistryControls(controls)) {
        return prompts;
    }
    for (const RegistryControl& rc : controls) {
        if (!rc.shown) {
            continue;
        }
        const std::string name = Win3DNameOf(rc.info.object);
        for (const char* promptName : kPromptNames) {
            if (name == promptName) {
                OpenPrompt prompt;
                prompt.object = rc.info.object;
                prompt.name = name;
                prompts.push_back(prompt);
            }
        }
    }
    for (OpenPrompt& prompt : prompts) {
        // Children that show text need not be active (a text window takes no input): visible.
        for (const RegistryControl& rc : controls) {
            if ((rc.flags & kWin3DVisible) == 0 || rc.info.object == prompt.object) {
                continue;
            }
            bool inside = false;
            int depth = 0;
            for (const void* walk = Win3DParentOf(rc.info.object); walk != nullptr && depth < 32;
                 walk = Win3DParentOf(walk), ++depth) {
                inside = inside || walk == prompt.object;
            }
            const std::string text = inside ? ControlText(rc.info.object) : std::string();
            if (!text.empty()) {
                prompt.text += (prompt.text.empty() ? "" : " | ") + text;
            }
        }
    }
    return prompts;
}

// Logs `prompt_open` (dialog name and text) for each open prompt; the number of them.
size_t LogOpenPrompts(const char* when, int stepOrder) {
    ResolveWin3DAccess();
    if (!g_Win3D.registryOk) {
        return 0;
    }
    const std::vector<OpenPrompt> prompts = FindOpenPrompts();
    for (const OpenPrompt& prompt : prompts) {
        WriteLogLine("\"event\":\"prompt_open\",\"when\":\"" + std::string(when) + "\",\"step\":" +
                     std::to_string(stepOrder) + ",\"name\":\"" + JsonEscape(prompt.name) + "\",\"text\":\"" +
                     JsonEscape(prompt.text) + "\",\"frame\":" + std::to_string(g_TotalFrames));
    }
    return prompts.size();
}

// ---------------------------------------------------------------------------
// Control lookup of mouse_click and wait_control
// ---------------------------------------------------------------------------
//
// With control_lookup = fast a lookup goes on until one way finds the control:
// - direct: the object in the registry. The mouse goes to its screen point and the game's hover is
//   checked two frames later.
// - spiral: points on square rings around the direct point, when another control covers it or its
//   shape does not reach there.
// - remembered: without the registry, the point of an earlier click with the same selector.
// - scan: the step's region at four times the grid spacing, then at the spacing itself
//   (scan_full). With the registry a scan runs only after kScanAfterSeconds, at every kScanEvery-th
//   lookup, for the case that the registry and the hover disagree.
// control_lookup = full scans every point of the step's grid.
namespace {

constexpr int kCoarseGridFactor = 4;

constexpr int kFullSweepEvery = 4;

constexpr int kScanEvery = 16;

constexpr double kScanAfterSeconds = 5.0;

constexpr int kSpiralSpacing = 8;

constexpr int kSpiralRings = 6;

std::map<std::string, std::pair<int, int>> g_RememberedControlPoints;

const char* LookupStageName(LookupStage stage) {
    switch (stage) {
    case LookupStage::Direct: return "direct";
    case LookupStage::Spiral: return "spiral";
    case LookupStage::Remembered: return "remembered";
    case LookupStage::Coarse: return "scan";
    case LookupStage::Full: return "scan_full";
    }
    return "?";
}

std::string ControlSelectorKey(const ProbeStep& step) {
    return ToLower(step.controlName) + "|" + ToLower(step.controlClass) + "|" + ToLower(step.controlParent) + "|" +
           (step.hasControlData ? std::to_string(step.controlData) : std::string("-")) + "|" +
           ToLower(step.controlText) + "|" + std::to_string(step.controlGrey);
}

// A scan of the step's region: coarse (four times the step's spacing) or full (its spacing).
void StartScan(const ProbeStep& step, bool full) {
    g_Lookup.stage = full ? LookupStage::Full : LookupStage::Coarse;
    StartHoverSweepGrid(step, full ? step.grid : step.grid * kCoarseGridFactor, StepRegionPixels(step));
    g_Sweep.stopAt = &step;
}

// The spiral around the direct point: square rings kSpiralSpacing pixels apart.
void StartSpiralSweep() {
    g_Lookup.stage = LookupStage::Spiral;
    g_Sweep = HoverSweep();
    UpdateClientDimensionsFromWindow();
    const int cx = g_Lookup.x;
    const int cy = g_Lookup.y;
    auto add = [](int x, int y) {
        if (x >= 0 && y >= 0 && x < g_ClientWidth && y < g_ClientHeight) {
            g_Sweep.points.emplace_back(x, y);
        }
    };
    for (int ring = 1; ring <= kSpiralRings; ++ring) {
        const int r = ring * kSpiralSpacing;
        for (int i = -ring; i < ring; ++i) add(cx + i * kSpiralSpacing, cy - r);
        for (int i = -ring; i < ring; ++i) add(cx + r, cy + i * kSpiralSpacing);
        for (int i = ring; i > -ring; --i) add(cx + i * kSpiralSpacing, cy + r);
        for (int i = ring; i > -ring; --i) add(cx - r, cy + i * kSpiralSpacing);
    }
    g_Sweep.stopObject = g_Lookup.target;
}

void LogControlTarget(const ProbeStep& step) {
    ControlInfo& info = g_Lookup.info;
    DescribeControl(info);
    if (g_Lookup.stage != LookupStage::Coarse && g_Lookup.stage != LookupStage::Full) {
        info.minX = info.maxX = g_Lookup.x;
        info.minY = info.maxY = g_Lookup.y;
        info.hits = 1;
    }
    WriteLogLine("\"event\":\"control_target\",\"step\":" + std::to_string(step.order) + "," +
                 ControlJson(info, g_Lookup.x, g_Lookup.y) + ",\"method\":\"" + LookupStageName(g_Lookup.stage) +
                 "\",\"move_counts\":" + std::to_string(MouseMoveCounts()) +
                 ",\"lookups\":" + std::to_string(g_Lookup.attempt) + ",\"frame\":" +
                 std::to_string(g_TotalFrames));
}

// settle = true: a control is clicked once it has come to rest: the same object at the same
// screen point, within the window, as at the lookup before (kLookupRetryFrames frames earlier; a
// sliding page or bar moves it), and no letterboxed sequence, room camera move or main menu
// animation running (the game ignores clicks then).
struct SettleState {
    const void* object = nullptr;
    int x = 0;
    int y = 0;
    int frame = -1;
};

SettleState g_Settle;

int g_UnsettledLookups = 0;

bool ControlSettled(const RegistryControl& rc) {
    const bool busy = g_Animation.letterboxed > 0 || g_Animation.cameraMoving || g_Animation.menuAnimating;
    const bool same = g_Settle.object == rc.info.object && g_Settle.x == rc.x && g_Settle.y == rc.y &&
                      g_Settle.frame >= 0 && g_TotalFrames - g_Settle.frame <= kLookupRetryFrames + 4;
    g_Settle.object = rc.info.object;
    g_Settle.x = rc.x;
    g_Settle.y = rc.y;
    g_Settle.frame = g_TotalFrames;
    if (same && !busy && rc.onScreen) {
        return true;
    }
    ++g_UnsettledLookups;
    return false;
}

// Starts a lookup of the step's control: the first of the step (`first`) or a repeated one.
// CheckPoint: the caller moves the mouse to (g_Lookup.x, g_Lookup.y) and checks the hover there
// two frames later; Sweeping: a sweep has started; Absent: the control is not in the registry.
// A control of the space HUD (an ancestor named HUD_...): the HUD ignores picks and clicks
// while HUDIsMousePickBlocked holds (ReadHudPick).
bool IsHudControl(const void* object) {
    for (const void* walk = object; walk != nullptr; walk = Win3DParentOf(walk)) {
        if (Win3DNameOf(walk).rfind("HUD_", 0) == 0) {
            return true;
        }
    }
    return false;
}

// The step that waits for the HUD's pick (hud_pick_wait, logged once), and since when.
int g_HudWaitStep = -1;

ULONGLONG g_HudWaitStartMs = 0;

int g_HudWaitStartFrame = 0;

constexpr int kDirectRechecks = 15;

}  // namespace

ControlLookup g_Lookup;

// Logs `control_not_found` for a step whose control did not appear within its time limit.
void LogControlNotFound(const ProbeStep& step, double waitedSec, int attempts) {
    char msg[700];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"control_not_found\",\"step\":%d,\"control\":\"%s\",\"control_class\":\"%s\","
                  "\"control_parent\":\"%s\",\"control_data\":%lld,\"waited_s\":%.1f,\"attempts\":%d,"
                  "\"win3d_ok\":%s,\"direct_lookup\":%s,\"frame\":%d",
                  step.order, JsonEscape(step.controlName).c_str(), JsonEscape(step.controlClass).c_str(),
                  JsonEscape(step.controlParent).c_str(), step.hasControlData ? step.controlData : -1LL,
                  waitedSec, attempts, g_Win3D.ok ? "true" : "false", g_Win3D.registryOk ? "true" : "false",
                  g_TotalFrames);
    WriteLogLine(msg);
}

// The screen point of the person with these name ids in the room: the middle of the CHotspot
// (s_Hotspots in Hotspot.cpp) whose owner is that CCharacterObject. False while the person is not
// in the room or takes no clicks.
bool FindCharacterPoint(unsigned int nameIds, int& x, int& y) {
    struct Access {
        const uint8_t* hotspots = nullptr;
        long owner = -1;
        long enabled = -1;
        long rect = -1;
        long names = -1;
    };
    static const Access access = [] {
        Access a;
        HMODULE exe = GetModuleHandleA(nullptr);
        a.hotspots = reinterpret_cast<const uint8_t*>(ResolvePdbGlobalAddress(exe, "s_Hotspots"));
        HANDLE symHandle = reinterpret_cast<HANDLE>(static_cast<uintptr_t>(0x0F1F1F5F));
        if (SymInitialize(symHandle, GetExeDir().c_str(), FALSE)) {
            char path[MAX_PATH] = {};
            GetModuleFileNameA(exe, path, MAX_PATH);
            MODULEINFO info = {};
            K32GetModuleInformation(GetCurrentProcess(), exe, &info, sizeof(info));
            const DWORD64 base = SymLoadModuleEx(symHandle, nullptr, path, nullptr,
                                                 static_cast<DWORD64>(reinterpret_cast<uintptr_t>(exe)),
                                                 info.SizeOfImage, nullptr, 0);
            std::vector<char> symBuffer(sizeof(SYMBOL_INFO) + 256);
            auto* sym = reinterpret_cast<SYMBOL_INFO*>(symBuffer.data());
            auto member = [&](const char* type, const wchar_t* name) {
                sym->SizeOfStruct = sizeof(SYMBOL_INFO);
                sym->MaxNameLen = 255;
                return SymGetTypeFromName(symHandle, base, type, sym)
                           ? PdbMemberOffset(symHandle, base, sym->TypeIndex, name, 0)
                           : -1;
            };
            a.owner = member("CHotspot", L"Owner");
            a.enabled = member("CHotspot", L"Enabled");
            a.rect = member("CHotspot", L"ScreenRect");
            const long props = member("CCharacterObject", L"m_Props");
            const long names = member("CharacterProperties", L"NameIDs");
            a.names = props >= 0 && names >= 0 ? props + names : -1;
            SymUnloadModule64(symHandle, base);
            SymCleanup(symHandle);
        }
        WriteLogLine(std::string("\"event\":\"character_access\",\"ok\":") +
                     (a.hotspots != nullptr && a.owner >= 0 && a.enabled >= 0 && a.rect >= 0 && a.names >= 0
                          ? "true" : "false"));
        return a;
    }();
    if (access.hotspots == nullptr || access.owner < 0 || access.enabled < 0 || access.rect < 0 || access.names < 0) {
        return false;
    }
    unsigned int head = 0;
    unsigned int node = 0;
    if (!ReadDwordsGuarded(access.hotspots + kListProxyWords * sizeof(void*), &head, 1) ||
        !ReadDwordsGuarded(reinterpret_cast<const void*>(static_cast<uintptr_t>(head)), &node, 1)) {
        return false;
    }
    for (int i = 0; i < 256 && node != head; ++i) {
        unsigned int links[3] = {};
        unsigned int owner = 0;
        unsigned int enabled = 0;
        unsigned int names = 0;
        unsigned int rect[4] = {};  // left, top, width, height
        if (!ReadDwordsGuarded(reinterpret_cast<const void*>(static_cast<uintptr_t>(node)), links, 3)) {
            return false;
        }
        const auto* hotspot = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(links[2]));
        if (ReadDwordsGuarded(hotspot + access.owner, &owner, 1) &&
            ReadDwordsGuarded(hotspot + access.enabled, &enabled, 1) &&
            ReadDwordsGuarded(hotspot + access.rect, rect, 4) &&
            ReadDwordsGuarded(reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(owner)) + access.names, &names, 1) &&
            names == nameIds && (enabled & 0xFFu) != 0 && static_cast<int>(rect[2]) > 0 &&
            static_cast<int>(rect[3]) > 0) {
            x = static_cast<int>(rect[0]) + static_cast<int>(rect[2]) / 2;
            y = static_cast<int>(rect[1]) + static_cast<int>(rect[3]) / 2;
            UpdateClientDimensionsFromWindow();
            return x >= 0 && y >= 0 && x < g_ClientWidth && y < g_ClientHeight;
        }
        node = links[0];
    }
    return false;
}

LookupStart BeginControlLookup(const ProbeStep& step, bool first) {
    const ControlLookup previous = g_Lookup;
    g_Lookup = ControlLookup();
    g_Lookup.attempt = first ? 1 : previous.attempt + 1;
    g_Lookup.startFrame = first ? g_TotalFrames : previous.startFrame;
    g_Lookup.startRealMs = first ? GetTickCount64() : previous.startRealMs;
    g_Lookup.directRechecks = first ? 0 : previous.directRechecks;
    ResolveGameCursor();
    ResolveWin3DAccess();
    if (!g_Config.controlLookupFast) {
        StartScan(step, true);
        return LookupStart::Sweeping;
    }
    RegistryControl rc;
    const RegistryFind registry = FindRegistryControl(step, true, rc);
    if (registry == RegistryFind::Found && step.settle && !ControlSettled(rc)) {
        return LookupStart::Unsettled;
    }
    // A HUD control while the HUD's pick is blocked: looked up again until the pick is free or
    // the step's time limit is reached.
    if (registry == RegistryFind::Found && g_HudPick == HudPick::Blocked && IsHudControl(rc.info.object)) {
        if (g_HudWaitStep != step.order) {
            g_HudWaitStep = step.order;
            g_HudWaitStartMs = GetTickCount64();
            g_HudWaitStartFrame = g_TotalFrames;
            WriteLogLine("\"event\":\"hud_pick_wait\",\"step\":" + std::to_string(step.order) + ",\"reason\":\"" +
                         g_HudPickReason + "\",\"frame\":" + std::to_string(g_TotalFrames));
        }
        return LookupStart::Unsettled;
    }
    if (registry == RegistryFind::Found && g_HudWaitStep == step.order) {
        WriteLogLine("\"event\":\"hud_pick_wait_done\",\"step\":" + std::to_string(step.order) + ",\"waited_ms\":" +
                     std::to_string(GetTickCount64() - g_HudWaitStartMs) + ",\"frames\":" +
                     std::to_string(g_TotalFrames - g_HudWaitStartFrame) + ",\"frame\":" +
                     std::to_string(g_TotalFrames));
        g_HudWaitStep = -1;
    }
    if (registry == RegistryFind::Found) {
        g_Lookup.stage = LookupStage::Direct;
        g_Lookup.target = rc.info.object;
        g_Lookup.info = rc.info;
        DirectClickPoint(step, rc, g_Lookup.x, g_Lookup.y);
        return LookupStart::CheckPoint;
    }
    if (registry == RegistryFind::Absent) {
        const double waitedSec = static_cast<double>(ProbeClockMs() - g_StepStartMs) / 1000.0;
        if (waitedSec < kScanAfterSeconds || g_Lookup.attempt % kScanEvery != 0) {
            return LookupStart::Absent;
        }
        StartScan(step, false);
        return LookupStart::Sweeping;
    }
    const auto known = g_RememberedControlPoints.find(ControlSelectorKey(step));
    const PixelRect region = StepRegionPixels(step);
    if (known != g_RememberedControlPoints.end() && known->second.first >= region.x0 &&
        known->second.first < region.x1 && known->second.second >= region.y0 &&
        known->second.second < region.y1) {
        g_Lookup.stage = LookupStage::Remembered;
        g_Lookup.x = known->second.first;
        g_Lookup.y = known->second.second;
        return LookupStart::CheckPoint;
    }
    StartScan(step, false);
    return LookupStart::Sweeping;
}

// After a finished sweep: the click point (the mouse is there and the hover is the control), the
// next sweep, or the end of the lookup.
LookupResult ContinueControlLookup(const ProbeStep& step) {
    if (g_Sweep.found) {
        g_Lookup.x = g_Sweep.foundX;
        g_Lookup.y = g_Sweep.foundY;
        g_Lookup.info = g_Sweep.controls[g_Sweep.foundControl];
        g_Lookup.pointChecked = true;
        LogControlTarget(step);
        g_RememberedControlPoints[ControlSelectorKey(step)] = {g_Lookup.x, g_Lookup.y};
        return LookupResult::Point;
    }
    if (g_Lookup.stage == LookupStage::Spiral) {
        if (g_Win3D.registryOk) {
            return LookupResult::NotFound;
        }
        StartScan(step, false);
        return LookupResult::Sweeping;
    }
    if (g_Lookup.stage == LookupStage::Coarse) {
        // Without registry access a repeated lookup runs the full scan only every
        // kFullSweepEvery-th time; the coarse grid can miss small controls.
        if (!g_Win3D.registryOk && g_Lookup.attempt > 1 && g_Lookup.attempt % kFullSweepEvery != 0) {
            return LookupResult::NotFound;
        }
        StartScan(step, true);
        return LookupResult::Sweeping;
    }
    return LookupResult::NotFound;
}

CheckResult ConfirmControlLookup(const ProbeStep& step) {
    if (g_Lookup.pointChecked) {
        return CheckResult::Press;
    }
    void* const hovered = g_Win3D.ok ? *g_Win3D.hover : nullptr;
    bool matches = false;
    if (g_Lookup.stage == LookupStage::Direct) {
        matches = hovered != nullptr && hovered == g_Lookup.target;
    } else if (hovered != nullptr) {
        g_Lookup.info = ControlInfo();
        g_Lookup.info.object = hovered;
        DescribeControl(g_Lookup.info);
        matches = ControlMatches(g_Lookup.info, step);
    }
    if (matches) {
        LogControlTarget(step);
        g_RememberedControlPoints[ControlSelectorKey(step)] = {g_Lookup.x, g_Lookup.y};
        return CheckResult::Press;
    }
    const bool recheck =
        g_Lookup.stage == LookupStage::Direct && g_Lookup.directRechecks < kDirectRechecks;
    if (!recheck || g_Lookup.directRechecks == 0) {
        WriteLogLine("\"event\":\"control_check_failed\",\"step\":" + std::to_string(step.order) + ",\"method\":\"" +
                     LookupStageName(g_Lookup.stage) + "\",\"x\":" + std::to_string(g_Lookup.x) + ",\"y\":" +
                     std::to_string(g_Lookup.y) + ",\"cursor_x\":" + std::to_string(g_GameCursorX ? *g_GameCursorX : -1) +
                     ",\"cursor_y\":" + std::to_string(g_GameCursorY ? *g_GameCursorY : -1) +
                     ",\"move_counts\":" + std::to_string(MouseMoveCounts()) +
                     ",\"hover\":\"" + JsonEscape(Win3DNameOf(hovered)) +
                     "\",\"rechecks\":" + std::to_string(g_Lookup.directRechecks) + ",\"lookups\":" +
                     std::to_string(g_Lookup.attempt) + ",\"frame\":" + std::to_string(g_TotalFrames));
    }
    if (recheck) {
        ++g_Lookup.directRechecks;
        return CheckResult::Retry;
    }
    if (g_Lookup.stage == LookupStage::Direct) {
        StartSpiralSweep();
    } else {
        StartScan(step, false);
    }
    return CheckResult::Sweeping;
}

}  // namespace probe
