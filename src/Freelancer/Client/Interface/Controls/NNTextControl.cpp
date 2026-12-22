// The text and edit controls.
//
// Retail: freelancer.exe, classes TextControl and EditControl.

#include "NNTextControl.h"
#include "Space/HUD/WidescreenHUDShiftScope.h"

#include "Common/Fonts/FontImp.h"
#include "Common/Fonts/FontAtlas.h"
#include "Common/Fonts/FontString.h"
#include "Core/GameOptions.h"
#include "Core/RenderMgr.h"
#include "Core/FrameTimer.h"
#include "Common/Fonts/IDsStrings.h"
#include "Common/Mouse.h"
#include "Interface/UISounds.h"
#include "UIPulse.h"
#include "Space/Cameras/SpaceCamera.h"
#include "TextWin.h"
#include "ToolTipHoverInfo.h"
#include "Interface/Win3D.h"
#include "Interface/Win3DEngineSubmit.h"
#include "Common/Graphics/OpenGL.h"
#include "Interface/WinFactory.h"

#include "Common/Csys.h"
#include "Common/INIReader.h"
#include "Common/DecompExtended.h"
#include "Decomp/BitCast.h"
#include "X86Math/X86Math.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include <string>

CWinfactory<CNNTextControl> g_TextControlFactory("TextControl");

namespace
{
    // Whether texts that appear letter by letter make the typing sound.
    bool s_TypingSound = true;
    // Whether a blinking text pulses in its off colour, in place of switching between two colours.
    bool s_SmoothTextBlink = true;

    const DecompExtended::Key TEXT_CONTROL_KEYS[] = {
        DecompExtended::Bool("Interface", "typing_sound", &s_TypingSound, true,
                           DecompExtended::SIDE_CLIENT,
                           "Loop the typing sound while arrival captions "
                           "and target names appear letter by letter."),
        DecompExtended::Bool("Interface", "smooth_text_blink", &s_SmoothTextBlink, true,
                           DecompExtended::SIDE_CLIENT,
                           "A blinking text (such as the highlighted buttons of the menus) "
                           "pulses smoothly like the other highlighted controls instead of "
                           "switching between two colours every second."),
    };

    DecompExtended::Registration s_TextControlKeysRegistration(TEXT_CONTROL_KEYS);

    // Number of texts that are being typed. The typing sound stops when it reaches 0.
    int s_TextControlTypingCount = 0;

    // A longer text is then shown whole.
    constexpr int MAX_TYPED_CHARACTERS = 0x3ff;
    constexpr float SECONDS_PER_MILLISECOND = 0.001f;
    constexpr float TEXT_BLINK_SECONDS = 1.0f;
    // Distance from the camera.
    constexpr float MIN_TEXT_DEPTH = 0.001f;
    constexpr unsigned INACTIVE_TEXT_COLOUR = 0xff808080;

    float TextDepth(CNNTextControl const* self)
    {
        return self->Offset.z + self->Placement.translation.z;
    }

    // The values are float bits.
    void TrimFromBits(float* trim, uintptr_t bits)
    {
        BitCopy(*trim, (unsigned)bits);
    }
} // namespace

// Retail: 0x00589ba0
CNNTextControl::CNNTextControl()
{
    m_OverrideColour = {0, 0, 0, 0};
    m_BlinkColourOn = {0, 0, 0, 0};
    m_BlinkColourOff = {0, 0, 0, 0};
    m_Width = 0.0f;
    m_Height = 0.0f;
    m_Highlighted = false;
    m_Justification = FONT_ALIGN_START;
    m_TextColour = g_NNPaletteCyan;
    m_TextColour.a = 0xff;
    m_LineCount = 0;
    TrimFromBits(&m_TrimLeft, 0);
    TrimFromBits(&m_TrimRight, 0);
    m_TextToolTipIDs = 0;
    m_Clickable = false;
    m_ColourOverride = false;
    m_Typewriter = false;
    m_TypedCount = 1;
    m_TypeElapsed = 0.0f;
    m_TypeInterval = 0.05f;
    m_TopLeftAnchor = false;
    m_Blink = false;
    m_BlinkPhase = false;
    m_BlinkElapsed = 0.0f;
    m_HoverPulse = true;
    m_Typing = false;
    if (s_TextControlTypingCount < 0)
        s_TextControlTypingCount = 0;

    m_FontString = new FontString;
    m_CachedPlacementValid = false;
    m_UseCachedPlacement = false;
    m_InCaptureList = false;
}

