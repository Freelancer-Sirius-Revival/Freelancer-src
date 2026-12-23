// The ship in the client: jump, docking and trade lane, thrust and damage effects, voice
// messages, lights, and the creation of effects.
//
// Retail: freelancer.exe, Client\space\ship.cpp and Client\space\createeffect.h.

#include "ClientShipGameobj.h"
#include "Common/EShield.h"
#include "Common/Solar.h"
#include "ClientSolarGameobj.h"

#include "GameObjInternal.h"

#include "DALib/DALib.h"
#include "Space/Effects/CliLauncher.h"
#include "Common/CliArch.h"
#include "Debris.h"
#include "Space/Effects/ClientEquipFX.h"
#include "Space/Effects/Action_Explode.h"
#include "Space/Effects/ClientFuse.h"
#include "ClientObjDB.h"
#include "Common/Csys.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Common/NewCharDB.h"
#include "Common/PubStateGraph.h"
#include "Server/Pub.h"
#include "Server/SpaceObjInfo.h"
#include "Common/CmnMisc.h"
#include "DACOM/DACOM.h"
#include "Common/Constants.h"
#include "Common/PhySys.h"
#include "Space/Effects/EffectTypes.h"
#include "EngBase/EngBase.h"
#include "Common/Graphics/FadeToBlack.h"
#include "Common/Graphics/EngineLight.h"
#include "Common/Graphics/GameLight.h"
#include "Core/GameOptions.h"
#include "Core/FrameTimer.h"
#include "Common/Audio/ClientSoundArch.h"
#include "NeuroNet/NNMessaging.h"
#include "NeuroNet/NNModal.h"
#include "Interface/EventHandler.h"
#include "Space/HUD/HUD_DamageIndicator.h"
#include "Space/HUD/HUD_Status.h"
#include "Space/Effects/JumpEffect.h"
#include "Space/Effects/GateTunnel.h"
#include "Render/IFLAppearance.h"
#include "Space/HUD/HUD_Waypoint.h"
#include "Common/Mouse.h"
#include "Interface/Controls/UIPulse.h"
#include "Interface/Win3DEngineSubmit.h"
#include "Space/ActionLand.h"
#include "Space/Effects/ParticleEffect.h"
#include "Space/PlayerBehavior.h"
#include "Space/PlayerSpawn.h"
#include "RendComp/RendComp.h"
#include "Network/ServerConnect.h"
#include "SoundManager/SoundManager.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Space/SceneObjDraw.h"
#include "Space/SpaceApp.h"
#include "Space/Environment/StarSphere.h"
#include "Space/Environment/StarSys.h"
#include "Space/Environment/TexturePanels.h"
#include "Space/Effects/TradeLaneRingRuntime.h"
#include "Common/Graphics/EffectArch.h"
#include "Common/Graphics/VisEffectArch.h"
#include "CreateEffect.h"
#include "X86Math/X86Math.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <set>
#include <string>
#include <windows.h>

// Constants local to this file.
namespace
{
    constexpr double RAND_SCALE = 1.0 / 32768.0;
    // Below this health of an engine the voice warns.
    constexpr double ENGINE_CRITICAL_HEALTH = 0.05;
    // Seconds.
    constexpr float JUMP_MAX_STEP_SECONDS = 0.1f;
    // Seconds after the arrival.
    constexpr float JUMP_ARRIVED_END_CLOCK = 1.0f;
    // Below this health of the hull the voice warns.
    constexpr float HULL_BREACH_HEALTH = 0.2f;
    // Seconds between two looks at the nebula: other ships, the player's ship near the edge of a
    // nebula, and elsewhere.
    constexpr float NEBULA_PERIOD_OTHER_SHIP = 1.0f;
    constexpr float NEBULA_PERIOD_PLAYER_EDGE = 0.1f;
    constexpr float NEBULA_PERIOD_PLAYER = 0.5f;
    // Meters.
    constexpr float NO_LEAD_AIM_DISTANCE = 1e10f;
    constexpr float DOCK_CAMERA_FADE_SECONDS = 3.0f;
    constexpr double LAUNCH_COLLISION_GRACE_SECONDS = 7.0;
} // namespace

// Retail: 0x00543380
CClientShipGameobj::CClientShipGameobj()
    : CClientEquippedObj(ClientGameobjKind::SHIP)
{
    m_BayCloseTimer = 0;
    m_BayCloseCount = 0;
    m_PendingRequestCB = nullptr;
    m_ThrusterSound = nullptr;
    m_AtmosphereBurnCompanion.EffectArchetype = nullptr;
    m_AtmosphereBurnCompanion.Sound = nullptr;
    m_AtmosphereBurnCompanion.Effect = nullptr;
    m_AtmosphereBurnCompanion.Light = nullptr;
    m_PilotMeshArch = nullptr;
    m_PilotMeshHolder.Construct();
    TransformSetIdentity(m_PilotTransform);
    m_FireFailedSoundArch = nullptr;
    m_FireFailedSound = nullptr;
    m_FireFailedCooldown = 0;
    m_HullBreachWarned = false;
    m_JumpInReady = false;
    TradeLaneRing = 0;
    TradeLaneShipCompanion.EffectArchetype = nullptr;
    TradeLaneShipCompanion.Sound = nullptr;
    TradeLaneShipCompanion.Effect = nullptr;
    TradeLaneShipCompanion.Light = nullptr;
    TradeLaneTunnelCompanion.EffectArchetype = nullptr;
    TradeLaneTunnelCompanion.Sound = nullptr;
    TradeLaneTunnelCompanion.Effect = nullptr;
    TradeLaneTunnelCompanion.Light = nullptr;
    ResetTradeLaneFlags();
    m_ShipFlags = (unsigned char)(m_ShipFlags & ~(SHIP_FLAG_HULL_HIT | SHIP_FLAG_SHIELD_HIT));
    m_JumpEffect = nullptr;
    m_ShipFlags = 0;
    m_JumpState = JUMP_STATE_NONE;
    m_NebulaUpdateTimer = (float)(rand() * RAND_SCALE);
}

// The ship gives up its own resources before the base class removes the equipment.
// Retail: 0x005444a0
CClientShipGameobj::~CClientShipGameobj()
{
    m_PilotMeshHolder.Release();
    if (m_PilotMeshArch != nullptr)
    {
        m_PilotMeshArch->Release();
        m_PilotMeshArch = nullptr;
    }
    if (m_FireFailedSoundArch != nullptr)
    {
        m_FireFailedSoundArch->Release();
    }
    if (m_FireFailedSound != nullptr)
    {
        m_FireFailedSound->Stop();
        m_FireFailedSound->Release();
        m_FireFailedSound = nullptr;
    }
    if (m_ThrusterSound != nullptr)
    {
        m_ThrusterSound->Stop();
        m_ThrusterSound->Release();
        m_ThrusterSound = nullptr;
    }
    if (m_JumpEffect != nullptr)
    {
        delete m_JumpEffect;
        m_JumpEffect = nullptr;
    }
    // In single player only a ship of the player leaves the database here; the others belong to
    // the server.
    if (m_Object != nullptr)
    {
        bool disconnectDB = true;
        if (SinglePlayer())
        {
            CObject* const owned = ObjectCast<CObject>(m_Object, CObject::CLASS_SIMPLE);
            unsigned const owner = (owned != nullptr)
                                       ? static_cast<CSimple const*>(owned)->GetOwnerPlayer()
                                       : GetPlayerConnectionID();
            disconnectDB = owner == GetPlayerConnectionID();
        }
        if (disconnectDB)
            ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ)->Disconnect(GetClientObjDB());
        ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ)->Disconnect(static_cast<INotify*>(this));
    }
    TradeLaneTunnelCompanion.Clear();
    TradeLaneShipCompanion.Clear();
    m_AtmosphereBurnCompanion.Clear();
}

// Types and helpers local to this file.
namespace
{
    struct ScopedEffectCompanion
    {
        explicit ScopedEffectCompanion(EffectArch* arch)
        {
            Slots.EffectArchetype = arch;
            Slots.Sound = nullptr;
            Slots.Effect = nullptr;
            Slots.Light = nullptr;
        }
        ~ScopedEffectCompanion()
        {
            Slots.Clear();
        }
        EffectCompanion Slots;

    private:
        ScopedEffectCompanion(ScopedEffectCompanion const&) = delete;
        ScopedEffectCompanion& operator=(ScopedEffectCompanion const&) = delete;
    };

    // Starts the parts of the companion and removes those that do not start. False when none is
    // left.
    // Retail: 0x00544230
    bool CreateEffectStart(EffectCompanion* companion, EffectArch* arch)
    {
        CParticleEffect* const particle = static_cast<CParticleEffect*>(companion->Effect);
        if (particle != nullptr && particle->Start(arch) == 0)
        {
            particle->Release();
            companion->Effect = nullptr;
        }

        ISoundSource* const sound = companion->Sound;
        if (sound != nullptr)
        {
            sound->SetLooping((arch->Flags & EFFECT_ARCH_FLAG_LOOPING) != 0);
            if (arch->SndEffect == nullptr || sound->Start(arch->SndEffect, 0) == 0)
            {
                sound->Release();
                companion->Sound = nullptr;
            }
        }

        CGameLight* const light = companion->Light;
        if (light != nullptr)
        {
            light->SetType(LIGHT_POINT, true);
            light->SetColorBytes(arch->GetLgtColor());
            light->SetRadius(arch->LgtRadius);
            if (!light->Enable())
            {
                IDString name;
                name.ID = arch->NicknameID;
                g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: couldnt open light",
                      __FILE__, __LINE__, name.GetLogString());
                light->Release();
                companion->Light = nullptr;
            }
            else if (arch->LgtEffectLen != 0)
            {
                light->AttachAnim(GameLightFindAnimByName(arch->LgtEffect),
                                  arch->LgtRangeScale, arch->LgtTimeScale, 0.0f);
            }
        }

