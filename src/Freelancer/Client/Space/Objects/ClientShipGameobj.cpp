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
#include "Common/CollisionGroupTypes.h"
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
#include "Space/Environment/PlanetRing.h"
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
    m_PilotMeshArch = nullptr;
    m_PilotMeshHolder.Construct();
    TransformSetIdentity(m_PilotTransform);
    m_FireFailedSoundArch = nullptr;
    m_FireFailedSound = nullptr;
    m_FireFailedCooldown = 0;
    m_HullBreachWarned = false;
    m_JumpInReady = false;
    TradeLaneRing = 0;
    ResetTradeLaneFlags();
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
    m_JumpEffect.reset();
    // In single player only a ship of the player leaves the database here; the others belong to
    // the server.
    if (m_Object != nullptr)
    {
        bool disconnectDB = true;
        if (SinglePlayer())
        {
            const CObject* const owned = ObjectCast<CObject>(m_Object, CObject::CLASS_SIMPLE);
            const unsigned owner = (owned != nullptr)
                                       ? static_cast<const CSimple*>(owned)->GetOwnerPlayer()
                                       : GetPlayerConnectionID();
            disconnectDB = owner == GetPlayerConnectionID();
        }
        if (disconnectDB)
            ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ)->Disconnect(GetClientObjDB());
        ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ)->Disconnect(static_cast<INotify*>(this));
    }
}

// Helpers local to this file.
namespace
{
    // Starts the parts of the companion and removes those that do not start. False when none is
    // left.
    // Retail: 0x00544230
    bool CreateEffectStart(EffectCompanion* companion, const EffectArch* arch)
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
            sound->SetLooping(arch->Looping);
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
        return companion->IsAlive();
    }

    // At the hardpoint HPBaySurface. Without the hardpoint the sound comes from the centre of the
    // ship.
    void PlayBaySurfaceSound(CClientShipGameobj* go, const IDString* soundID)
    {
        const CShip* const ship = ObjectCast<CShip>(go->GetObject(), CObject::CLASS_SHIP);
        const Archetype::CShipArchetype* const shipArch =
            static_cast<const Archetype::CShipArchetype*>(ship->GetArchetype());

        Transform pose;
        TransformSetIdentity(pose);
        HardpointInfo hp;
        long hpHandle = 0;
        const char* const hpName = shipArch->HPBaySurface.Value;
        if (hpName[0] != '\0' && FindHardpointPS(go->GetIndex(), hpName, hpHandle, hp))
        {
            pose.rotation = hp.Orient;
            pose.translation = hp.Position;
        }

        EffectArch arch;
        arch.SndEffect = LookupClientSoundArch(soundID);
        CreateEffectOnGameobj(go, &arch, go->GetIndex(), &pose);
    }

    void PlayBayDoorSound(CClientShipGameobj* go, bool open)
    {
        const CShip* const ship = ObjectCast<CShip>(go->GetObject(), CObject::CLASS_SHIP);
        PlayBaySurfaceSound(go, Archetype::CliShipBayDoorSound(ship->GetArchetype()->Companion, open));
    }
} // namespace

// See CreateEffect.h.
void CreateEffectOnGameobj(CClientGameobj* go, EffectArch* arch, long engineIndex,
                           const Transform* pose)
{
    if (GetGameOption(GAME_OPT_EFFECTS_GROUP) == 0)
        return;

    OwnedEffectCompanion companion;
    companion.EffectArchetype = arch;
    if (GetGameOption(GAME_OPT_PARTICLES) != 0 && arch->VisEffect != nullptr &&
        arch->VisEffect->Nickname[0] != '\0')
        companion.Effect = new CParticleEffect(0);
    if (arch->SndEffect != nullptr)
        companion.Sound = CreateClientSoundSource3D();
    if (arch->LgtRadius > 0.0f)
        companion.Light = new CGameLight;

    if (companion.Effect != nullptr)
        companion.Effect->Attach(go, engineIndex, pose);
    if (companion.Sound != nullptr)
        companion.Sound->SetPose(engineIndex, pose);
    if (companion.Light != nullptr)
        companion.Light->AttachLocalXform(engineIndex, pose);

    if (CreateEffectStart(&companion, arch))
        go->InsertEffect(&companion);
}

// Retail: 0x00543f50
void CClientShipGameobj::PlayCargoJettisonSound()
{
    if (!g_SndCargoJettisoned.IsEmpty())
        PlayBaySurfaceSound(this, &g_SndCargoJettisoned);
}

