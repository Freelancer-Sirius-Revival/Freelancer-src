// The game object of a solar: stars, jump gates, the waypoint marker, door sounds and trade lane
// rings.
//
// Retail: freelancer.exe, Client\space\solar.cpp.

#include "ClientSolarGameobj.h"
#include "EquippedObj.h"
#include "Common/Solar.h"
#include "GameObjInternal.h"
#include "DALib/DALib.h"
#include "Common/CliArch.h"
#include "Common/Fuse.h"  // std::vector<unsigned short> is exported by Common.dll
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
#include "Space/Environment/PlanetRing.h"
#include "Space/Effects/TradeLaneRingRuntime.h"
#include "Common/Graphics/EffectArch.h"
#include "CreateEffect.h"
#include "X86Math/X86Math.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <string>
#include <windows.h>

// Variables local to this file.
namespace
{
    // The waypoint marker has the size 1 near the player and grows with the distance in meters.
    constexpr float WAYPOINT_SCALE_START_DISTANCE = 2500.0f;
    constexpr float WAYPOINT_SCALE_PER_METRE = 0.0005f;
    constexpr float WAYPOINT_MAX_SCALE = 99.0f;

    // Once for each object: it is read each time that its system is loaded.
    void ReportUnknownStar(WorldObjectID solarID, INIReader& reader)
    {
        static std::set<WorldObjectID> s_Reported;
        if (!s_Reported.insert(solarID).second)
            return;
        g_Fdump(FDUMP_ERROR,
                "%s(%d) : *** ERROR: %s: [Object] %s names star %s, which stararch.ini does not have; "
                "the star is invisible\n",
                __FILE__, __LINE__, reader.GetFileName(), FormatLogID((unsigned int)solarID, true),
                reader.GetValueString());
    }
} // namespace

// Retail: 0x005475b0
CClientSolarGameobj::CClientSolarGameobj()
    : CClientEquippedObj(ClientGameobjKind::SOLAR)
{
    StarSphere = 0;
    TradeLaneActive = true;
    JumpEffectID.Clear();
}

// Retail: 0x00547680
CClientSolarGameobj::~CClientSolarGameobj()
{
    GateEffect.reset();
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
bool CClientSolarGameobj::Find(WorldObjectID const& id)
{
    return FindAndConnect(this, CObject::CLASS_SOLAR, id);
}

// Retail: 0x00547850
void CClientSolarGameobj::PostCreateInit()
{
    CClientEquippedObj::PostCreateInit();
    CNebulaEffect* const nebula =
        StarSysFindNebula(&GetPosition(), &m_NebulaFogFactor, nullptr);
    m_CurrentNebula = nebula;
}

// Retail: 0x00547880
void CClientSolarGameobj::Update(float dt)
{
    // In multiplayer the server moves the solars.
    if (!SinglePlayer())
        ObjectCast<CObject>(m_Object, CObject::CLASS_SOLAR)->Update(dt, CObject::UPDATE_DUMB);

    CClientEquippedObj::Update(dt);

    if (GateEffect != nullptr)
        GateEffect->Update(dt);

    if (StarSphere != nullptr)
    {
        StarSphere->UpdateIntensity(dt);
    }
}

// For a star the size of its glow. For planets, suns and moons the size of the mesh.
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

    CSimple const* const simple = ObjectCast<CSimple>(m_Object, CObject::CLASS_SOLAR);
    if ((simple->GetType() & (OBJ_MOON | OBJ_PLANET | OBJ_SUN)) != 0)
    {
        float radius = 0.0f;
        long const inst = GetIndex();
        DALib::g_Engine->GetInstanceExtent(inst, INSTANCE_EXTENT_SUBTREE,
                                         &radius, &center);
        Transform const& xform = GetTransform();
        center = TransformPoint(xform, center);
        return radius;
    }

    return CClientGameobj::GetPhysicalRadiusAndCenter(center);
}

// Helpers local to this file.
namespace
{
    // 1 without a player.
    float WaypointMarkerSize(CClientGameobj const* waypoint)
    {
        IObjRW const* const player = GetPlayerObjRW();
        if (player == nullptr)
            return 1.0f;
        float const distance = Length(waypoint->GetPosition() - player->GetPosition());
        if (distance <= WAYPOINT_SCALE_START_DISTANCE)
            return 1.0f;
        return std::min<float>(distance * WAYPOINT_SCALE_PER_METRE, WAYPOINT_MAX_SCALE);
    }
} // namespace