        // A light with an animation ends by itself and does not keep the effect alive.
        CParticleEffect* const liveParticle = static_cast<CParticleEffect*>(companion->Effect);
        if (liveParticle != nullptr && (liveParticle->EffectFlags & EFFECT_FLAG_DEACTIVATED) == 0)
            return true;
        ISoundSource* const liveSound = companion->Sound;
        if (liveSound != nullptr && liveSound->IsActive() != 0)
            return true;
        CGameLight* const liveLight = companion->Light;
        if (liveLight != nullptr && liveLight->GetAnim().Keys == nullptr)
            return true;
        return false;
    }

    // The doors sound at the hardpoint HPBaySurface.
    void ShipBayDoorSound(CClientShipGameobj* go, bool open)
    {
        CObject* const obj = go->GetObject();
        CShip* const ship = ObjectCast<CShip>(obj, CObject::CLASS_SHIP);
        Archetype::CShipArchetype const* const shipArch =
            static_cast<Archetype::CShipArchetype const*>(ship->GetArchetype());

        // Without the hardpoint the sound comes from the centre of the ship.
        HardpointInfo hp;
        long hpHandle = 0;
        char const* const hpName = shipArch->HPBaySurface.Value;
        if (hpName[0] == '\0' || !FindHardpointPS(go->GetIndex(), hpName, hpHandle, hp))
        {
            hp.Position = {0.0f, 0.0f, 0.0f};
            MatrixSetIdentity(hp.Orient);
        }

        EffectArch arch;
        IDString const* const soundID = Archetype::CliShipBayDoorSound(shipArch->Companion, open);
        arch.SndEffect = LookupClientSoundArch(soundID);

        Transform pose;
        pose.rotation.e[0][0] = hp.Orient.e[0][0];
        pose.rotation.e[0][1] = hp.Orient.e[0][1];
        pose.rotation.e[0][2] = hp.Orient.e[0][2];
        pose.rotation.e[1][0] = hp.Orient.e[1][0];
        pose.rotation.e[1][1] = hp.Orient.e[1][1];
        pose.rotation.e[1][2] = hp.Orient.e[1][2];
        pose.rotation.e[2][0] = hp.Orient.e[2][0];
        pose.rotation.e[2][1] = hp.Orient.e[2][1];
        pose.rotation.e[2][2] = hp.Orient.e[2][2];
        pose.translation = hp.Position;
        long const engineIndex = go->GetIndex();

        CreateEffectOnGameobj(go, &arch, engineIndex, &pose);
    }
} // namespace

// See CreateEffect.h.
void CreateEffectOnGameobj(CClientGameobj* go, EffectArch* arch, long engineIndex,
                           Transform const* pose)
{
    if (GetGameOption(GAME_OPT_EFFECTS_GROUP) == 0)
        return;

    ScopedEffectCompanion scoped(arch);
    EffectCompanion* const companion = &scoped.Slots;
    if (GetGameOption(GAME_OPT_PARTICLES) != 0 && arch->VisEffect != nullptr &&
        arch->VisEffect->Nickname[0] != '\0')
        companion->Effect = new CParticleEffect(0);
    if (arch->SndEffect != nullptr)
        companion->Sound = CreateClientSoundSource3D();
    if (arch->LgtRadius > 0.0f)
        companion->Light = GameLightConstruct(static_cast<CGameLight*>(GameLightHeapAlloc(sizeof(CGameLight))));

    if (companion->Effect != nullptr)
        companion->Effect->Attach(go, engineIndex,
                                  pose);
    if (companion->Sound != nullptr)
        companion->Sound->SetPose(engineIndex, pose);
    if (companion->Light != nullptr)
        companion->Light->AttachLocalXform(engineIndex,
                                           pose);

    if (CreateEffectStart(companion, arch))
        go->InsertEffect(companion);
}

// Retail: 0x00543f50
void CClientShipGameobj::PlayCargoJettisonSound()
{
    // At the hardpoint HPBaySurface.
    if (g_SndCargoJettisoned.IsEmpty())
        return;

    CObject* const obj = m_Object;
    CShip* const ship = ObjectCast<CShip>(obj, CObject::CLASS_SHIP);
    Archetype::CShipArchetype const* const shipArch = static_cast<Archetype::CShipArchetype const*>(ship->GetArchetype());
    HardpointInfo hp;
    long hpHandle = 0;
    char const* const hpName = shipArch->HPBaySurface.Value;
    if (hpName[0] == '\0' || !FindHardpointPS(GetIndex(), hpName, hpHandle, hp))
    {
        hp.Position = {0.0f, 0.0f, 0.0f};
        MatrixSetIdentity(hp.Orient);
    }

    EffectArch arch;
    arch.SndEffect = LookupClientSoundArch(&g_SndCargoJettisoned);

    Transform pose;
    pose.rotation.e[0][0] = hp.Orient.e[0][0];
    pose.rotation.e[0][1] = hp.Orient.e[0][1];
    pose.rotation.e[0][2] = hp.Orient.e[0][2];
    pose.rotation.e[1][0] = hp.Orient.e[1][0];
    pose.rotation.e[1][1] = hp.Orient.e[1][1];
    pose.rotation.e[1][2] = hp.Orient.e[1][2];
    pose.rotation.e[2][0] = hp.Orient.e[2][0];
    pose.rotation.e[2][1] = hp.Orient.e[2][1];
    pose.rotation.e[2][2] = hp.Orient.e[2][2];
    pose.translation = hp.Position;
    long const engineIndex = GetIndex();

    CreateEffectOnGameobj(this, &arch, engineIndex, &pose);
}

unsigned g_ShipVoiceCargoExpiredID = CreateNicknameID("cargo_expired");
unsigned g_ShipVoiceWeaponExpiredID = CreateNicknameID("weapon_expired");
unsigned g_ShipVoiceEngineCriticalID = CreateNicknameID("engine_critical");
unsigned g_ShipVoiceHullBreachID = CreateNicknameID("hull_breach_imminent");
unsigned g_ShipVoiceTradeLaneDisruptedID = CreateNicknameID("nnvoice_trade_lane_disrupted");
unsigned g_ShipVoiceDockGrantedID = CreateNicknameID("dock_granted");
unsigned g_ShipVoiceDockDeniedHostileID = CreateNicknameID("dock_denied_hostile");
unsigned g_ShipVoiceDockDeniedLockedID = CreateNicknameID("dock_denied_locked");
unsigned g_ShipVoiceCannotDockID = CreateNicknameID("cannot_dock");
unsigned g_ShipVoiceWaitingToDockID = CreateNicknameID("waiting_to_dock");
unsigned g_ShipVoiceDockTooFarID = CreateNicknameID("nnv_dock_too_far");
unsigned g_ShipVoiceFormationLostID = CreateNicknameID("nnv_formation_lost");

// Constants local to this file.
namespace
{
    unsigned const ENGINE_GROUP_TYPE_MASK =
        Archetype::CollisionGroup::GROUP_TYPE_ENGINE | Archetype::CollisionGroup::GROUP_TYPE_PORT_ENGINE |
        Archetype::CollisionGroup::GROUP_TYPE_MIDDLE_ENGINE |
        Archetype::CollisionGroup::GROUP_TYPE_STARBOARD_ENGINE |
        Archetype::CollisionGroup::GROUP_TYPE_TOP_ENGINE |
        Archetype::CollisionGroup::GROUP_TYPE_BOTTOM_ENGINE;
} // namespace

// Retail: 0x00545670
void CClientShipGameobj::Notify(Event code, void* param)
{
    switch ((int)code)
    {
    case INotify::BAY_STATE_CHANGED:
        ShipBayDoorSound(this, *static_cast<unsigned char const*>(param) != 0);
        break;
    case INotify::EQUIP_EXPIRED:
        if (static_cast<IObjRW*>(this) == GetPlayerObjRW())
            NNVoiceEnqueue(g_ShipVoiceWeaponExpiredID, false);
        break;
    case INotify::CARGO_EXPIRED:
        if (static_cast<IObjRW*>(this) == GetPlayerObjRW())
            NNVoiceEnqueue(g_ShipVoiceCargoExpiredID, false);
        break;
    case INotify::ARCH_GROUP_DAMAGED:
    {
        if (static_cast<IObjRW*>(this) != GetPlayerObjRW())
            break;
        ArchGroup* const group = static_cast<ArchGroup*>(param);
        if (group == nullptr)
            break;
        if ((group->GetCollisionGroupType() & ENGINE_GROUP_TYPE_MASK) == 0)
            break;
        if (!(group->GetRelativeHealth() < ENGINE_CRITICAL_HEALTH))
            break;
        NNVoiceEnqueue(g_ShipVoiceEngineCriticalID, false);
        break;
    }
    default:
        break;
    }
    CClientEquippedObj::Notify(code, param);
}

// Retail: 0x00546550
void CClientShipGameobj::Create(Archetype::CRootArchetype* arch)
{
    CreateOpenConnect(this, CObject::CLASS_SHIP, arch);
}

// Retail: 0x005465d0
bool CClientShipGameobj::Find(unsigned const& id)
{
    return FindAndConnect(this, CObject::CLASS_SHIP, id);
}

// Only a ship of this client gets the behavior of the player.
// Retail: 0x005447b0
void CClientShipGameobj::PostCreateInit()
{
    CClientEquippedObj::PostCreateInit();
    m_ShipFlags = (unsigned char)(m_ShipFlags & ~(SHIP_FLAG_HULL_HIT | SHIP_FLAG_SHIELD_HIT));
    SetJumpState(JUMP_STATE_NONE);

    CShip* const ship = ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP);
    AttachPilotMesh(&static_cast<Archetype::CCliShipArchetype const*>(ship->GetArchetype()->Companion)->PilotMesh);

    if (ship->GetOwnerPlayer() == GetPlayerConnectionID())
    {
        int const graphID = pub::StateGraph::GetStateGraph("Player", pub::StateGraph::LEADER);
        ship->CreateBehaviorInterface(static_cast<IObjRW*>(this), graphID);
    }

    if (!ship->IsLaunching() && !ship->IsJumping())
        ship->EnableCollisionsR(true);
}