// Retail: 0x00589d50
CNNTextControl::~CNNTextControl()
{
    EndTyping();
    delete m_FontString;

    if (m_InCaptureList)
        CWin3D::RemoveCapture(this);

}

// Retail: 0x0058a110
void CNNTextControl::Init(char const* styleName, Vector const* position, char const* hardpoint,
                         float width, float height, float, unsigned ids,
                         int justification,
                         int textToolTipIDs, bool topLeftAnchor)
{
    m_TopLeftAnchor = topLeftAnchor;

    if (styleName != nullptr)
    {
        IFont* const font = FindMenuFontImp(styleName);
        if (font != nullptr)
            SetFont(font);
    }

    Offset = *position;

    if (hardpoint != nullptr)
    {
        strcpy(m_HardpointName, hardpoint);
        MatrixSetIdentity(m_AttachXform.rotation);
        m_AttachXform.translation.z = 0.0f;
        m_AttachXform.translation.y = 0.0f;
        m_AttachXform.translation.x = 0.0f;
        CWin3D* const parentWin = GetParent();
        if (parentWin != nullptr)
        {
            CWinControl* const parentControl = parentWin->AsWinControl();
            if (parentControl != nullptr)
                parentControl->GetHardpointTransform(hardpoint, &m_AttachXform);
        }
    }

    m_Height = height;
    m_Width = width;
    StoreTextIDs(ids);
    m_Justification = justification;
    m_TextToolTipIDs = textToolTipIDs;
}

// stringID needs width and offset before it, which set the size of the text.
// Retail: 0x00589ed0
bool CNNTextControl::Create(CWin3D* newParent, void* data)
{
    CWin3D::Create(newParent, nullptr);

    INIReader* const ini = static_cast<INIReader*>(data);
    if (ini != nullptr && ini->ReadValue())
    {
        do
        {
            if (ini->IsValue("font"))
            {
                IFont* const font = FindMenuFontImp(ini->GetValueString());
                if (font != nullptr)
                    m_FontString->SetFont(font);
            }
            else if (ini->IsValue("offset"))
            {
                Offset = ini->GetVector();
            }
            else if (ini->IsValue("hardpoint"))
            {
                MatrixSetIdentity(m_AttachXform.rotation);
                m_AttachXform.translation.z = 0.0f;
                m_AttachXform.translation.y = 0.0f;
                m_AttachXform.translation.x = 0.0f;
                if (newParent != nullptr)
                {
                    CWinControl* const parentControl = newParent->AsWinControl();
                    if (parentControl != nullptr)
                        parentControl->GetHardpointTransform(ini->GetValueString(),
                                                             &m_AttachXform);
                }
            }
            else if (ini->IsValue("width"))
            {
                m_Width = ini->GetValueFloat(0);
            }
            else if (ini->IsValue("height"))
            {
                m_Height = ini->GetValueFloat(0);
            }
            else if (ini->IsValue("font_scale"))
            {
                // Not used.
            }
            else if (ini->IsValue("stringID"))
            {
                StoreTextIDs((unsigned)(long)ini->GetValueFloat(0));
            }
            else if (ini->IsValue("justification"))
            {
                m_Justification = (long)ini->GetValueFloat(0);
            }
            else if (ini->IsValue("tooltip"))
            {
                m_TextToolTipIDs = (long)ini->GetValueFloat(0);
            }
        } while (ini->ReadValue());
    }

    // Also positions this control.
    CWin3D* const parentWin = GetParent();
    if (parentWin != nullptr)
        parentWin->SetPosition(&parentWin->Placement.translation);
    return true;
}

