// The HUD element registry and the CHUDItem base class, the CHudfactory registration chain, and
// CHUD_Steer (the mouse-flight steering arrow).
//
// The classes are declared in HUD.h.
//
// Retail: freelancer.exe, Client\space\HUD.cpp.

#include "HUD.h"

#include "Common/Equip.h"
#include "Common/Object.h"
#include "Common/Csys.h"
#include "Common/IObjInspectImpl.h"
#include "Common/INIReader.h"
#include "Common/DecompExtended.h"
#include "Common/Fonts/FontString.h"
#include "Core/GameOptions.h"
#include "Core/RenderMgr.h"
#include "Core/FrameTimer.h"
#include "Core/Widescreen.h"   // decomp-only (widescreen)
#include "HUD_Status.h"
#include "Common/Mouse.h"
#include "Interface/Controls/UIPulse.h"
#include "Space/PlayerBehavior.h"
#include "Space/Letterbox.h"
#include "Common/Graphics/ShapeDB.h"
#include "Interface/Controls/ToolTipHoverInfo.h"
#include "Interface/Win3D.h"

#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "EngBase/EngBase.h"
#include "RendComp/RendComp.h"
#include "Shading/Shading.h"
#include "X86Math/X86Math.h"

#include <math.h>
#include <string.h>

// Helpers local to this file.
namespace
{
    // Constants local to this file.
    // CHUD_Steer::Render(): the steering range in pixels is range x surface width x this.
    double const STEER_RANGE_PIXELS_PER_WIDTH = 0.0012499999720603228;
    // CHUD_Steer::Render()'s arrow row: interface units between the centre and an arrow per
    // steering range of distance, the arrows' depth, and the size of an arrow at the centre.
    float const ARROW_OFFSET_PER_RANGE = 0.265f;
    float const ARROW_DEPTH = -1.0f;
    float const ARROW_BASE_SIZE = 0.1f;

    CHUDItemFactory* s_HUDFactoryHead = nullptr;
    CHUDItemFactory* s_HUDFactoryTail = nullptr;

    CHUDItem* s_HUDItemHead = nullptr;
    CHUDItem* s_HUDItemTail = nullptr;

    // SetHUDINIPath()'s copy of the hud.ini path (at most 0x103 characters).
    unsigned s_HUDINIPathLength = 0;
    char s_HUDINIPath[MAX_PATH] = {};

    // The [HUD] static_txm texture.
    TextureRef s_HUDStaticTexture;

    // [HUD] static_blend.
    HUDStaticBlend s_HUDStaticBlend = HUD_STATIC_BLEND_SRCALPHA_ONE;

    // CHUD_Steer::Render()'s arrow row: whether and where its length is clamped, the arrow
    // spacing and the growth of the arrow scale with the length ([SteeringArrows]).
    bool s_ClampArrowLength = true;
    float s_MaxArrowLength = 1.0f;
    float s_ArrowSpacing = 0.15000000596046448f;
    float s_ArrowSizePerLength = 0.5f;

    const DecompExtended::Key STEERING_ARROW_KEYS[] = {
        DecompExtended::Bool("SteeringArrows", "clamp_length", &s_ClampArrowLength, true,
                           DecompExtended::SIDE_CLIENT,
                           "The mouse-flight steering arrows end at max_length; false lets them "
                           "reach the cursor, with more arrows the farther it is."),
        DecompExtended::Float("SteeringArrows", "max_length", &s_MaxArrowLength, 1.0f,
                            DecompExtended::SIDE_CLIENT, "steering ranges",
                            "Longest row of mouse-flight steering arrows, in units of the "
                            "steering circle's range.")
            .Range(0.0, 100.0),
        DecompExtended::Float("SteeringArrows", "spacing", &s_ArrowSpacing, 0.15f,
                            DecompExtended::SIDE_CLIENT, "steering ranges",
                            "Distance of the first steering arrow from the centre and between "
                            "two arrows.")
            .Range(0.01, 10.0),
        DecompExtended::Float("SteeringArrows", "size_per_length", &s_ArrowSizePerLength, 0.5f,
                            DecompExtended::SIDE_CLIENT, "scale per steering range",
                            "Growth of a steering arrow's size with its distance from the centre "
                            "(size = distance x this + 0.1).")
            .Range(0.0, 100.0),
    };