// The HpConnect of the pilot lies on the HpPilot of the ship.
// Retail: 0x00544380
void CClientShipGameobj::AttachPilotMesh(IDString const* pilotMesh)
{
    if (pilotMesh->IsEmpty())
        return;

    long handle = 0;
    HardpointInfo pilotInfo;
    if (!FindHardpointPS(GetIndex(), "HpPilot", handle, pilotInfo))
        return;

    m_PilotMeshArch = Archetype::GetSimple(pilotMesh->ID);
    if (m_PilotMeshArch == nullptr)
        return;
    m_PilotMeshArch->Load();
    m_PilotMeshArch->Companion->Load(0);
    long const instance = m_PilotMeshArch->CreateInstance(nullptr);
    if (instance == INVALID_INSTANCE_INDEX)
        return;
    m_PilotMeshHolder.EngineInstance = instance;

    HardpointInfo connectInfo = {};
    FindHardpointPS(instance, "HpConnect", handle, connectInfo);

    m_PilotTransform.rotation = pilotInfo.Orient;
    m_PilotTransform.translation.x = pilotInfo.Position.x - connectInfo.Position.x;
    m_PilotTransform.translation.y = pilotInfo.Position.y - connectInfo.Position.y;
    m_PilotTransform.translation.z = pilotInfo.Position.z - connectInfo.Position.z;
}

// The nearest enemy on the scanner. A marked one comes first.
// Retail: 0x005449f0
IObjRW* CClientShipGameobj::PickNextTarget(int)
{
    IObjRW* nearest = nullptr;
    IObjRW* nearestListed = nullptr;
    float nearestDist = 1.0e9f;
    float nearestListedDist = 1.0e9f;

    CObject* obj = const_cast<CObject*>(Cobject());
    if (obj == nullptr || !IsObjectClass(obj, CObject::CLASS_SHIP))
        obj = nullptr;
    CShip* const ship = static_cast<CShip*>(obj);

    CEScanner* const scanner = static_cast<CEScanner*>(ship->GetEquipManager().FindFirst(EQUIP_TYPE_SCANNER));
    if (scanner == nullptr)
        return nearest;

    for (int i = 0; i < scanner->Scans.GetCount(); ++i)
    {
        IObjRW* const other =
            static_cast<IObjRW*>(const_cast<CWatchable*>(scanner->Scans.GetEntries()[i].Target()));
        if (other == nullptr)
            continue;
        bool listed = false;
        if (!ship->IsEnemy(other))
            continue;
        if (IsPlayerGroupMember(this, other))
            continue;
        if (other->IsDying())
            continue;
        // Only ships and marked objects.
        CObject const* const otherObj = other->Cobject();
        if (otherObj != nullptr && IsObjectClass(otherObj, CObject::CLASS_SIMPLE))
        {
            CClientGameobj* const otherGo = ClientObjDB_FindObject(other->GetID(), ANY_GAMEOBJ_KIND);
            if (otherGo != nullptr)
                listed = otherGo->GetWatchListed();
            if ((static_cast<CSimple const*>(otherObj)->GetType() & OBJ_SHIP_MASK) == 0 && !listed)
                continue;
        }
        Vector const& mine = GetPosition();
        Vector const& theirs = other->GetPosition();
        double const dx = (double)theirs.x - mine.x;
        double const dy = (double)theirs.y - mine.y;
        double const dz = (double)theirs.z - mine.z;
        double const dist = std::sqrt(dx * dx + dz * dz + dy * dy);
        if (dist < nearestDist)
        {
            nearestDist = (float)dist;
            nearest = other;
        }
        if (listed && dist < nearestListedDist)
        {
            nearestListedDist = (float)dist;
            nearestListed = other;
        }
    }

    if (nearestListed != nullptr)
        return nearestListed;
    return nearest;
}

// Retail: 0x00544b90
void CClientShipGameobj::SetTargetWithGuns(IObjRW* target, unsigned short subTarget)
{
    static_cast<IObjAffect*>(this)->SetTarget(target, subTarget,
                                               (int)GetPlayerConnectionID());

    EquipTraverser walk(EQUIP_TYPE_GUN);
    for (;;)
    {
        CShip* const ship = ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP);
        CEquip* const gun = ship->GetEquipManager().Traverse(walk);
        if (gun == nullptr)
            break;
        unsigned short const gunID = gun->GetID();
        SetGunTarget(&gunID, target, subTarget,
                     (int)GetPlayerConnectionID());
    }
}

// False without a tractor. Only loot can be a target; without a target the tractor is switched
// off.
// Retail: 0x00544c30
bool CClientShipGameobj::RequestTractor(IObjRW* target)
{
    CShip* const ship = ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP);
    CEquip* const tractor = ship->GetEquipManager().FindFirst(EQUIP_TYPE_TRACTOR);
    if (tractor == nullptr)
        return false;

    unsigned short const tractorID = tractor->GetID();
    IObjAffect* const affect = static_cast<IObjAffect*>(this);
    if (target != nullptr && !tractor->IsDestroyed())
    {
        CObject const* const targetObj = target->Cobject();
        if (targetObj != nullptr &&
            IsObjectClass(targetObj, CObject::CLASS_LOOT))
        {
            affect->TractorSingle(&tractorID, target, (int)GetPlayerConnectionID());
        }
        return true;
    }
    affect->ToggleItem(&tractorID, false, (int)GetPlayerConnectionID());
    return true;
}

// Set until the fade at the end of the tunnel has started. The times are in seconds.
bool g_JumpTunnelFadeOutPending = true;
float g_JumpTunnelFadeOutTime = 1.5f;
float g_JumpTunnelFadeInTime = 1.5f;

unsigned g_ShipVoiceDangerID = CreateNicknameID("danger");
unsigned g_ShipVoiceEnteringSunCoronaID = CreateNicknameID("entering_sun_corona");
unsigned g_ShipVoiceEnteringAtmosphereID = CreateNicknameID("entering_atmosphere");

// A ship of this client has the full update. In multiplayer the others follow the server.
// Retail: 0x00545050
void CClientShipGameobj::Update(float dt)
{
    if (IsDead())
        return;

    CShip* const ship = ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP);

    if (static_cast<IObjRW*>(this) == GetPlayerObjRW())
        ApplyCollisionOption(ship);

    // In single player the server updates the other ships.
    CObject* const ownerObject = ObjectCast<CObject>(m_Object, CObject::CLASS_SIMPLE);
    unsigned const owner = (ownerObject != nullptr)
                               ? static_cast<CSimple const*>(ownerObject)->GetOwnerPlayer()
                               : GetPlayerConnectionID();
    if (owner == GetPlayerConnectionID())
        ship->Update(dt, CObject::UPDATE_DEFAULT);
    else if (!SinglePlayer())
        ship->Update(dt, CObject::UPDATE_DUMB);

    CClientEquippedObj::Update(dt);

    UpdateBayClose(dt);
    UpdateJump(dt);
    UpdateAtmosphereBurn(ship);

    if (m_ThrusterSound == nullptr && ship->GetEquipManager().FindFirst(EQUIP_TYPE_THRUSTER) != nullptr)
        m_ThrusterSound = CreateClientThrusterSound(this);
    if (m_ThrusterSound != nullptr)
        TickClientThrusterSound(m_ThrusterSound, dt);

    if (m_FireFailedCooldown > 0.0f)
        m_FireFailedCooldown = m_FireFailedCooldown - dt;
}

// Follows the option DISABLE_COLLIDE for the player's ship.
void CClientShipGameobj::ApplyCollisionOption(CShip* ship)
{
    static int s_DisableCollide = GetGameOption(GAME_OPT_DISABLE_COLLIDE);
    if (s_DisableCollide != GetGameOption(GAME_OPT_DISABLE_COLLIDE))
    {
        s_DisableCollide = GetGameOption(GAME_OPT_DISABLE_COLLIDE);
        ship->EnableCollisionsR(s_DisableCollide == 0);
    }

    // The change above does not see a value that was set at the start. A shield that comes back
    // also switches its own collisions on, so both are tested.
    if (GetGameOption(GAME_OPT_DISABLE_COLLIDE) != 0)
    {
        CEShield const* const shield =
            CEShield::Cast(ship->GetEquipManager().FindFirst(EQUIP_TYPE_SHIELD));
        CObject const* const shieldObject =
            (shield != nullptr && shield->GetAttachment() != nullptr)
                ? shield->GetAttachment()->GetPhysicsOwner()
                : nullptr;
        if (PhySys::GetCollisionState(ship) ||
            (shieldObject != nullptr && PhySys::GetCollisionState(shieldObject)))
            ship->EnableCollisionsR(false);
    }
}

void CClientShipGameobj::UpdateBayClose(float dt)
{
    if (m_BayCloseTimer == 0.0f)
        return;
    m_BayCloseTimer -= dt;
    if (m_BayCloseTimer <= 0.0f)
    {
        while (m_BayCloseCount > 0)
        {
            ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP)->CloseBay();
            --m_BayCloseCount;
        }
        m_BayCloseTimer = 0.0f;
    }
}