unsigned g_ShipVoiceCargoExpiredID = CreateNicknameID("cargo_expired");
unsigned g_ShipVoiceWeaponExpiredID = CreateNicknameID("weapon_expired");
unsigned g_ShipVoiceHullBreachID = CreateNicknameID("hull_breach_imminent");
unsigned g_ShipVoiceTradeLaneDisruptedID = CreateNicknameID("nnvoice_trade_lane_disrupted");
unsigned g_ShipVoiceDockGrantedID = CreateNicknameID("dock_granted");
unsigned g_ShipVoiceDockDeniedHostileID = CreateNicknameID("dock_denied_hostile");
unsigned g_ShipVoiceDockDeniedLockedID = CreateNicknameID("dock_denied_locked");
unsigned g_ShipVoiceCannotDockID = CreateNicknameID("cannot_dock");
unsigned g_ShipVoiceWaitingToDockID = CreateNicknameID("waiting_to_dock");
unsigned g_ShipVoiceDockTooFarID = CreateNicknameID("nnv_dock_too_far");
unsigned g_ShipVoiceFormationLostID = CreateNicknameID("nnv_formation_lost");

// Helpers local to this file.
namespace
{
    // Plays the damage_notification whose share of the hit points the latest hit crossed, the lowest
    // one if it crossed several. The original plays "engine_critical" for the six engine types at
    // every hit below 0.05.
    void NotifyGroupDamage(const ArchGroup& group)
    {
        const CollisionGroupType* const type = CollisionGroupTypeFind(group.GetCollisionGroupType());
        if (type == nullptr)
            return;

        const double health = group.GetRelativeHealth();
        const double previousHealth = group.GetPreviousHitPoints() / group.GetMaxHitPoints();
        const CollisionGroupDamageNotification* lowest = nullptr;
        for (const CollisionGroupDamageNotification& notification : type->DamageNotifications)
        {
            if (!(health < notification.RelativeHealth) || previousHealth < notification.RelativeHealth)
                continue;
            if (lowest == nullptr || notification.RelativeHealth < lowest->RelativeHealth)
                lowest = &notification;
        }
        if (lowest != nullptr)
            NNVoiceEnqueue(lowest->NNVoiceMsgID, false);
    }

    // Plays the destruction_notification of the groups that the damage destroys. The damage must not be
    // applied yet, while the groups are still alive.
    void NotifyGroupDestruction(CEqObj& eqObj, const DamageList& damage)
    {
        // Not when the ship itself is lost.
        if (damage.Destroyed || !(eqObj.GetHitPts() > 0.0f))
            return;

        for (const DamageEntry& entry : damage.Entries)
        {
            if (entry.Fate == DamageEntry::SubObjFate::NONE || !SubObjectID::IsArchGroupID(entry.SubObjID))
                continue;
            const ArchGroup* const group = eqObj.GetArchGroups().FindByID(entry.SubObjID);
            if (group == nullptr || group->IsDead())
                continue;
            const CollisionGroupType* const type = CollisionGroupTypeFind(group->GetCollisionGroupType());
            if (type != nullptr && type->DestructionNNVoiceMsgID != 0)
                NNVoiceEnqueue(type->DestructionNNVoiceMsgID, false);
        }
    }
} // namespace