// Suns and planets have game options of their own. The waypoint is only drawn while the mouse
// cursor is on the screen.
// Retail: 0x00548220
LodResult CClientSolarGameobj::SubmitDraw(CSpaceCamera* camera, LodResult cached, Transform const* xform,
                                          void* extra)
{
    CSimple const* const simple = ObjectCast<CSimple>(m_Object, CObject::CLASS_SOLAR);

    if (StarSphere != nullptr)
    {
        if (GetGameOption(GAME_OPT_SUN) == 0)
            return {};
        StarSphere->DrawSimple(camera);
        return {SPHERE_INSIDE, LOD_GROUP_NONE};
    }

    unsigned const typeBits = simple->GetType();
    bool submit = false;
    if ((typeBits & (OBJ_MOON | OBJ_PLANET | OBJ_SUN)) != 0)
    {
        if (GetGameOption(GAME_OPT_PLANETS) == 0)
            return {};
        submit = true;
    }
    else if ((typeBits & OBJ_BLACKHOLE) != 0)
        return {};
    else if ((typeBits & OBJ_WAYPOINT) == 0)
    {
        submit = true;
    }

    if (submit)
    {
        return CClientEquippedObj::SubmitDraw(camera, cached, xform, extra);
    }

    if (!GetClientMouseCursorDrawFlag())
        return {};
    CHUD_Waypoint const* const waypoint = CHUD_Waypoint::GetInstance();
    if (waypoint == nullptr)
        return {};
    bool const active = CHUD_Waypoint::GetInstance()->IsActive();
    float const fade = CHUD_Waypoint::GetInstance()->GetScale();
    if (!active)
        return {};

    ColorRGBA8 color = NN_PALETTE_VIOLET;
    float const size = WaypointMarkerSize(this);

    color.a = (unsigned char)(long)(color.a * fade);
    long const inst = GetIndex();
    LodResult lod;
    lod.Sphere = (unsigned short)SubmitWin3DMaterialEngineInstance(
        camera, (intptr_t)inst, true, color, false, size, false,
        0);

    if (lod.Sphere < SPHERE_STRADDLING ||
        (ObjectCast<CSimple>(m_Object, CObject::CLASS_SOLAR)->GetType() & OBJ_WAYPOINT) == 0)
        return lod;

    ColorRGBA8 const outline = {0xff, 0x80, 0xff, (unsigned char)(long)(fade * 255.0f)};
    long const outlineInst = GetIndex();
    SubmitWin3DTintedEngineInstanceWrapped(
        camera, (intptr_t)outlineInst, true, outline, false, size,
        0);
    return lod;
}

// Retail: 0x00548520
void CClientSolarGameobj::OnSurfaceCollisionHit(ClientCollisionRecord const* contact,
                                                unsigned short subObjID, CClientGameobj const* other,
                                                unsigned short otherSubObjID)
{
    if ((ObjectCast<CSimple>(m_Object, CObject::CLASS_SOLAR)->GetType() & (OBJ_MOON | OBJ_PLANET | OBJ_SUN | OBJ_BLACKHOLE)) != 0)
        return;
    CClientEquippedObj::OnSurfaceCollisionHit(contact, subObjID, other, otherSubObjID);
}

// Moons, planets, suns and black holes ignore hits.
// Retail: 0x00548570
void CClientSolarGameobj::OnMunitionHit(ClientCollisionRecord const* contact, unsigned short subObjID,
                                        CClientGameobj const* munition)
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