// Each state ends when its time is over.
void CClientShipGameobj::UpdateJump(float dt)
{
    if (m_JumpState == JUMP_STATE_NONE || m_JumpEffect == nullptr)
        return;
    JumpShipEffect* const jumpFX = m_JumpEffect;
    float jumpDt = dt;
    if (dt > JUMP_MAX_STEP_SECONDS)
        jumpDt = JUMP_MAX_STEP_SECONDS;
    jumpFX->Clock += jumpDt;

    // Fades to white before the end of the tunnel.
    if (g_JumpTunnelFadeOutPending && m_JumpState == JUMP_STATE_JUMP_OUT_TUNNEL &&
        (double)jumpFX->JumpOutTunnelTime - jumpFX->Clock <= g_JumpTunnelFadeOutTime)
    {
        g_JumpTunnelFadeOutPending = false;
        float const white[3] = {1.0f, 1.0f, 1.0f};
        FadeOutColoured(white, g_JumpTunnelFadeOutTime);
    }

    switch (m_JumpState)
    {
    case JUMP_STATE_JUMP_OUT:
        if (jumpFX->JumpOutTime < jumpFX->Clock)
            SetJumpState(JUMP_STATE_JUMP_OUT_TUNNEL);
        break;
    case JUMP_STATE_JUMP_OUT_TUNNEL:
        // Fades in from white.
        if (jumpFX->JumpOutTunnelTime < jumpFX->Clock)
        {
            g_JumpTunnelFadeOutPending = true;
            SetJumpState(JUMP_STATE_JUMP_IN_TUNNEL);
            float const white[3] = {1.0f, 1.0f, 1.0f};
            FadeInColoured(white, g_JumpTunnelFadeInTime, true);
        }
        break;
    case JUMP_STATE_JUMP_IN_TUNNEL:
        // The tunnel lasts until the server has sent the arrival.
        if (jumpFX->JumpInTunnelTime < jumpFX->Clock && m_JumpInReady)
            SetJumpState(JUMP_STATE_JUMP_IN);
        break;
    case JUMP_STATE_JUMP_IN:
        if (jumpFX->JumpInTime < jumpFX->Clock)
            SetJumpState(JUMP_STATE_ARRIVED);
        break;
    case JUMP_STATE_ARRIVED:
        if (jumpFX->Clock > JUMP_ARRIVED_END_CLOCK)
            SetJumpState(JUMP_STATE_NONE);
        break;
    default:
        break;
    }

    if (m_JumpEffect != nullptr)
        m_JumpEffect->Update(jumpDt);
}

// While the ship is in an atmosphere. For the player's ship the voice warns, too.
void CClientShipGameobj::UpdateAtmosphereBurn(CShip* ship)
{
    bool const collides = PhySys::GetCollisionState(m_Object);
    CSolar* const atmosphere = ship->GetAtmosphereSolar();

    if (CreateEffectCompanionAlive(&m_AtmosphereBurnCompanion))
    {
        if (!collides || atmosphere == nullptr || (m_ShipFlags & SHIP_FLAG_LANDING) != 0)
            m_EffectList.Remove(&m_AtmosphereBurnCompanion);
    }
    else if (collides && atmosphere != nullptr && (m_ShipFlags & SHIP_FLAG_LANDING) == 0)
    {
        IDString burnEffect;
        burnEffect.ID = CreateID("atmosphere_burn");
        Transform local;
        for (int row = 0; row < 3; ++row)
        {
            for (int col = 0; col < 3; ++col)
                local.rotation.e[row][col] = (row == col) ? 1.0f : 0.0f;
        }
        local.translation = {0.0f, 0.0f, 0.0f};
        int const index = (int)GetIndex();
        if (!burnEffect.IsEmpty())
            CliCreateEffectOneShot(FindEffectArch(&burnEffect.ID), this, index, &local,
                                   &m_AtmosphereBurnCompanion);

        if (static_cast<IObjRW*>(this) == GetPlayerObjRW())
        {
            unsigned const typeBits = atmosphere->GetType();
            if ((typeBits & OBJ_SUN) != 0)
            {
                NNVoiceEnqueue(g_ShipVoiceDangerID, false);
                NNVoiceEnqueue(g_ShipVoiceEnteringSunCoronaID, false);
            }
            else if ((typeBits & OBJ_PLANET) != 0)
            {
                NNVoiceEnqueue(g_ShipVoiceDangerID, false);
                NNVoiceEnqueue(g_ShipVoiceEnteringAtmosphereID, false);
            }
        }
    }
}

// In the tunnel only the light of the tunnel falls on the player's ship.
// Retail: 0x00546480
void CClientShipGameobj::UpdateDrawLighting(CSpaceCamera* camera)
{
    if ((m_JumpState == JUMP_STATE_JUMP_OUT_TUNNEL || m_JumpState == JUMP_STATE_JUMP_IN_TUNNEL) &&
        this == GetPlayerObjRW())
    {
        CEngineLight::ClearRegisteredList();
        JumpShipEffect* const effect = m_JumpEffect;
        if (effect == nullptr)
            return;
        if (effect->Ambient != nullptr)
            EngineLightSetAmbientRGBBytes(effect->Ambient);
        if (effect->Tunnel == nullptr)
            return;
        Vector pos = GetPosition();
        CGameLight* const light = effect->Tunnel->GetLight();
        if (light == nullptr)
            return;
        light->SetPosition(&pos);
        CEngineLight* const lights[1] = {light};
        EngineLightApplyList(lights, 1, camera, &pos.x);
        return;
    }
    CClientGameobj::UpdateDrawLighting(camera);
}

// Helpers local to this file.
namespace
{
    // False also when the engine has no IFLAppearance.
    // Retail: 0x005462d0
    bool GetAppearanceInstanceValue(int id, void** out)
    {
        IFLAppearance* ifl = nullptr;
        if (DALib::g_Engine->QueryInterface(IID_IFLAppearance, reinterpret_cast<void**>(&ifl)) < 0)
        {
            if (ifl != nullptr)
                ifl->Release();
            return false;
        }
        bool const ok = ifl->GetInstanceValue(id, out) >= 0;
        if (ifl != nullptr)
            ifl->Release();
        return ok;
    }

    // Retail: 0x00546380
    void SetAppearanceDirectionalLight(float const* first, float const* second)
    {
        IFLAppearance* ifl = nullptr;
        if (DALib::g_Engine->QueryInterface(IID_IFLAppearance, reinterpret_cast<void**>(&ifl)) >= 0)
            ifl->SetDirectionalLight(first, second);
        if (ifl != nullptr)
            ifl->Release();
    }

    // Retail: 0x00546400
    void SetAppearanceDirectionalLightEnabled(bool flag)
    {
        IFLAppearance* ifl = nullptr;
        if (DALib::g_Engine->QueryInterface(IID_IFLAppearance, reinterpret_cast<void**>(&ifl)) >= 0)
            ifl->SetDirectionalLightEnabled(flag);
        if (ifl != nullptr)
            ifl->Release();
    }
} // namespace

// Draws the pilot, then the ship. The first star gives the direction of the light.
// Retail: 0x00546050
unsigned* CClientShipGameobj::SubmitDraw(unsigned* outLOD, CSpaceCamera* camera, unsigned cachedLOD,
                                      Transform const* xform, void* extra)
{
    // The player does not see his own ship from the cockpit.
    if (IsFirstPersonCameraCurrent() && GetPlayerObjRW() == this)
    {
        *outLOD = MakeLodWord(0, LOD_GROUP_NONE);
        return outLOD;
    }

    unsigned short const lodLow = (unsigned short)(cachedLOD & 0xffff);
    short const lodHigh = (short)(cachedLOD >> 16);
    if (GetGameOption(GAME_OPT_SHIPS) > 0 && lodLow >= SPHERE_STRADDLING && lodHigh < LOD_GROUP_CULLED &&
        lodHigh < LOD_GROUP_FAR &&
        m_PilotMeshHolder.HasInstance())
    {
        // A cloaked ship also cloaks its pilot.
        CEqObj* const eqObj = ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ);
        if (eqObj->GetCloakPercentage() > 0.0f)
        {
            GetAppearanceOverrideMaterial(3, &extra);
            void* value = nullptr;
            GetAppearanceInstanceValue((int)GetIndex(), &value);
            SetAppearanceInstanceValue(m_PilotMeshHolder.EngineInstance, value);
        }

        UpdateDrawLighting(camera);
        Transform const& shipXform = GetTransform();
        Transform pilotXform = MultiplyTransforms(shipXform, m_PilotTransform);
        m_PilotMeshHolder.SetMatrix(&pilotXform);
        DALib::g_Renderer->RenderInstance(camera, m_PilotMeshHolder.EngineInstance, 1.0f, DRAW_PICK_SWITCH, nullptr, extra);
    }

    SetAppearanceDirectionalLightEnabled(false);

    std::list<CStarSphere*> const& stars = GetStarSphereList();
    if (!stars.empty())
    {
        Vector starPos;
        stars.front()->GetOwnerPosition(&starPos);
        Vector const direction = Normalize(GetPosition() - starPos);
        float const white[3] = {1.0f, 1.0f, 1.0f};
        SetAppearanceDirectionalLight(&direction.x, white);
    }

    unsigned lod = 0;
    unsigned* const result =
        CClientEquippedObj::SubmitDraw(&lod, camera, cachedLOD, xform, extra);
    *outLOD = *result;
    return outLOD;
}