// Retail: 0x0058a230
bool CNNTextControl::HitTest(Vector const* ray)
{
    if (m_TextToolTipIDs == 0 && !m_Clickable)
        return false;

    float const halfWidth = m_Width * 0.5f;
    float const halfHeight = m_Height * 0.5f;
    float const centreX = Placement.translation.x + Offset.x + halfWidth;
    float const centreY = Placement.translation.y + Offset.y - halfHeight;
    float const centreZ = Placement.translation.z + Offset.z;

    Vector const halfExtents = {halfWidth, halfHeight, 0.0f};
    Transform xform = {Matrix(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f),
                       {centreX, centreY, centreZ}};
    if (!Win3DRayHitsAABBHalfExtents(&halfExtents, &xform, ray))
        return false;

    if (m_TextToolTipIDs != 0)
    {
        ToolTipHoverInfo info;
        info.IDs = m_TextToolTipIDs;
        info.IDsAlt = m_TextToolTipIDs;
        info.Live = true;
        info.WorldPos[0] = centreX;
        info.WorldPos[1] = centreY;
        info.WorldPos[2] = centreZ;
        info.HalfExtents[0] = halfWidth;
        info.HalfExtents[1] = halfHeight;
        NNToolTipFeedHover(&info);
    }

    TellParent(WIN_NOTIFY_TEXT_HOVER);
    return true;
}

// A release sends the click even when the mouse has left the text.
// Retail: 0x0058ad90
bool CNNTextControl::MouseEvent(Win3DMouseEvent const* event)
{
    if (!m_Clickable)
        return false;

    if (event->Button == WIN3D_MOUSE_LEFT && event->Action == WIN3D_MOUSE_DOUBLE_CLICK)
        TellParent(WIN_NOTIFY_DOUBLE_CLICK);

    if (m_InCaptureList)
    {
        m_InCaptureList = false;
        CWin3D::RemoveCapture(this);
        if (event->Button != WIN3D_MOUSE_LEFT)
            return false;
        if (event->Action == WIN3D_MOUSE_RELEASE)
        {
            TellParent(WIN_NOTIFY_CLICK);
            return true;
        }
    }

    if (event->Button != WIN3D_MOUSE_LEFT || event->Action == WIN3D_MOUSE_RELEASE)
        return false;
    m_InCaptureList = true;
    CWin3D::PushCapture(this);
    return true;
}

// Retail: 0x0058af70
void CNNTextControl::SetOrientation(Matrix const* newOrientation)
{
    m_Attached = true;
    Matrix attach;
    GetAttachOrientation(&attach);
    Placement.rotation = MultiplyMatrices(*newOrientation, attach);
}

// Retail: 0x0058afd0
void CNNTextControl::UpdateInactive()
{
    for (CWin3D* child = m_ChildHead; child != nullptr; child = child->GetNextSibling())
    {
        if (!child->HasFlag(WIN3D_ACTIVE))
            child->UpdateInactive();
    }
    EndTyping();
}

// Retail: 0x0058b060
void CNNTextControl::Update()
{
    CWin3D::Update();

    bool const hasChildren = m_FontString->HasChildSlots();
    if (m_Typewriter && hasChildren && HasFlag(WIN3D_VISIBLE) && !ShouldSkipLocalServerTick())
    {
        AdvanceTypewriter();
    }
    else if (!HasFlag(WIN3D_VISIBLE) || !hasChildren)
    {
        EndTyping();
    }

    if (m_Blink)
        UpdateBlink();
}

void CNNTextControl::AdvanceTypewriter()
{
    if (m_PendingText.empty())
        m_PendingText = m_FontString->GetText();
    if (m_PendingText.empty())
        return;

    // The start of the text.
    if (m_TypeElapsed == 0.0f)
    {
        if (s_TypingSound)
            PlayUISoundSlotLooped(UI_SOUND_TYPING_CHARACTERS);
        if (!m_Typing)
        {
            m_Typing = true;
            ++s_TextControlTypingCount;
        }
    }
    m_TypeElapsed = (float)(m_TypeElapsed + GetClientFrameTimeCapped());
    int const length = (int)m_PendingText.length();
    while (m_TypeElapsed > m_TypeInterval)
    {
        m_TypeElapsed = m_TypeElapsed - m_TypeInterval;
        ++m_TypedCount;
        if (m_TypedCount < length)
            continue;

        m_Typewriter = false;
        EndTyping();
    }
}

