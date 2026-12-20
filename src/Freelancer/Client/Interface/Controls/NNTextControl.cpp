// The text label and edit box: construction, Init and Create, text and font setting, drawing,
// mouse and key input and the properties. Declared in NNTextControl.h.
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

// Helpers local to this file.
namespace
{
    // Whether a typewriter run starts the looped typing sound ([Interface] typing_sound).
    bool s_TypingSound = true;
    // A blinking text pulses smoothly in its off colour ([Interface] smooth_text_blink).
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

    // How many CNNTextControls hold a typewriter run (m_Typing). The ctor clamps it to 0 from
    // below; the dtor and TEXT_PROP_TYPEWRITER decrement it and stop
    // UI_SOUND_TYPING_CHARACTERS when it reaches zero.
    int s_TextControlTypingCount = 0;

    // CNNTextControl's cached 3D math engine, acquired on first use.
    CI3DMathEngine* s_TextControlMath = nullptr;

    // The most characters a typewriter run shows; a longer text is shown whole.
    constexpr int MAX_TYPED_CHARACTERS = 0x3ff;
    // TEXT_PROP_TYPEWRITER's param3 is in milliseconds.
    constexpr float SECONDS_PER_MILLISECOND = 0.001f;
    // The colour phase of a blinking text flips once per this many seconds.
    constexpr double TEXT_BLINK_SECONDS = 1.0;
    // A text nearer than this (the negated depth) is not drawn.
    constexpr double MIN_TEXT_DEPTH = 0.001;
    // The colour of an inactive text: bytes 80 80 80 ff.
    constexpr unsigned INACTIVE_TEXT_COLOUR = 0xff808080;

    // The second argument every FontString scale call of this class gets.
    float TextDepth(CNNTextControl const* self)
    {
        return self->Offset.z + self->Placement.translation.z;
    }

    // TEXT_PROP_TRIM carries the two trim values as float bits in its dword arguments.
    void TrimFromBits(float* trim, uintptr_t bits)
    {
        BitCopy(*trim, (unsigned)bits);
    }
} // namespace

// Retail: 0x00589ba0
CNNTextControl::CNNTextControl()
{
    m_OverrideColour = {0, 0, 0, 0};
    m_PendingText = nullptr;
    m_PendingCapacity = 0;
    m_BlinkColourOn = {0, 0, 0, 0};
    m_BlinkColourOff = {0, 0, 0, 0};
    m_Width = 0.0f;
    m_Height = 0.0f;
    m_Highlighted = 0;
    m_Justification = FONT_ALIGN_START;
    // The palette cyan at full alpha.
    m_TextColour = g_NNPaletteCyan;
    m_TextColour.a = 0xff;
    m_LineCount = 0;
    TrimFromBits(&m_TrimLeft, 0);
    TrimFromBits(&m_TrimRight, 0);
    m_TextToolTipIDs = 0;
    m_Clickable = 0;
    m_ColourOverride = 0;
    m_Typewriter = 0;
    m_TypedCount = 1;
    m_TypeElapsed = 0.0f;
    m_TypeInterval = 0.05f;
    m_TopLeftAnchor = 0;
    m_Blink = 0;
    m_BlinkPhase = 0;
    m_BlinkElapsed = 0.0f;
    m_HoverPulse = 1;
    m_Typing = 0;
    if (s_TextControlTypingCount < 0)
        s_TextControlTypingCount = 0;

    m_FontString = static_cast<FontString*>(::operator new(sizeof(FontString)));
    m_FontString->Construct();
    m_CachedPlacementValid = 0;
    m_UseCachedPlacement = 0;
    m_InCaptureList = 0;
}

// Finish any typing run before releasing its text. Only the last run stops the shared typing
// sound.
// Retail: 0x00589d50
CNNTextControl::~CNNTextControl()
{
    if (m_Typing != 0)
    {
        // End the typewriter run; the full pending text goes into the FontString.
        m_Typing = 0;
        --s_TextControlTypingCount;
        if (s_TextControlTypingCount <= 0)
            StopUISoundSlot(UI_SOUND_TYPING_CHARACTERS);
        wchar_t* const text = m_PendingText;
        m_FontString->SetScale(m_Width, TextDepth(this));
        m_FontString->SetText(text);
    }
    m_FontString->ClearContents();

    // The FontString's own destructor (ClearContents again; the clear left no child).
    FontString* const string = m_FontString;
    if (string != nullptr)
    {
        string->ClearContents();
        string->FreeChildBuffer();
        ::operator delete(string);
    }
    m_FontString = nullptr;

    if (m_InCaptureList != 0)
        CWin3D::RemoveCapture(this);

    if (m_PendingText != nullptr)
    {
        free(m_PendingText);
        m_PendingText = nullptr;
        m_PendingCapacity = 0;
    }
}