// Retail: 0x00545670
void CClientShipGameobj::Notify(Event code, void* param)
{
    switch ((int)code)
    {
    case INotify::BAY_STATE_CHANGED:
        PlayBayDoorSound(this, *static_cast<const unsigned char*>(param) != 0);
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
        const ArchGroup* const group = static_cast<ArchGroup*>(param);
        if (group != nullptr)
            NotifyGroupDamage(*group);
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
bool CClientShipGameobj::Find(const unsigned& id)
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
    AttachPilotMesh(&static_cast<const Archetype::CCliShipArchetype*>(ship->GetArchetype()->Companion)->PilotMesh);

    if (ship->GetOwnerPlayer() == GetPlayerConnectionID())
    {
        const int graphID = pub::StateGraph::GetStateGraph("Player", pub::StateGraph::LEADER);
        ship->CreateBehaviorInterface(static_cast<IObjRW*>(this), graphID);
    }

    if (!ship->IsLaunching() && !ship->IsJumping())
        ship->EnableCollisionsR(true);
}

// The HpConnect of the pilot lies on the HpPilot of the ship.
// Retail: 0x00544380
void CClientShipGameobj::AttachPilotMesh(const IDString* pilotMesh)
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
    const long instance = m_PilotMeshArch->CreateInstance(nullptr);
    if (instance == INVALID_INSTANCE_INDEX)
        return;
    m_PilotMeshHolder.EngineInstance = instance;

    HardpointInfo connectInfo = {};
    FindHardpointPS(instance, "HpConnect", handle, connectInfo);

    m_PilotTransform.rotation = pilotInfo.Orient;
    m_PilotTransform.translation = pilotInfo.Position - connectInfo.Position;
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

    const CEScanner* const scanner = static_cast<CEScanner*>(ship->GetEquipManager().FindFirst(EQUIP_TYPE_SCANNER));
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
        const CObject* const otherObj = other->Cobject();
        if (otherObj != nullptr && IsObjectClass(otherObj, CObject::CLASS_SIMPLE))
        {
            const CClientGameobj* const otherGo = ClientObjDB_FindObject(other->GetID(), ANY_GAMEOBJ_KIND);
            if (otherGo != nullptr)
                listed = otherGo->GetWatchListed();
            if ((static_cast<const CSimple*>(otherObj)->GetType() & OBJ_SHIP_MASK) == 0 && !listed)
                continue;
        }
        const Vector& mine = GetPosition();
        const Vector& theirs = other->GetPosition();
        const double dx = (double)theirs.x - mine.x;
        const double dy = (double)theirs.y - mine.y;
        const double dz = (double)theirs.z - mine.z;
        const double dist = std::sqrt(dx * dx + dz * dz + dy * dy);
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
        const CShip* const ship = ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP);
        const CEquip* const gun = ship->GetEquipManager().Traverse(walk);
        if (gun == nullptr)
            break;
        const unsigned short gunID = gun->GetID();
        SetGunTarget(&gunID, target, subTarget,
                     (int)GetPlayerConnectionID());
    }
}