// Retail: 0x005485c0
void CClientSolarGameobj::ReadINI(INIReader& reader)
{
    CClientEquippedObj::PostCreateInit();

    while (reader.ReadValue())
    {
        if (reader.IsValue("ring"))
        {
            // The ring belongs to the global list of the texture panels.
            FixedString<0x20> zone;
            zone = reader.GetValueString(0);
            FixedString<MAX_PATH> file;
            file = reader.GetValueString(1);
            // A ring needs its zone. Without it the ring is left out.
            if (Universe::GetZone(zone.Data) == nullptr)
            {
                g_Fdump(FDUMP_ERROR,
                        "%s(%d) : *** ERROR: %s: ring %s names zone %s, which the system does not "
                        "have; the ring is left out\n",
                        __FILE__, __LINE__, reader.GetFileName(), file.Data, zone.Data);
                continue;
            }
            PlanetRingCreate()->Load(file.Data, zone.Data);
        }
        else if (reader.IsValue("voice"))
        {
            char const* const voice = reader.GetValueString();
            CSolar* const solar = ObjectCast<CSolar>(m_Object, CObject::CLASS_SOLAR);
            solar->VoiceID = (VoiceProfileID)CreateID(voice);
        }
        else if (reader.IsValue("jump_effect"))
        {
            JumpEffectID.ID = CreateID(reader.GetValueString());
        }
        else if (reader.IsValue("star"))
        {
            StarSphere = StarSphereCreateListed(this);
            char path[MAX_PATH];
            GetFileSysPath(path, "solar\\stararch.ini", DALib::g_DataFileSystem);
            if (StarSphere->Load(path, reader.GetValueString()) != STAR_LOADED)
                ReportUnknownStar(ObjectCast<CSimple>(m_Object, CObject::CLASS_SOLAR)->GetID(), reader);
        }
        // burn_color and dock_script have no effect.
    }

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
    void SolarDoorSound(CClientSolarGameobj* go, bool open)
    {
        CObject const* const obj = go->GetObject();
        CObject const* const solar = ObjectCast<CObject>(obj, CObject::CLASS_SOLAR);
        EffectArch arch;
        IDString const* const soundID =
            Archetype::CliSolarDoorSound(solar->GetArchetype()->Companion, open);
        arch.SndEffect = LookupClientSoundArch(soundID);

        Transform pose;
        TransformSetIdentity(pose);
        long const engineIndex = go->GetIndex();
        CreateEffectOnGameobj(go, &arch, engineIndex, &pose);
    }
} // namespace

// Door sounds, jump gate effects and disruptions of a trade lane.
// Retail: 0x005478f0
void CClientSolarGameobj::Notify(Event code, void* param)
{
    int const kind = (int)code;
    if (kind == INotify::DOCK_ANIM_STARTED)
    {
        CObject const* const obj = m_Object;
        CObject const* const solar = ObjectCast<CObject>(obj, CObject::CLASS_SOLAR);
        Archetype::CEqObjArchetype const* const solarArch =
            static_cast<Archetype::CEqObjArchetype const*>(solar->GetArchetype());
        if (solarArch->DockingCamera)
            SolarDoorSound(this, *static_cast<unsigned char const*>(param) != 0);
    }
    else if (kind == INotify::SOLAR_GATE_STATE_CHANGED)
    {
        int const state = *static_cast<int const*>(param);
        if (state == INotify::GATE_STATE_OPENING)
        {
            SolarDoorSound(this, true);
            if ((GetTypeBits() & (OBJ_JUMP_GATE | OBJ_JUMP_HOLE)) != 0)
            {
                if (GateEffect == nullptr)
                    GateEffect = std::make_unique<JumpGateEffect>(this);
            }
        }
        else if (state == INotify::GATE_STATE_CLOSING)
        {
            SolarDoorSound(this, false);
            if ((GetTypeBits() & (OBJ_JUMP_GATE | OBJ_JUMP_HOLE)) != 0)
            {
                if (GateEffect != nullptr)
                    GateEffect->Fire();
            }
        }
        else if (state == INotify::GATE_STATE_CLOSED)
        {
            if ((GetTypeBits() & (OBJ_JUMP_GATE | OBJ_JUMP_HOLE)) != 0)
            {
                GateEffect.reset();
            }
        }
    }
    else if (kind == INotify::SHIELD_ONLINE_STATE_CHANGED)
    {
        // A trade lane ring without its shield is disrupted. The lane works again when the shield
        // is back.
        CObject const* const obj = m_Object;
        CSimple const* const simple = ObjectCast<CSimple>(obj, CObject::CLASS_SOLAR);
        if ((simple->GetType() & OBJ_TRADELANE_RING) != 0)
            TradeLaneActive =
                TradeLaneSolarLaneSwitch(this, *static_cast<bool const*>(param));
    }
    CClientEquippedObj::Notify(code, param);
}

// Retail: 0x005484c0
void CClientSolarGameobj::TradeLaneSolarActivate(bool activate, WorldObjectID shipID)
{
    CSolar* const solar = ObjectCast<CSolar>(GetObject(), CObject::CLASS_SOLAR);
    if (solar->IsLaneRing())
        TradeLaneRingSideCommand(this, shipID, activate);
    if (!SinglePlayer())
        solar->Activate(activate, (unsigned)shipID);
}