// Resolve the parent hardpoint and set the label dimensions before loading its text.
// Retail: 0x0058a110
void CNNTextControl::Init(char const* styleName, Vector const* position, char const* hardpoint,
                         float width, float height, float fontScale, unsigned ids,
                         int justification,
                         int textToolTipIDs, unsigned char topLeftAnchor)
{
    // fontScale has no read in the body.
    (void)fontScale;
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
        // The current parent resolves the hardpoint; the result is not looked at.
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
    SetIDs(ids);
    m_Justification = justification;
    m_TextToolTipIDs = textToolTipIDs;
}

// Read the INI keys in order. A stringID uses the width and depth in effect when the key is
// read.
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
                // Straight into the FontString, not through SetFont.
                IFont* const font = FindMenuFontImp(ini->GetValueString());
                if (font != nullptr)
                    m_FontString->SetFont(font);
            }
            else if (ini->IsValue("offset"))
            {
                // The values are read in the order 1, 0, 2.
                float const y = (float)ini->GetValueFloat(1);
                float const x = ini->GetValueFloat(0);
                float const z = ini->GetValueFloat(2);
                Offset = {x, y, z};
            }
            else if (ini->IsValue("hardpoint"))
            {
                // Unlike Init, the name is not copied to m_HardpointName.
                MatrixSetIdentity(m_AttachXform.rotation);
                m_AttachXform.translation.z = 0.0f;
                m_AttachXform.translation.y = 0.0f;
                m_AttachXform.translation.x = 0.0f;
                // The new parent (the argument, not m_Parent) resolves it; the result is not
                // looked at.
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
                // Matched and skipped, no read.
            }
            else if (ini->IsValue("stringID"))
            {
                SetIDs((unsigned)(long)ini->GetValueFloat(0));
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

    // The parent is re-placed at its own position, which positions this control with it.
    CWin3D* const parentWin = GetParent();
    if (parentWin != nullptr)
        parentWin->SetPosition(&parentWin->Placement.translation);
    return true;
}

// Test the text rectangle. A hit also feeds the tooltip and notifies the parent of the hover.
// Retail: 0x0058a230
bool CNNTextControl::HitTest(Vector const* ray)
{
    if (m_TextToolTipIDs == 0 && m_Clickable == 0)
        return false;

    // The sums Position + Offset stay at full precision; each half extent is rounded to a float
    // first.
    double const sumX = (double)Placement.translation.x + (double)Offset.x;
    double const sumY = (double)Placement.translation.y + (double)Offset.y;
    float const centreZ =
        (float)((double)Placement.translation.z + (double)Offset.z);
    float const halfWidth = m_Width * 0.5f;
    float const halfHeight = m_Height * 0.5f;
    float const centreX = (float)(sumX + (double)halfWidth);
    float const centreY = (float)(sumY - (double)halfHeight);

    Vector const halfExtents = {halfWidth, halfHeight, 0.0f};
    Transform xform = {Matrix(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f),
                       {centreX, centreY, centreZ}};
    if (!Win3DRayHitsAABBHalfExtents(&halfExtents, &xform, ray))
        return false;

    if (m_TextToolTipIDs != 0)
    {
        ToolTipHoverInfo info;
        info.AuxField = 0;
        info.IDs = m_TextToolTipIDs;
        info.IDsAlt = m_TextToolTipIDs;
        info.Live = 1;
        info.WorldPos[0] = centreX;
        info.WorldPos[1] = centreY;
        info.WorldPos[2] = centreZ;
        info.HalfExtents[0] = halfWidth;
        info.HalfExtents[1] = halfHeight;
        info.HalfExtents[2] = 0.0f;
        NNToolTipFeedHover(&info);
    }

    CWin3D* const parentWin = GetParent();
    if (parentWin != nullptr)
    {
        CWinControl* const parentControl = parentWin->AsWinControl();
        if (parentControl != nullptr)
            parentControl->SetProperty(WIN_NOTIFY_TEXT_HOVER, reinterpret_cast<uintptr_t>(AsWinControl()), 0);
    }
    return true;
}