    DecompExtended::Registration s_SteeringArrowKeysRegistration(STEERING_ARROW_KEYS);

    // The player's ship: the player's IObjRW, its CBase sub-object tested against null, the
    // CEqObj that CBase holds, and the ship class test.
    CEqObj* HUDPlayerShip()
    {
        IObjRW* const objRW = GetPlayerObjRW();
        CBase* const base = static_cast<IObjInspectImpl*>(objRW);
        if (base == nullptr)
            return nullptr;
        CEqObj* const eqObj = static_cast<CEqObj*>(base->Cobject());
        if (eqObj == nullptr)
            return nullptr;
        if (!IsObjectClass(eqObj, CObject::CLASS_SHIP))
            return nullptr;
        return eqObj;
    }

    // Render()'s cursor Y: with the mouse-flight lock on or the hold
    // timer past 0.25 s, "INVERSE MOUSE" flips the cursor against the surface height.
    int HUDSteerCursorY(int cursorY)
    {
        bool const flightView = IsMouseFlightLocked() || IsMouseFlightHoldThresholdReached();
        if (flightView && GetGameOption(GAME_OPT_INVERSE_MOUSE) != 0)
            return (int)g_RenderSurfaceHeight - cursorY;
        return cursorY;
    }

    // Whether the steering arrows may show: not while the player ship's behaviour interface
    // blocks user steering, in a trade lane or under the letterbox. True without a ship.
    bool IsSteeringArrowAllowed()
    {
        CEqObj* const ship = HUDPlayerShip();
        if (ship == nullptr)
            return true;

        IBehaviorManager* const behavior = ship->GetBehaviorInterface();
        bool const steeringAllowed = behavior == nullptr || behavior->GetAllowUserSteering();
        if (static_cast<CShip*>(ship)->IsUsingTradelane() || IsLetterboxVisible())
            return false;
        return steeringAllowed;
    }

    // The values of a [HUD] section.
    void ReadHUDSection(INIReader& reader)
    {
        while (reader.ReadValue())
        {
            if (reader.IsValue("shapes"))
            {
                g_HUDShapeDB.Load(reader.GetValueString(), DALib::g_DataFileSystem);
            }
            else if (reader.IsValue("static_txm"))
            {
                s_HUDStaticTexture.Load(reader.GetValueString());
            }
            else if (reader.IsValue("static_blend"))
            {
                // Read as a float, then truncated.
                s_HUDStaticBlend = (HUDStaticBlend)(int)reader.GetValueFloat(0);
            }
        }
    }

    // The element of the reader's current section. Every factory whose name matches the header
    // is asked in chain order; the first one that returns an element wins. Null without one.
    CHUDItem* CreateHUDItem(INIReader& reader)
    {
        for (CHUDItemFactory* factory = s_HUDFactoryHead; factory != nullptr;
             factory = factory->GetNext())
        {
            if (!reader.IsHeader(factory->GetSectionName().Data))
                continue;
            CHUDItem* const item = factory->Create(reader);
            if (item != nullptr)
                return item;
        }
        return nullptr;
    }

    void AppendHUDItem(CHUDItem* item)
    {
        if (s_HUDItemTail != nullptr)
        {
            s_HUDItemTail->Next = item;
        }
        else
        {
            s_HUDItemHead = item;
        }
        s_HUDItemTail = item;
    }
} // namespace

// Retail: 0x004c8b10
void HUDVec3ScaleByInverse(Vector* out, Vector const* in, float length)
{
    *out = *in * (1.0f / length);
}

// Retail: 0x004c8b40
void HUDMatrixRotationY(Matrix* m, float angle)
{
    *m = RotationY(angle);
}

// Retail: 0x004c8b80
void HUDMatrixRotateRows12(Matrix* m, float angle)
{
    *m = MultiplyMatrices(RotationX(angle), *m);
}