void CNNTextControl::EndTyping()
{
    if (!m_Typing)
        return;

    m_Typing = false;
    --s_TextControlTypingCount;
    if (s_TextControlTypingCount <= 0)
        StopUISoundSlot(UI_SOUND_TYPING_CHARACTERS);
    StoreText(m_PendingText.c_str());
}

void CNNTextControl::UpdateBlink()
{
    if (s_SmoothTextBlink)
    {
        NNUIPulseBlendFrom(&m_OverrideColour, m_BlinkColourOff);
        return;
    }
    m_BlinkElapsed += (float)GetClientFrameTimeCapped();
    while (m_BlinkElapsed > TEXT_BLINK_SECONDS)
    {
        m_BlinkElapsed -= TEXT_BLINK_SECONDS;
        m_BlinkPhase = !m_BlinkPhase;
    }
    if (m_BlinkPhase)
        m_OverrideColour = m_BlinkColourOn;
    else
        m_OverrideColour = m_BlinkColourOff;
}

// Retail: 0x0058a5f0
void CNNTextControl::StoreTextIDs(unsigned ids)
{
    if (ids != 0)
    {
        wchar_t buffer[0x1000];
        unsigned const count = GetIDsStringWWithRawFallback(ids, buffer, _countof(buffer));
        std::wstring temp;
        if (count == 0)
            temp.assign(L"IDS?");
        else
            temp.assign(buffer, count);
        StoreText(temp.c_str());
        return;
    }
    StoreText(L"");
}

// Retail: 0x0058a530
void CNNTextControl::StoreText(wchar_t const* text)
{
    m_FontString->SetScale(m_Width, TextDepth(this));
    m_FontString->SetText(text);
}

// Retail: 0x0058a580
void CNNTextControl::SetNumberText(char const* format)
{
    m_FontString->SetScale(m_Width, TextDepth(this));
    m_FontString->SetNumberText(format);
}

// Retail: 0x0058a740
void CNNTextControl::SetFont(IFont* font)
{
    m_FontString->SetFont(font);
}

// Retail: 0x0058a790
void CNNTextControl::SetFontByName(char const* styleName)
{
    IFont* const font = FindMenuFontImp(styleName);
    if (font == nullptr)
        return;
    SetFont(font);
}

// Retail: 0x0058b730
void CNNTextControl::SetWidth(float newWidth)
{
    m_Width = newWidth;
    m_FontString->SetScale(m_Width, TextDepth(this));
}

// Retail: 0x0058ad70
void CNNTextControl::SetCachedDraw(bool cached, bool invalidate)
{
    m_UseCachedPlacement = cached;
    if (invalidate)
        m_CachedPlacementValid = false;
}

// Retail: 0x0058ae70
void CNNTextControl::SetPosition(Vector const* newPosition)
{
    // Moves the anchor from the middle to the upper left corner.
    m_Attached = true;
    Vector attach;
    GetAttachPosition(&attach);
    if (!m_TopLeftAnchor)
    {
        attach.x -= m_Width * 0.5f;
        attach.y += m_Height * 0.5f;
    }

    Vector placed = {newPosition->x, newPosition->y, newPosition->z};
    if ((m_PositionFlags & WIN_POSITION_ADD_OFFSET) != 0)
    {
        placed.x += attach.x;
        placed.y += attach.y;
        placed.z += attach.z;
    }
    CWinControl::SetPosition(&placed); // the position is final here
    if (m_Width > 0.0f)
        m_FontString->SetScale(m_Width, TextDepth(this));
}