// Notify double clicks immediately. A captured left release reports a click without another hit
// test.
// Retail: 0x0058ad90
bool CNNTextControl::MouseEvent(Win3DMouseEvent const* event)
{
    if (m_Clickable == 0)
        return false;

    if (event->Button == WIN3D_MOUSE_LEFT && event->Action == WIN3D_MOUSE_DOUBLE_CLICK &&
        m_Parent != nullptr)
    {
        CWinControl* const parentControl = m_Parent->AsWinControl();
        if (parentControl != nullptr)
            parentControl->SetProperty(WIN_NOTIFY_DOUBLE_CLICK, reinterpret_cast<uintptr_t>(AsWinControl()), 0);
    }

    if (m_InCaptureList != 0)
    {
        m_InCaptureList = 0;
        CWin3D::RemoveCapture(this);
        if (event->Button != WIN3D_MOUSE_LEFT)
            return false;
        if (event->Action == WIN3D_MOUSE_RELEASE)
        {
            // True with or without a parent.
            if (m_Parent == nullptr)
                return true;

            CWinControl* const parentControl = m_Parent->AsWinControl();
            if (parentControl != nullptr)
                parentControl->SetProperty(WIN_NOTIFY_CLICK, reinterpret_cast<uintptr_t>(AsWinControl()),
                                           0);
            return true;
        }
    }

    // Onto the capture stack.
    if (event->Button != WIN3D_MOUSE_LEFT || event->Action == WIN3D_MOUSE_RELEASE)
        return false;
    m_InCaptureList = 1;
    CWin3D::PushCapture(this);
    return true;
}

// Retail: 0x0058af70
void CNNTextControl::SetOrientation(Matrix const* newOrientation)
{
    m_Attached = 1;
    Matrix attach;
    GetAttachOrientation(&attach);
    Matrix product;
    MathEngineCached(s_TextControlMath)->MulMatrix(product, *newOrientation, attach);
    Placement.rotation = product;
}

// Finish any typing run after updating the inactive children.
// Retail: 0x0058afd0
void CNNTextControl::UpdateInactive()
{
    // UpdateInactive on every inactive child.
    for (CWin3D* child = m_ChildHead; child != nullptr; child = child->GetNextSibling())
    {
        if (!child->HasFlag(WIN3D_ACTIVE))
            child->UpdateInactive();
    }
    // The typewriter stops: the same flush as TEXT_PROP_TYPEWRITER.
    if (m_Typing == 0)
        return;

    m_Typing = 0;
    --s_TextControlTypingCount;
    if (s_TextControlTypingCount <= 0)
        StopUISoundSlot(UI_SOUND_TYPING_CHARACTERS);
    m_FontString->SetScale(m_Width, TextDepth(this));
    m_FontString->SetText(m_PendingText);
}

