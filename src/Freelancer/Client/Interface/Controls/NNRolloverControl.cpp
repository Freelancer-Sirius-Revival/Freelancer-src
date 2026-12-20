// The rollover window and its factory: loading the rollover table, ticking the hold and grace
// times, mapping a hover through the table and showing it. See NNRolloverControl.h.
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

#include <math.h>
#include <string.h>
#include <wchar.h>

// Helpers local to this file.
namespace
{
    CNNRolloverControl* s_RolloverSingleton = nullptr;
    int s_RolloverCursorX = 0;
    int s_RolloverCursorY = 0;

    // How long a hidden rollover lets the next hover skip the cursor rest, in seconds.
    constexpr float ROLLOVER_GRACE_SECONDS = 0.5f;
    // How long the cursor must rest on a new hover before the rollover shows, in seconds.
    constexpr float ROLLOVER_CURSOR_REST_SECONDS = 0.25f;
    // The anchor's height and depth; its x depends on the environment.
    constexpr float ROLLOVER_ANCHOR_Y = 0.385f;
    constexpr float ROLLOVER_ANCHOR_Z = -1.0f;

    // The applied value of "enable_rollover" against 0.999 (a double): only a value below it
    // bails (equal and unordered go on).
    bool IsRolloverEnabled()
    {
        PerfOption const* const option = FindPerfOption("enable_rollover");
        return !((double)option->Applied < 0.999);
    }

    // A record {ids, ids, empty caption} as NNRolloverShowIDsGlobal / NNRolloverShowIDsAtGlobal
    // build it on the stack: a reset record, then IDs = IDsAlt = the argument.
    void BuildIDsRecord(ToolTipHoverInfo* record, int ids)
    {
        record->Reset();
        record->IDs = ids;
        record->IDsAlt = ids;
    }
} // namespace

CRolloverFactory g_RolloverFactory("Rollover");

CNNRolloverControl::CNNRolloverControl()
    : m_HoldSeconds(0.0f)
    , m_WasVisible(0)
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
    // The members' own destructors follow (map, then the record).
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
    m_WasVisible = 0;

    // CTextWin::SetFont's body without the scale store.
    m_Text.SetFont(FindMenuFontImp("Rollover"));
    m_Text.SetMaxLines(4);
    m_Text.EnableMultiLine();
}

// Retail: 0x0053f330
bool CNNRolloverControl::HitTest(Vector const* /*Ray*/)
{
    return false;
}

// Register a hidden description window at the anchor for the current environment.
// Retail: 0x004b54d0
bool CNNRolloverControl::Create(CWin3D* newParent, void* /*Data*/)
{
    CWin3D::Reparent(this, newParent);
    Win3DRegister(this);
    Flags = (unsigned char)((Flags & ~WIN3D_UNREGISTERED) | WIN3D_ACTIVE | WIN3D_VISIBLE);
    InitTextDefaults();
    m_Width = 0.1f;
    m_Height = 0.1f;
    Flags &= ~WIN3D_VISIBLE;
    DrawSubLayer = 7;
    m_TextScale = 0.0011f;
    m_DrawBackground = 1;
    m_BackgroundColor = {0x43, 0x43, 0x43, 0xff};
    m_ColorIdle = {0x87, 0xc3, 0xe0, 0xff};

    // In the intro menu m_AnchorXIntro, else m_AnchorXSpace.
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
                // Both values are read as floats and truncated, key first.
                int const key = (int)reader.GetValueFloat(0);
                int const value = (int)reader.GetValueFloat(1);
                // A repeated key keeps its first value.
                m_Table.insert(std::pair<int const, int>(key, value));
            }
        } while (reader.ReadValue());
    } while (reader.ReadHeader());
}

// Retail: 0x004b5700
bool CNNRolloverControl::ProcessMessage(unsigned msg, unsigned /*param2*/, unsigned /*param3*/)
{
    if (msg != WIN_MSG_HIDE)
        return false;
    Flags &= ~WIN3D_VISIBLE;
    return true;
}