// Retail: 0x0058a7f0
void CNNTextControl::Draw()
{
    // Decomp-only: some owners draw their children without the loop of Win3D, so the shift is set
    // here.
    WidescreenHUDShiftScope const widescreenScope(WidescreenHUDShiftPixelsFor(this), true);
    if (GetGameOption(GAME_OPT_INTERFACE_GROUP) == 0)
        return;
    if (GetGameOption(GAME_OPT_NEURONET) == 0)
        return;
    if (GetGameOption(GAME_OPT_DRAW_TEXT_CONTROLS) == 0)
        return;

    DrawChildren();

    if (m_Typewriter)
        ShowTypedText();

    Vector const world = Placement.translation + Offset;
    m_FontString->SetScale(m_Width, world.z);
    if (m_FontString->ChildCount() == 0)
        return;
    if (m_FontString->FontIface == nullptr)
        m_FontString->SetFont(FindMenuFontImp("Normal"));
    if (m_FontString->FontIface == nullptr)
    {
        Win3DDisable(WIN3D_DEPTH_TEST);
        return;
    }
    if (-world.z < MIN_TEXT_DEPTH)
        return;

    SetDrawColour();

    m_LineCount = m_FontString->ChildCount();
    FontStringDrawOrigin origin;
    origin.VerticalAlign = FONT_ALIGN_START;
    float screenWidth = 0.0f;
    float screenHeight = 0.0f;
    TextWinProjectExtent(m_Width, m_Height, world.z, &screenWidth, &screenHeight);
    origin.Scale = screenWidth;
    origin.Height = screenHeight;
    if (m_UseCachedPlacement)
    {
        if (m_CachedSurfaceWidth != g_RenderSurfaceWidth)
            m_CachedPlacementValid = false;
        if (!m_CachedPlacementValid)
        {
            // Centred by the width of the text.
            m_CachedPlacementValid = true;
            TextWinProjectPoint(&world, &m_CachedX, &m_CachedY);
            int extent[2] = {0, 0};
            int const* const textExtent = m_FontString->GetExtent(extent);
            m_CachedX += (screenWidth - textExtent[0]) * 0.5f;
            m_CachedSurfaceWidth = g_RenderSurfaceWidth;
        }
        origin.HorizontalAlign = FONT_ALIGN_START;
        origin.x = m_CachedX;
        origin.y = m_CachedY;
    }
    else
    {
        origin.HorizontalAlign = (unsigned)m_Justification;
        TextWinProjectPoint(&world, &origin.x, &origin.y);
    }
    origin.DrawChildren(m_FontString, m_TrimLeft, m_TrimRight);
    Win3DDisable(WIN3D_DEPTH_TEST);
}

void CNNTextControl::ShowTypedText()
{
    if (m_PendingText.empty())
        m_PendingText = m_FontString->GetText();
    if (m_PendingText.empty())
        return;

    if ((unsigned)m_TypedCount > MAX_TYPED_CHARACTERS)
    {
        m_TypedCount = MAX_TYPED_CHARACTERS;
        m_Typewriter = false;
        EndTyping();
    }
    std::wstring const typed = m_PendingText.substr(0, (size_t)m_TypedCount);
    float const typedDepth = Placement.translation.z + Offset.z;
    m_FontString->SetScale(m_Width, typedDepth);
    m_FontString->SetText(typed.c_str());
}

void CNNTextControl::SetDrawColour()
{
    if (m_ColourOverride)
    {
        FontAtlasSetDrawColor((unsigned)PackRGBA(m_OverrideColour));
    }
    else if (m_Highlighted)
    {
        FontAtlasSetDrawColor((unsigned)PackRGBA(g_NNPaletteAmber));
    }
    else if (!HasFlag(WIN3D_ACTIVE))
    {
        FontAtlasSetDrawColor(INACTIVE_TEXT_COLOUR);
    }
    else
    {
        FontAtlasSetDrawColor((unsigned)PackRGBA(m_TextColour));
        if (m_Clickable)
        {
            Vector ray;
            Win3DCursorRay(&ray);
            if (HitTest(&ray) && m_HoverPulse)
            {
                ColorRGBA8 pulse = {0, 0, 0, 0};
                NNUIPulseBlend(&pulse);
                FontAtlasSetDrawColor((unsigned)PackRGBA(pulse));
            }
        }
    }
}