// Advance the visible character count for Draw and update the blink colour independently.
// Retail: 0x0058b060
void CNNTextControl::Update()
{
    CWin3D::Update();

    // The typewriter runs while m_Typewriter is set, the FontString has a child slot (read
    // inline, no layout rebuild), the control is visible and the local server tick is not held.
    bool const hasChildren = m_FontString->HasChildSlots();
    if (m_Typewriter != 0 && hasChildren && HasFlag(WIN3D_VISIBLE) && !ShouldSkipLocalServerTick())
    {
        // An empty pending text takes a copy of the FontString's text; with no text there, a
        // non-empty pending text is emptied.
        if (m_PendingText == nullptr || m_PendingText[0] == L'\0')
        {
            wchar_t const* const source = m_FontString->GetText();
            if (source != nullptr)
            {
                unsigned const len = (unsigned)wcslen(source);
                HUDWideText pending = {m_PendingText, m_PendingCapacity};
                pending.Reserve(len + 1);
                m_PendingText = pending.Text;
                m_PendingCapacity = pending.Capacity;
                wcsncpy(m_PendingText, source, len);
                m_PendingText[len] = L'\0';
            }
            else if (m_PendingText != nullptr && m_PendingText[0] != L'\0')
            {
                m_PendingText[0] = L'\0';
            }
        }
        // Still nothing to type: on to the blink.
        if (m_PendingText != nullptr && m_PendingText[0] != L'\0')
        {
            // An elapsed time of exactly 0 starts the run (the looped typing sound), which takes
            // a typing reference once.
            if (m_TypeElapsed == 0.0f)
            {
                if (s_TypingSound)
                    PlayUISoundSlotLooped(UI_SOUND_TYPING_CHARACTERS);
                if (m_Typing == 0)
                {
                    m_Typing = 1;
                    ++s_TextControlTypingCount;
                }
            }
            m_TypeElapsed = (float)(GetClientFrameTimeCapped() +
                                             (double)m_TypeElapsed);
            int const length =
                m_PendingText != nullptr ? (int)wcslen(m_PendingText) : 0;
            while (m_TypeElapsed > m_TypeInterval)
            {
                m_TypeElapsed = m_TypeElapsed - m_TypeInterval;
                ++m_TypedCount;
                if (m_TypedCount < length)
                    continue;

                m_Typewriter = 0; // before the m_Typing test
                if (m_Typing == 0)
                    continue;

                m_Typing = 0;
                --s_TextControlTypingCount;
                if (s_TextControlTypingCount <= 0)
                    StopUISoundSlot(UI_SOUND_TYPING_CHARACTERS);
                m_FontString->SetScale(m_Width, TextDepth(this));
                m_FontString->SetText(m_PendingText);
            }
        }
    }
    else if (m_Typing != 0)
    {
        // A run in progress ends when the control is hidden or its FontString has no child
        // slot.
        if (!HasFlag(WIN3D_VISIBLE) || !hasChildren)
        {
            m_Typing = 0;
            --s_TextControlTypingCount;
            if (s_TextControlTypingCount <= 0)
                StopUISoundSlot(UI_SOUND_TYPING_CHARACTERS);
            m_FontString->SetScale(m_Width, TextDepth(this));
            m_FontString->SetText(m_PendingText);
        }
    }

    // The colour blink. The sum is stored as a float but compared (with TEXT_BLINK_SECONDS) at
    // full precision.
    if (m_Blink == 0)
        return;
    if (s_SmoothTextBlink)
    {
        // The off colour through the global UI pulse, every frame.
        NNUIPulseBlendFrom(&m_OverrideColour, m_BlinkColourOff);
        return;
    }
    double sum = GetClientFrameTimeCapped() + (double)m_BlinkElapsed;
    m_BlinkElapsed = (float)sum;
    if (sum > TEXT_BLINK_SECONDS)
    {
        // Whole periods subtracted, the phase toggling each time.
        unsigned char phase = m_BlinkPhase;
        do
        {
            sum = sum - TEXT_BLINK_SECONDS;
            phase = (unsigned char)(phase == 0);
        } while (sum > TEXT_BLINK_SECONDS);
        m_BlinkElapsed = (float)sum;
        m_BlinkPhase = phase;
    }
    if (m_BlinkPhase != 0)
        m_OverrideColour = m_BlinkColourOn;
    else
        m_OverrideColour = m_BlinkColourOff;
}

// Retail: 0x0058a5f0
void CNNTextControl::SetIDs(unsigned ids)
{
    if (ids != 0)
    {
        wchar_t buffer[0x1000];
        unsigned const count = GetIDsStringWWithRawFallback(ids, buffer, _countof(buffer));
        // "IDS?" when the lookup copied nothing.
        std::wstring temp;
        if (count == 0)
            temp.assign(L"IDS?");
        else
            temp.assign(buffer, count);
        m_FontString->SetScale(m_Width, TextDepth(this));
        m_FontString->SetText(temp.c_str());
        return;
    }
    m_FontString->SetScale(m_Width, TextDepth(this));
    m_FontString->SetText(L"");
}

// Retail: 0x0058a530
void CNNTextControl::SetText(wchar_t const* text)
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
    // The kind byte of a child slot is not looked at: every child gets the font.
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
void CNNTextControl::SetCachedDraw(unsigned char cached, unsigned char invalidate)
{
    m_UseCachedPlacement = cached;
    if (invalidate != 0)
        m_CachedPlacementValid = 0;
}

// Convert a centre anchor to the upper left when applying the attachment offset.
// Retail: 0x0058ae70
void CNNTextControl::SetPosition(Vector const* newPosition)
{
    // Keep the requested anchor separately; the base WinControl position is
    // the rectangle's upper-left corner when m_TopLeftAnchor is clear.
    m_RequestedPosition = *newPosition;
    m_Attached = 1;
    Vector attach;
    GetAttachPosition(&attach);
    if (m_TopLeftAnchor == 0)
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
    CWinControl::SetPosition(&placed); // a direct base call
    if (m_Width > 0.0f)
        m_FontString->SetScale(m_Width, TextDepth(this));
}

