// The solar game object (CClientSolarGameobj): creation, update, the radius, the draw with
// the waypoint marker, collisions, the explosion, the [Solar] keys and the door / effect
// notify; and its factory ClientGameobjCreateSolar.
//
// The class is declared in Objects/ClientSolarGameobj.h; the base classes are in GameObj.cpp
// and EquippedObj.cpp.
//
// Retail: freelancer.exe, Client\space\solar.cpp.

#include "ClientSolarGameobj.h"
#include "EquippedObj.h"
#include "Common/Solar.h"
#include "GameObjInternal.h"
#include "DALib/DALib.h"
#include "Common/CliArch.h"
#include "Common/Fuse.h"  // std::vector<unsigned short> (Common.dll's instance, extern template)
#include "ClientObjDB.h"
#include "Common/Csys.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "EngBase/EngBase.h"
#include "Core/GameOptions.h"
#include "Common/Audio/ClientSoundArch.h"
#include "Space/Effects/JumpEffect.h"
#include "Space/HUD/HUD_Waypoint.h"
#include "Common/Mouse.h"
#include "Interface/Controls/UIPulse.h"
#include "Interface/Win3DEngineSubmit.h"
#include "Space/PlayerBehavior.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Space/Environment/StarSphere.h"
#include "Space/Environment/StarSys.h"
#include "Space/Environment/TexturePanels.h"
#include "Space/Effects/TradeLaneRingRuntime.h"
#include "Common/Graphics/VisEffectArch.h"
#include "CreateEffect.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <set>
#include <string>
#include <windows.h>

// Variables local to this file.
namespace
{
    // solar.cpp's 3D math engine, acquired on first use by GetPhysicalRadiusAndCenter.
    CI3DMathEngine* s_SolarMath = nullptr;

    // The waypoint marker's size: 1 up to WAYPOINT_SCALE_START_DISTANCE from the player, beyond
    // it the distance times WAYPOINT_SCALE_PER_METRE, capped at WAYPOINT_MAX_SCALE.
    constexpr double WAYPOINT_SCALE_START_DISTANCE = 2500.0;
    constexpr float WAYPOINT_SCALE_PER_METRE = 0.0005f;
    constexpr double WAYPOINT_MAX_SCALE = 99.0;

} // namespace

// Retail: 0x005475b0
CClientSolarGameobj::CClientSolarGameobj()
    : CClientEquippedObj(ClientGameobjKind::SOLAR)
{
    // DockScript's buffer past the first char is not written.
    StarSphere = 0;
    DockScript.Length = 0;
    DockScript.Data[0] = '\0';
    TradeLaneActive = true;
    BurnColor.r = 1.0f;
    BurnColor.g = 1.0f;
    BurnColor.b = 1.0f;
    JumpEffectID.Clear();
    GateEffect = nullptr;
}

// Retail: 0x00547680
CClientSolarGameobj::~CClientSolarGameobj()
{
    // GateEffect is not cleared after the delete.
    delete GateEffect;
    // Disconnect from the ObjDB and from this INotify.
    if (m_Object != nullptr)
    {
        CEqObj* const eqObj = ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ);
        eqObj->Disconnect(GetClientObjDB());
        ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ)->Disconnect(static_cast<INotify*>(this));
    }
}

// Retail: 0x005477d0
void CClientSolarGameobj::Create(Archetype::CRootArchetype* arch)
{
    CreateOpenConnect(this, CObject::CLASS_SOLAR, arch);
}

// Retail: 0x00547760
bool CClientSolarGameobj::Find(unsigned const& id)
{
    return FindAndConnect(this, CObject::CLASS_SOLAR, id);
}

// Retail: 0x00547850
void CClientSolarGameobj::PostCreateInit()
{
    // Then the nebula at the position into m_CurrentNebula, its fog factor into
    // m_NebulaFogFactor.
    CClientEquippedObj::PostCreateInit();
    CNebulaEffect* const nebula =
        StarSysFindNebula(&GetPosition(), &m_NebulaFogFactor, nullptr);
    m_CurrentNebula = nebula;
}

// Retail: 0x00547880
void CClientSolarGameobj::Update(float dt)
{
    // In multiplayer the CSolar runs the dumb update.
    if (!SinglePlayer())
        ObjectCast<CObject>(m_Object, CObject::CLASS_SOLAR)->Update(dt, CObject::UPDATE_DUMB);

    CClientEquippedObj::Update(dt);

    if (GateEffect != nullptr)
        GateEffect->Update(dt);

    // The star's intensity update.
    if (StarSphere != nullptr)
    {
        StarSphere->UpdateIntensity(dt);
    }
}