// A cruise disruptor ends the cruise of the player's ship.
// Retail: 0x00545f50
void CClientShipGameobj::ApplyDamageList(DamageList const& damage)
{
    if (damage.Cause == DamageCause::CRUISE_DISRUPTER && this == GetPlayerObjRW())
    {
        static_cast<IObjAffect*>(this)->ToggleCruise(false, true,
                                                (int)GetPlayerConnectionID());
        IBehaviorManager* const behavior =
            ObjectCast<CEqObj>(m_Object, CObject::CLASS_SHIP)->GetBehaviorInterface();
        if (behavior != nullptr)
            behavior->UpdateCurrentBehaviorCruise(false);
    }

    CClientEquippedObj::ApplyDamageList(damage);

    // Once, until the hull is healthy again.
    if (this == GetPlayerObjRW())
    {
        CSimple* const simple = ObjectCast<CSimple>(m_Object, CObject::CLASS_SHIP);
        if (!(simple->GetRelativeHealth() < HULL_BREACH_HEALTH))
        {
            m_HullBreachWarned = false;
            StarSysNoteDamage(this, &damage);
            return;
        }
        if (!m_HullBreachWarned && !damage.Destroyed)
        {
            m_HullBreachWarned = true;
            NNVoiceEnqueue(g_ShipVoiceHullBreachID, false);
        }
    }

    StarSysNoteDamage(this, &damage);
}

// Retail: 0x00545e90
void CClientShipGameobj::OnSurfaceCollisionHit(ClientCollisionRecord const* contact,
                                               void const* subObjID, CClientGameobj* other,
                                               void const* otherSubObjID)
{
    CClientEquippedObj::OnSurfaceCollisionHit(contact, subObjID, other, otherSubObjID);
    if (this != GetPlayerObjRW())
        return;
    CHUD_DamageIndicator* const indicator = GetHUDDamageIndicator();
    if (indicator == nullptr)
        return;
    indicator->FlashFromPosition(&contact->Point);
}

// Marks the hit for the shake of the camera and shows the player where it came from.
// Retail: 0x00545ed0
void CClientShipGameobj::OnMunitionHit(ClientCollisionRecord const* contact, void const* subObjID,
                                       CClientGameobj* munition)
{
    CClientEquippedObj::OnMunitionHit(contact, subObjID, munition);

    unsigned short const subObj = (unsigned short)reinterpret_cast<uintptr_t>(subObjID);
    if (SubObjectID::IsShieldEquipID(subObj))
        m_ShipFlags |= SHIP_FLAG_SHIELD_HIT;
    else
        m_ShipFlags |= SHIP_FLAG_HULL_HIT;

    if (this != GetPlayerObjRW())
        return;
    if (GetHUDDamageIndicator() == nullptr)
        return;
    Vector const velocity = munition->GetVelocity();
    GetHUDDamageIndicator()->FlashAlongRay(&contact->Point, &velocity);
}

// Retail: 0x00545d80
void CClientShipGameobj::Explode(Vector const* pos)
{
    CliEffectCompanionArmStop(&m_AtmosphereBurnCompanion);
    m_AtmosphereBurnCompanion.Clear();
    CClientEquippedObj::Explode(pos);
}

// In the tunnel there is no nebula. Near the edge of a nebula the player's ship looks more often.
// Retail: 0x005455b0
void CClientShipGameobj::UpdateNebula(float dt)
{
    m_NebulaUpdateTimer += dt;

    if (m_JumpState == JUMP_STATE_JUMP_OUT_TUNNEL || m_JumpState == JUMP_STATE_JUMP_IN_TUNNEL)
    {
        m_CurrentNebula = nullptr;
        m_NebulaFogFactor = 0.0f;
        return;
    }

    float period = NEBULA_PERIOD_OTHER_SHIP;
    if (this == GetPlayerObjRW())
    {
        float const factor = m_NebulaFogFactor;
        if (factor > 0.0f && factor < 1.0f)
            period = NEBULA_PERIOD_PLAYER_EDGE;
        else
            period = NEBULA_PERIOD_PLAYER;
    }

    if (!(m_NebulaUpdateTimer > period))
        return;

    CNebulaEffect* const hint = m_CurrentNebula;
    CNebulaEffect* const nebula =
        StarSysFindNebula(&GetPosition(), &m_NebulaFogFactor, hint);
    m_CurrentNebula = nebula;

    double clock = m_NebulaUpdateTimer;
    if (!(clock > period))
        return;
    do
    {
        clock -= period;
    } while (clock > period);
    m_NebulaUpdateTimer = (float)clock;
}

// The player's ship hears it when it follows this ship or flies in its formation, and loses it as
// a target.
// Retail: 0x00545a90
bool CClientShipGameobj::LightFuse(unsigned sourceID, IDString const* fuseID,
                                 unsigned short subObjID, float atT, float lifetime)
{
    bool const lit = CClientEquippedObj::LightFuse(sourceID, fuseID, subObjID, atT, lifetime);
    if (!lit)
        return lit;
    if (fuseID->ID != g_DeathCommFuse.ID)
        return lit;

    CShip* const ship = ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP);

    for (std::vector<ObjRWWatcher>::const_iterator it = ship->GetFormationFollowerSlots().begin();
         it != ship->GetFormationFollowerSlots().end(); ++it)
    {
        IObjRW* const follower = it->Get();
        if (follower == nullptr || !IsPlayerShipID(follower->GetID()))
            continue;
        CObject* const followerObj = const_cast<CObject*>(follower->Cobject());
        CEqObj* const followerShip = ObjectCast<CEqObj>(followerObj, CObject::CLASS_SHIP);
        IBehaviorManager* const behavior = followerShip->GetBehaviorInterface();
        if (behavior == nullptr)
            continue;
        unsigned selfID = GetID();
        BehaviorManagerEvent event;
        event.EventType = BehaviorManagerEvent::EVENT_OBJECT_DYING;
        event.Data = &selfID;
        behavior->OnEvent(&event);
    }

    for (std::vector<ObjRWWatcher>::const_iterator it = ship->GetFollowFollowerSlots().begin();
         it != ship->GetFollowFollowerSlots().end(); ++it)
    {
        IObjRW* const follower = it->Get();
        if (follower == nullptr || !IsPlayerShipID(follower->GetID()))
            continue;
        CObject* const followerObj = const_cast<CObject*>(follower->Cobject());
        CEqObj* const followerShip = ObjectCast<CEqObj>(followerObj, CObject::CLASS_SHIP);
        IBehaviorManager* const behavior = followerShip->GetBehaviorInterface();
        if (behavior == nullptr)
            continue;
        unsigned selfID = GetID();
        BehaviorManagerEvent event;
        event.EventType = BehaviorManagerEvent::EVENT_OBJECT_DYING;
        event.Data = &selfID;
        behavior->OnEvent(&event);
    }

    CClientGameobj* const player = static_cast<CClientGameobj*>(GetPlayerObjRW());
    if (player == nullptr)
        return lit;
    CObject* const playerObj = player->GetObject();
    if (playerObj == nullptr ||
        !IsObjectClass(playerObj, CObject::CLASS_SHIP))
        return lit;
    IObjRW* const target = static_cast<CShip*>(playerObj)->GetTarget();
    if (target == nullptr)
        return lit;
    if (target->GetID() != GetID())
        return lit;
    static_cast<IObjAffect*>(player)->SetTarget(nullptr, SUBOBJ_ID_NONE,
                                                 (int)GetPlayerConnectionID());
    return lit;
}

bool CClientShipGameobj::HandleEquipMsg(SpaceCommand const* command)
{
    return ShipHandleEquipUpdate(command);
}

// USER_NEXT_ITEM and USER_PREV_ITEM become USER_ACTIVATE_ITEM with the next or previous launcher.
// Retail: 0x00544e70
void CClientEquippedObj::ShipPreprocessEquipUpdate(SpaceCommand* command)
{
    if (this == nullptr)
        return;

    CEqObj* const ship = ObjectCast<CEqObj>(m_Object, CObject::CLASS_SHIP);
    if (ship == nullptr)
        return;

    constexpr int LAUNCHER_MASK = EQUIP_TYPE_MINE_DROPPER | EQUIP_TYPE_CM_DROPPER | EQUIP_TYPE_GUN | EQUIP_TYPE_SHIELD |
                                  EQUIP_TYPE_SHIELD_GEN | EQUIP_TYPE_THRUSTER | EQUIP_TYPE_CARGO_POD | EQUIP_TYPE_CLOAK;

    if (command->ID == USER_NEXT_ITEM)
    {
        command->ID = USER_ACTIVATE_ITEM;
        EquipTraverser trav(LAUNCHER_MASK);
        EquipManager* mgr = &ship->GetEquipManager();
        CEquip* first = mgr->Traverse(trav);
        while (first != nullptr)
        {
            CELauncher* asLaunch = CELauncher::Cast(first);
            if (asLaunch != nullptr && first->IsActive())
                break;
            first = mgr->Traverse(trav);
        }
        CEquip* next = mgr->Traverse(trav);
        if (next == nullptr)
            next = mgr->Traverse(trav);
        unsigned short hp = SUBOBJ_ID_NONE;
        if (next != nullptr && next != first)
            hp = next->GetID();
        command->ActivateSubOp = ACTIVATE_SUB_OP_EXCLUSIVE;
        command->EquipID = hp;
        command->EquipIDHigh = 0;
        return;
    }

    if (command->ID != USER_PREV_ITEM)
        return;

    command->ID = USER_ACTIVATE_ITEM;
    EquipTraverser trav(LAUNCHER_MASK);
    EquipManager* mgr = &ship->GetEquipManager();
    CEquip* first = mgr->ReverseTraverse(trav);
    while (first != nullptr)
    {
        CELauncher* asLaunch = CELauncher::Cast(first);
        if (asLaunch != nullptr && first->IsActive())
            break;
        first = mgr->ReverseTraverse(trav);
    }
    CEquip* next = mgr->ReverseTraverse(trav);
    if (next == nullptr)
        next = mgr->ReverseTraverse(trav);
    unsigned short hp = SUBOBJ_ID_NONE;
    if (next != nullptr && next != first)
        hp = next->GetID();
    command->ActivateSubOp = ACTIVATE_SUB_OP_EXCLUSIVE;
    command->EquipID = hp;
    command->EquipIDHigh = 0;
}