// Copy the visible prefix into the font string before measuring it. Cached placement centres the
// text once per surface width or invalidation.
// Retail: 0x0058a7f0
void CNNTextControl::Draw()
{
    // Decomp-only: owners that walk their children themselves (CHUDTargetBase, CNNMainButton)
    // reach this without the Win3D draw walk, so the control sets its own HUD shift.
    WidescreenHUDShiftScope const widescreenScope(WidescreenHUDShiftPixelsFor(this), true);
    // Three game options gate the draw before the child walk.
    if (GetGameOption(GAME_OPT_INTERFACE_GROUP) == 0)
        return;
    if (GetGameOption(GAME_OPT_NEURONET) == 0)
        return;
    if (GetGameOption(GAME_OPT_DRAW_TEXT_CONTROLS) == 0)
        return;

    // The children first (no visibility test of its own).
    DrawChildren();

    if (m_Typewriter != 0)
    {
        // An empty pending text takes the FontString's text.
        if (m_PendingText == nullptr || m_PendingText[0] == L'\0')
        {
            HUDWideText pending = {m_PendingText, m_PendingCapacity};
            pending.Assign(m_FontString->GetText(), 0xffffffff);
            m_PendingText = pending.Text;
            m_PendingCapacity = pending.Capacity;
        }
        if (m_PendingText != nullptr && m_PendingText[0] != L'\0')
        {
            // Past MAX_TYPED_CHARACTERS (unsigned) the run is cut there: the typewriter goes off
            // and a live run shows the whole text.
            if ((unsigned)m_TypedCount > MAX_TYPED_CHARACTERS)
            {
                m_TypedCount = MAX_TYPED_CHARACTERS;
                m_Typewriter = 0;            // before the m_Typing test
                if (m_Typing != 0)
                {
                    m_Typing = 0;
                    --s_TextControlTypingCount;
                    if (s_TextControlTypingCount <= 0)
                        StopUISoundSlot(UI_SOUND_TYPING_CHARACTERS);
                    wchar_t* const whole = m_PendingText;
                    Vector sum;
                    Win3DVec3Add(&sum, &Placement.translation, &Offset);
                    m_FontString->SetScale(m_Width, sum.z);
                    m_FontString->SetText(whole);
                }
            }
            // The first m_TypedCount characters become the text shown.
            wchar_t typed[MAX_TYPED_CHARACTERS + 1];
            wcsncpy(typed, m_PendingText, (size_t)m_TypedCount);
            typed[m_TypedCount] = L'\0';
            float const typedDepth = Placement.translation.z + Offset.z;
            m_FontString->SetScale(m_Width, typedDepth);
            m_FontString->SetText(typed);
        }
    }

    // Each sum rounded to a float.
    Vector const world = {Placement.translation.x + Offset.x, Placement.translation.y + Offset.y,
                          Placement.translation.z + Offset.z};
    m_FontString->SetScale(m_Width, world.z);
    // No line: nothing more, and no depth-test call.
    if (m_FontString->ChildCount() == 0)
        return;
    // No font: "Normal".
    if (m_FontString->FontIface == nullptr)
        m_FontString->SetFont(FindMenuFontImp("Normal"));
    if (m_FontString->FontIface == nullptr)
    {
        Win3DDisable(WIN3D_DEPTH_TEST);
        return;
    }
    // -z against MIN_TEXT_DEPTH (a double): below returns without the depth-test call; equal or
    // unordered go on.
    if (-(double)world.z < MIN_TEXT_DEPTH)
        return;

    // The colour.
    if (m_ColourOverride != 0)
    {
        FontAtlasSetDrawColor((unsigned)PackRGBA(m_OverrideColour));
    }
    else if (m_Highlighted != 0)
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
        if (m_Clickable != 0)
        {
            Vector ray;
            Win3DCursorRay(&ray);
            // A hit with m_HoverPulse set draws in the pulse colour.
            if (HitTest(&ray) && m_HoverPulse != 0)
            {
                ColorRGBA8 pulse = {0, 0, 0, 0};
                NNUIPulseBlend(&pulse);
                FontAtlasSetDrawColor((unsigned)PackRGBA(pulse));
            }
        }
    }

    m_LineCount = m_FontString->ChildCount(); // the line count
    // Scale / Height from TextWinProjectExtent.
    FontStringDrawOrigin origin;
    origin.x = 0.0f;
    origin.y = 0.0f;
    origin.HorizontalAlign = FONT_ALIGN_START;
    origin.VerticalAlign = FONT_ALIGN_START;
    float screenWidth = 0.0f;
    float screenHeight = 0.0f;
    TextWinProjectExtent(m_Width, m_Height, world.z, &screenWidth, &screenHeight);
    origin.Scale = screenWidth;
    origin.Height = screenHeight;
    if (m_UseCachedPlacement != 0)
    {
        // A different surface width drops the cache.
        if (m_CachedSurfaceWidth != g_RenderSurfaceWidth)
            m_CachedPlacementValid = 0;
        if (m_CachedPlacementValid == 0)
        {
            // x moves right by half of (box width - text width); the text width is widened as
            // unsigned.
            m_CachedPlacementValid = 1;
            TextWinProjectPoint(&world, &m_CachedX, &m_CachedY);
            int extent[2] = {0, 0};
            int const* const textExtent = m_FontString->GetExtent(extent);
            double const textWidth =
                (double)(unsigned)textExtent[0];
            m_CachedX = (float)(
                ((double)screenWidth - textWidth) * 0.5 +
                (double)m_CachedX);
            m_CachedSurfaceWidth = g_RenderSurfaceWidth;
        }
        // Left-aligned at the cached point.
        origin.HorizontalAlign = FONT_ALIGN_START;
        origin.x = m_CachedX;
        origin.y = m_CachedY;
    }
    else
    {
        // Aligned by m_Justification at the projected world point.
        origin.HorizontalAlign = (unsigned)m_Justification;
        TextWinProjectPoint(&world, &origin.x, &origin.y);
    }
    origin.DrawChildren(m_FontString, m_TrimLeft, m_TrimRight);
    Win3DDisable(WIN3D_DEPTH_TEST);
}