// Use the glow extent for star spheres and the instance bounds for planets, suns and moons.
// Retail: 0x00548110
float CClientSolarGameobj::GetPhysicalRadiusAndCenter(Vector& center)
{
    if (StarSphere != nullptr)
    {
        Vector starPos;
        StarSphere->GetOwnerPosition(&starPos);
        center = starPos;
        return StarSphere->MaxGlowScale();
    }

    // A planet / star / moon type -> the engine instance's extent, center taken to world space.
    CSimple* const simple = ObjectCast<CSimple>(m_Object, CObject::CLASS_SOLAR);
    if ((simple->GetType() & (OBJ_MOON | OBJ_PLANET | OBJ_SUN)) != 0)
    {
        float radius = 0.0f;
        long const inst = GetIndex();
        DALib::g_Engine->GetInstanceExtent(inst, INSTANCE_EXTENT_SUBTREE,
                                         &radius, &center);
        Transform const& xform = GetTransform();
        Vector world;
        MathEngineCached(s_SolarMath)->TransformXform(world, xform, center);
        center = world;
        return radius;
    }

    return CClientGameobj::GetPhysicalRadiusAndCenter(center);
}

// Helpers local to this file.
namespace
{
    // Beyond WAYPOINT_SCALE_START_DISTANCE from the player the waypoint marker grows with the full
    // distance, capped; 1 without a player.
    float WaypointMarkerSize(CClientGameobj* waypoint)
    {
        IObjRW* const player = GetPlayerObjRW();
        if (player == nullptr)
            return 1.0f;
        Vector const& playerPos = player->GetPosition();
        Vector const& pos = waypoint->GetPosition();
        double const dx = (double)pos.x - playerPos.x;
        double const dy = (double)pos.y - playerPos.y;
        double const dz = (double)pos.z - playerPos.z;
        double const distance = std::sqrt((dy * dy + dx * dx) + dz * dz);
        if (!(distance > WAYPOINT_SCALE_START_DISTANCE))
            return 1.0f;
        double const scaled = distance * (double)WAYPOINT_SCALE_PER_METRE;
        return scaled > WAYPOINT_MAX_SCALE ? (float)WAYPOINT_MAX_SCALE : (float)scaled;
    }
} // namespace

// Draw stars and waypoints separately. A skipped draw returns LOD {0, LOD_GROUP_NONE}.
// Retail: 0x00548220
unsigned* CClientSolarGameobj::SubmitDraw(unsigned* outLOD, CSpaceCamera* camera, unsigned cachedLOD,
                                       Transform const* xform, void* extra)
{
    unsigned lod = MakeLodWord(0, LOD_GROUP_NONE);
    CSimple* const simple = ObjectCast<CSimple>(m_Object, CObject::CLASS_SOLAR);

    // A star is drawn only with GAME_OPT_SUN on, and gives {SPHERE_INSIDE, LOD_GROUP_NONE}.
    if (StarSphere != nullptr)
    {
        if (GetGameOption(GAME_OPT_SUN) == 0)
        {
            *outLOD = lod;
            return outLOD;
        }
        StarSphere->DrawSimple(camera);
        *outLOD = MakeLodWord(SPHERE_INSIDE, LOD_GROUP_NONE);
        return outLOD;
    }

    unsigned const typeBits = simple->GetType();
    bool submit = false;
    if ((typeBits & (OBJ_MOON | OBJ_PLANET | OBJ_SUN)) != 0)
    {
        // Planet / star / moon -> drawn only with GAME_OPT_PLANETS on.
        if (GetGameOption(GAME_OPT_PLANETS) == 0)
        {
            *outLOD = lod;
            return outLOD;
        }
        submit = true;
    }
    else if ((typeBits & OBJ_BLACKHOLE) != 0)
    {
        *outLOD = lod;
        return outLOD;
    }
    else if ((typeBits & OBJ_WAYPOINT) == 0)
    {
        // Not a waypoint solar -> the ordinary draw.
        submit = true;
    }

    if (submit)
    {
        // CClientEquippedObj's draw into a temporary.
        unsigned temp = 0;
        unsigned* const result =
            CClientEquippedObj::SubmitDraw(&temp, camera, cachedLOD, xform, extra);
        *outLOD = *result;
        return outLOD;
    }

    // The waypoint marker -- only while the software cursor is drawn and the HUD_Waypoint
    // exists and is active; its fade is fetched before the active test.
    if (GetClientMouseCursorDrawFlag() == 0)
    {
        *outLOD = lod;
        return outLOD;
    }
    CHUD_Waypoint* const waypoint = CHUD_Waypoint::GetInstance();
    if (waypoint == nullptr)
    {
        *outLOD = lod;
        return outLOD;
    }
    bool const active = CHUD_Waypoint::GetInstance()->IsActive();
    float const fade = CHUD_Waypoint::GetInstance()->GetScale();
    if (!active)
    {
        *outLOD = lod;
        return outLOD;
    }

    ColorRGBA8 color = g_NNPaletteViolet;
    float const size = WaypointMarkerSize(this);

    // SubmitWin3DMaterialEngineInstance's answer (a sphere class) is the new LOD
    // {answer, LOD_GROUP_NONE}.
    color.a = (unsigned char)(
        (long)((double)color.a * fade));
    long const inst = GetIndex();
    int const answer = SubmitWin3DMaterialEngineInstance(
        camera, (intptr_t)inst, true, color, false, size, false,
        0);
    lod = MakeLodWord((unsigned short)answer, LOD_GROUP_NONE);

    // The waypoint bit is re-read.
    if ((unsigned short)answer < SPHERE_STRADDLING ||
        (ObjectCast<CSimple>(m_Object, CObject::CLASS_SOLAR)->GetType() & OBJ_WAYPOINT) == 0)
    {
        *outLOD = lod;
        return outLOD;
    }

    // The outline pass.
    ColorRGBA8 const outline = {0xff, 0x80, 0xff, (unsigned char)(long)((double)fade * 255.0f)};
    long const outlineInst = GetIndex();
    SubmitWin3DTintedEngineInstanceWrapped(
        camera, (intptr_t)outlineInst, true, outline, false, size,
        0);
    *outLOD = lod;
    return outLOD;
}