// Retail: 0x004c8bc0
void HUDMatrixRotateRows01(Matrix* m, float angle)
{
    *m = MultiplyMatrices(RotationZ(angle), *m);
}

// ============================================================================================
// CHUDItem
// ============================================================================================

CHUDItem::CHUDItem()
{
    Next = nullptr;
    m_ToolTipIDs = 0;
}

// Retail: 0x004c8630
CHUDItem::~CHUDItem()
{
    // m_Target's own destructor stops the watch.
}

// Retail: 0x0053e4a0
void CHUDItem::SetViewport(int const*)
{
}

// Retail: 0x004b6c50
bool CHUDItem::Init()
{
    return true;
}

// Retail: 0x00401e90
void CHUDItem::Shutdown()
{
}

// Retail: 0x004c81a0
void CHUDItem::SetTarget(IObjRW* newTarget)
{
    // Watches the object's Watchable (null stays null).
    m_Target.Set(newTarget);
}

// Retail: 0x0053aaa0
void CHUDItem::Render(CSpaceCamera*, float)
{
}

// Retail: 0x0053f330
bool CHUDItem::FilterCommand(SpaceCommand*)
{
    return false;
}

// Retail: 0x0053f330
bool CHUDItem::HandleCommand(SpaceCommand*)
{
    return false;
}

// Retail: 0x004c81d0
void CHUDItem::ShowToolTip()
{
    if (m_ToolTipIDs == 0)
        return;

    // IDsAlt = the id and IDs = this + id (the tool-tip's "same source" key).
    ToolTipHoverInfo info;
    info.IDsAlt = m_ToolTipIDs;
    info.IDs = (int)(reinterpret_cast<intptr_t>(this) + m_ToolTipIDs);
    NNToolTipFeedHover(&info);
}

// ============================================================================================
// CHUDItemFactory
// ============================================================================================

CHUDItemFactory::CHUDItemFactory(char const* name)
{
    // A null name leaves it empty.
    m_Next = nullptr;
    m_SectionName = name;
    AddToFactoryList();
}

// Retail: 0x004c8350
CHUDItemFactory::~CHUDItemFactory()
{
    RemoveFromFactoryList();
}

// Retail: 0x0053e180
CHUDItem* CHUDItemFactory::Create(INIReader&)
{
    return nullptr;
}

// ============================================================================================
// Registry
// ============================================================================================

// Retail: 0x004c72a0
void HUDElementFactoryListInit()
{
    s_HUDFactoryHead = nullptr;
    s_HUDFactoryTail = nullptr;
}

// Retail: 0x004c72b0
void CHUDItemFactory::AddToFactoryList()
{
    if (s_HUDFactoryTail != nullptr)
    {
        s_HUDFactoryTail->m_Next = this;
        s_HUDFactoryTail = this;
        return;
    }
    s_HUDFactoryHead = this;
    s_HUDFactoryTail = this;
}

// Retail: 0x004c72e0
void CHUDItemFactory::RemoveFromFactoryList()
{
    CHUDItemFactory* prev = nullptr;
    CHUDItemFactory* cur = s_HUDFactoryHead;
    if (cur == nullptr)
        return;
    while (cur != this)
    {
        prev = cur;
        cur = cur->m_Next;
        if (cur == nullptr)
            return;
    }
    if (prev != nullptr)
        prev->m_Next = cur->m_Next;
    else
        s_HUDFactoryHead = cur->m_Next;
    if (cur == s_HUDFactoryTail)
        s_HUDFactoryTail = prev;
    m_Next = nullptr;
}

// Retail: 0x004c7260
void HUDElementListInit()
{
    s_HUDItemHead = nullptr;
    s_HUDItemTail = nullptr;
}

// Retail: 0x004c7330
void HUDElementListSetTarget(IObjRW* newTarget)
{
    for (CHUDItem* item = s_HUDItemHead; item != nullptr; item = item->Next)
        item->SetTarget(newTarget);
}

// Retail: 0x004c78a0
void HUDElementListSetViewport(int const* viewRect4)
{
    for (CHUDItem* item = s_HUDItemHead; item != nullptr; item = item->Next)
        item->SetViewport(viewRect4);
}