// Changing the label discards the pending text. Restarting the typewriter first completes the
// previous run.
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
        if (m_TopLeftAnchor == 0)
        {
            local.x = local.x - m_Width * 0.5f;
            local.y = m_Height * 0.5f + local.y;
        }
        // Without WIN_POSITION_ADD_OFFSET, Offset itself is placed, not local.
        Vector sum;
        Vector const* source = &Offset;
        if ((m_PositionFlags & WIN_POSITION_ADD_OFFSET) != 0)
        {
            sum.x = local.x + Offset.x;
            sum.y = local.y + Offset.y;
            sum.z = local.z + Offset.z;
            source = &sum;
        }
        Vector copy = {source->x, source->y, source->z};
        CWinControl::SetPosition(&copy); // a direct base call
        return 0;
    }
    case WIN_PROP_LIT:
        m_Highlighted = (unsigned char)(param2 != 0 ? 1 : 0);
        return 0;
    case TEXT_PROP_SET_TEXT:
        m_FontString->SetScale(m_Width, TextDepth(this));
        m_FontString->SetText(reinterpret_cast<wchar_t const*>(param2));
        break;
    case TEXT_PROP_SET_IDS:
        SetIDs((unsigned)param2);
        break;
    case TEXT_PROP_GET_TEXT:
        return reinterpret_cast<intptr_t>(m_FontString->GetText());
    case TEXT_PROP_GET_LENGTH:
        if (m_FontString->GetText() == nullptr)
            return 0;
        return (intptr_t)wcslen(m_FontString->GetText());
    case TEXT_PROP_GET_LINE_COUNT:
        return m_LineCount;
    case TEXT_PROP_UNKNOWN_22:
        // The original keeps param3 and param2 in two ints that nothing reads.
        return 0;
    case TEXT_PROP_TRIM:
        TrimFromBits(&m_TrimLeft, param2);
        TrimFromBits(&m_TrimRight, param3);
        return 0;
    case TEXT_PROP_CLICKABLE:
        m_Clickable = (unsigned char)(param2 != 0 ? 1 : 0);
        return 0;
    case WIN_PROP_COLOUR:
        // The override flag is param3 == 1; the colour is the four bytes param2 points at.
        m_ColourOverride = (unsigned char)(param3 == 1 ? 1 : 0);
        m_OverrideColour = *reinterpret_cast<ColorRGBA8 const*>(param2);
        return 0;
    case TEXT_PROP_TYPEWRITER:
    {
        if (m_Typing != 0)
        {
            m_Typing = 0;
            --s_TextControlTypingCount;
            if (s_TextControlTypingCount <= 0)
                StopUISoundSlot(UI_SOUND_TYPING_CHARACTERS);
            // The pending text goes in whole.
            wchar_t* const text = m_PendingText;
            float const depth = Placement.translation.z + Offset.z;
            m_FontString->SetScale(m_Width, depth);
            m_FontString->SetText(text);
        }
        m_Typewriter = 0;
        m_TypedCount = 1;
        m_TypeElapsed = 0.0f;
        if (m_PendingText != nullptr && m_PendingText[0] != L'\0')
            m_PendingText[0] = L'\0';
        // param2 == 1 turns the typewriter on with param3 (unsigned) milliseconds per step.
        if (param2 == 1)
        {
            m_Typewriter = 1;
            m_TypeInterval = (float)((double)(unsigned)param3 *
                                              (double)SECONDS_PER_MILLISECOND);
        }
        return 0;
    }
    case WIN_PROP_BLINK:
        m_Blink = 0;
        if (param2 != 0)
        {
            m_Blink = 1;
            m_ColourOverride = 1;
        }
        return 0;
    default:
        return CWinControl::SetProperty(msg, param2, param3);
    }

    // TEXT_PROP_SET_TEXT and TEXT_PROP_SET_IDS: a non-empty pending text is emptied.
    if (m_PendingText != nullptr && m_PendingText[0] != L'\0')
        m_PendingText[0] = L'\0';
    return 0;
}