// Retail: 0x00548520
void CClientSolarGameobj::OnSurfaceCollisionHit(ClientCollisionRecord const* contact,
                                                void const* subObjID, CClientGameobj* other,
                                                void const* otherSubObjID)
{
    // A moon, planet, sun or black hole ignores the hit.
    if ((ObjectCast<CSimple>(m_Object, CObject::CLASS_SOLAR)->GetType() & (OBJ_MOON | OBJ_PLANET | OBJ_SUN | OBJ_BLACKHOLE)) != 0)
        return;
    CClientEquippedObj::OnSurfaceCollisionHit(contact, subObjID, other, otherSubObjID);
}

// Moons, planets, suns and black holes ignore munition hits.
// Retail: 0x00548570
void CClientSolarGameobj::OnMunitionHit(ClientCollisionRecord const* contact, void const* subObjID,
                                        CClientGameobj* munition)
{
    if ((ObjectCast<CSimple>(m_Object, CObject::CLASS_SOLAR)->GetType() & (OBJ_MOON | OBJ_PLANET | OBJ_SUN | OBJ_BLACKHOLE)) != 0)
        return;
    CClientEquippedObj::OnMunitionHit(contact, subObjID, munition);
}

// Retail: 0x005485b0
void CClientSolarGameobj::Explode(Vector const* pos)
{
    CClientEquippedObj::Explode(pos);
}

// Initialise equipment before reading the solar's client settings and locating its nebula.
// Retail: 0x005485c0
void CClientSolarGameobj::ReadINI(INIReader& reader)
{
    CClientEquippedObj::PostCreateInit();

    while (reader.ReadValue())
    {
        if (reader.IsValue("ring"))
        {
            // A new TexturePanels; nothing keeps the pointer but the panels'
            // global list.
            FixedString<0x20> zone;
            zone = reader.GetValueString(0);
            FixedString<MAX_PATH> file;
            file = reader.GetValueString(1);
            // A ring lives in its zone; one whose zone the system does not have is left out.
            if (Universe::GetZone(StarSysGetActiveSystemID(), zone.Data) == nullptr)
            {
                g_Fdump(FDUMP_ERROR,
                        "%s(%d) : *** ERROR: %s: ring %s names zone %s, which the system does not "
                        "have; the ring is left out\n",
                        __FILE__, __LINE__, reader.GetFileName(), file.Data, zone.Data);
                continue;
            }
            TexturePanelsCreate()->Load(file.Data, zone.Data);
        }
        else if (reader.IsValue("burn_color"))
        {
            // The values are read in the order 1, 0, 2.
            float const green = reader.GetValueFloat(1);
            float const red = reader.GetValueFloat(0);
            float const blue = reader.GetValueFloat(2);
            float const INV255 = 1.0f / 255.0f;
            BurnColor.r = red * INV255;
            BurnColor.g = green * INV255;
            BurnColor.b = blue * INV255;
        }
        else if (reader.IsValue("dock_script"))
        {
            DockScript = reader.GetValueString();
        }
        else if (reader.IsValue("voice"))
        {
            char const* const voice = reader.GetValueString();
            CSolar* const solar = ObjectCast<CSolar>(m_Object, CObject::CLASS_SOLAR);
            solar->VoiceID = CreateID(voice);
        }
        else if (reader.IsValue("jump_effect"))
        {
            JumpEffectID.ID = CreateID(reader.GetValueString());
        }
        else if (reader.IsValue("star"))
        {
            // A listed star.
            StarSphere = StarSphereCreateListed(this);
            char path[MAX_PATH];
            GetFileSysPath(path, "solar\\stararch.ini", DALib::g_DataFileSystem);
            StarSphere->Load(path, reader.GetValueString());
        }
    }

    // The nebula into m_CurrentNebula, its fog factor into m_NebulaFogFactor.
    CNebulaEffect* const nebula =
        StarSysFindNebula(&GetPosition(), &m_NebulaFogFactor, nullptr);
    m_CurrentNebula = nebula;
}