// Fires all weapons straight ahead, as far as the lead point of the target.
// Retail: 0x00544880
void CClientEquippedObj::ShipLeadAimFire()
{
    IObjInspect const* const inspect = static_cast<IObjInspect const*>(this);

    Transform const& xform = inspect->GetTransform();
    float dirX = -xform.rotation.e[0][2];
    float dirY = -xform.rotation.e[1][2];
    float dirZ = -xform.rotation.e[2][2];

    double const invLen =
        1.0 / std::sqrt(((double)dirY * dirY + (double)dirZ * dirZ) +
                        (double)dirX * dirX);
    dirX = static_cast<float>(dirX * invLen);
    dirY = static_cast<float>(dirY * invLen);
    dirZ = static_cast<float>(dirZ * invLen);

    CObject* const obj = m_Object;
    CShip* const ship = ObjectCast<CShip>(obj, CObject::CLASS_SHIP);
    Vector lead;
    if (ship->GetTgtLeadFirePos(lead))
    {
        Vector const& pos = inspect->GetPosition();
        double const dx = (double)lead.x - pos.x;
        double const dy = (double)lead.y - pos.y;
        double const dz = (double)lead.z - pos.z;
        double const dist = std::sqrt((dz * dz + dy * dy) + dx * dx);
        dirX = static_cast<float>(dirX * dist);
        dirY = static_cast<float>(dirY * dist);
        dirZ = static_cast<float>(dirZ * dist);
    }
    else
    {
        dirX *= NO_LEAD_AIM_DISTANCE;
        dirY *= NO_LEAD_AIM_DISTANCE;
        dirZ *= NO_LEAD_AIM_DISTANCE;
    }

    Vector aim = Vector{dirX, dirY, dirZ} + inspect->GetPosition();
    int const playerID = (int)GetPlayerConnectionID();
    FireWeapons(nullptr, 0, &aim, playerID);
}

// The equipment comes first, then the target and the shot ahead.
// Retail: 0x00544d70
bool CClientEquippedObj::ShipHandleEquipUpdate(SpaceCommand const* command)
{
    if (ShouldSkipLocalServerTick())
        return true;

    SpaceCommand local = *command;
    ShipPreprocessEquipUpdate(&local);
    bool const handled = CClientEquippedObj::HandleEquipMsg(&local);
    if (handled)
        return true;

    if (local.ID == USER_SET_TARGET)
    {
        unsigned const targetID = local.ObjectID;
        unsigned short const subID = (unsigned short)local.SubObjectID;
        CClientGameobj* targetGo = ClientObjDB_FindObject(targetID, ANY_GAMEOBJ_KIND);
        if (targetGo != nullptr)
        {
            IObjRW* targetRw = static_cast<IObjRW*>(targetGo);
            int const playerID = (int)GetPlayerConnectionID();

            SetTarget(targetRw, subID, playerID);

            EquipTraverser trav(EQUIP_TYPE_GUN);
            while (true)
            {
                CObject* const obj = m_Object;
                CEqObj* const ship = ObjectCast<CEqObj>(obj, CObject::CLASS_SHIP);
                CEquip* const equip = ship->GetEquipManager().Traverse(trav);
                if (equip == nullptr)
                    break;
                unsigned short hpID = equip->GetID();
                SetGunTarget(&hpID, targetRw, subID, playerID);
            }
        }
    }
    else if (local.ID == USER_FIRE_FORWARD)
    {
        ShipLeadAimFire();
    }
    return true;
}

// Nothing before the delay of the last sound is over.
// Retail: 0x00545cc0
void CClientShipGameobj::PlayFireFailedSound()
{
    if (!(m_FireFailedCooldown <= 0.0f))
        return;

    if (m_FireFailedSoundArch == nullptr)
    {
        m_FireFailedSoundArch = LookupClientSoundArch(&g_FireFailedSound);
        if (m_FireFailedSoundArch != nullptr)
            AcquireClientSoundArch(m_FireFailedSoundArch);
    }

    if (m_FireFailedSoundArch != nullptr)
    {
        if (m_FireFailedSound == nullptr)
        {
            PlayClientSoundArch(m_FireFailedSoundArch, nullptr, &m_FireFailedSound, false);
            m_FireFailedCooldown = g_FireFailedDelay;
            return;
        }
        if (m_FireFailedSound->IsActive())
        {
            m_FireFailedSound->SetStartOffset(0);
            m_FireFailedCooldown = g_FireFailedDelay;
            return;
        }
        m_FireFailedSound->Start(m_FireFailedSoundArch, 0);
    }

    m_FireFailedCooldown = g_FireFailedDelay;
}

// Retail: 0x00546640
int CClientShipGameobj::SetThrottle(float throttle)
{
    ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP)->SetThrottle(throttle);
    return 0;
}

// Retail: 0x00546680
int CClientShipGameobj::SetAxisThrottle(Vector const& axisThrottle)
{
    ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP)->SetAxisThrottle(axisThrottle);
    return 0;
}

// Retail: 0x005466c0
int CClientShipGameobj::SetNudgeVec(Vector const& nudgeVec)
{
    ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP)->SetNudgeVec(nudgeVec);
    return 0;
}

// Switches the engine on first.
// Retail: 0x00546700
int CClientShipGameobj::SetStrafeDir(StrafeDir dir)
{
    if (ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP)->GetStrafeDir() == dir)
        return 0;

    CEquip* const engine =
        ObjectCast<CEqObj>(m_Object, CObject::CLASS_SHIP)->GetEquipManager().FindFirst(EQUIP_TYPE_ENGINE);
    if (engine != nullptr && !engine->IsActive())
    {
        unsigned short engineID = engine->GetID();
        static_cast<IObjAffect*>(this)->ToggleItem(&engineID, true,
                                                (int)GetPlayerConnectionID());
    }

    ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP)->SetStrafeDir(dir);
    return 0;
}

// Retail: 0x00547140
FormationRtype CClientShipGameobj::SetFormationLeader(IObjRW* leader)
{
    CShip* const ship = ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP);
    ship->SetFormationLeader(leader);
    return FORMATION_RTYPE_OK;
}

// Retail: 0x005470f0
FormationRtype CClientShipGameobj::SetFormationOffset(Vector const& offset)
{
    ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP)->FormationOffset = offset;
    return FORMATION_RTYPE_OK;
}

// Retail: 0x00547190
FormationRtype CClientShipGameobj::AddFormationFollower(IObjRW* follower)
{
    return ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP)->AddFormationFollower(follower);
}

// Retail: 0x005471c0
FormationRtype CClientShipGameobj::RemoveFormationFollower(IObjRW* follower)
{
    return ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP)->RemoveFormationFollower(follower);
}

// A jettison of this client asks the server. The answer of the server removes the cargo and moves
// the bay doors.
// Retail: 0x005467e0
int CClientShipGameobj::JettisonCargo(unsigned short equipID, int count, int sourceClient)
{
    if (sourceClient == NO_SOURCE_CLIENT || (unsigned)sourceClient == GetPlayerConnectionID())
    {
        JettisonCargoInfo info;
        info.ObjectID = GetID();
        info.ItemID = equipID;
        info.Count = (unsigned int)count;
        GetLocalServerInterface()->JettisonCargo(GetPlayerConnectionID(), info);
        return 0;
    }

    // One more close of the bay doors for each jettison.
    CEquip* const equip =
        ObjectCast<CEqObj>(m_Object, CObject::CLASS_SHIP)->GetEquipManager().FindByID(equipID);
    CECargo* const cargo = CECargo::Cast(equip);
    if (cargo == nullptr)
        return 0;
    cargo->RemoveFromStack((unsigned)count);
    float const bayTime = ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP)->OpenBay();
    ++m_BayCloseCount;
    m_BayCloseTimer = (float)(
        ((double)bayTime + CShip::JETTISON_CLEARANCE_TIME) + m_BayCloseTimer);
    return 0;
}

// A new target clears the subtarget. Only a change by this client goes to the server.
// Retail: 0x005468e0
int CClientShipGameobj::SetTarget(IObjRW* target, unsigned short subTarget, int sourceClient)
{
    int const localID = (int)GetPlayerConnectionID();
    bool const local = sourceClient == NO_SOURCE_CLIENT || sourceClient == localID;

    CEqObj* eqObj = GetEqObject();
    CShip* const ship = ObjectCast<CShip>(eqObj, CObject::CLASS_SHIP);

    unsigned short effectiveSub = subTarget;
    if (local)
    {
        if (target != nullptr)
            HUDPostCommand(USER_TARGET_CHANGED, false);
        IObjRW* current = ship->GetTarget();
        if (current != target)
            effectiveSub = SUBOBJ_ID_NONE;
    }

    if (SinglePlayer() && !local)
        return 0;

    if (ship->GetTarget() == target && ship->GetSubTarget() == effectiveSub)
        return 0;

    ship->SetTarget(target);
    ship->SetSubTarget(effectiveSub);

    if (!local)
        return 0;

    SetTargetInfo info{};
    info.ObjectID = HostObjectID(this);
    info.SubObjID = SUBOBJ_ID_NONE;
    info.TargetObjectID = TargetObjectID(target);
    info.TargetSubObjID = effectiveSub;
    InvokeServerSetTarget(info);
    return 0;
}