// Keep a timed rollover visible until its hold expires. Recent visibility lets the next hover
// skip the cursor delay.
// Retail: 0x004b5600
void CNNRolloverControl::TickRollover(double deltaSeconds)
{
    if (GetClientMouseCursorDrawFlag() == 0)
    {
        Flags &= ~WIN3D_VISIBLE;
        m_HoldSeconds = 0.0f;
        return;
    }

    if (!HasFlag(WIN3D_VISIBLE))
    {
        // Hidden: the grace time runs down while positive and is clamped to 0 when the
        // unrounded difference goes below 0.
        Flags &= ~WIN3D_ACTIVE;
        if (m_HiddenGrace > 0.0f)
        {
            double const left = (double)m_HiddenGrace - deltaSeconds;
            m_HiddenGrace = (float)left;
            if (left < 0.0)
                m_HiddenGrace = 0.0f;
        }
    }
    else
    {
        m_HiddenGrace = ROLLOVER_GRACE_SECONDS;
    }

    m_WasVisible = (unsigned char)HasFlag(WIN3D_VISIBLE);

    // The software cursor against the last one seen.
    int cursorX = 0;
    int cursorY = 0;
    GetClientSoftwareCursor(&cursorX, &cursorY, nullptr);
    if (s_RolloverCursorX == cursorX && s_RolloverCursorY == cursorY)
    {
        m_CursorStillSeconds =
            (float)((double)m_CursorStillSeconds + deltaSeconds);
    }
    else
    {
        s_RolloverCursorX = cursorX;
        s_RolloverCursorY = cursorY;
        m_CursorStillSeconds = 0.0f;
    }

    // The hold time runs down; at or below 0 the rollover hides.
    if (m_HoldSeconds > 0.0f)
    {
        double const left = (double)m_HoldSeconds - deltaSeconds;
        m_HoldSeconds = (float)left;
        if (left > 0.0)
            return;
        m_HoldSeconds = 0.0f;
    }
    Flags &= ~WIN3D_VISIBLE;
}

// Map the alternate tooltip ID to a description and reveal it in the knowledge map when the
// hover key changes.
// Retail: 0x004b5ca0
void CNNRolloverControl::FeedHover(ToolTipHoverInfo const* info)
{
    if (info->IDsAlt == 0)
        return;
    if (GetClientMouseCursorDrawFlag() == 0)
    {
        Flags &= ~WIN3D_VISIBLE;
        return;
    }
    if (!IsRolloverEnabled())
        return;
    // A record still held is not replaced.
    if (m_HoldSeconds > 0.0f)
        return;
    // The same record while it was visible goes straight on; otherwise, once the grace time is
    // over, the cursor must have rested for ROLLOVER_CURSOR_REST_SECONDS.
    if (m_Entry.IDs != info->IDs || m_WasVisible == 0)
    {
        if (!(m_HiddenGrace > 0.0f) && m_CursorStillSeconds < ROLLOVER_CURSOR_REST_SECONDS)
            return;
    }

    // The table maps the hover's IDsAlt to the ids shown.
    std::map<int, int>::const_iterator const found = m_Table.find(info->IDsAlt);
    if (found == m_Table.end())
        return;

    ToolTipHoverInfo record;
    record.Reset();
    record.IDsAlt = found->second;
    record.IDs = info->IDs;
    if (info->CaptionW != nullptr)
    {
        ToolTipHoverSetCaption(&record, info->CaptionW);
    }
    else if (record.CaptionW != nullptr && record.CaptionW[0] != L'\0')
    {
        record.CaptionW[0] = L'\0';
    }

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
        SetText(record.CaptionW);
    }
    SetPosition(&m_Anchor);
    KnowledgeMapReveal((unsigned)record.IDsAlt);
}

// Show the supplied description directly. Repeating a held key leaves its remaining time
// unchanged.
// Retail: 0x004b5fd0
void CNNRolloverControl::ShowHover(ToolTipHoverInfo const* info, float holdSeconds)
{
    if (info->IDsAlt == 0)
        return;
    if (GetClientMouseCursorDrawFlag() == 0)
    {
        Flags &= ~WIN3D_VISIBLE;
        return;
    }
    if (!IsRolloverEnabled())
        return;
    Flags |= WIN3D_ACTIVE;
    // The same record while it is still held only turns visible again.
    if (m_Entry.IDs == info->IDs && m_HoldSeconds > 0.0f)
    {
        Flags |= WIN3D_VISIBLE;
        return;
    }

    m_Anchor.x = IsClientIntroEnvironment() ? m_AnchorXIntro : m_AnchorXSpace;
    m_Anchor.y = ROLLOVER_ANCHOR_Y;
    m_Anchor.z = ROLLOVER_ANCHOR_Z;
    m_HoldSeconds = holdSeconds;
    Flags |= WIN3D_VISIBLE;
    m_Entry.IDs = info->IDs;
    m_Entry.IDsAlt = info->IDsAlt;
    if (info->IDsAlt != 0)
    {
        GetIDsStringWWithRawFallback((unsigned)info->IDsAlt, g_NNTextScratchB,
                                     g_NNTextScratchCapacity);
        SetText(g_NNTextScratchB);
    }
    else
    {
        SetText(info->CaptionW);
    }
    SetPosition(&m_Anchor);
    KnowledgeMapReveal((unsigned)info->IDsAlt);
}