// A new text ends the typewriter's text. Setting the typewriter starts it again from the first
// character.
// Retail: 0x0058b360
intptr_t CNNTextControl::SetProperty(int msg, uintptr_t param2, uintptr_t param3)
{
    switch (msg)
    {
    case WIN_PROP_OFFSET:
    {
        Offset = *reinterpret_cast<Vector const*>(param2);
        if (m_MeshHolder.EngineInstance == INVALID_INSTANCE_INDEX)
            return 0;
        Vector local;
        GetAttachPosition(&local);
        if (!m_TopLeftAnchor)
        {
            local.x = local.x - m_Width * 0.5f;
            local.y = m_Height * 0.5f + local.y;
        }
        // Without WIN_POSITION_ADD_OFFSET the attachment is ignored.
        Vector const position =
            (m_PositionFlags & WIN_POSITION_ADD_OFFSET) != 0 ? local + Offset : Offset;
        CWinControl::SetPosition(&position);
        return 0;
    }
    case WIN_PROP_LIT:
        m_Highlighted = param2 != 0;
        return 0;
    case TEXT_PROP_SET_TEXT:
        StoreText(reinterpret_cast<wchar_t const*>(param2));
        break;
    case TEXT_PROP_SET_IDS:
        StoreTextIDs((unsigned)param2);
        break;
    case TEXT_PROP_GET_TEXT:
        return reinterpret_cast<intptr_t>(m_FontString->GetText());
    case TEXT_PROP_GET_LENGTH:
        return (intptr_t)wcslen(m_FontString->GetText());
    case TEXT_PROP_GET_LINE_COUNT:
        return m_LineCount;
    case TEXT_PROP_TRIM:
        TrimFromBits(&m_TrimLeft, param2);
        TrimFromBits(&m_TrimRight, param3);
        return 0;
    case TEXT_PROP_CLICKABLE:
        m_Clickable = param2 != 0;
        return 0;
    case WIN_PROP_COLOUR:
        m_ColourOverride = param3 == 1;
        m_OverrideColour = *reinterpret_cast<ColorRGBA8 const*>(param2);
        return 0;
    case TEXT_PROP_TYPEWRITER:
    {
        EndTyping();
        m_Typewriter = false;
        m_TypedCount = 1;
        m_TypeElapsed = 0.0f;
        m_PendingText.clear();
        if (param2 == 1)
        {
            m_Typewriter = true;
            m_TypeInterval = (unsigned)param3 * SECONDS_PER_MILLISECOND;
        }
        return 0;
    }
    case WIN_PROP_BLINK:
        m_Blink = false;
        if (param2 != 0)
        {
            m_Blink = true;
            m_ColourOverride = true;
        }
        return 0;
    default:
        return CWinControl::SetProperty(msg, param2, param3);
    }

    m_PendingText.clear();
    return 0;
}

CWinfactory<CNNEditControl> g_EditControlFactory("EditControl");

namespace
{
    wchar_t const EDIT_CURSOR[] = L"|";
    float const EDIT_BLINK_SECONDS = 0.5f;
    int const EDIT_NO_MAX_LENGTH = -1;
} // namespace

CNNEditControl::CNNEditControl()
    : m_CursorTimer(0.0f)
    , m_CursorShown(false)
    , m_MaxLength(EDIT_NO_MAX_LENGTH)
    , m_Editable(true)
    , m_DigitsOnly(false)
{
}

// Retail: 0x0058bcb0
void CNNEditControl::RemoveCursor()
{
    if (!m_CursorShown)
        return;

    std::wstring text = m_FontString->GetText();
    if (!text.empty())
    {
        text.pop_back();
        StoreText(text.c_str());
    }
    m_CursorShown = false;
}