// Cruise stops the thrusters. Only a change by this client goes to the server.
// Retail: 0x00546a10
int CClientShipGameobj::ToggleCruise(bool engage, bool instant, int sourceClient)
{
    bool const local =
        sourceClient == NO_SOURCE_CLIENT || (unsigned)sourceClient == GetPlayerConnectionID();
    bool changed = false;
    if (SinglePlayer() && !local)
        return OBJ_RESULT_REFUSED;

    CEEngine* const engine = CEEngine::Cast(
        ObjectCast<CEqObj>(m_Object, CObject::CLASS_SHIP)->GetEquipManager().FindFirst(EQUIP_TYPE_ENGINE));
    if (engine == nullptr)
        return OBJ_RESULT_NOT_FOUND;

    if (engine->IsCruiseEngaged() != engage)
    {
        changed = true;
        if (engage && local)
            static_cast<IObjAffect*>(this)->ToggleThrusters(false,
                                                    (int)GetPlayerConnectionID());
        engine->EngageCruise(engage, instant);
    }

    if (!changed || !local)
        return 0;

    ActivateCruiseInfo info;
    info.ObjectID = GetID();
    info.DisruptCruise = instant;
    info.Activate = engage;
    GetLocalServerInterface()->ActivateCruise(GetPlayerConnectionID(), info);
    return 0;
}

// Refused during cruise. Switches the engine on first. Only a change by this client goes to the
// server.
// Retail: 0x00546b50
int CClientShipGameobj::ToggleThrusters(bool activate, int sourceClient)
{
    bool const local =
        sourceClient == NO_SOURCE_CLIENT || (unsigned)sourceClient == GetPlayerConnectionID();
    bool changed = false;
    if (SinglePlayer() && !local)
        return OBJ_RESULT_REFUSED;

    CEquip* const engine =
        ObjectCast<CEqObj>(m_Object, CObject::CLASS_SHIP)->GetEquipManager().FindFirst(EQUIP_TYPE_ENGINE);
    if (engine == nullptr)
        return OBJ_RESULT_REFUSED;
    bool const cruise = static_cast<CEEngine*>(engine)->IsCruiseEngaged();
    bool const engineActive = engine->IsActive();
    if (local)
    {
        if (activate && cruise)
            return OBJ_RESULT_REFUSED;
        if (activate && !engineActive)
        {
            unsigned short engineID = engine->GetID();
            static_cast<IObjAffect*>(this)->ToggleItem(&engineID, true, sourceClient);
        }
    }

    EquipTraverser walk(EQUIP_TYPE_THRUSTER);
    for (;;)
    {
        CEquip* const thruster =
            ObjectCast<CEqObj>(m_Object, CObject::CLASS_SHIP)->GetEquipManager().Traverse(walk);
        if (thruster == nullptr)
            break;
        if (thruster->IsActive() == activate)
            continue;
        changed = true;
        thruster->Activate(activate);
    }

    if (!changed || !local)
        return 0;

    ActivateThrustersInfo info;
    info.ObjectID = GetID();
    info.Activate = activate;
    GetLocalServerInterface()->ActivateThrusters(GetPlayerConnectionID(), info);
    return 0;
}

// The callback must exist until the answer. A new request replaces it.
// Retail: 0x00546df0
int CClientShipGameobj::RequestEvent(RequestEventType requestType, unsigned const* targetID,
                                unsigned const* secondID, bool noTimeout, CRequestCB* callback)
{
    m_PendingRequestCB = callback;
    unsigned const second = *secondID;
    unsigned const target = *targetID;
    unsigned const selfID = GetID();
    GetLocalServerInterface()->RequestEvent(requestType, selfID, target, second,
                                noTimeout, GetPlayerConnectionID());
    return 0;
}

// Retail: 0x00546e40
int CClientShipGameobj::RequestCancel(RequestEventType requestType, unsigned const* targetID, int unusedValue)
{
    m_PendingRequestCB = nullptr;
    unsigned const target = *targetID;
    unsigned const selfID = GetID();
    GetLocalServerInterface()->RequestCancel(requestType, selfID, target, (unsigned long)unusedValue,
                                 GetPlayerConnectionID());
    return 0;
}

// The ship moves at once; the server hears of it afterwards.
// Retail: 0x00546e90
int CClientShipGameobj::GoTradelane(IObjInspect const* entranceRing, IObjInspect const* secondRing,
                                     bool midLane, float spawnOffset)
{
    if (secondRing == nullptr)
        return -4;

    IObjRW* const self = static_cast<IObjRW*>(this);
    CShip* const ship = ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP);
    if (ship->GoTradelane(entranceRing, secondRing, self, midLane, spawnOffset) != 0)
        return OBJ_RESULT_REFUSED;

    GoTradelaneInfo info;
    info.ObjectID = self->GetID();
    info.TradelaneRing1 = entranceRing->GetID();
    info.TradelaneRing2 = secondRing->GetID();
    info.MidLane = midLane;
    GetLocalServerInterface()->GoTradelane(GetPlayerConnectionID(), info);

    CClientGameobj* const entranceGo = ClientObjDB_FindObject(entranceRing->GetID(), ClientGameobjKind::SOLAR);
    CClientGameobj* const secondGo = ClientObjDB_FindObject(secondRing->GetID(), ClientGameobjKind::SOLAR);
    TradeLaneShipGoHandler(this, entranceGo, secondGo);
    return 0;
}

// Retail: 0x00546f80
int CClientShipGameobj::StopTradelane()
{
    CShip* const ship = ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP);
    ship->StopTradelane();

    IBehaviorManager* const behavior = static_cast<CEqObj*>(ship)->GetBehaviorInterface();
    BehaviorTradelaneEvent block;
    block.EnteringLane = 0;
    block.ExitRequested = 0;
    block.MidLane = 0;
    block.SpawnOffset = 0.0f;
    block.ShipID = GetID();
    block.EntranceID = ship->GetTradelaneEntranceRing();
    block.ExitID = 0;
    BehaviorManagerEvent event;
    event.EventType = BehaviorManagerEvent::EVENT_TRADELANE;
    event.Data = &block;
    behavior->OnEvent(&event);

    unsigned const exitID = ship->GetTradelaneExitRing();
    unsigned const entranceID = ship->GetTradelaneEntranceRing();
    unsigned const selfID = GetID();
    GetLocalServerInterface()->StopTradelane(GetPlayerConnectionID(), selfID, entranceID, exitID);

    TradeLaneShipStop(this);
    return 0;
}

// Only for the player's ship.
// Retail: 0x00547250
int CClientShipGameobj::PlayShipVoice(int notice)
{
    if (GetPlayerObjRW() != this)
        return 0;
    unsigned voiceID = 0;
    switch (notice)
    {
    case SHIP_VOICE_DOCK_TOO_FAR:
        voiceID = g_ShipVoiceDockTooFarID;
        break;
    case SHIP_VOICE_TRADE_LANE_DISRUPTED:
        voiceID = g_ShipVoiceTradeLaneDisruptedID;
        break;
    case SHIP_VOICE_FORMATION_LOST:
        voiceID = g_ShipVoiceFormationLostID;
        break;
    default:
        return 0;
    }
    if (voiceID != 0)
        NNVoiceEnqueue(voiceID, false);
    return 0;
}

// The callback stays while its OnResult returns true.
// Retail: 0x00546d00
void CClientShipGameobj::RequestReturned(RequestEventType requestType, int response, int extra)
{
    if (m_PendingRequestCB == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", __FILE__, __LINE__,
              "stale request detected");
        return;
    }
    if (!m_PendingRequestCB->OnResult(requestType, response, extra))
        m_PendingRequestCB = nullptr;

    if (GetPlayerObjRW() != this)
        return;

    unsigned voiceID = 0;
    if (requestType == REQUEST_EVENT_DOCK)
    {
        switch (response)
        {
        case DOCK_HOST_RESPONSE_DENIED_HOSTILE:
            voiceID = g_ShipVoiceDockDeniedHostileID;
            break;
        case DOCK_HOST_RESPONSE_ACCESS_DENIED:
            voiceID = g_ShipVoiceDockDeniedLockedID;
            break;
        case DOCK_HOST_RESPONSE_NO_FITTING_TERMINAL:
        case DOCK_HOST_RESPONSE_NO_TERMINAL:
            voiceID = g_ShipVoiceCannotDockID;
            break;
        case DOCK_HOST_RESPONSE_BUSY:
            voiceID = g_ShipVoiceWaitingToDockID;
            break;
        case DOCK_HOST_RESPONSE_PROCEED:
            voiceID = g_ShipVoiceDockGrantedID;
            break;
        default:
            return;
        }
    }
    else if (requestType == REQUEST_EVENT_TRADELANE)
    {
        switch (response)
        {
        case DOCK_HOST_RESPONSE_DENIED_HOSTILE:
        case DOCK_HOST_RESPONSE_ACCESS_DENIED:
        case DOCK_HOST_RESPONSE_NO_FITTING_TERMINAL:
        case DOCK_HOST_RESPONSE_NO_TERMINAL:
            voiceID = g_ShipVoiceCannotDockID;
            break;
        case DOCK_HOST_RESPONSE_PROCEED:
            voiceID = g_ShipVoiceDockGrantedID;
            break;
        default:
            return;
        }
    }
    else
    {
        return;
    }
    if (voiceID != 0)
        NNVoiceEnqueue(voiceID, false);
}

// Retail: 0x005471f0
int CClientShipGameobj::LaunchComplete(unsigned baseObjID)
{
    unsigned const selfID = GetID();
    GetLocalServerInterface()->LaunchComplete(baseObjID, selfID);
    return 0;
}

// Retail: 0x00547220
int CClientShipGameobj::JumpInComplete(unsigned systemID)
{
    unsigned const selfID = GetID();
    GetLocalServerInterface()->JumpInComplete(systemID, selfID);
    return 0;
}