// False without a tractor. Only loot can be a target; without a target the tractor is switched
// off.
// Retail: 0x00544c30
bool CClientShipGameobj::RequestTractor(const IObjRW* target)
{
    const CShip* const ship = ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP);
    const CEquip* const tractor = ship->GetEquipManager().FindFirst(EQUIP_TYPE_TRACTOR);
    if (tractor == nullptr)
        return false;

    const unsigned short tractorID = tractor->GetID();
    IObjAffect* const affect = static_cast<IObjAffect*>(this);
    if (target != nullptr && !tractor->IsDestroyed())
    {
        const CObject* const targetObj = target->Cobject();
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
    const CObject* const ownerObject = ObjectCast<CObject>(m_Object, CObject::CLASS_SIMPLE);
    const unsigned owner = (ownerObject != nullptr)
                               ? static_cast<const CSimple*>(ownerObject)->GetOwnerPlayer()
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
        const CEShield* const shield =
            CEShield::Cast(ship->GetEquipManager().FindFirst(EQUIP_TYPE_SHIELD));
        const CObject* const shieldObject =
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
    JumpShipEffect* const jumpFX = m_JumpEffect.get();
    float jumpDt = dt;
    if (dt > JUMP_MAX_STEP_SECONDS)
        jumpDt = JUMP_MAX_STEP_SECONDS;
    jumpFX->Clock += jumpDt;

    // Fades to white before the end of the tunnel.
    if (g_JumpTunnelFadeOutPending && m_JumpState == JUMP_STATE_JUMP_OUT_TUNNEL &&
        (double)jumpFX->JumpOutTunnelTime - jumpFX->Clock <= g_JumpTunnelFadeOutTime)
    {
        g_JumpTunnelFadeOutPending = false;
        const float white[3] = {1.0f, 1.0f, 1.0f};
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
            const float white[3] = {1.0f, 1.0f, 1.0f};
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
void CClientShipGameobj::UpdateAtmosphereBurn(const CShip* ship)
{
    const bool collides = PhySys::GetCollisionState(m_Object);
    const CSolar* const atmosphere = ship->GetAtmosphereSolar();

    if (m_AtmosphereBurnCompanion.IsAlive())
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
        const int index = (int)GetIndex();
        CLI_EFFECT_FACTORY_STANDARD.CreateEffectFromID(&burnEffect, this, index, &local,
                                                       &m_AtmosphereBurnCompanion);

        if (static_cast<IObjRW*>(this) == GetPlayerObjRW())
        {
            const unsigned typeBits = atmosphere->GetType();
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
        const JumpShipEffect* const effect = m_JumpEffect.get();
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
        const bool ok = ifl->GetInstanceValue(id, out) >= 0;
        if (ifl != nullptr)
            ifl->Release();
        return ok;
    }

    // Retail: 0x00546380
    void SetAppearanceDirectionalLight(const float* first, const float* second)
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
LodResult CClientShipGameobj::SubmitDraw(CSpaceCamera* camera, LodResult cached, const Transform* xform,
                                         void* extra)
{
    // The player does not see his own ship from the cockpit.
    if (IsFirstPersonCameraCurrent() && GetPlayerObjRW() == this)
        return {};

    if (GetGameOption(GAME_OPT_SHIPS) > 0 && cached.IsDrawn() && cached.Group < LOD_GROUP_FAR &&
        m_PilotMeshHolder.HasInstance())
    {
        // A cloaked ship also cloaks its pilot.
        const CEqObj* const eqObj = ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ);
        if (eqObj->GetCloakPercentage() > 0.0f)
        {
            GetAppearanceOverrideMaterial(3, &extra);
            void* value = nullptr;
            GetAppearanceInstanceValue((int)GetIndex(), &value);
            SetAppearanceInstanceValue(m_PilotMeshHolder.EngineInstance, value);
        }

        UpdateDrawLighting(camera);
        const Transform& shipXform = GetTransform();
        Transform pilotXform = MultiplyTransforms(shipXform, m_PilotTransform);
        m_PilotMeshHolder.SetMatrix(&pilotXform);
        DALib::g_Renderer->RenderInstance(camera, m_PilotMeshHolder.EngineInstance, 1.0f, DRAW_PICK_SWITCH, nullptr, extra);
    }

    SetAppearanceDirectionalLightEnabled(false);

    const std::list<CStarSphere*>& stars = GetStarSphereList();
    if (!stars.empty())
    {
        Vector starPos;
        stars.front()->GetOwnerPosition(&starPos);
        const Vector direction = Normalize(GetPosition() - starPos);
        const float white[3] = {1.0f, 1.0f, 1.0f};
        SetAppearanceDirectionalLight(&direction.x, white);
    }

    return CClientEquippedObj::SubmitDraw(camera, cached, xform, extra);
}

// A cruise disruptor ends the cruise of the player's ship.
// Retail: 0x00545f50
void CClientShipGameobj::ApplyDamageList(const DamageList& damage)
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

    if (this == GetPlayerObjRW())
        NotifyGroupDestruction(*ObjectCast<CEqObj>(m_Object, CObject::CLASS_SHIP), damage);

    CClientEquippedObj::ApplyDamageList(damage);

    // Once, until the hull is healthy again.
    if (this == GetPlayerObjRW())
    {
        const CSimple* const simple = ObjectCast<CSimple>(m_Object, CObject::CLASS_SHIP);
        if (simple->GetRelativeHealth() >= HULL_BREACH_HEALTH)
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
void CClientShipGameobj::OnSurfaceCollisionHit(const ClientCollisionRecord* contact,
                                               const void* subObjID, const CClientGameobj* other,
                                               const void* otherSubObjID)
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
void CClientShipGameobj::OnMunitionHit(const ClientCollisionRecord* contact, const void* subObjID,
                                       const CClientGameobj* munition)
{
    CClientEquippedObj::OnMunitionHit(contact, subObjID, munition);

    const unsigned short subObj = (unsigned short)reinterpret_cast<uintptr_t>(subObjID);
    if (SubObjectID::IsShieldEquipID(subObj))
        m_ShipFlags |= SHIP_FLAG_SHIELD_HIT;
    else
        m_ShipFlags |= SHIP_FLAG_HULL_HIT;

    if (this != GetPlayerObjRW())
        return;
    if (GetHUDDamageIndicator() == nullptr)
        return;
    const Vector velocity = munition->GetVelocity();
    GetHUDDamageIndicator()->FlashAlongRay(&contact->Point, &velocity);
}

// Retail: 0x00545d80
void CClientShipGameobj::Explode(const Vector* pos)
{
    m_AtmosphereBurnCompanion.StopAndClear();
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
        const float factor = m_NebulaFogFactor;
        if (factor > 0.0f && factor < 1.0f)
            period = NEBULA_PERIOD_PLAYER_EDGE;
        else
            period = NEBULA_PERIOD_PLAYER;
    }

    if (m_NebulaUpdateTimer <= period)
        return;

    CNebulaEffect* const hint = m_CurrentNebula;
    CNebulaEffect* const nebula =
        StarSysFindNebula(&GetPosition(), &m_NebulaFogFactor, hint);
    m_CurrentNebula = nebula;

    double clock = m_NebulaUpdateTimer;
    if (clock <= period)
        return;
    do
    {
        clock -= period;
    } while (clock > period);
    m_NebulaUpdateTimer = (float)clock;
}

// Helpers local to this file.
namespace
{
    // The player's ship hears that the ship dyingID dies when it is one of the followers.
    void SendDyingEventToPlayer(const std::vector<ObjRWWatcher>& followers, unsigned dyingID)
    {
        for (const ObjRWWatcher& slot : followers)
        {
            const IObjRW* const follower = slot.Get();
            if (follower == nullptr || !IsPlayerShipID(follower->GetID()))
                continue;
            const CEqObj* const followerShip =
                ObjectCast<CEqObj>(const_cast<CObject*>(follower->Cobject()), CObject::CLASS_SHIP);
            IBehaviorManager* const behavior = followerShip->GetBehaviorInterface();
            if (behavior == nullptr)
                continue;
            BehaviorManagerEvent event;
            event.EventType = BehaviorManagerEvent::EVENT_OBJECT_DYING;
            event.Data = &dyingID;
            behavior->OnEvent(&event);
            return;
        }
    }
} // namespace

// The player's ship hears it when it follows this ship or flies in its formation, and loses it as
// a target.
// Retail: 0x00545a90
bool CClientShipGameobj::LightFuse(unsigned sourceID, const IDString* fuseID,
                                 unsigned short subObjID, float atT, float lifetime)
{
    const bool lit = CClientEquippedObj::LightFuse(sourceID, fuseID, subObjID, atT, lifetime);
    if (!lit)
        return lit;
    if (fuseID->ID != g_DeathCommFuse.ID)
        return lit;

    const CShip* const ship = ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP);

    SendDyingEventToPlayer(ship->GetFormationFollowerSlots(), GetID());
    SendDyingEventToPlayer(ship->GetFollowFollowerSlots(), GetID());

    CClientGameobj* const player = static_cast<CClientGameobj*>(GetPlayerObjRW());
    if (player == nullptr)
        return lit;
    CObject* const playerObj = player->GetObject();
    if (playerObj == nullptr ||
        !IsObjectClass(playerObj, CObject::CLASS_SHIP))
        return lit;
    const IObjRW* const target = static_cast<CShip*>(playerObj)->GetTarget();
    if (target == nullptr)
        return lit;
    if (target->GetID() != GetID())
        return lit;
    static_cast<IObjAffect*>(player)->SetTarget(nullptr, SUBOBJ_ID_NONE,
                                                 (int)GetPlayerConnectionID());
    return lit;
}

bool CClientShipGameobj::HandleEquipMsg(const SpaceCommand* command)
{
    return ShipHandleEquipUpdate(command);
}

// Helpers local to this file.
namespace
{
    // The equipment after the first active launcher, or before it when backwards. After the last
    // item comes the first, also when no launcher is active. SUBOBJ_ID_NONE when there is no
    // other.
    unsigned short NeighbourOfActiveLauncher(const EquipManager& manager, bool backwards)
    {
        EquipTraverser walk(EQUIP_TYPE_MINE_DROPPER | EQUIP_TYPE_CM_DROPPER | EQUIP_TYPE_GUN |
                            EQUIP_TYPE_SHIELD | EQUIP_TYPE_SHIELD_GEN | EQUIP_TYPE_THRUSTER |
                            EQUIP_TYPE_CARGO_POD | EQUIP_TYPE_CLOAK);
        const auto step = [&manager, &walk, backwards]()
        {
            return backwards ? manager.ReverseTraverse(walk) : manager.Traverse(walk);
        };

        const CEquip* active = step();
        while (active != nullptr && !(CELauncher::Cast(active) != nullptr && active->IsActive()))
            active = step();

        // A walk that has ended starts again.
        const CEquip* neighbour = step();
        if (neighbour == nullptr)
            neighbour = step();
        if (neighbour == nullptr || neighbour == active)
            return SUBOBJ_ID_NONE;
        return neighbour->GetID();
    }
} // namespace

// USER_NEXT_ITEM and USER_PREV_ITEM become USER_ACTIVATE_ITEM with the next or previous launcher.
// Retail: 0x00544e70
void CClientEquippedObj::ShipPreprocessEquipUpdate(SpaceCommand* command)
{
    const CEqObj* const ship = ObjectCast<CEqObj>(m_Object, CObject::CLASS_SHIP);
    if (ship == nullptr)
        return;
    if (command->ID != USER_NEXT_ITEM && command->ID != USER_PREV_ITEM)
        return;

    command->EquipID = NeighbourOfActiveLauncher(ship->GetEquipManager(), command->ID == USER_PREV_ITEM);
    command->EquipIDHigh = 0;
    command->ActivateSubOp = ACTIVATE_SUB_OP_EXCLUSIVE;
    command->ID = USER_ACTIVATE_ITEM;
}

// Fires all weapons straight ahead, as far as the lead point of the target.
// Retail: 0x00544880
void CClientEquippedObj::ShipLeadAimFire()
{
    const IObjInspect* const inspect = static_cast<const IObjInspect*>(this);

    const Transform& xform = inspect->GetTransform();
    float dirX = -xform.rotation.e[0][2];
    float dirY = -xform.rotation.e[1][2];
    float dirZ = -xform.rotation.e[2][2];

    const double invLen =
        1.0 / std::sqrt(((double)dirY * dirY + (double)dirZ * dirZ) +
                        (double)dirX * dirX);
    dirX = static_cast<float>(dirX * invLen);
    dirY = static_cast<float>(dirY * invLen);
    dirZ = static_cast<float>(dirZ * invLen);

    const CObject* const obj = m_Object;
    const CShip* const ship = ObjectCast<CShip>(obj, CObject::CLASS_SHIP);
    Vector lead;
    if (ship->GetTgtLeadFirePos(lead))
    {
        const Vector& pos = inspect->GetPosition();
        const double dx = (double)lead.x - pos.x;
        const double dy = (double)lead.y - pos.y;
        const double dz = (double)lead.z - pos.z;
        const double dist = std::sqrt((dz * dz + dy * dy) + dx * dx);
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
    const int playerID = (int)GetPlayerConnectionID();
    FireWeapons(nullptr, 0, &aim, playerID);
}

// The equipment comes first, then the target and the shot ahead.
// Retail: 0x00544d70
bool CClientEquippedObj::ShipHandleEquipUpdate(const SpaceCommand* command)
{
    if (ShouldSkipLocalServerTick())
        return true;

    SpaceCommand local = *command;
    ShipPreprocessEquipUpdate(&local);
    const bool handled = CClientEquippedObj::HandleEquipMsg(&local);
    if (handled)
        return true;

    if (local.ID == USER_SET_TARGET)
    {
        const unsigned targetID = local.ObjectID;
        const unsigned short subID = (unsigned short)local.SubObjectID;
        CClientGameobj* targetGo = ClientObjDB_FindObject(targetID, ANY_GAMEOBJ_KIND);
        if (targetGo != nullptr)
        {
            IObjRW* targetRw = static_cast<IObjRW*>(targetGo);
            const int playerID = (int)GetPlayerConnectionID();

            SetTarget(targetRw, subID, playerID);

            EquipTraverser trav(EQUIP_TYPE_GUN);
            while (true)
            {
                const CObject* const obj = m_Object;
                const CEqObj* const ship = ObjectCast<CEqObj>(obj, CObject::CLASS_SHIP);
                const CEquip* const equip = ship->GetEquipManager().Traverse(trav);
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
    if (m_FireFailedCooldown > 0.0f)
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
int CClientShipGameobj::SetAxisThrottle(const Vector& axisThrottle)
{
    ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP)->SetAxisThrottle(axisThrottle);
    return 0;
}

// Retail: 0x005466c0
int CClientShipGameobj::SetNudgeVec(const Vector& nudgeVec)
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

    const CEquip* const engine =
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
FormationRtype CClientShipGameobj::SetFormationLeader(const IObjRW* leader)
{
    CShip* const ship = ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP);
    ship->SetFormationLeader(leader);
    return FORMATION_RTYPE_OK;
}

// Retail: 0x005470f0
FormationRtype CClientShipGameobj::SetFormationOffset(const Vector& offset)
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
FormationRtype CClientShipGameobj::RemoveFormationFollower(const IObjRW* follower)
{
    return ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP)->RemoveFormationFollower(follower);
}

// A jettison of this client asks the server. The answer of the server removes the cargo and moves
// the bay doors.
// Retail: 0x005467e0
int CClientShipGameobj::JettisonCargo(unsigned short equipID, int count, int sourceClient)
{
    if (IsLocalRequest(sourceClient))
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
    const float bayTime = (float)ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP)->OpenBay();
    ++m_BayCloseCount;
    m_BayCloseTimer = (float)(
        ((double)bayTime + CShip::JETTISON_CLEARANCE_TIME) + m_BayCloseTimer);
    return 0;
}

// A new target clears the subtarget. Only a change by this client goes to the server.
// Retail: 0x005468e0
int CClientShipGameobj::SetTarget(IObjRW* target, unsigned short subTarget, int sourceClient)
{
    const bool local = IsLocalRequest(sourceClient);

    CEqObj* eqObj = GetEqObject();
    CShip* const ship = ObjectCast<CShip>(eqObj, CObject::CLASS_SHIP);

    unsigned short effectiveSub = subTarget;
    if (local)
    {
        if (target != nullptr)
            HUDPostCommand(USER_TARGET_CHANGED, false);
        const IObjRW* current = ship->GetTarget();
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
    const bool local = IsLocalRequest(sourceClient);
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
    const bool local = IsLocalRequest(sourceClient);
    bool changed = false;
    if (SinglePlayer() && !local)
        return OBJ_RESULT_REFUSED;

    CEquip* const engine =
        ObjectCast<CEqObj>(m_Object, CObject::CLASS_SHIP)->GetEquipManager().FindFirst(EQUIP_TYPE_ENGINE);
    if (engine == nullptr)
        return OBJ_RESULT_REFUSED;
    const bool cruise = static_cast<CEEngine*>(engine)->IsCruiseEngaged();
    const bool engineActive = engine->IsActive();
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
int CClientShipGameobj::RequestEvent(RequestEventType requestType, const unsigned* targetID,
                                const unsigned* secondID, bool noTimeout, CRequestCB* callback)
{
    m_PendingRequestCB = callback;
    const unsigned second = *secondID;
    const unsigned target = *targetID;
    const unsigned selfID = GetID();
    GetLocalServerInterface()->RequestEvent(requestType, selfID, target, second,
                                noTimeout, GetPlayerConnectionID());
    return 0;
}

// Retail: 0x00546e40
int CClientShipGameobj::RequestCancel(RequestEventType requestType, const unsigned* targetID, int unusedValue)
{
    m_PendingRequestCB = nullptr;
    const unsigned target = *targetID;
    const unsigned selfID = GetID();
    GetLocalServerInterface()->RequestCancel(requestType, selfID, target, (unsigned long)unusedValue,
                                 GetPlayerConnectionID());
    return 0;
}

// The ship moves at once; the server hears of it afterwards.
// Retail: 0x00546e90
int CClientShipGameobj::GoTradelane(const IObjInspect* entranceRing, const IObjInspect* secondRing,
                                     bool midLane, float spawnOffset)
{
    if (secondRing == nullptr)
        return -4;

    const IObjRW* const self = static_cast<IObjRW*>(this);
    CShip* const ship = ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP);
    if (ship->GoTradelane(entranceRing, secondRing, self, midLane, spawnOffset) != 0)
        return OBJ_RESULT_REFUSED;

    GoTradelaneInfo info;
    info.ObjectID = self->GetID();
    info.TradelaneRing1 = entranceRing->GetID();
    info.TradelaneRing2 = secondRing->GetID();
    info.MidLane = midLane;
    GetLocalServerInterface()->GoTradelane(GetPlayerConnectionID(), info);

    const CClientGameobj* const entranceGo = ClientObjDB_FindObject(entranceRing->GetID(), ClientGameobjKind::SOLAR);
    const CClientGameobj* const secondGo = ClientObjDB_FindObject(secondRing->GetID(), ClientGameobjKind::SOLAR);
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

    const unsigned exitID = ship->GetTradelaneExitRing();
    const unsigned entranceID = ship->GetTradelaneEntranceRing();
    const unsigned selfID = GetID();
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
    const unsigned selfID = GetID();
    GetLocalServerInterface()->LaunchComplete(baseObjID, selfID);
    return 0;
}

// Retail: 0x00547220
int CClientShipGameobj::JumpInComplete(unsigned systemID)
{
    const unsigned selfID = GetID();
    GetLocalServerInterface()->JumpInComplete(systemID, selfID);
    return 0;
}

// Flies the ship into the dock. Without a dock the landing is over at once.
// Retail: 0x00543b40
void CClientShipGameobj::RequestLand(const CClientGameobj* dockGo, const unsigned* baseID)
{
    m_ShipFlags |= SHIP_FLAG_LANDING;

    if (dockGo != nullptr)
    {
        const CObject* const dockObject = dockGo->GetObject();
        const CEqObj* const dock = ObjectCast<CEqObj>(dockObject, CObject::CLASS_SOLAR);
        m_Actions.Add(new CAction_Land(this, dock));

        Vector zero = {0.0f, 0.0f, 0.0f};
        static_cast<IObjAffect*>(this)->SetAxisThrottle(zero);

        if (static_cast<IObjRW*>(this) != GetPlayerObjRW())
            return;

        // Unless the docking camera is already on.
        if (!CSpaceApp::IsDockingCameraCurrent())
        {
            Transform csys;
            if (GetDockCameraCsys(dockGo, "HPDockCam", 0, &csys))
            {
                CloseRearAndTurretViews();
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
        m_JumpEffect.reset();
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
            CSpaceApp::RequestCameraMode(SPACE_CAMERA_PLAYER);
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
            const unsigned destSystem = m_JumpEffect->DestSystem;
            SetPendingJumpSystem(&destSystem);
        }
        break;
    }
    case JUMP_STATE_JUMP_IN:
    {
        // Other ships appear at the end of the jump at once.
        const JumpShipEffect* const effect = m_JumpEffect.get();
        if (effect != nullptr)
        {
            if (GetID() == GetPlayerCharacterID())
            {
                const float duration = effect->JumpInTime;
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
    m_JumpEffect.reset();
    m_JumpEffect.reset(new (std::nothrow) JumpShipEffect(this, static_cast<CClientSolarGameobj*>(gate)));

    unsigned gateType = 0;
    if (gate != nullptr)
        gate->GetType(gateType);

    SetJumpState(JUMP_STATE_JUMP_OUT);

    m_Actions.Add(new CAction_JumpOut(this, m_JumpEffect->JumpOutTime,
                                   gateType));
}

// The player's ship leaves the tunnel at this place later, other ships appear at once.
// Retail: 0x00543630
void CClientShipGameobj::BeginJumpIn(const Vector* pos, const Matrix* orient)
{
    m_JumpInReady = true;

    // Without a jump out before it the player's ship has no effect, and nothing happens.
    if (static_cast<IObjRW*>(this) == GetPlayerObjRW())
    {
        JumpShipEffect* const effect = m_JumpEffect.get();
        if (effect == nullptr)
            return;
        effect->JumpInPosition = *pos;
        effect->JumpInOrientation = *orient;
        CSpaceApp::RaiseActiveCameraCut();
        return;
    }

    m_JumpEffect.reset();
    m_JumpEffect.reset(new (std::nothrow) JumpShipEffect(this));
    JumpShipEffect* const effect = m_JumpEffect.get();
    effect->JumpInPosition = *pos;
    effect->JumpInOrientation = *orient;
    SetJumpState(JUMP_STATE_JUMP_IN);
}

// Retail: 0x00543750
void CClientShipGameobj::RequestSystemSwitch(const CClientGameobj* gate)
{
    const CSolar* const solar = ObjectCast<CSolar>(gate->GetObject(), CObject::CLASS_SOLAR);
    const unsigned destSystem = solar->GetDestSystem();
    SetPendingJumpSystem(&destSystem);
}

// Retail: 0x005437a0
void CClientShipGameobj::AirlockIn(const Vector& pos, const Matrix& orient)
{
    ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP)->AirlockIn(pos, orient);
}

// Only for the player's ship. For a while it does not collide. The camera looks from the
// hardpoint HPLaunchCam of the dock, or HPDockCam.
// Retail: 0x00543d50
void CClientShipGameobj::LaunchFromDock(const CClientGameobj* dockGo, int launchIndex)
{
    if (GetID() != GetPlayerCharacterID())
        return;

    const CEqObj* const dockEqObj = (dockGo != nullptr)
                                  ? ObjectCast<CEqObj>(dockGo->GetObject(), CObject::CLASS_EQ_OBJ)
                                  : nullptr;

    CShip* const ship = ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP);
    ship->Launch(this, dockEqObj, launchIndex);

    StarSysSuppressPlayerCollisions(LAUNCH_COLLISION_GRACE_SECONDS);

    if (static_cast<IObjRW*>(this) != GetPlayerObjRW())
        return;

    Transform csys;
    const bool found = GetDockCameraCsys(dockGo, "HPLaunchCam", launchIndex, &csys) ||
                       GetDockCameraCsys(dockGo, "HPDockCam", launchIndex, &csys);

    CloseRearAndTurretViews();
    if (found)
    {
        CSpaceApp::SetDockingCameraTransform(&csys);
    }
    else
    {
        CSpaceApp::RequestCameraMode(SPACE_CAMERA_PLAYER);
    }
}

// Retail: 0x00549e30
void CloseRearAndTurretViews()
{
    // The server can launch the ship before the HUD is loaded. Neither view is on then.
    const CHUD_Status* const status = GetHUDStatus();
    if (status == nullptr)
        return;
    if (status->RearView)
        HUDPostCommand(USER_REARVIEW_CAMERA_MODE_OFF, false);
    if (status->TurretView)
        HUDPostCommand(USER_AUTO_TURRET, false);
}