// Retail: 0x004c8090
void HUDElementListRender(CSpaceCamera* camera, float deltaSeconds)
{
    DALib::g_MaterialBatcher->SetBinOrder(1, -1);
    for (CHUDItem* item = s_HUDItemHead; item != nullptr; item = item->Next)
        item->Render(camera, deltaSeconds);
    DALib::g_MaterialBatcher->SetBinOrder(1, 1);
}

// Retail: 0x004c7820
bool HUDElementListFilterCommand(SpaceCommand* command)
{
    for (CHUDItem* item = s_HUDItemHead; item != nullptr; item = item->Next)
    {
        if (item->FilterCommand(command))
            return true;
    }
    return false;
}

// Retail: 0x004c7860
bool HUDElementListHandleCommand(SpaceCommand* command)
{
    for (CHUDItem* item = s_HUDItemHead; item != nullptr; item = item->Next)
    {
        if (item->HandleCommand(command))
            return true;
    }
    return false;
}

// All elements finish Shutdown while the entire list is still alive.
// Retail: 0x004c77a0
void HUDElementListShutdown()
{
    if (s_HUDStaticTexture.Texture != nullptr)
    {
        DALib::g_TextureLib->ReleaseTextureRecord(s_HUDStaticTexture.Texture);
        s_HUDStaticTexture.Texture = nullptr;
    }
    for (CHUDItem* item = s_HUDItemHead; item != nullptr; item = item->Next)
        item->Shutdown();
    CHUDItem* item = s_HUDItemHead;
    while (item != nullptr)
    {
        CHUDItem* const nextItem = item->Next;
        delete item;
        item = nextItem;
    }
    s_HUDItemTail = nullptr;
    s_HUDItemHead = nullptr;
    g_HUDShapeDB.Clear();
}

// Retail: 0x004c7370
void SetHUDINIPath(char const* path)
{
    if (path == nullptr)
    {
        s_HUDINIPathLength = 0;
        s_HUDINIPath[0] = '\0';
        return;
    }
    unsigned len = (unsigned)strlen(path);
    if (len >= MAX_PATH)
        len = MAX_PATH - 1;
    memcpy(s_HUDINIPath, path, len);
    s_HUDINIPath[len] = '\0';
    s_HUDINIPathLength = len;
}

TextureRef* GetHUDStaticTexture()
{
    return &s_HUDStaticTexture;
}

HUDStaticBlend GetHUDStaticBlend()
{
    return s_HUDStaticBlend;
}

// Build the active list in file order. A failed Init discards the element without
// trying another factory for that section.
// Retail: 0x004c73d0
void LoadHUDElementsFromINI()
{
    INIReader reader;
    if (!reader.Open(s_HUDINIPath, false))
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: hud file not found '%s'\n", __FILE__, __LINE__,
              s_HUDINIPath);
    }
    else if (reader.ReadHeader())
    {
        do
        {
            if (reader.IsHeader("HUD"))
            {
                ReadHUDSection(reader);
                continue;
            }

            CHUDItem* const item = CreateHUDItem(reader);
            if (item == nullptr)
            {
                g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: HUD - unknown INI entry '%s'\n", __FILE__, __LINE__, reader.GetHeaderPtr());
                continue;
            }

            if (item->Init())
            {
                AppendHUDItem(item);
            }
            else
            {
                delete item;
            }
        } while (reader.ReadHeader());
    }

    ResetMouseFlightState();
}

// Measure radians from positive Y, turning towards negative X. The zero vector gives zero.
// Retail: 0x0053eb10
float HUDVectorAngle(float x, float y)
{
    return atan2f(-x, y);
}

// ============================================================================================
// CHUD_Steer
// ============================================================================================

CHUD_Steer::CHUD_Steer(INIReader& reader)
{
    m_Range = 200.0f;
    m_Radius = 40.0f;
    m_MeshHolder.LoadFromPath("interface\\hud\\HUD_steeringarrow.3db", 0, true);

    while (reader.ReadValue())
    {
        if (reader.IsValue("radius"))
            m_Radius = reader.GetValueFloat(0);
        else if (reader.IsValue("range"))
            m_Range = reader.GetValueFloat(0);
    }
}