// Flies the ship into the dock. Without a dock the landing is over at once.
// Retail: 0x00543b40
void CClientShipGameobj::RequestLand(CClientGameobj* dockGo, unsigned const* baseID)
{
    m_ShipFlags |= SHIP_FLAG_LANDING;

    if (dockGo != nullptr)
    {
        CObject* const dockObject = dockGo->GetObject();
        CEqObj* const dock = ObjectCast<CEqObj>(dockObject, CObject::CLASS_SOLAR);
        m_Actions.Add(new CAction_Land(this, dock));

        Vector zero = {0.0f, 0.0f, 0.0f};
        static_cast<IObjAffect*>(this)->SetAxisThrottle(zero);

        if (static_cast<IObjRW*>(this) != GetPlayerObjRW())
            return;

        // Unless the docking camera is already on.
        if (!CSpaceApp::IsDockingCameraCurrent())
        {
            Transform csys;
            TransformSetIdentity(csys);
            char hardpointName[0x40];
            sprintf(hardpointName, "%s%c", "HPDockCam", 'A');
            if (dockGo->GetHardpoint(hardpointName, &csys.translation, &csys.rotation) == 0)
            {
                CloseRearAndTurretViewsForDocking();
                CSpaceApp::SetDockingCameraTransform(&csys);
            }
        }

        CSpaceApp::BeginDockingCameraSequence(DOCK_CAMERA_FADE_SECONDS);
        return;
    }

    if (static_cast<IObjRW*>(this) == GetPlayerObjRW())
    {
        // The player asks for the base also with the id 0, which gives an error line.
        if (*baseID == 0)
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", __FILE__, __LINE__,
                  "Cannot land on BASE_ID_NONE");
        }
        SetPendingLandBase(baseID);
        SetFadeImmediate(1.0f);
        return;
    }
    MarkForRemoval(true);
}

// Retail: 0x005397f0
void CClientGameobj::SetOwnerPlayer(unsigned playerID)
{
    ObjectCast<CSimple>(m_Object, CObject::CLASS_SIMPLE)->SetOwnerPlayer(playerID);
}

// The new state is stored at the end, so the code for the new state still sees the old one.
// Retail: 0x005437d0
void CClientShipGameobj::SetJumpState(JumpState state)
{
    switch (state)
    {
    case JUMP_STATE_NONE:
    {
        if (m_JumpEffect != nullptr)
        {
            delete m_JumpEffect;
            m_JumpEffect = nullptr;
        }
        if (m_JumpState == JUMP_STATE_ARRIVED &&
            static_cast<IObjRW*>(this) == GetPlayerObjRW())
        {
            ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP)->SetControlExclusion(CONTROL_EXCLUSION_NONE);
            g_NNScreenUp = false;
        }
        break;
    }
    case JUMP_STATE_JUMP_OUT:
    {
        if (m_JumpEffect != nullptr)
            m_JumpEffect->StartJumpOut();
        if (static_cast<IObjRW*>(this) == GetPlayerObjRW())
            CSpaceApp::RequestCameraMode("player");
        if (static_cast<IObjRW*>(this) == GetPlayerObjRW())
        {
            CShip* const ship = ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP);
            if (ship->IsControlExcluded(CONTROL_EXCLUSION_ALL))
                ship->SetControlExclusion(CONTROL_EXCLUSION_NONE);
            ship->SetControlExclusion(CONTROL_EXCLUSION_ALL);
            g_NNScreenUp = true;
        }
        ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP)->SetTarget(nullptr);
        break;
    }
    case JUMP_STATE_JUMP_OUT_TUNNEL:
    {
        if (m_JumpEffect != nullptr)
            m_JumpEffect->EnterTunnel();
        IAction* const jumpOut = m_Actions.Find("JumpOut");
        if (jumpOut != nullptr)
            m_Actions.Remove(jumpOut);
        // Other ships disappear in the tunnel. In single player the server can still hold the
        // ship; then it stays without an owner.
        if (static_cast<IObjRW*>(this) == GetPlayerObjRW())
            break;

        MarkForRemoval(true);
        if (!SinglePlayer())
            break;

        CShip* const ship = ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP);
        ship->SetJumpedOut(true);
        ship->AddRef();
        if (ship->Release() != 1)
        {
            ship->SetOwnerPlayer(0);
            ship->SetControlExclusion(CONTROL_EXCLUSION_NONE);
        }
        break;
    }
    case JUMP_STATE_JUMP_IN_TUNNEL:
    {
        // The space client changes the system.
        if (m_JumpEffect != nullptr)
        {
            unsigned const destSystem = m_JumpEffect->DestSystem;
            SetPendingJumpSystem(&destSystem);
        }
        break;
    }
    case JUMP_STATE_JUMP_IN:
    {
        // Other ships appear at the end of the jump at once.
        JumpShipEffect* const effect = m_JumpEffect;
        if (effect != nullptr)
        {
            if (GetID() == GetPlayerCharacterID())
            {
                float const duration = effect->JumpInTime;
                ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP)
                    ->JumpIn(static_cast<IObjRW*>(this), effect->JumpInPosition,
                              effect->JumpInOrientation, duration);
                m_JumpEffect->StartJumpIn();
            }
            else
            {
                ObjectCast<CObject>(m_Object, CObject::CLASS_SHIP)
                    ->BeamObject(effect->JumpInPosition, effect->JumpInOrientation, false);
            }
        }
        ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP)->SetTarget(nullptr);
        m_JumpInReady = false;
        break;
    }
    case JUMP_STATE_ARRIVED:
    {
        m_JumpEffect->FinishJump();
        if (GetID() == GetPlayerCharacterID())
            NNArrivalTextShow();
        break;
    }
    default:
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", __FILE__, __LINE__,
              "invalid jump state set in ship");
        break;
    }

    if (m_JumpEffect != nullptr)
        m_JumpEffect->Clock = 0.0f;
    m_JumpState = state;
}

// The effect knows how long the jump out takes.
// Retail: 0x00543530
void CClientShipGameobj::BeginJumpOut(CClientGameobj* gate)
{
    if (m_JumpEffect != nullptr)
    {
        delete m_JumpEffect;
        m_JumpEffect = nullptr;
    }
    m_JumpEffect = new (std::nothrow) JumpShipEffect(this, static_cast<CClientSolarGameobj*>(gate));

    unsigned gateType = 0;
    if (gate != nullptr)
        gate->GetType(gateType);

    SetJumpState(JUMP_STATE_JUMP_OUT);

    m_Actions.Add(new CAction_JumpOut(this, m_JumpEffect->JumpOutTime,
                                   gateType));
}

// The player's ship leaves the tunnel at this place later, other ships appear at once.
// Retail: 0x00543630
void CClientShipGameobj::BeginJumpIn(Vector const* pos, Matrix const* orient)
{
    m_JumpInReady = true;

    // Without a jump out before it the player's ship has no effect, and nothing happens.
    if (static_cast<IObjRW*>(this) == GetPlayerObjRW())
    {
        JumpShipEffect* const effect = m_JumpEffect;
        if (effect == nullptr)
            return;
        effect->JumpInPosition = *pos;
        effect->JumpInOrientation = *orient;
        CSpaceApp::RaiseActiveCameraCut();
        return;
    }

    if (m_JumpEffect != nullptr)
    {
        delete m_JumpEffect;
        m_JumpEffect = nullptr;
    }
    m_JumpEffect = new (std::nothrow) JumpShipEffect(this);
    JumpShipEffect* const effect = m_JumpEffect;
    effect->JumpInPosition = *pos;
    effect->JumpInOrientation = *orient;
    SetJumpState(JUMP_STATE_JUMP_IN);
}

// Retail: 0x00543750
void CClientShipGameobj::RequestSystemSwitch(CClientGameobj* gate)
{
    CSolar const* const solar = ObjectCast<CSolar>(gate->GetObject(), CObject::CLASS_SOLAR);
    unsigned const destSystem = solar->GetDestSystem();
    SetPendingJumpSystem(&destSystem);
}

// Retail: 0x005437a0
void CClientShipGameobj::AirlockIn(Vector const& pos, Matrix const& orient)
{
    ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP)->AirlockIn(pos, orient);
}

// Only for the player's ship. For a while it does not collide. The camera looks from the
// hardpoint HPLaunchCam of the dock, or HPDockCam.
// Retail: 0x00543d50
void CClientShipGameobj::LaunchFromDock(CClientGameobj* dockGo, int launchIndex)
{
    if (GetID() != GetPlayerCharacterID())
        return;

    CEqObj* const dockEqObj = (dockGo != nullptr)
                                  ? ObjectCast<CEqObj>(dockGo->GetObject(), CObject::CLASS_EQ_OBJ)
                                  : nullptr;

    CShip* const ship = ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP);
    ship->Launch(this, dockEqObj, launchIndex);

    StarSysSuppressPlayerCollisions(LAUNCH_COLLISION_GRACE_SECONDS);

    if (static_cast<IObjRW*>(this) != GetPlayerObjRW())
        return;

    // Both calls write to csys.
    Transform csys;
    TransformSetIdentity(csys);

    char hardpointName[0x40];
    int const suffix = launchIndex + 'A';
    sprintf(hardpointName, "%s%c", "HPLaunchCam", suffix);

    bool found = dockGo->GetHardpoint(hardpointName, &csys.translation, &csys.rotation) == 0;
    if (!found)
    {
        sprintf(hardpointName, "%s%c", "HPDockCam", suffix);
        found = dockGo->GetHardpoint(hardpointName, &csys.translation, &csys.rotation) == 0;
    }

    CloseRearAndTurretViewsForDocking();
    if (found)
    {
        CSpaceApp::SetDockingCameraTransform(&csys);
    }
    else
    {
        CSpaceApp::RequestCameraMode("player");
    }
}

// Retail: 0x00549e30
void CloseRearAndTurretViewsForDocking()
{
    // The server can launch the ship before the HUD is loaded. Neither view is on then.
    CHUD_Status const* const status = GetHUDStatus();
    if (status == nullptr)
        return;
    if (status->RearView)
        HUDPostCommand(USER_REARVIEW_CAMERA_MODE_OFF, false);
    if (status->TurretView)
        HUDPostCommand(USER_AUTO_TURRET, false);
}
