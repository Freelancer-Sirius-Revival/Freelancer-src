// The rollover window.
//
// Retail: freelancer.exe, class Rollover.

#include "NNRolloverControl.h"

#include "CargoBarControl.h"
#include "Core/ClientState.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/Fonts/FontAtlas.h"
#include "Common/Fonts/FontImp.h"
#include "Common/Fonts/FontString.h"
#include "Core/GameOptions.h"
#include "Common/Fonts/IDsStrings.h"
#include "Common/Mouse.h"
#include "NeuroNet/Missions/KnowledgeMap.h"
#include "TextScratch.h"
#include "UIPulse.h"
#include "Core/PerfOptions.h"
#include "Space/Letterbox.h"
#include "Common/Graphics/OpenGL.h"

#include <algorithm>
#include <math.h>
#include <string.h>
#include <wchar.h>

namespace
{
    CNNRolloverControl* s_RolloverSingleton = nullptr;
    int s_RolloverCursorX = 0;
    int s_RolloverCursorY = 0;

    // For this time after a rollover, the next one appears without a rest of the mouse, in seconds.
    constexpr float ROLLOVER_GRACE_SECONDS = 0.5f;
    // How long the mouse must rest before a rollover appears, in seconds.
    constexpr float ROLLOVER_CURSOR_REST_SECONDS = 0.25f;
    constexpr float ROLLOVER_ANCHOR_Y = 0.385f;
    constexpr float ROLLOVER_ANCHOR_Z = -1.0f;

    bool IsRolloverEnabled()
    {
        PerfOption const* const option = FindPerfOption("enable_rollover");
        return option->Applied >= 0.999;
    }

    void BuildIDsRecord(ToolTipHoverInfo* record, int ids)
    {
        record->IDs = ids;
        record->IDsAlt = ids;
    }
} // namespace

namespace
{
    CRolloverFactory s_RolloverFactory("Rollover");
} // namespace

CNNRolloverControl::CNNRolloverControl()
    : m_HoldSeconds(0.0f)
    , m_WasVisible(false)
    , m_HiddenGrace(0.0f)
    , m_CursorStillSeconds(0.0f)
    , m_AnchorXSpace(0.0f)
    , m_AnchorXIntro(0.0f)
{
    m_Entry.Reset();
    m_Anchor = {0.0f, 0.0f, 0.0f};
    InitRolloverDefaults();
}

// Retail: 0x004b5340
CNNRolloverControl::~CNNRolloverControl()
{
    if (s_RolloverSingleton == this)
        s_RolloverSingleton = nullptr;
}

// Retail: 0x004b4f10
void CNNRolloverControl::InitRolloverDefaults()
{
    DrawLayer = 10;
    m_HoldSeconds = 0.0f;
    m_HiddenGrace = 0.0f;
    m_CursorStillSeconds = 0.0f;
    m_AnchorXSpace = -0.51f;
    m_AnchorXIntro = 0.2f;
    m_WasVisible = false;

    m_Text.SetFont(FindMenuFontImp("Rollover"));
    m_Text.SetMaxLines(4);
    m_Text.EnableMultiLine();
}

// Retail: 0x0053f330
bool CNNRolloverControl::HitTest(Vector const* /*Ray*/)
{
    return false;
}

// Starts hidden.
// Retail: 0x004b54d0
bool CNNRolloverControl::Create(CWin3D* newParent, void* /*Data*/)
{
    CWin3D::Create(newParent, nullptr);
    InitTextDefaults();
    m_Width = 0.1f;
    m_Height = 0.1f;
    Flags &= ~WIN3D_VISIBLE;
    DrawSubLayer = 7;
    m_TextScale = 0.0011f;
    m_DrawBackground = true;
    m_BackgroundColor = {0x43, 0x43, 0x43, 0xff};
    m_ColorIdle = {0x87, 0xc3, 0xe0, 0xff};

    m_Anchor.x = IsClientIntroEnvironment() ? m_AnchorXIntro : m_AnchorXSpace;
    m_Anchor.y = ROLLOVER_ANCHOR_Y;
    m_Anchor.z = ROLLOVER_ANCHOR_Z;

    LoadRolloverTable();
    return true;
}

// Retail: 0x004b59b0
void CNNRolloverControl::LoadRolloverTable()
{
    char fullPath[MAX_PATH];
    GetFileSysPath(fullPath, "interface\\Rollover.ini", nullptr);

    INIReader reader;
    if (!reader.Open(fullPath, false))
        return;
    if (!reader.ReadHeader())
        return;
    do
    {
        if (!reader.IsHeader("RolloverTable") || !reader.ReadValue())
            continue;

        do
        {
            if (reader.IsValue("map"))
            {
                int const key = (int)reader.GetValueFloat(0);
                int const value = (int)reader.GetValueFloat(1);
                // A repeated key keeps its first value.
                m_Table.insert(std::pair<int const, int>(key, value));
            }
        } while (reader.ReadValue());
    } while (reader.ReadHeader());
}