// ---------------------------------------------------------------------------
// CNNEditControl
// ---------------------------------------------------------------------------

CWinfactory<CNNEditControl> g_EditControlFactory("EditControl");

// Constants local to this file.
namespace
{
    wchar_t const EDIT_CURSOR[] = L"|";
    float const EDIT_BLINK_SECONDS = 0.5f;
    // m_MaxLength of an edit control without a maximum length.
    int const EDIT_NO_MAX_LENGTH = -1;
} // namespace

CNNEditControl::CNNEditControl()
    : m_CursorTimer(0.0f)
    , m_CursorShown(0)
    , m_MaxLength(EDIT_NO_MAX_LENGTH)
    , m_Editable(1)
    , m_DigitsOnly(0)
{
}

// Retail: 0x0058bcb0
void CNNEditControl::RemoveCursor()
{
    // Nothing without the cursor.
    if (m_CursorShown == 0)
        return;

    // A non-empty copy of the text loses its last character and goes back in through
    // SetText.
    HUDWideText copy = {nullptr, 0};
    copy.Assign(m_FontString->GetText(), 0xffffffff);
    if (copy.Text != nullptr)
    {
        size_t const len = wcslen(copy.Text);
        if ((int)len > 0)
        {
            if (copy.Capacity > (unsigned)(len - 1))
                copy.Text[len - 1] = L'\0';
            SetText(copy.Text);
        }
    }
    m_CursorShown = 0;
    copy.Free();
}

// Blink by adding or removing a literal cursor character before the normal text update.
// Retail: 0x0058bdb0
void CNNEditControl::Update()
{
    // Not editable: straight out, without CNNTextControl's Update.
    if (m_Editable == 0)
        return;

    // The timer is stored as a float but compared at full precision; less or unordered skips.
    double const sum = GetClientFrameTimeCapped() + (double)m_CursorTimer;
    m_CursorTimer = (float)sum;
    if (sum >= (double)EDIT_BLINK_SECONDS)
    {
        // One toggle per EDIT_BLINK_SECONDS owed.
        do
        {
            m_CursorTimer = (float)((double)m_CursorTimer -
                                             (double)EDIT_BLINK_SECONDS);
            if (m_CursorShown == 0)
            {
                // The text plus '|' (a null text gives just the cursor).
                HUDWideText copy = {nullptr, 0};
                copy.Assign(m_FontString->GetText(), 0xffffffff);
                unsigned const len =
                    copy.Text != nullptr ? (unsigned)wcslen(copy.Text) : 0;
                copy.Reserve(len + 2);
                wcsncpy(&copy.Text[len], EDIT_CURSOR, 1);
                copy.Text[len + 1] = L'\0';
                SetText(copy.Text);
                m_CursorShown = 1;
                copy.Free();
            }
            else
            {
                RemoveCursor();
            }
        } while (m_CursorTimer >= EDIT_BLINK_SECONDS);
    }

    CNNTextControl::Update();
}