// Retail: 0x004c8c20
CHUD_Steer::~CHUD_Steer()
{
    // The holder's own destructor then runs the same release again and finds nothing.
    if (m_MeshHolder.EngineInstance != INVALID_INSTANCE_INDEX)
        m_MeshHolder.ReleaseWithAnim();
}

// Once the cursor leaves the dead zone, space the arrows in units of steering range.
// Retail: 0x004c8680
void CHUD_Steer::Render(CSpaceCamera*, float)
{
    // Neither argument is read.

    bool const allowed = IsSteeringArrowAllowed();

    // Under the 0.25s hold, only a locked mouse-flight draws.
    if (!IsMouseFlightHoldThresholdReached() && !IsMouseFlightLocked())
        return;
    if (HUDStatusIsTurretView() || HUDStatusIsRearView())
        return;
    if (ShouldSkipLocalServerTick())
        return;
    if (!allowed)
        return;

    int cursorX = 0;
    int cursorY = 0;
    int cursorZ = 0;
    GetClientSoftwareCursor(&cursorX, &cursorY, &cursorZ);
    int const surfaceW = (int)g_RenderSurfaceWidth;
    int const surfaceH = (int)g_RenderSurfaceHeight;

    // The cursor's offset from the surface centre, the range in pixels, and radius / range as the
    // dead zone.
    float const cursorYf = (float)HUDSteerCursorY(cursorY);
    float const halfW = (float)(surfaceW / 2);
    float const halfH = (float)(surfaceH / 2);
    // Decomp-only Hor+: the steering circle is interface, scaled by height like the rest of it
    // (the original uses the surface width).
    float const rangePixels = (float)(
        m_Range * WidescreenEquivalentSurfaceWidth() * STEER_RANGE_PIXELS_PER_WIDTH);
    int const cursorYi = (int)cursorYf;
    Vector const offset = {cursorX - halfW, cursorYi - halfH, 0.0f};
    float const deadZone = m_Radius / m_Range;

    // The length clamped to s_MaxArrowLength (unless the clamp is off), and zero inside the
    // dead zone.
    float length = Length(offset * (1.0f / rangePixels));
    if (s_ClampArrowLength && length > s_MaxArrowLength)
        length = s_MaxArrowLength;
    if (length <= deadZone)
        length = 0.0f;

    // The arrow's roll.
    float const angle = HUDVectorAngle(offset.x, -offset.y);

    Win3DBeginDraw();

    // The HUD chrome colour into the holder's user floats.
    m_MeshHolder.SetColor(g_HUDChromeColorRGBA);

    Matrix const rotation = RotationZ(angle);

    // One arrow segment every s_ArrowSpacing while below the length: placed at
    // rotation * (0, t * 0.265, 0) with z = -1, scaled by t * s_ArrowSizePerLength + 0.1.
    for (float t = s_ArrowSpacing; t < length; t += s_ArrowSpacing)
    {
        Transform xform;
        xform.rotation = ScaleMatrix(rotation, t * s_ArrowSizePerLength + ARROW_BASE_SIZE);
        xform.translation = RotateVector(rotation, {0.0f, t * ARROW_OFFSET_PER_RANGE, ARROW_DEPTH});

        DALib::g_Engine->SetInstanceMatrix(m_MeshHolder.EngineInstance, &xform);
        DALib::g_Engine->UpdateInstance(m_MeshHolder.EngineInstance, 0, 0.0f);
        DALib::g_Renderer->RenderInstance(Win3DGetCamera(), m_MeshHolder.EngineInstance, 1.0f, 0, nullptr,
                               nullptr);
    }

    Win3DEndDraw();
}

// Retail: 0x004c84a0
CHUDItem* CHUD_SteerFactory::Create(INIReader& reader)
{
    return new CHUD_Steer(reader);
}

// Variables local to this file.
namespace
{
    CHUD_SteerFactory s_HUDSteerFactory("Steer");
} // namespace