// Retail: 0x004b5700
bool CNNRolloverControl::ProcessMessage(unsigned msg, unsigned /*value*/, unsigned /*extra*/)
{
    if (msg != WIN_MSG_HIDE)
        return false;
    Flags &= ~WIN3D_VISIBLE;
    return true;
}

// Hides the rollover when its hold time is over.
// Retail: 0x004b5600
void CNNRolloverControl::TickRollover(double deltaSeconds)
{
    if (!GetClientMouseCursorDrawFlag())
    {
        Flags &= ~WIN3D_VISIBLE;
        m_HoldSeconds = 0.0f;
        return;
    }

    if (!HasFlag(WIN3D_VISIBLE))
    {
        Flags &= ~WIN3D_ACTIVE;
        m_HiddenGrace = std::max<float>(m_HiddenGrace - (float)deltaSeconds, 0.0f);
    }
    else
    {
        m_HiddenGrace = ROLLOVER_GRACE_SECONDS;
    }

    m_WasVisible = HasFlag(WIN3D_VISIBLE);

    int cursorX = 0;
    int cursorY = 0;
    GetClientSoftwareCursor(&cursorX, &cursorY, nullptr);
    if (s_RolloverCursorX == cursorX && s_RolloverCursorY == cursorY)
    {
        m_CursorStillSeconds += (float)deltaSeconds;
    }
    else
    {
        s_RolloverCursorX = cursorX;
        s_RolloverCursorY = cursorY;
        m_CursorStillSeconds = 0.0f;
    }

    if (m_HoldSeconds > 0.0f)
    {
        m_HoldSeconds -= (float)deltaSeconds;
        if (m_HoldSeconds > 0.0f)
            return;
        m_HoldSeconds = 0.0f;
    }
    Flags &= ~WIN3D_VISIBLE;
}

// Retail: 0x004b5ca0
void CNNRolloverControl::FeedHover(ToolTipHoverInfo const* info)
{
    if (info->IDsAlt == 0)
        return;
    if (!GetClientMouseCursorDrawFlag())
    {
        Flags &= ~WIN3D_VISIBLE;
        return;
    }
    if (!IsRolloverEnabled())
        return;
    // A rollover with a hold time is not replaced.
    if (m_HoldSeconds > 0.0f)
        return;
    // The mouse must rest first, unless the same rollover is visible or one was visible shortly
    // before.
    if (m_Entry.IDs != info->IDs || !m_WasVisible)
    {
        if (m_HiddenGrace <= 0.0f && m_CursorStillSeconds < ROLLOVER_CURSOR_REST_SECONDS)
            return;
    }

    std::map<int, int>::const_iterator const found = m_Table.find(info->IDsAlt);
    if (found == m_Table.end())
        return;

    ToolTipHoverInfo record;
    record.IDsAlt = found->second;
    record.IDs = info->IDs;
    if (info->Caption.Text != nullptr)
        ToolTipHoverSetCaption(&record, info->Caption.Text);

    Flags |= WIN3D_ACTIVE;
    if (m_Entry.IDs == record.IDs)
    {
        Flags |= WIN3D_VISIBLE;
        return;
    }

    m_Anchor.x = IsClientIntroEnvironment() ? m_AnchorXIntro : m_AnchorXSpace;
    m_Anchor.y = ROLLOVER_ANCHOR_Y;
    m_Anchor.z = ROLLOVER_ANCHOR_Z;
    m_Entry.IDs = record.IDs;
    Flags |= WIN3D_VISIBLE;
    m_Entry.IDsAlt = record.IDsAlt;
    if (record.IDsAlt != 0)
    {
        GetIDsStringWWithRawFallback((unsigned)record.IDsAlt, g_NNTextScratchB,
                                     g_NNTextScratchCapacity);
        SetText(g_NNTextScratchB);
    }
    else
    {
        SetText(record.Caption.Text);
    }
    SetPosition(&m_Anchor);
    KnowledgeMapReveal((unsigned)record.IDsAlt);
}

// Retail: 0x004b5fd0
void CNNRolloverControl::ShowHover(ToolTipHoverInfo const* info, float holdSeconds)
{
    ShowHoverAt(info, holdSeconds, IsClientIntroEnvironment() ? m_AnchorXIntro : m_AnchorXSpace);
}

// A repeated call for the same control changes neither the remaining time nor the place.
// Retail: 0x004b6130
void CNNRolloverControl::ShowHoverAt(ToolTipHoverInfo const* info, float holdSeconds, float anchorX)
{
    if (info->IDsAlt == 0)
        return;
    if (!GetClientMouseCursorDrawFlag())
    {
        Flags &= ~WIN3D_VISIBLE;
        return;
    }
    if (!IsRolloverEnabled())
        return;
    Flags |= WIN3D_ACTIVE;
    if (m_Entry.IDs == info->IDs && m_HoldSeconds > 0.0f)
    {
        Flags |= WIN3D_VISIBLE;
        return;
    }

    m_Anchor = {anchorX, ROLLOVER_ANCHOR_Y, ROLLOVER_ANCHOR_Z};
    m_HoldSeconds = holdSeconds;
    Flags |= WIN3D_VISIBLE;
    m_Entry.IDs = info->IDs;
    m_Entry.IDsAlt = info->IDsAlt;
    SetPosition(&m_Anchor);
    // Decomp-only: a text of the decomp has no string id.
    if (info->Caption.Text != nullptr)
    {
        SetText(info->Caption.Text);
        return;
    }
    GetIDsStringWWithRawFallback((unsigned)info->IDsAlt, g_NNTextScratchB,
                                 g_NNTextScratchCapacity);
    SetText(g_NNTextScratchB);
    KnowledgeMapReveal((unsigned)info->IDsAlt);
}