CClientGameobj* ClientGameobjCreateSolar()
{
    return new CClientSolarGameobj();
}

// Helpers local to this file.
namespace
{
    // Notify's door sounds: the solar's open_sound or close_sound at the root, pose identity --
    // the same createeffect.h sequence as the ship's bay doors.
    void SolarDoorSound(CClientSolarGameobj* go, bool open)
    {
        // The archetype is read through the 0x303 narrowing.
        CObject* const obj = go->GetObject();
        CObject* const solar = ObjectCast<CObject>(obj, CObject::CLASS_SOLAR);
        ScopedEffectArch scoped;
        EffectArch& arch = scoped.Arch;
        IDString const* const soundID =
            Archetype::CliSolarDoorSound(solar->GetArchetype()->Companion, open);
        arch.SndEffect = LookupClientSoundArch(soundID);

        Transform pose;
        TransformSetIdentity(pose);
        long const engineIndex = go->GetIndex();
        CreateEffectOnGameobj(go, &arch, engineIndex, &pose);
    }
} // namespace

// Handle door sounds, jump effects and lane disruptions before forwarding the event.
// Retail: 0x005478f0
void CClientSolarGameobj::Notify(Event code, void* param)
{
    // Every path ends in CClientEquippedObj's Notify.
    int const kind = (int)code;
    if (kind == INotify::DOCK_ANIM_STARTED)
    {
        // The archetype is read through the narrowing.
        CObject* const obj = m_Object;
        CObject* const solar = ObjectCast<CObject>(obj, CObject::CLASS_SOLAR);
        Archetype::CEqObjArchetype const* const solarArch =
            static_cast<Archetype::CEqObjArchetype const*>(solar->GetArchetype());
        if (solarArch->DockingCamera)
            SolarDoorSound(this, *static_cast<unsigned char const*>(param) != 0);
    }
    else if (kind == INotify::SOLAR_GATE_STATE_CHANGED)
    {
        // GATE_STATE_OPEN needs no action. The jump gate effect test calls GetTypeBits twice.
        int const state = *static_cast<int const*>(param);
        if (state == INotify::GATE_STATE_OPENING)
        {
            // A failed allocation stores null.
            SolarDoorSound(this, true);
            if ((GetTypeBits() & OBJ_JUMP_GATE) != 0 || (GetTypeBits() & OBJ_JUMP_HOLE) != 0)
            {
                if (GateEffect == nullptr)
                    GateEffect = new (std::nothrow) JumpGateEffect(this);
            }
        }
        else if (state == INotify::GATE_STATE_CLOSING)
        {
            // Fire sets the effect's fire flag.
            SolarDoorSound(this, false);
            if ((GetTypeBits() & OBJ_JUMP_GATE) != 0 || (GetTypeBits() & OBJ_JUMP_HOLE) != 0)
            {
                if (GateEffect != nullptr)
                    GateEffect->Fire();
            }
        }
        else if (state == INotify::GATE_STATE_CLOSED)
        {
            if ((GetTypeBits() & OBJ_JUMP_GATE) != 0 || (GetTypeBits() & OBJ_JUMP_HOLE) != 0)
            {
                delete GateEffect;
                GateEffect = nullptr;
            }
        }
    }
    else if (kind == INotify::SHIELD_ONLINE_STATE_CHANGED)
    {
        // CEShield passes its online flag. Going offline disrupts the lane, and coming
        // back online clears that shield's disruption.
        CObject* const obj = m_Object;
        CSimple const* const simple = ObjectCast<CSimple>(obj, CObject::CLASS_SOLAR);
        if ((simple->GetType() & OBJ_TRADELANE_RING) != 0)
            TradeLaneActive =
                TradeLaneSolarLaneSwitch(this, *static_cast<unsigned char const*>(param));
    }
    CClientEquippedObj::Notify(code, param);
}