// Retail: 0x0058bdb0
void CNNEditControl::Update()
{
    if (!m_Editable)
        return;

    m_CursorTimer += (float)GetClientFrameTimeCapped();
    while (m_CursorTimer >= EDIT_BLINK_SECONDS)
    {
        m_CursorTimer -= EDIT_BLINK_SECONDS;
        if (!m_CursorShown)
        {
            std::wstring const text = std::wstring(m_FontString->GetText()) + EDIT_CURSOR;
            StoreText(text.c_str());
            m_CursorShown = true;
        }
        else
        {
            RemoveCursor();
        }
    }

    CNNTextControl::Update();
}

// The maximum length counts a visible cursor too.
// Retail: 0x0058b7a0
bool CNNEditControl::KeyEvent(unsigned key, unsigned char* modifiers)
{
    if (!HasFlag(WIN3D_ACTIVE) || !m_Editable)
        return false;

    if (key == VK_RETURN && (*modifiers & WIN3D_KEY_RELEASED) != 0)
    {
        if (m_Parent == nullptr)
            return true;
        RemoveCursor();
        m_CursorTimer = 0.0f;
        ReportText(m_FontString->GetText(), true);
        return true;
    }

    if (key == VK_BACK)
    {
        if ((*modifiers & WIN3D_KEY_PRESSED) != 0)
            return true;
        EraseLastCharacter();
        return true;
    }

    // Enter with WIN3D_KEY_RELEASED clear comes here too, as the character 0x0d.
    if (key != VK_RETURN && key >= VK_NUMPAD0 && key <= VK_NUMPAD9)
        key -= VK_NUMPAD0 - '0';

    if (m_DigitsOnly && (key < '0' || key > '9'))
        return false;
    if ((*modifiers & WIN3D_KEY_PRESSED) != 0)
        return true;

    if (m_MaxLength > 0 && (int)wcslen(m_FontString->GetText()) + 1 > m_MaxLength)
        return true;

    char narrow[2] = {(char)(key & 0xff), '\0'};
    wchar_t wide[2] = {L'\0', L'\0'};
    if (MultiByteToWideChar(CP_UTF8, 0, narrow, (int)strlen(narrow), wide, _countof(wide)) <= 0)
        return true;

    RemoveCursor();
    m_CursorTimer = 0.0f;

    std::wstring const text = std::wstring(m_FontString->GetText()) + wide[0];
    StoreText(text.c_str());
    ReportText(m_FontString->GetText(), false);
    return true;
}

void CNNEditControl::EraseLastCharacter()
{
    RemoveCursor();
    m_CursorTimer = 0.0f;

    std::wstring text = m_FontString->GetText();
    if (!text.empty())
    {
        text.pop_back();
        StoreText(text.c_str());
    }
    ReportText(text.empty() ? nullptr : m_FontString->GetText(), false);
}

void CNNEditControl::ReportText(wchar_t const* text, bool enter)
{
    CWinControl* const owner = m_Parent != nullptr ? m_Parent->AsWinControl() : nullptr;
    if (owner != nullptr)
        owner->SetProperty(WIN_NOTIFY_EDIT_CHANGED, reinterpret_cast<uintptr_t>(text), enter);
}

// A length of 0 keeps the old limit.
// Retail: 0x0058c030
intptr_t CNNEditControl::SetProperty(int msg, uintptr_t param2, uintptr_t param3)
{
    switch (msg)
    {
    case TEXT_PROP_SET_TEXT:
        m_CursorShown = false;
        return CNNTextControl::SetProperty(msg, param2, param3);
    case EDIT_PROP_EDITABLE:
        if (param2 == 0)
        {
            m_Editable = false;
            RemoveCursor();
            return 1;
        }
        m_Editable = true;
        if (param3 != 0)
            m_MaxLength = (int)param3;
        return 1;
    case EDIT_PROP_DIGITS_ONLY:
        m_DigitsOnly = (param2 & 1) != 0;
        return 1;
    default:
        return CNNTextControl::SetProperty(msg, param2, param3);
    }
}