// Retail: 0x004b5720
void CNNRolloverControl::Draw()
{
    if (GetGameOption(GAME_OPT_INTERFACE_GROUP) == 0)
        return;
    if (!HasFlag(WIN3D_VISIBLE))
        return;
    if (IsLetterboxVisible())
        return;

    Win3DSetDepthWrite(false);
    Win3DDisable(WIN3D_DEPTH_TEST);
    Win3DDisable(WIN3D_CULL_FACE);

    m_Text.SetScale(0.29f, Placement.translation.z);
    int extent[2];
    m_Text.GetExtent(extent);
    float const extentW = (float)(unsigned)extent[0];
    float const extentH = (float)(unsigned)extent[1];
    m_Width = extentW;
    m_Height = extentH;

    float screenX = 0.0f;
    float screenY = 0.0f;
    TextWinProjectPoint(&Placement.translation, &screenX, &screenY);

    if (m_DrawBackground)
        DrawTextBackground(screenX, screenY);

    FontAtlasSetDrawColor((unsigned)PackRGBA(m_ColorIdle));

    FontStringDrawOrigin origin;
    origin.x = screenX + 1.0f;
    origin.y = screenY;
    origin.Scale = extentW;
    origin.Height = extentH;
    origin.HorizontalAlign = FONT_ALIGN_START;
    origin.VerticalAlign = FONT_ALIGN_START;
    origin.DrawChildren(&m_Text, 0.0f, 0.0f);

    Win3DEnable(WIN3D_DEPTH_TEST);
    Win3DSetDepthWrite(true);
}

void CNNRolloverControl::HideRollover()
{
    m_HoldSeconds = 0.0f;
    Flags &= ~WIN3D_VISIBLE;
}

// Retail: 0x004b6630
CWin3D* CRolloverFactory::Create(CWin3D* parent, void* payload)
{
    CNNRolloverControl* const tip = new CNNRolloverControl();
    tip->Flags &= ~WIN3D_VISIBLE;
    s_RolloverSingleton = tip;
    tip->ClassName = ClassName;
    if (!tip->Create(parent, payload))
    {
        delete tip;
        return nullptr;
    }
    return tip;
}

// Retail: 0x004b6290
void NNRolloverTickGlobal(double deltaSeconds)
{
    if (s_RolloverSingleton == nullptr)
        return;
    s_RolloverSingleton->TickRollover(deltaSeconds);
}

// Retail: 0x004b62b0
void NNRolloverFeedHoverGlobal(ToolTipHoverInfo const* info)
{
    if (s_RolloverSingleton == nullptr)
        return;
    s_RolloverSingleton->FeedHover(info);
}

// Retail: 0x004b62d0
void NNRolloverShowHoverGlobal(ToolTipHoverInfo const* info, float holdSeconds)
{
    if (s_RolloverSingleton == nullptr)
        return;
    s_RolloverSingleton->ShowHover(info, holdSeconds);
}

// Retail: 0x004b62f0
void NNRolloverShowIDsGlobal(int ids, float holdSeconds)
{
    if (s_RolloverSingleton == nullptr)
        return;
    ToolTipHoverInfo record;
    BuildIDsRecord(&record, ids);
    s_RolloverSingleton->ShowHover(&record, holdSeconds);
}

// Retail: 0x004b6420
void NNRolloverShowHoverAtGlobal(ToolTipHoverInfo const* info, float holdSeconds,
                                 float anchorX)
{
    if (s_RolloverSingleton == nullptr)
        return;
    s_RolloverSingleton->ShowHoverAt(info, holdSeconds, anchorX);
}

// Retail: 0x004b6440
void NNRolloverShowIDsAtGlobal(int ids, float holdSeconds, float anchorX)
{
    if (s_RolloverSingleton == nullptr)
        return;
    ToolTipHoverInfo record;
    BuildIDsRecord(&record, ids);
    s_RolloverSingleton->ShowHoverAt(&record, holdSeconds, anchorX);
}

// Retail: 0x004b65a0
void NNRolloverHideGlobal()
{
    if (s_RolloverSingleton == nullptr)
        return;
    s_RolloverSingleton->HideRollover();
}

// Retail: 0x004b6580
void NNRolloverDestroyGlobal()
{
    if (s_RolloverSingleton == nullptr)
        return;
    s_RolloverSingleton->Destroy();
    if (s_RolloverSingleton == nullptr)
        return;
    delete s_RolloverSingleton;
}