// Report edits and Enter to the parent. The length check includes a visible cursor because it
// runs before cursor removal.
// Retail: 0x0058b7a0
bool CNNEditControl::KeyEvent(unsigned key, unsigned char* modifiers)
{
    // Only an active, editable control.
    if (!HasFlag(WIN3D_ACTIVE) || m_Editable == 0)
        return false;

    if (key == VK_RETURN && (*modifiers & WIN3D_KEY_RELEASED) != 0)
    {
        // Enter. Without a parent nothing happens (but it is taken).
        if (m_Parent == nullptr)
            return true;
        RemoveCursor();
        m_CursorTimer = 0.0f;
        CWinControl* const owner = m_Parent->AsWinControl();
        if (owner != nullptr)
            owner->SetProperty(WIN_NOTIFY_EDIT_CHANGED, reinterpret_cast<uintptr_t>(m_FontString->GetText()), 1);
        return true;
    }

    if (key == VK_BACK)
    {
        // Backspace.
        if ((*modifiers & WIN3D_KEY_PRESSED) != 0)
            return true;
        RemoveCursor();
        m_CursorTimer = 0.0f;

        HUDWideText copy = {nullptr, 0};
        copy.Assign(m_FontString->GetText(), 0xffffffff);
        int len = 0;
        if (copy.Text != nullptr)
        {
            len = (int)wcslen(copy.Text);
            if (len > 0)
            {
                if (copy.Capacity > (unsigned)(len - 1))
                    copy.Text[len - 1] = L'\0';
                SetText(copy.Text);
            }
        }
        // A missing parent counts as a parent that is no WinControl: the text is edited and
        // nobody is notified.
        CWinControl* const owner = m_Parent != nullptr ? m_Parent->AsWinControl() : nullptr;
        if (len - 1 > 0)
        {
            if (owner != nullptr)
                owner->SetProperty(WIN_NOTIFY_EDIT_CHANGED, reinterpret_cast<uintptr_t>(m_FontString->GetText()), 0);
        }
        else if (owner != nullptr)
        {
            owner->SetProperty(WIN_NOTIFY_EDIT_CHANGED, 0, 0);
        }
        copy.Free();
        return true;
    }

    // The numeric keypad types '0'..'9'. Enter without WIN3D_KEY_RELEASED comes here too, as
    // the character 0x0d.
    if (key != VK_RETURN && key >= VK_NUMPAD0 && key <= VK_NUMPAD9)
        key -= VK_NUMPAD0 - '0';

    if (m_DigitsOnly != 0 && (key < '0' || key > '9'))
        return false;
    if ((*modifiers & WIN3D_KEY_PRESSED) != 0)
        return true;

    // With a maximum, a text already that long takes nothing more. A control whose text was
    // never set (or set to null) has no copy, which counts as empty.
    if (m_MaxLength > 0)
    {
        HUDWideText copy = {nullptr, 0};
        copy.Assign(m_FontString->GetText(), 0xffffffff);
        int const len = copy.Text != nullptr ? (int)wcslen(copy.Text) : 0;
        copy.Free();
        if (len + 1 > m_MaxLength)
            return true;
    }

    // The key's low byte as a one-byte UTF-8 string, widened by MultiByteToWideChar.
    char narrow[2] = {(char)(key & 0xff), '\0'};
    wchar_t wide[2] = {L'\0', L'\0'};
    if (MultiByteToWideChar(CP_UTF8, 0, narrow, (int)strlen(narrow), wide, _countof(wide)) <= 0)
        return true;

    RemoveCursor();
    m_CursorTimer = 0.0f;

    HUDWideText copy = {nullptr, 0};
    copy.Assign(m_FontString->GetText(), 0xffffffff);
    unsigned const len = copy.Text != nullptr ? (unsigned)wcslen(copy.Text) : 0;
    copy.Reserve(len + 2);
    wcsncpy(&copy.Text[len], wide, 1);
    copy.Text[len + 1] = L'\0';

    // A missing parent is handled as in the Backspace path.
    SetText(copy.Text);
    CWinControl* const owner = m_Parent != nullptr ? m_Parent->AsWinControl() : nullptr;
    if (owner != nullptr)
        owner->SetProperty(WIN_NOTIFY_EDIT_CHANGED, reinterpret_cast<uintptr_t>(m_FontString->GetText()), 0);
    copy.Free();
    return true;
}

// Remove the cursor when editing stops. A zero length argument preserves the previous limit.
// Retail: 0x0058c030
intptr_t CNNEditControl::SetProperty(int msg, uintptr_t param2, uintptr_t param3)
{
    switch (msg)
    {
    case TEXT_PROP_SET_TEXT:
        // The new text carries no cursor.
        m_CursorShown = 0;
        return CNNTextControl::SetProperty(msg, param2, param3);
    case EDIT_PROP_EDITABLE:
        if (param2 == 0)
        {
            m_Editable = 0;
            RemoveCursor();
            return 1;
        }
        m_Editable = 1;
        if (param3 != 0) // unsigned: only zero keeps the old maximum
            m_MaxLength = (int)param3;
        return 1;
    case EDIT_PROP_DIGITS_ONLY:
        m_DigitsOnly = (param2 & 1) != 0 ? 1 : 0;
        return 1;
    default:
        return CNNTextControl::SetProperty(msg, param2, param3);
    }
}