// Use an explicit horizontal anchor unless the same key is still held.
// Retail: 0x004b6130
void CNNRolloverControl::ShowHoverAt(ToolTipHoverInfo const* info, float holdSeconds, float anchorX)
{
    if (info->IDsAlt == 0)
        return;
    if (GetClientMouseCursorDrawFlag() == 0)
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
    if (info->IDsAlt != 0)
    {
        GetIDsStringWWithRawFallback((unsigned)info->IDsAlt, g_NNTextScratchB,
                                     g_NNTextScratchCapacity);
        SetText(g_NNTextScratchB);
    }
    else
    {
        SetText(info->CaptionW);
    }
    SetPosition(&m_Anchor);
    KnowledgeMapReveal((unsigned)info->IDsAlt);
}

// Measure the text at the current depth and draw the background in screen pixels.
// Retail: 0x004b5720
void CNNRolloverControl::Draw()
{
    if (GetGameOption(GAME_OPT_INTERFACE_GROUP) == 0)
        return;
    if (!HasFlag(WIN3D_VISIBLE))
        return;
    if (IsLetterboxVisible())
        return;

    Win3DSetDepthWrite(0);
    Win3DDisable(WIN3D_DEPTH_TEST);
    Win3DDisable(WIN3D_CULL_FACE);

    m_Text.SetScale(0.29f, Placement.translation.z);
    int extent[2];
    m_Text.GetExtent(extent);
    // Both extents are widened as unsigned.
    float const extentW = (float)(unsigned)extent[0];
    float const extentH = (float)(unsigned)extent[1];
    m_Width = extentW;
    m_Bounds[0] = 0.0f;
    m_Bounds[1] = 0.0f;
    m_Height = extentH;
    m_Bounds[2] = extentW;
    m_Bounds[3] = -extentH;

    float screenX = 0.0f;
    float screenY = 0.0f;
    TextWinProjectPoint(&Placement.translation, &screenX, &screenY);

    if (m_DrawBackground != 0)
    {
        // Projected bounds use a floored origin, extent + {3, 2}, in the 2D projection.
        float const x0 = (float)floor((double)screenX);
        float const y0 = (float)floor((double)screenY);
        float const padW = m_Width + 3.0f;
        float const padH = m_Height + 2.0f;
        Win3DPushProjection();
        Win3DSetOrtho2D();
        Win3DColor4Ubv(m_BackgroundColor);
        Win3DDisable(WIN3D_TEXTURE2D);
        float const x1 = x0 + padW;
        float const y1 = y0 + padH;
        Win3DBegin(WIN3D_QUADS);
        Win3DVertex3f(x0, y0, 0.0f);
        Win3DVertex3f(x1, y0, 0.0f);
        Win3DVertex3f(x1, y1, 0.0f);
        Win3DVertex3f(x0, y1, 0.0f);
        Win3DEnd();
        Win3DColor4Ubv(g_HUDChromeColorRGBA);
        Win3DBegin(WIN3D_LINE_LOOP);
        Win3DVertex3f(x0, y0, 0.0f);
        Win3DVertex3f(x1, y0, 0.0f);
        Win3DVertex3f(x1, y1, 0.0f);
        Win3DVertex3f(x0, y1, 0.0f);
        Win3DEnd();
        Win3DPopProjection();
    }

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
    Win3DSetDepthWrite(1);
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
    // NNRolloverShowIDsGlobal's shape around ShowHoverAt.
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
    // The singleton is re-read between Destroy and delete.
    if (s_RolloverSingleton == nullptr)
        return;
    s_RolloverSingleton->Destroy();
    if (s_RolloverSingleton == nullptr)
        return;
    delete s_RolloverSingleton;
}
