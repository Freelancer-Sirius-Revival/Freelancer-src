// The calls of the server that act on objects in space: create, update, damage and destroy,
// launch and land, system switch, comm, cargo, camera and music. IClientImpl.cpp has the others.
//
// Retail: freelancer.exe, Client\space\IClientS.cpp.

#include "Freelancer/IClientImpl.h"
#include "Decomp/BitCast.h"

#include "Core/Player.h"
#include "Space/Effects/CliLauncher.h"
#include "Common/CliArch.h"
#include "Space/Effects/CliTractorEquipFX.h"
#include "Space/Objects/ClientSolarGameobj.h"
#include "Space/Objects/ClientShipGameobj.h"
#include "Space/Objects/Munition.h"
#include "Space/Objects/ClientObjDB.h"
#include "Common/Archetype.h"
#include "Common/Equip.h"
#include "Common/Object.h"
#include "Common/Csys.h"
#include "Common/Loadout.h"
#include "Common/IObjInspectImpl.h"
#include "Server/SpaceObjInfo.h"
#include "Common/CmnMisc.h"
#include "Common/PhySys.h"
#include "Common/PubAI.h"
#include "Common/Reputation.h"
#include "Server/IServerTypes.h"
#include "Common/FixedString.h"
#include "Common/Fuse.h"
#include "Common/Universe.h"
#include "DACOM/DACOM.h"
#include "Core/GameOptions.h"
#include "Space/HUD/HUDComm.h"
#include "Space/HUD/HUD_Waypoint.h"
#include "Space/HUD/WeaponGroups.h"
#include "Common/MiscUtil.h"
#include "Common/Audio/ClientSoundArch.h"
#include "PlayerGroup.h"
#include "NeuroNet/Chat/ChatInit.h"
#include "GameFlow/Thorn/Script.h"
#include "NeuroNet/NNMessaging.h"
#include "NeuroNet/Missions/NNMissionMessage.h"
#include "NeuroNet/NavMap/NNNavMap.h"
#include "NeuroNet/NNPlayerInfo.h"
#include "NeuroNet/Economy/NNDealer.h"
#include "NeuroNet/Missions/NNStoryStar.h"
#include "PlayerBehavior.h"
#include "PlayerSpawn.h"
#include "RPC/IClientArgs.h"
#include "Server/CreateInfo.h"
#include "Space/Cameras/SpaceCamera.h"
#include "SpaceApp.h"
#include "Space/Environment/StarSys.h"
#include "Space/Effects/TradeLaneRingRuntime.h"
#include "X86Math/X86Math.h"
#include "Common/Loot.h"
#include "Common/Projectile.h"
#include "Common/Solar.h"
#include "Common/FLIDMaker.h"

#include <stdint.h>
#include <string.h>
#include <vector>

// Helpers local to this file.
namespace
{

    // Ships and solars.
    bool IsEquippedGameobj(CClientGameobj const* go)
    {
        return go->GetManagerKind() == ClientGameobjKind::SHIP ||
               go->GetManagerKind() == ClientGameobjKind::SOLAR;
    }

    bool IsPlayerGameobj(CClientGameobj const* go)
    {
        return static_cast<IObjRW const*>(go) == GetPlayerObjRW();
    }

    IDirectiveInfo MakeDirectiveInfo(DirectiveInfoKind kind, unsigned type)
    {
        IDirectiveInfo info;
        info.Kind = kind;
        info.Priority = pub::AI::DIR_PRI_NONE;
        info.BehaviorID = type;
        return info;
    }

    // The items of the loadout, then those of the create info.
    void BuildCreateEquipment(CEqObjCreateInfo const* info, EquipDescVector& out)
    {
        if (info->LoadoutID != 0)
        {
            // Without the loadout in the client's data only the items of the create info count.
            Loadout::Map const* const map = Loadout::Get(info->LoadoutID);
            if (map != nullptr)
                out.Append(map->Items);
        }
        out.Append(info->Equipment);
    }
} // namespace

// Retail: 0x0053aaa0
void IClientImpl::PushToClient(unsigned int /*clientID*/, CDAPacket* /*packet*/)
{
}

void IClientImpl::SendServerSetCargo(unsigned int /*clientID*/, const EquipDescVector& /*cargo*/)
{
}

void IClientImpl::SendServerRepairObject(unsigned int /*clientID*/, const ServerRepairObjectInfo& /*info*/)
{
}

void IClientImpl::SendServerSetStoryCue(const unsigned int& /*clientID*/, const unsigned int& /*cueID*/)
{
}

// Retail: 0x0053e180
unsigned int IClientImpl::GetSendQSize(unsigned int /*clientID*/)
{
    return 0;
}

unsigned int IClientImpl::GetSendQBytes(unsigned int /*clientID*/)
{
    return 0;
}

// Retail: 0x0053e190
double IClientImpl::GetLinkSaturation(unsigned int /*clientID*/)
{
    return 0.0;
}

// Retail: 0x0053d4f0
void IClientImpl::SendServerSetGuidedTarget(unsigned int /*clientID*/, unsigned int /*guidedID*/,
                                            unsigned int /*targetID*/, unsigned short /*targetSubObjID*/)
{
}

// Retail: 0x0053e4a0
void IClientImpl::SendServerPlayerListClear(unsigned int /*clientID*/)
{
}

void IClientImpl::DumpPacketStats(const char* /*name*/)
{
}

// Equipment

// Retail: 0x0053c2c0
void IClientImpl::SendCommonFireWeapon(unsigned int /*clientID*/, const FireWeaponInfo& info)
{
    CClientGameobj* const go = ClientObjDB_FindObject(info.ObjectID, ANY_GAMEOBJ_KIND);
    if (go == nullptr)
    {
        return;
    }
    go->FireWeapons(info.Hardpoints.data(), (unsigned)info.Hardpoints.size(),
                &info.TargetPos, 0);
}

// Retail: 0x0053c730
void IClientImpl::SendCommonActivateEquip(unsigned int /*clientID*/, const ActivateEquipInfo& info)
{
    CClientGameobj* const go = ClientObjDB_FindObject(info.ObjectID, ANY_GAMEOBJ_KIND);
    if (go == nullptr)
    {
        return;
    }
    go->ToggleItem(&info.EquipID, info.Activate, 0);
}

// Retail: 0x0053c940
void IClientImpl::SendCommonActivateCruise(unsigned int /*clientID*/, const ActivateCruiseInfo& info)
{
    CClientGameobj* const go = ClientObjDB_FindObject(info.ObjectID, ClientGameobjKind::SHIP);
    if (go == nullptr)
    {
        return;
    }
    go->ToggleCruise(info.Activate, info.DisruptCruise, 0);
}

// Retail: 0x0053c980
void IClientImpl::SendCommonActivateThrusters(unsigned int /*clientID*/, const ActivateThrustersInfo& info)
{
    CClientGameobj* const go = ClientObjDB_FindObject(info.ObjectID, ClientGameobjKind::SHIP);
    if (go == nullptr)
    {
        return;
    }
    go->ToggleThrusters(info.Activate, 0);
}

// Outside single player the subtarget is set first.
// Retail: 0x0053c9b0
void IClientImpl::SendCommonSetTarget(unsigned int /*clientID*/, const SetTargetInfo& info)
{
    CClientGameobj* const go = ClientObjDB_FindObject(info.ObjectID, ANY_GAMEOBJ_KIND);
    if (go == nullptr)
    {
        return;
    }
    if (!SinglePlayer())
    {
        go->SetSubTarget(info.SubObjID, info.TargetObjectID, info.TargetSubObjID);
    }
    CClientGameobj* const targetGo = ClientObjDB_FindObject(info.TargetObjectID, ANY_GAMEOBJ_KIND);
    IObjRW* const target = targetGo;
    if (info.SubObjID == SUBOBJ_ID_NONE)
    {
        go->SetTarget(target, info.TargetSubObjID, 0);
        return;
    }
    go->SetGunTarget(&info.SubObjID, target, info.TargetSubObjID, 0);
}

// Retail: 0x0053c470
void IClientImpl::SendCommonTractorObjects(unsigned int /*clientID*/, const TractorObjectsInfo& info)
{
    CClientGameobj* const go = ClientObjDB_FindObject(info.ObjectID, ANY_GAMEOBJ_KIND);
    if (go == nullptr)
    {
        return;
    }
    std::vector<IObjRW*> targets;
    unsigned int const count = (unsigned int)info.TargetIDs.size();
    for (unsigned int index = 0; index < count; ++index)
    {
        CClientGameobj* const found = ClientObjDB_FindObject(info.TargetIDs[index], ANY_GAMEOBJ_KIND);
        if (found != nullptr)
        {
            targets.push_back(found);
        }
    }
    if (!targets.empty())
    {
        go->TractorAll(&info.TractorEquipID, targets, 0);
    }
}

// Retail: 0x0053c830
void IClientImpl::SendCommonGoTradeLane(unsigned int /*clientID*/, const GoTradelaneInfo& info)
{
    TradeLaneIClientGoTradelane(&info);
}

// Retail: 0x0053c760
void IClientImpl::SendCommonStopTradeLane(unsigned int /*clientID*/, unsigned int shipID,
                                          unsigned int tradelaneRing1, unsigned int /*tradelaneRing2*/)
{
    TradeLaneIClientStopTradelane(shipID, tradelaneRing1);
}

// The player's own list loses the item also when the object is not found.
// Retail: 0x0053c570
void IClientImpl::SendCommonJettisonCargo(unsigned int /*clientID*/, const JettisonCargoInfo& info)
{
    CClientGameobj* const go = ClientObjDB_FindObject(info.ObjectID, ANY_GAMEOBJ_KIND);
    if (go != nullptr)
    {
        go->JettisonCargo(info.ItemID, (int)info.Count, 0);
    }
    if (IsPlayerShipID(info.ObjectID))
    {
        RemovePlayerEquip(info.ItemID, (int)info.Count);
    }
}

// Helpers local to this file.
namespace
{
    // Fills go with a solar of its own. dockWith and dock base are the same base.
    bool MultiplayerCreateSolar(CClientSolarGameobj* go, CSolarCreateInfo const* info,
                                EquipDescVector const& equipment)
    {
        // False without the archetype. The caller then leaves the solar out.
        Archetype::CSolarArchetype* const arch = Archetype::GetSolar(info->ArchetypeNickname);
        if (arch == nullptr)
        {
            g_Fdump(FDUMP_ERROR,
                    "%s(%d) : *** ERROR: The server creates solar 0x%08x with solar archetype "
                    "0x%08x, which this client does not have; the solar is left out\n",
                    __FILE__, __LINE__, info->ObjID, info->ArchetypeNickname);
            return false;
        }
        arch->Load();
        go->Create(arch);
        arch->Release();

        CSolar* const solar = ObjectCast<CSolar>(go->GetObject(), CObject::CLASS_SOLAR);

        CSolar::CreateParms parms;
        parms.SetDefaults();
        parms.VisitValue = 0;
        parms.ParentNicknameID = 0;
        parms.DestSystem = 0;
        parms.DestGateID = 0;
        parms.PrevRing = 0;
        parms.NextRing = 0;
        parms.TradelaneSpaceNameID = 0;
        parms.AtmosphereRange = 0.0f;

        parms.HitPts = (float)info->HitPts;
        parms.ID = info->ObjID;
        parms.ObjDB = GetClientObjDB();
        parms.DockingBaseID = info->DockingBaseID;
        parms.DockWithBaseID = info->DockingBaseID;
        parms.Pos = info->Position;
        parms.OwnerPlayer = 0;

        parms.Orient = QuaternionToMatrix(info->Orientation);

        parms.VibeID = (unsigned)info->VibeGroupID;
        parms.SpaceCostume.PartIDs[COSTUME_HEAD] = info->CostumeHead;
        parms.VoiceID = info->VoiceID;
        parms.SpaceCostume.PartIDs[COSTUME_BODY] = info->CostumeBody;
        parms.SpaceCostume.PartIDs[COSTUME_LEFT_HAND] = info->CostumeLeftHand;
        parms.SpaceCostume.PartIDs[COSTUME_RIGHT_HAND] = info->CostumeRightHand;
        parms.SpaceCostume.AccessoryCount = info->CostumeAccessoryCount;
        if (info->CostumeAccessoryCount > (int)COSTUME_ACCESSORY_CAPACITY)
            parms.SpaceCostume.AccessoryCount = COSTUME_ACCESSORY_CAPACITY;
        for (int index = 0; index < (int)parms.SpaceCostume.AccessoryCount; ++index)
        {
            parms.SpaceCostume.AccessoryIDs[index] = info->CostumeAccessory[index];
        }

        parms.Equipment = equipment;
        parms.ArchGroupDescs = info->CollisionGroups;

        parms.Destructible = info->Destructible;
        parms.Dynamic = 1;
        parms.NicknameSrc.ID = parms.ID;

        solar->Init(parms);
        return true;
    }
} // namespace

// Single player uses the CObject of the server, multiplayer creates its own. A new solar that
// covers the player's ship moves the ship above or below it.
// Retail: 0x0053ac10
void IClientImpl::SendServerCreateSolar(unsigned int /*clientID*/, const CSolarCreateInfo& info)
{
    if (!PhySys::AnyActive())
    {
        return;
    }
    CClientSolarGameobj* const go = new CClientSolarGameobj();
    EquipDescVector equipment;
    BuildCreateEquipment(&info, equipment);

    if (SinglePlayer())
    {
        if (!go->Find(info.ObjID))
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: SolarCreate - CObject %d not found.",
                  __FILE__, __LINE__, info.ObjID);
            delete go;
            return;
        }
    }
    else
    {
        if (!MultiplayerCreateSolar(go, &info, equipment))
        {
            delete go;
            return;
        }
    }

    CObject* const obj = ObjectCast<CObject>(go->GetObject(), CObject::CLASS_SOLAR);
    obj->GetArchetype()->Companion->Load(1);
    Archetype::LoadMountedEquipmentCompanions(&equipment, 1);
    Archetype::HookUpInstanceTreeMaterials(obj->GetIndex());
    go->PostCreateInit();
    go->SetWatchListed((int)GetPlayerConnectionID(), info.MarkedBy);
    ClientObjDB_RegisterGameobj(go, false);
    obj->EnableCollisionsR(true);

    IObjRW* const player = GetPlayerObjRW();
    if (SinglePlayer() || player == nullptr)
    {
        return;
    }

    Vector solarCenter = go->GetPosition();
    float solarRadius = 0.0f;
    go->GetPhysicalRadius(solarRadius, solarCenter);
    Vector playerCenter = player->GetPosition();
    float playerRadius = 0.0f;
    player->GetPhysicalRadius(playerRadius, playerCenter);

    double const dx = (double)solarCenter.x - playerCenter.x;
    double const dy = (double)solarCenter.y - playerCenter.y;
    double const dz = (double)solarCenter.z - playerCenter.z;
    double const reach = (double)playerRadius + solarRadius;
    float const reachStored = (float)reach;
    double const distanceSq = dz * dz + dy * dy + dx * dx;
    if (!(reach * reach > distanceSq))
    {
        return;
    }

    // Below the solar when the ship is not above its centre.
    Vector clear;
    clear.x = solarCenter.x;
    clear.z = solarCenter.z;
    if (solarCenter.y < playerCenter.y)
    {
        clear.y = (float)((double)solarCenter.y + playerRadius + solarRadius);
    }
    else
    {
        clear.y = (float)((double)solarCenter.y - reachStored);
    }

    CObject* const playerShip = ObjectCast<CObject>(const_cast<CObject*>(player->Cobject()), CObject::CLASS_SHIP);
    if (playerShip == nullptr)
    {
        return;
    }
    playerShip->BeamObject(clear, player->GetTransform().rotation, false);
}

// Helpers local to this file.
namespace
{
    // Fills go with a ship of its own.
    bool MultiplayerCreateShip(CClientShipGameobj* go, CShipCreateInfo const* info,
                               EquipDescVector const& equipment)
    {
        // False without the archetype. The caller then leaves the ship out.
        Archetype::CShipArchetype* const arch = Archetype::GetShip(info->ArchetypeNickname);
        if (arch == nullptr)
        {
            g_Fdump(FDUMP_ERROR,
                    "%s(%d) : *** ERROR: The server creates ship 0x%08x with ship archetype 0x%08x, "
                    "which this client does not have; the ship is left out\n",
                    __FILE__, __LINE__, info->ObjID, info->ArchetypeNickname);
            return false;
        }
        arch->Load();
        go->Create(arch);
        arch->Release();

        CShip* const ship = ObjectCast<CShip>(go->GetObject(), CObject::CLASS_SHIP);

        // Value initialisation zeroes the fields without a default.
        CShip::CreateParms parms{};

        parms.HitPts = (float)info->HitPts;
        parms.ID = info->ObjID;
        parms.ObjDB = GetClientObjDB();
        parms.OwnerPlayer = info->OwnerPlayer;
        parms.Pos = info->Position;

        parms.Orient = QuaternionToMatrix(info->Orientation);

        parms.Velocity = info->Velocity;
        parms.AngularVelocity = info->AngularVelocity;
        parms.VibeID = (unsigned)info->VibeGroupID;
        parms.VoiceID = info->VoiceID;
        parms.Rank = info->ReputationRank;
        parms.SpaceCostume.PartIDs[COSTUME_HEAD] = info->CostumeHead;
        parms.SpaceCostume.PartIDs[COSTUME_BODY] = info->CostumeBody;
        parms.SpaceCostume.PartIDs[COSTUME_LEFT_HAND] = info->CostumeLeftHand;
        parms.SpaceCostume.PartIDs[COSTUME_RIGHT_HAND] = info->CostumeRightHand;
        parms.SpaceCostume.AccessoryCount = info->CostumeAccessoryCount;
        if (info->CostumeAccessoryCount > (int)COSTUME_ACCESSORY_CAPACITY)
            parms.SpaceCostume.AccessoryCount = COSTUME_ACCESSORY_CAPACITY;
        for (int index = 0; index < (int)parms.SpaceCostume.AccessoryCount; ++index)
        {
            parms.SpaceCostume.AccessoryIDs[index] = info->CostumeAccessory[index];
        }

        parms.Equipment = equipment;
        parms.ArchGroupDescs = info->CollisionGroups;

        parms.GroupNameID = info->GroupNameID;
        parms.DockingBaseID = info->DockingBaseID;
        parms.UsingTradelane = info->UsingTradelane;

        ship->Init(parms);

        ship->GroupID = info->GroupID;
        PhySys::RCBegin(ship, info->Position, info->Velocity, info->Orientation,
                        info->AngularVelocity);
        return true;
    }
} // namespace

// As CREATESOLAR. Outside single player the pilot name is printed into the reputation.
// Retail: 0x0053b220
void IClientImpl::SendServerCreateShip(unsigned int /*clientID*/, const CShipCreateInfo& info)
{
    if (!PhySys::AnyActive())
    {
        return;
    }
    CClientShipGameobj* const go = new CClientShipGameobj();
    EquipDescVector equipment;
    BuildCreateEquipment(&info, equipment);

    if (SinglePlayer())
    {
        if (!go->Find(info.ObjID))
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: ShipCreate - CObject %d not found.",
                  __FILE__, __LINE__, info.ObjID);
            delete go;
            return;
        }
        if (info.MarkedBy)
        {
            go->SetWatchListed((int)GetPlayerConnectionID(), true);
        }
    }
    else
    {
        if (!MultiplayerCreateShip(go, &info, equipment))
        {
            delete go;
            return;
        }
    }

    CObject* const obj = ObjectCast<CObject>(go->GetObject(), CObject::CLASS_SHIP);
    obj->GetArchetype()->Companion->Load(1);
    Archetype::LoadMountedEquipmentCompanions(&equipment, 1);
    Archetype::HookUpInstanceTreeMaterials(obj->GetIndex());
    go->PostCreateInit();
    go->SetWatchListed((int)GetPlayerConnectionID(), info.MarkedBy);
    ClientObjDB_RegisterGameobj(go, false);

    if (SinglePlayer())
    {
        return;
    }
    FmtStr name;
    FmtStr pilotName;
    wchar_t const* displayName = nullptr;
    Reputation::Vibe::GetName(info.VibeGroupID, name, pilotName, displayName);
    if (pilotName.GetMadLibID() != 0)
    {
        wchar_t printed[24];
        pilotName.Sprintf(printed, (int)_countof(printed));
        Reputation::Vibe::SetName(info.VibeGroupID, name, pilotName, printed);
    }
}

// Helpers local to this file.
namespace
{
    // The point a launcher aims at lies this many times the direction away.
    constexpr float I_CLIENT_FAR_SCALE = 1.0e10f;

    CCliLauncherFX* FindRemoteLauncher(unsigned ownerID, unsigned short subObjID)
    {
        if (ownerID == 0)
        {
            return nullptr;
        }
        if (IsPlayerShipID(ownerID))
        {
            return nullptr;
        }
        CClientGameobj* const owner = ClientObjDB_FindObject(ownerID, ANY_GAMEOBJ_KIND);
        if (owner == nullptr)
        {
            return nullptr;
        }
        CClientEquip* const wrapper = owner->FindEquipFX(subObjID);
        if (wrapper == nullptr || CELauncher::Cast(wrapper->GetEquip()) == nullptr)
        {
            return nullptr;
        }
        return static_cast<CCliLauncherFX*>(wrapper);
    }

    // A mine or a countermeasure. When the object cannot be created, the launcher still fires.
    void CreateDroppedProjectile(CClientProjectileGameobj* go, CObject::Class mask,
                                 Archetype::AClassType archClass,
                                 ServerCreateProjectileInfo const* info)
    {
        if (SinglePlayer())
        {
            if (!go->Find(info->ObjID))
            {
                delete go;
                go = nullptr;
            }
        }
        else
        {
            // Without the archetype, or with one of another class, there is no object.
            Archetype::CEquipmentArchetype* const arch = Archetype::GetEquipment(info->ArchetypeNickname);
            if (arch == nullptr || arch->GetClassType() != archClass)
            {
                delete go;
                go = nullptr;
            }
            else
            {
                arch->Load();
                go->Create(arch);
                arch->Release();
                CProjectile* const shot = ObjectCast<CProjectile>(go->GetObject(), mask);
                CProjectile::CreateParms parms;
                parms.ID = info->ObjID;
                parms.ObjDB = GetClientObjDB();
                parms.OwnerPlayer = info->OwnerPlayer;
                parms.Pos = info->Position;
                parms.Orient = QuaternionToMatrix(info->Orientation);
                parms.Velocity = info->Velocity;
                parms.AngularVelocity = info->AngularVelocity;
                parms.OwnerID = info->OwnerID;
                shot->Init(parms);
                PhySys::RCBegin(static_cast<CSimple*>(shot), info->Position, info->Velocity,
                                info->Orientation, info->AngularVelocity);
            }
        }
        if (go != nullptr)
        {
            CObject* const obj = ObjectCast<CObject>(go->GetObject(), mask);
            obj->GetArchetype()->Companion->Load(1);
            Archetype::HookUpInstanceTreeMaterials(obj->GetIndex());
            go->PostCreateInit();
            ClientObjDB_RegisterGameobj(go, false);
        }

        // The other player's launcher shows its effect.
        CCliLauncherFX* const launcher = FindRemoteLauncher(info->OwnerID, info->SubObjID);
        if (launcher == nullptr)
        {
            return;
        }
        Vector target;
        target.x = (float)((double)info->Velocity.x * I_CLIENT_FAR_SCALE +
                                      info->Position.x);
        target.y = (float)((double)info->Velocity.y * I_CLIENT_FAR_SCALE +
                                      info->Position.y);
        target.z = info->Velocity.z * I_CLIENT_FAR_SCALE + info->Position.z;
        launcher->FireDirect(&target);
    }
} // namespace

// Each item gets its own object. The owner's ship plays a sound for jettisoned cargo.
// Retail: 0x0053b910
void IClientImpl::SendServerCreateLoot(unsigned int /*clientID*/, const ServerCreateLootRequest& info)
{
    if (!PhySys::AnyActive())
    {
        return;
    }
    ServerLootDesc const* desc = info.Items;
    for (unsigned left = info.Count; left != 0; --left, ++desc)
    {
        CClientLootGameobj* const go = new CClientLootGameobj();
        if (SinglePlayer())
        {
            if (!go->Find(desc->LootID))
            {
                g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", __FILE__, __LINE__,
                      "LootCreate - CObject not found.");
                delete go;
                continue;
            }
        }
        else
        {
            // ApplyDamageList and the HUD read the archetype of the contents, so an item without
            // it is left out.
            Archetype::CEquipmentArchetype* const arch = Archetype::GetEquipment(desc->ContainerNickname);
            Archetype::CEquipmentArchetype* const contents = Archetype::GetEquipment(desc->ContentsNickname);
            if (arch == nullptr || contents == nullptr)
            {
                delete go;
                continue;
            }
            arch->Load();
            go->Create(arch);
            arch->Release();
            CLoot* const loot = ObjectCast<CLoot>(go->GetObject(), CObject::CLASS_LOOT);
            CLoot::CreateParms parms;
            parms.ID = desc->LootID;
            parms.ObjDB = GetClientObjDB();
            parms.OwnerPlayer = 0;
            parms.HitPts = desc->HitPts;
            parms.Pos = desc->Position;
            parms.Orient = QuaternionToMatrix(desc->Orientation);
            parms.Velocity = desc->Velocity;
            parms.AngularVelocity = {0.0f, 0.0f, 0.0f};
            parms.OwnerID = info.OwnerID;
            parms.NameID = (int)desc->NameOverride;
            parms.ContentsArch = contents;
            parms.Units = desc->Units;
            parms.ContentsHitPts = desc->ContentsHitPts;
            parms.CanAITractor = true;
            parms.Temporary = desc->Temporary;
            loot->Init(parms);
            Vector noSpin = {0.0f, 0.0f, 0.0f};
            PhySys::RCBegin(loot, desc->Position, desc->Velocity, desc->Orientation, noSpin);
        }

        CObject* const obj = ObjectCast<CObject>(go->GetObject(), CObject::CLASS_LOOT);
        obj->GetArchetype()->Companion->Load(1);
        Archetype::HookUpInstanceTreeMaterials(go->GetIndex());
        go->PostCreateInit();
        go->SetWatchListed((int)GetPlayerConnectionID(), desc->MarkedBy);
        ClientObjDB_RegisterGameobj(go, false);
    }

    if (info.Kind != LOOT_CREATE_JETTISONED)
        return;

    CClientGameobj* const owner = ClientObjDB_FindObject(info.OwnerID, ANY_GAMEOBJ_KIND);
    if (owner != nullptr && owner->GetManagerKind() == ClientGameobjKind::SHIP)
    {
        static_cast<CClientShipGameobj*>(owner)->PlayCargoJettisonSound();
    }
}

// Retail: 0x0053ca40
void IClientImpl::SendServerCreateMine(unsigned int /*clientID*/, const ServerCreateProjectileInfo& info)
{
    if (!PhySys::AnyActive())
    {
        return;
    }
    CreateDroppedProjectile(new CClientMineGameobj(), CObject::CLASS_MINE, Archetype::A_CLASS_MINE,
                            &info);
}

// The other player's launcher shows its effect also when the object cannot be created.
// Retail: 0x0053d080
void IClientImpl::SendServerCreateGuided(const unsigned int& /*clientID*/, const ServerCreateGuidedInfo& info)
{
    if (!PhySys::AnyActive())
    {
        return;
    }
    CClientGuidedGameobj* go = new CClientGuidedGameobj();
    if (SinglePlayer())
    {
        if (!go->Find(info.ObjID))
        {
            delete go;
            go = nullptr;
        }
    }
    else
    {
        // Without the archetype, or with one of another class, there is no object.
        Archetype::CEquipmentArchetype* const arch = Archetype::GetEquipment(info.ArchetypeNickname);
        if (arch == nullptr || arch->GetClassType() != Archetype::A_CLASS_MUNITION)
        {
            delete go;
            go = nullptr;
        }
        else
        {
            arch->Load();
            go->Create(arch);
            arch->Release();
            CGuided* const guided = ObjectCast<CGuided>(go->GetObject(), CObject::CLASS_GUIDED);
            CGuided::CreateParms parms;
            parms.SubTarget = SUBOBJ_ID_NONE;
            parms.OwnerPlayer = info.OwnerPlayer;
            parms.ID = info.ObjID;
            parms.ObjDB = GetClientObjDB();
            parms.Pos = info.Position;
            parms.Orient = QuaternionToMatrix(info.Orientation);
            parms.OwnerID = info.OwnerID;
            CClientGameobj* const targetGo = ClientObjDB_FindObject(info.TargetID, ANY_GAMEOBJ_KIND);
            parms.SubTarget = info.TargetSubObjID;
            parms.Target = static_cast<IObjRW*>(targetGo);
            guided->Init(parms);
            PhySys::RCBegin(guided, info.Position, parms.Velocity, info.Orientation,
                            parms.AngularVelocity);
        }
    }
    if (go != nullptr)
    {
        CObject* const obj = ObjectCast<CObject>(go->GetObject(), CObject::CLASS_GUIDED);
        obj->GetArchetype()->Companion->Load(1);
        Archetype::HookUpInstanceTreeMaterials(go->GetIndex());
        go->PostCreateInit();
        ClientObjDB_RegisterGameobj(go, false);
    }

    // Forward is the negative z axis.
    CCliLauncherFX* const launcher = FindRemoteLauncher(info.OwnerID, info.SubObjID);
    if (launcher == nullptr)
    {
        return;
    }
    Matrix const orient = QuaternionToMatrix(info.Orientation);
    Vector target;
    target.x = -orient.e[0][2] * I_CLIENT_FAR_SCALE + info.Position.x;
    target.y = -orient.e[1][2] * I_CLIENT_FAR_SCALE + info.Position.y;
    target.z = (float)(-(double)orient.e[2][2] * I_CLIENT_FAR_SCALE +
                                  info.Position.z);
    launcher->FireDirect(&target);
}

// Retail: 0x0053cd70
void IClientImpl::SendServerCreateCounter(const unsigned int& /*clientID*/,
                                          const ServerCreateProjectileInfo& info)
{
    if (!PhySys::AnyActive())
    {
        return;
    }
    CreateDroppedProjectile(new CClientCounterMeasureGameobj(), CObject::CLASS_COUNTER_MEASURE,
                            Archetype::A_CLASS_COUNTER_MEASURE, &info);
}

// Object state

// Retail: 0x0053d480
void IClientImpl::SendServerExplodeAsteroidMine(unsigned int /*clientID*/, const MineExplosion& info)
{
    CClientGameobj* const go = ClientObjDB_FindObject(info.MineID, ClientGameobjKind::MED_ASTEROID);
    if (go == nullptr)
    {
        return;
    }
    CObject* const obj = ObjectCast<CObject>(go->GetObject(), CObject::CLASS_OBJECT);
    Vector const& offset = info.Offset;
    Vector pos;
    pos.x = offset.x + obj->GetPosition().x;
    pos.y = obj->GetPosition().y + offset.y;
    pos.z = obj->GetPosition().z + offset.z;
    go->Explode(&pos);
}

// A ship also takes the throttle and the behavior from the server.
// Retail: 0x0053bd40
void IClientImpl::SendCommonUpdateObject(unsigned int /*clientID*/, const CommonUpdateObjectInfo& info)
{
    CClientGameobj* const go = ClientObjDB_FindObject(info.ObjectID, ANY_GAMEOBJ_KIND);
    if (go == nullptr)
    {
        return;
    }
    CSimple* const simple = ObjectCast<CSimple>(go->GetObject(), CObject::CLASS_SIMPLE);
    PhySys::RCSet(simple, info.Position, info.Orientation, info.Timestamp);
    CShip* const ship = ObjectCast<CShip>(go->GetObject(), CObject::CLASS_SHIP);
    if (ship == nullptr)
    {
        return;
    }
    ship->SetThrottle(info.Throttle);
    ship->BehaviorIndex = (int)info.State;
}

// The player's ship starts the death camera. Outside single player an object that vanishes is
// deleted here.
// Retail: 0x0053bc80
void IClientImpl::SendServerDestroyObject(unsigned int /*clientID*/, const ServerDestroyObjectInfo& info)
{
    unsigned int const destroyType = info.DestroyType;
    CClientGameobj* const go = ClientObjDB_FindObject(info.ObjectID, ANY_GAMEOBJ_KIND);
    if (go == nullptr)
    {
        return;
    }
    if (IsPlayerShipID(info.ObjectID))
    {
        if (destroyType == DESTROY_FUSE)
        {
            ReqPlayerHullStatus(0.0f);
        }
        CSpaceApp::ArmDeathCamera();
    }
    else
    {
        go->SetOwnerPlayer(GetPlayerConnectionID());
        CSimple* const simple = ObjectCast<CSimple>(go->GetObject(), CObject::CLASS_SIMPLE);
        simple->Connect(GetClientObjDB());
    }
    go->Destroy((DestroyType)destroyType);
    if (SinglePlayer() || destroyType != DESTROY_VANISH)
    {
        return;
    }
    ClientObjDB_Unregister(go);
    delete go;
}

// Retail: 0x0053d940
void IClientImpl::SendServerActivateObject(unsigned int /*clientID*/, const PayloadServerActivateObject& info)
{
    TradeLaneSPObjActivate(info.ObjectID, info.Activate != 0, info.ActivateParam);
}

// The ship flies through a jump gate or hole first. Without one the system changes at once.
// Retail: 0x0053d500
void IClientImpl::SendServerSystemSwitchOut(unsigned int /*clientID*/, const ServerSystemSwitchOutInfo& info)
{
    CClientShipGameobj* const ship =
        static_cast<CClientShipGameobj*>(ClientObjDB_FindObject(info.ShipID, ClientGameobjKind::SHIP));
    if (ship == nullptr)
    {
        return;
    }

    CClientGameobj* const gate = ClientObjDB_FindObject(info.GateID, ClientGameobjKind::SOLAR);
    // Decomp-only: a server plugin (MovePlayer) names a system instead of a gate. The switch
    // starts at once, and SYSTEM_SWITCH_IN places the ship.
    if (gate == nullptr && IsPlayerGameobj(ship) && Universe::GetSystem(info.GateID) != nullptr)
    {
        unsigned const destSystem = info.GateID;
        SetPendingJumpSystem(&destSystem);
        return;
    }
    if (gate == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", __FILE__, __LINE__,
              "No facilitator found for SystemSwitchOut");
        // Only the gate names the destination, so the switch of the player's ship would never
        // end.
        if (IsPlayerGameobj(ship))
        {
            DACOM_FatalError(__FILE__, __LINE__,
                             "The server switches the player's ship out of the system through "
                             "solar 0x%08x, which this client's system files do not have; the "
                             "game cannot go on",
                             info.GateID);
        }
        return;
    }
    if (gate->GetManagerKind() != ClientGameobjKind::SOLAR)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", __FILE__, __LINE__,
              "SystemSwitchOut, obj is not a Solar?");
    }

    // The behavior of the player's ship hears which ship left through which gate.
    CClientGameobj* const player = static_cast<CClientGameobj*>(GetPlayerObjRW());
    if (player != nullptr)
    {
        CEqObj* const playerEq = ObjectCast<CEqObj>(player->GetObject(), CObject::CLASS_EQ_OBJ);
        IBehaviorManager* const behavior = playerEq->GetBehaviorInterface();
        if (behavior != nullptr)
        {
            unsigned int block[3];
            block[0] = info.GateID;
            block[2] = info.ShipID;
            unsigned gateType = 0;
            gate->GetType(gateType);
            block[1] = gateType;
            BehaviorManagerEvent event;
            event.EventType = BehaviorManagerEvent::EVENT_OBJECT_LEFT_SYSTEM;
            event.Data = block;
            behavior->OnEvent(&event);
        }
    }

    // The AI of other ships is off during the jump.
    if (!IsPlayerGameobj(ship))
    {
        ship->SetOwnerPlayer(GetPlayerConnectionID());
        CEqObj* const shipEq = ObjectCast<CEqObj>(ship->GetObject(), CObject::CLASS_EQ_OBJ);
        shipEq->SetControlExclusion(CONTROL_EXCLUSION_BEHAVIOR);
    }

    unsigned type = 0;
    gate->GetType(type);
    if ((type & OBJ_JUMP_GATE) != 0 || (type & OBJ_JUMP_HOLE) != 0)
    {
        ship->BeginJumpOut(gate);
    }
    else
    {
        ship->RequestSystemSwitch(gate);
    }
}

// Retail: 0x0053d680
void IClientImpl::SendServerSystemSwitchIn(unsigned int /*clientID*/, const PayloadServerSystemSwitchIn& info)
{
    CClientShipGameobj* const ship = static_cast<CClientShipGameobj*>(
        ClientObjDB_FindObject(info.ShipID, ClientGameobjKind::SHIP));
    if (ship == nullptr)
    {
        return;
    }

    Matrix orient = QuaternionToMatrix(info.Orientation);

    // Out of the jump gate or hole, else out of the airlock.
    if ((info.JumpObjTypeBits & OBJ_JUMP_GATE) != 0 || (info.JumpObjTypeBits & OBJ_JUMP_HOLE) != 0)
    {
        ship->BeginJumpIn(&info.Position, &orient);
    }
    else
    {
        ship->AirlockIn(info.Position, orient);
    }
}

// Dropped when the dock is not a solar, or when the player's ship would enter a base that the
// universe does not have.
// Retail: 0x0053d720
void IClientImpl::SendServerLand(unsigned int /*clientID*/, const ServerLandInfo& info)
{
    CClientShipGameobj* const ship = static_cast<CClientShipGameobj*>(
        ClientObjDB_FindObject(info.ShipID, ClientGameobjKind::SHIP));
    if (ship == nullptr)
    {
        return;
    }

    CClientGameobj* const dock = ClientObjDB_FindObject(info.DockID, ANY_GAMEOBJ_KIND);
    if (dock != nullptr && dock->GetManagerKind() != ClientGameobjKind::SOLAR)
    {
        return;
    }
    if (IsPlayerGameobj(ship))
    {
        unsigned const enterBase =
            (dock != nullptr)
                ? ObjectCast<CEqObj>(dock->GetObject(), CObject::CLASS_SOLAR)->GetDockTarget()
                : info.BaseID;
        if (IsSetID(enterBase) && Universe::GetBase(enterBase) == nullptr)
        {
            return;
        }
    }

    // The player enters the base at once. Other ships land under the control of this client.
    if (dock != nullptr)
    {
        if (IsPlayerGameobj(ship))
        {
            CEqObj* const dockEq = ObjectCast<CEqObj>(dock->GetObject(), CObject::CLASS_SOLAR);
            EnterBaseFromDock(&dockEq->GetDockTarget());
        }
        else
        {
            ship->SetOwnerPlayer(GetPlayerConnectionID());
        }
    }

    if (!SinglePlayer())
    {
        CObject* const obj = const_cast<CObject*>(ship->Cobject());
        PhySys::RCEnd(ObjectCast<CSimple>(obj, CObject::CLASS_SIMPLE));
    }

    ship->RequestLand(dock, &info.BaseID);
}

// Without the launch object the player's ship cannot leave the base: the system files of client
// and server differ, and the game ends with a message.
// Retail: 0x0053d7e0
void IClientImpl::SendServerLaunch(unsigned int /*clientID*/, const ServerLaunchInfo& info)
{
    CClientShipGameobj* const ship =
        static_cast<CClientShipGameobj*>(ClientObjDB_FindObject(info.ShipID, ClientGameobjKind::SHIP));
    if (ship == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Launch (): launching object %d not found.",
              __FILE__, __LINE__, info.ShipID);
        return;
    }

    CClientGameobj* launchGo = nullptr;
    if (info.LaunchObjID != 0)
    {
        launchGo = ClientObjDB_FindObject(info.LaunchObjID, ANY_GAMEOBJ_KIND);
        if (launchGo == nullptr && ship->GetID() == GetPlayerCharacterID())
        {
            DACOM_FatalError(__FILE__, __LINE__,
                             "The server launches the player's ship from object 0x%08x, which "
                             "this client's system files do not have; the game cannot go on",
                             info.LaunchObjID);
        }
        if ((launchGo == nullptr || launchGo->GetManagerKind() != ClientGameobjKind::SOLAR) &&
            ship->GetID() == GetPlayerCharacterID())
        {
            return;
        }
    }

    // In single player a launch from a dock keeps the position of the ship.
    if (info.LaunchObjID != 0)
    {
        if (!SinglePlayer())
        {
            Matrix const orient = QuaternionToMatrix(info.Orientation);
            ObjectCast<CObject>(ship->GetObject(), CObject::CLASS_OBJECT)->BeamObject(info.Position, orient, false);
        }
        ship->LaunchFromDock(launchGo,
                             (int)info.LaunchPosIndex);
    }
    else
    {
        Matrix const orient = QuaternionToMatrix(info.Orientation);
        ObjectCast<CObject>(ship->GetObject(), CObject::CLASS_OBJECT)->BeamObject(info.Position, orient, false);
    }

    SetPlayerLaunchAcknowledged(true);
}

// shipID is the character id of the spawn.
// Retail: 0x0053d920
void IClientImpl::SendServerRequestCreateShipResp(unsigned int /*clientID*/, bool success, unsigned int shipID)
{
    SetPlayerCreateShipResponse(success, shipID);
}

// Retail: 0x0053d9d0
void IClientImpl::SendServerRequestSpaceScript(unsigned int /*clientID*/, const ServerRequestSpaceScriptInfo& info)
{
    CClientGameobj* const object = ClientObjDB_FindObject(info.ObjectID, ANY_GAMEOBJ_KIND);
    if (object == nullptr)
    {
        return;
    }

    if (info.CameraMode == REQUEST_SPACE_SCRIPT_CAMERA_KEEP_TRANSFORM)
    {
        CSpaceApp::SetupScriptCamera(object, nullptr, info.Name);
        return;
    }

    // Other modes do nothing.
    if (info.CameraMode != REQUEST_SPACE_SCRIPT_CAMERA_IDENTITY)
    {
        return;
    }
    Transform transform;
    MatrixSetIdentity(transform.rotation);
    BitCopy(transform.translation, info.Position);
    CSpaceApp::SetupScriptCamera(object, &transform, info.Name);
}

// Retail: 0x0053bdd0
void IClientImpl::SendServerDamageObject(unsigned int /*clientID*/, unsigned int objectID, const DamageList& damage)
{
    CClientGameobj* const go = ClientObjDB_FindObject(objectID, ANY_GAMEOBJ_KIND);
    if (go == nullptr)
    {
        return;
    }
    go->ApplyDamageList(damage);
    if (!IsPlayerShipID(objectID))
    {
        return;
    }
    CEqObj* const eq = ObjectCast<CEqObj>(go->GetObject(), CObject::CLASS_EQ_OBJ);
    // Loot can have the id of the player's ship after the ship was removed. The player's records
    // stay as they are then.
    if (eq == nullptr)
    {
        return;
    }
    for (DamageEntry const& entry : damage.Entries)
    {
        unsigned short const id = entry.SubObjID;
        if (SubObjectID::IsEquipID(id))
        {
            if (entry.Fate != DamageEntry::SubObjFate::NONE)
            {
                RemovePlayerEquip(id, REMOVE_WHOLE_STACK);
                continue;
            }
            CEquip* const equip = eq->GetEquipManager().FindByID(id);
            if (equip == nullptr)
            {
                RemovePlayerEquip(id, REMOVE_WHOLE_STACK);
                continue;
            }
            EquipDesc desc;
            if (equip->GetEquipDesc(desc))
            {
                ModifyPlayerEquip(desc.ID, &desc.GetHardpoint(), desc.Count, desc.Health,
                                        desc.Equipped);
            }
        }
        else if (SubObjectID::IsArchGroupID(id))
        {
            ArchGroup* const group = eq->GetArchGroups().FindByID(id);
            if (group != nullptr)
            {
                SetPlayerCollisionGroupHealth(id, group->GetRelativeHealth());
            }
        }
        else if (id == SUBOBJ_ID_ROOT)
        {
            SetPlayerHealthScale(eq->GetRelativeHealth());
        }
    }
}

// Outside single player the loot loses the units here.
// Retail: 0x0053c5d0
void IClientImpl::SendServerItemTractored(unsigned int /*clientID*/, const PayloadServerItemTractored& info)
{
    CClientGameobj* const tractoring = ClientObjDB_FindObject(info.ShipID, ANY_GAMEOBJ_KIND);
    if (tractoring != nullptr)
    {
        // The id can name other equipment.
        CClientEquip* const wrapper = tractoring->FindEquipFX(info.TractorEquipID);
        if (wrapper != nullptr && CETractor::Cast(wrapper->GetEquip()) != nullptr)
            static_cast<CCliTractorEquipFX*>(wrapper)->DropLoot(info.LootID, (int)info.UnitsTaken);
    }
    if (SinglePlayer())
    {
        return;
    }
    CClientGameobj* const lootGo = ClientObjDB_FindObject(info.LootID, ANY_GAMEOBJ_KIND);
    if (lootGo == nullptr)
    {
        return;
    }
    CLoot* const loot = ObjectCast<CLoot>(lootGo->GetObject(), CObject::CLASS_LOOT);
    if (loot == nullptr)
    {
        return;
    }
    loot->RemoveUnits(info.UnitsTaken);
}

// Outside single player the cargo of the object shrinks here. The player's own list always does.
// Retail: 0x0053c660
void IClientImpl::SendServerUseItem(unsigned int /*clientID*/, const PayloadServerUseItem& info)
{
    if (!SinglePlayer())
    {
        CClientGameobj* const go = ClientObjDB_FindObject(info.ObjectID, ANY_GAMEOBJ_KIND);
        if (go != nullptr)
        {
            CEqObj* const eq = ObjectCast<CEqObj>(go->GetObject(), CObject::CLASS_EQ_OBJ);
            CECargo* const cargo =
                (eq != nullptr) ? CECargo::Cast(eq->GetEquipManager().FindByID(info.EquipID)) : nullptr;
            if (cargo != nullptr)
            {
                cargo->RemoveFromStack(info.Count);
            }
        }
    }
    if (!IsPlayerShipID(info.ObjectID))
    {
        return;
    }
    EquipDesc* const desc = GetPlayerEquipDescList().FindEquipmentItem(info.EquipID);
    if (desc == nullptr)
    {
        return;
    }
    int const count = (int)info.Count;
    if (desc->Count > count)
    {
        RemovePlayerEquip(desc->ID, count);
        return;
    }
    RemovePlayerEquip(desc->ID, count);
}

// Comm, reputation and cargo

// Retail: 0x0053bfb0
void IClientImpl::SendServerSendComm(unsigned int clientID, unsigned int senderID, unsigned int receiverID,
                                     unsigned int voiceID, Costume commCostume, unsigned int captionIDs,
                                     const unsigned int* textIDs, int textCount, unsigned int permutationIDs,
                                     float duration, bool receiverIsOwnShip)
{
    ClientSendComm(clientID, senderID, receiverID, voiceID, commCostume, captionIDs, textIDs, textCount,
                   permutationIDs, duration, receiverIsOwnShip);
}

// Retail: 0x0053c2a0
void IClientImpl::SendServerSendNNMessage(unsigned int /*clientID*/, unsigned int messageID)
{
    NNVoiceEnqueue(messageID, false);
}

// Loads the costume early. Other hints do nothing.
// Retail: 0x0053de70
void IClientImpl::SendServerLoadHint(const unsigned int& /*clientID*/, CBaseHint* hint)
{
    // hint is null for a kind the receiver does not know.
    if (hint == nullptr)
        return;
    if (hint->GetKind() == LOAD_HINT_KIND_COSTUME)
    {
        Costume copy;
        copy = static_cast<CCostumeHint*>(hint)->GetCost();
        HUDCommPreloadCostume(&copy);
    }
}

// Retail: 0x0053da90
void IClientImpl::SendServerSetGroupFeelings(unsigned int /*clientID*/, const ServerSetGroupFeelingsInfo& info)
{
    FixedString<16> name;
    name = info.Name;
    Reputation::Set(name, info.Relations, info.RelationCount);
}

// Retail: 0x0053bf80
void IClientImpl::SendServerRequestReturned(const unsigned int& /*clientID*/, unsigned int shipID, int requestType,
                                            int response, int extra)
{
    CClientGameobj* const go =
        ClientObjDB_FindObject(shipID, ClientGameobjKind::SHIP);
    if (go == nullptr)
    {
        return;
    }
    static_cast<CClientShipGameobj*>(go)->RequestReturned((RequestEventType)requestType, response, extra);
}

// Retail: 0x0053deb0
void IClientImpl::SendServerRemoteObjectCargoUpdate(const unsigned int& /*clientID*/, unsigned int objectID,
                                                    const EquipDescVector& cargo, unsigned char /*flag*/)
{
    CClientGameobj* const go = ClientObjDB_FindObject(objectID, ANY_GAMEOBJ_KIND);
    if (go == nullptr)
    {
        return;
    }
    CEqObj* const eq =
        ObjectCast<CEqObj>(const_cast<CObject*>(go->Cobject()), CObject::CLASS_SHIP);
    if (eq == nullptr)
    {
        return;
    }
    EquipDescList const cargoList(cargo);
    eq->SyncCargo(cargoList);
}

// Outside single player the cargo of the object changes here. The player's own list always does;
// a count of 0 removes the item.
// Retail: 0x0053df80
void IClientImpl::SendServerObjectCargoUpdate(const unsigned int& /*clientID*/, unsigned int objectID,
                                              const EquipDesc& item)
{
    EquipDesc const* const desc = &item;
    if (!SinglePlayer())
    {
        CClientGameobj* const go = ClientObjDB_FindObject(objectID, ANY_GAMEOBJ_KIND);
        CEqObj* const eq =
            (go != nullptr) ? ObjectCast<CEqObj>(go->GetObject(), CObject::CLASS_EQ_OBJ) : nullptr;
        if (eq != nullptr)
        {
            CEquip* const equip = eq->GetEquipManager().FindByID(desc->ID);
            if (equip == nullptr)
            {
                eq->AddItem(*desc);
            }
            else
            {
                CECargo* const cargo = CECargo::Cast(equip);
                if (cargo != nullptr)
                {
                    cargo->SetCount((unsigned)desc->Count);
                    cargo->SetHitPoints(desc->Health * cargo->EquipArch()->HitPts);
                }
            }
        }
    }
    if (!IsPlayerShipID(objectID))
    {
        return;
    }
    if (GetPlayerEquipDescList().FindEquipmentItem(desc->ID) == nullptr)
    {
        AddPlayerEquip(desc);
        return;
    }
    if (desc->Count > 0)
    {
        ModifyPlayerEquip(desc->ID, &desc->GetHardpoint(), desc->Count, desc->Health, false);
        return;
    }
    RemovePlayerEquip(desc->ID, REMOVE_WHOLE_STACK);
}

// Only ships and solars have fuses.
// Retail: 0x0053e090
void IClientImpl::SendServerBurnFuse(const unsigned int& /*clientID*/, const ServerBurnFuseInfo& info)
{
    CClientGameobj* const found = ClientObjDB_FindObject(info.ObjectID, ANY_GAMEOBJ_KIND);
    if (found == nullptr || !IsEquippedGameobj(found))
    {
        return;
    }
    CClientEquippedObj* const equipped = static_cast<CClientEquippedObj*>(found);
    IDString fuseID;
    fuseID.ID = info.FuseID;
    if (info.Lit != 0)
    {
        equipped->LightFuse(info.SourceID, &fuseID, info.SubObjID, info.AtT, info.Lifetime);
        return;
    }
    equipped->UnLightFuse(&fuseID, info.SubObjID, info.AtT);
}

// Retail: 0x0053e100
void IClientImpl::SendServerSetCamera(const unsigned int& /*clientID*/, const PayloadServerSetCamera& info)
{
    Transform csys;
    csys.rotation = QuaternionToMatrix(info.Orient);
    csys.translation.x = info.Position.x;
    csys.translation.y = info.Position.y;
    csys.translation.z = info.Position.z;
    CSpaceApp::SetStaticCameraTransform(&csys);
}

// Retail: 0x0053e170
void IClientImpl::SendServerRevertCamera(const unsigned int& /*clientID*/)
{
    CSpaceApp::RequestCameraMode("player");
}

// Shared with the server

// Retail: 0x0053c310
void IClientImpl::SendCommonSetWeaponGroup(unsigned int /*clientID*/, const unsigned char* data, unsigned int size)
{
    g_WeaponGroups.ReadFromServer(reinterpret_cast<char const*>(data), (int)size);
}

// data is a VisitedStateHeader and its VisitedStateEntry records. A block that is too short is
// ignored.
// Retail: 0x0053c330
void IClientImpl::SendCommonSetVisitedState(unsigned int /*clientID*/, unsigned char* data, unsigned int size)
{
    if (size < sizeof(VisitedStateHeader))
    {
        return;
    }
    VisitedStateHeader const* const header = reinterpret_cast<VisitedStateHeader const*>(data);
    int const count = header->Count;
    if ((unsigned int)count > (size - sizeof(VisitedStateHeader)) / sizeof(VisitedStateEntry))
    {
        return;
    }
    VisitedStateEntry const* entry = reinterpret_cast<VisitedStateEntry const*>(header + 1);
    for (int index = 0; index < count; ++index, ++entry)
    {
        SetPlayerVisitFlags(entry->ID, entry->VisitFlags, false);
    }
}

// data is a BestPathHeader and its BestPathPoint records. The last waypoint takes the object id
// that the client stored with its request. A block that is too short is ignored.
// Retail: 0x0053c370
void IClientImpl::SendCommonRequestBestPath(unsigned int /*clientID*/, const unsigned char* data,
                                            unsigned int size)
{
    if (size < sizeof(BestPathHeader))
    {
        return;
    }
    BestPathHeader const* const header = reinterpret_cast<BestPathHeader const*>(data);
    if (header->Count > 0 &&
        (unsigned int)header->Count > (size - sizeof(BestPathHeader)) / sizeof(BestPathPoint))
    {
        return;
    }
    g_NavMapNoBestPath = header->NoPath != 0;
    ResetPlayerWaypoints();
    BestPathPoint const* point = reinterpret_cast<BestPathPoint const*>(data + sizeof(BestPathHeader));
    for (int index = 0; index < header->Count; ++index, ++point)
    {
        if (index == header->Count - 1)
        {
            AddPlayerWaypoint(point->Position, point->SystemID, GetPlayerWaypointTailTag());
        }
        else
        {
            AddPlayerWaypoint(point->Position, point->SystemID, point->ObjectID);
        }
    }
}

// data is a PlayerStatsHeader, the ship kills and the reputations. A block that is too short is
// ignored.
// Retail: 0x0053c3d0
void IClientImpl::SendCommonRequestPlayerStats(unsigned int /*clientID*/, const unsigned char* data,
                                               unsigned int size)
{
    if (size < sizeof(PlayerStatsHeader))
    {
        return;
    }
    PlayerStatsHeader const* const block = reinterpret_cast<PlayerStatsHeader const*>(data);
    unsigned int const killEntries = (unsigned int)block->ShipKillCount;
    unsigned int const repEntries = (unsigned int)block->ReputationCount;
    static_assert(sizeof(PlayerStatsShipKills) == sizeof(Reputation::Relation),
                  "both player-stats tables have the same entry size");
    unsigned int const tableEntries =
        (size - sizeof(PlayerStatsHeader)) / sizeof(PlayerStatsShipKills);
    if (killEntries > tableEntries || repEntries > tableEntries - killEntries)
    {
        return;
    }
    PlayerStatsShipKills const* const shipKills =
        reinterpret_cast<PlayerStatsShipKills const*>(block + 1);
    NNPlayerInfoOnPlayerStats(block, shipKills,
                              reinterpret_cast<Reputation::Relation const*>(shipKills + killEntries));
}

// Retail: 0x0053c3f0
void IClientImpl::SendCommonPopUpDialog(unsigned int /*clientID*/, const FmtStr& title, const FmtStr& text,
                                        unsigned int buttons)
{
    NNMissionMessagePopUp(&title, &text, buttons);
}

// Retail: 0x0053c410
void IClientImpl::SendCommonRequestGroupPositions(unsigned int /*clientID*/, unsigned char* data,
                                                  unsigned int size)
{
    NavMapSetGroupPositions(data, size);
}

// Retail: 0x0053c430
void IClientImpl::SendCommonSetMissionLog(unsigned int /*clientID*/, unsigned char* data, unsigned int size)
{
    StoryStarLoadHistory(data, (int)size);
}

// Retail: 0x0053c450
void IClientImpl::SendCommonSetInterfaceState(unsigned int /*clientID*/, unsigned char* data,
                                              unsigned int size)
{
    if (size < sizeof(unsigned))
    {
        return;
    }
    AssignGameSessionFlags(*reinterpret_cast<unsigned const*>(data));
}

// Retail: 0x0053c460
void IClientImpl::SendCommonRequestRankLevel(unsigned int /*clientID*/, unsigned char* data,
                                             unsigned int size)
{
    if (size < sizeof(int))
    {
        return;
    }
    SetPlayerRankLevel(*reinterpret_cast<int const*>(data));
}

// The idle directive also sets throttle and cruise to 0.
// Retail: 0x0053db60
void IClientImpl::SendServerSetDirective(const unsigned int& /*clientID*/, const PayloadServerSetDirective& info)
{
    IObjRW* const playerObj = GetPlayerObjRW();
    if (playerObj == nullptr)
    {
        return;
    }
    CClientGameobj* const player = static_cast<CClientGameobj*>(playerObj);
    CEqObj* const playerEq = ObjectCast<CEqObj>(player->GetObject(), CObject::CLASS_SHIP);
    IBehaviorManager* const behavior = playerEq->GetBehaviorInterface();

    switch (info.DirectiveKind)
    {
    case DIRECTIVE_KIND_CANCEL:
    {
        pub::AI::CDirectiveCancelOp op;
        behavior->SetCurrentDirective(MakeDirectiveInfo(DIRECTIVE_INFO_CANCEL, (unsigned)BEHAVIOR_NONE), &op);
        break;
    }
    case DIRECTIVE_KIND_DELAY:
    {
        pub::AI::CDirectiveDelayOp op;
        op.DelaySeconds = info.DelaySeconds;
        behavior->SetCurrentDirective(MakeDirectiveInfo(DIRECTIVE_INFO_BEHAVIOR, BEHAVIOR_DELAY), &op);
        break;
    }
    case DIRECTIVE_KIND_DOCK:
    {
        pub::AI::CDirectiveDockOp op;
        op.DockObjectID = info.DockObjectID;
        op.NextRingID = info.DockSecondaryObjectID;
        op.DockPortSet = info.DockApproachCleared;
        op.DockPortIndex = info.DockPortIndex;
        op.TetherObjectID = (int32_t)info.ProxTargetID;
        op.TetherNearRange = info.ProxNearDist;
        op.TetherFarRange = info.ProxFarDist;
        behavior->SetCurrentDirective(MakeDirectiveInfo(DIRECTIVE_INFO_BEHAVIOR, BEHAVIOR_DOCK), &op);
        break;
    }
    case DIRECTIVE_KIND_FOLLOW:
    {
        pub::AI::CDirectiveFollowOp op;
        op.TargetID = info.FollowTargetID;
        op.FollowDistance = info.FollowDistance;
        op.FollowOffsetX = info.FollowOffset.x;
        op.FollowOffsetY = info.FollowOffset.y;
        op.FollowOffsetZ = info.FollowOffset.z;
        op.EngageRange = info.FollowEngageRange;
        behavior->SetCurrentDirective(MakeDirectiveInfo(DIRECTIVE_INFO_BEHAVIOR, BEHAVIOR_FOLLOW), &op);
        break;
    }
    case DIRECTIVE_KIND_GOTO:
    {
        pub::AI::CDirectiveGotoOp op;
        op.GotoKind = info.GotoMode;
        op.Destination = info.GotoDestination;
        op.TargetID = info.GotoTargetID;
        op.SplineP1 = info.SplineP1;
        op.SplineP2 = info.SplineP2;
        op.SplineP0 = info.SplineP0;
        op.SplineP3 = info.SplineP3;
        op.ArrivalRange = info.GotoRange;
        op.MaxSpeed = info.GotoSpeed;
        op.FlyThrough = info.GotoFlyThrough;
        op.GotoCruise = info.GotoCruise;
        op.GotoNoCruise = info.GotoNoCruise;
        op.TetherObjectID = info.ProxTargetID;
        op.TetherNearRange = info.ProxNearDist;
        op.TetherFarRange = info.ProxFarDist;
        op.DisableAvoidance = info.GotoDisableAvoidance;
        behavior->SetCurrentDirective(MakeDirectiveInfo(DIRECTIVE_INFO_BEHAVIOR, BEHAVIOR_GOTO), &op);
        break;
    }
    case DIRECTIVE_KIND_IDLE:
    {
        behavior->SetCurrentDirective(MakeDirectiveInfo(DIRECTIVE_INFO_BEHAVIOR, BEHAVIOR_IDLE), nullptr);
        behavior->UpdateCurrentBehaviorThrottle(0.0f);
        behavior->UpdateCurrentBehaviorCruise(false);
        break;
    }
    default:
        break;
    }
}

// Other updates

// Retail: 0x0053db40
void IClientImpl::SendServerScanNotify(unsigned int /*clientID*/, unsigned int scannerID, unsigned int goodID)
{
    if (GetPlayerObjRW() == nullptr)
    {
        return;
    }
    NNMissionMessageShowScanNotice(scannerID, goodID);
}

// The multiplayer group of a ship.
// Retail: 0x0053e2b0
void IClientImpl::SendServerMiscObjUpdateObjectGroup(unsigned int /*clientID*/, unsigned int objectID,
                                                     unsigned int groupID)
{
    CClientGameobj* const go = ClientObjDB_FindObject(objectID, ANY_GAMEOBJ_KIND);
    if (go == nullptr)
    {
        return;
    }
    CShip* const ship =
        ObjectCast<CShip>(const_cast<CObject*>(go->Cobject()), CObject::CLASS_SHIP);
    if (ship == nullptr)
    {
        return;
    }
    ship->GroupID = groupID;
}

// A group member's answer to a mission offer.
// Retail: 0x0053e370
void IClientImpl::SendServerMiscObjUpdateMission(unsigned int /*clientID*/, unsigned int missionID,
                                                 unsigned int missionSetBy)
{
    SetMissionOfferAnswer(missionID, missionSetBy);
    GFScriptSequence* const sequence = GetMissionOfferSequence();
    if (sequence != nullptr)
        sequence->OnMissionOfferAnswered();
}

// Retail: 0x0053e3a0
void IClientImpl::SendServerMiscObjUpdateMotd(unsigned int /*clientID*/, const std::wstring& motd)
{
    ChatSetServerMotd(motd.c_str());
}

// The id of the local character without an object stands for the player's own reputation.
// Retail: 0x0053e2f0
void IClientImpl::SendServerMiscObjUpdateAffiliation(unsigned int /*clientID*/, unsigned int objectID,
                                                     unsigned int affiliation)
{
    CClientGameobj* const go = ClientObjDB_FindObject(objectID, ANY_GAMEOBJ_KIND);
    if (go != nullptr)
    {
        CEqObj const* const eq = ObjectCast<CEqObj>(go->Cobject(), CObject::CLASS_EQ_OBJ);
        if (eq == nullptr)
        {
            return;
        }
        int const vibe = (int)eq->GetVibe();
        Reputation::Vibe::SetAffiliation(vibe, affiliation, true);
        return;
    }
    if (GetPlayerCharacterID() != objectID)
    {
        return;
    }
    int const playerVibe = GetPlayerRepVibe();
    Reputation::Vibe::SetAffiliation(playerVibe, affiliation, true);
}

// Retail: 0x0053e200
void IClientImpl::SendServerMiscObjUpdateRank(unsigned int clientID, unsigned int playerID, int rank)
{
    ChatSetPlayerRank(playerID, (unsigned)rank);
    if (clientID == playerID)
    {
        int const playerVibe = GetPlayerRepVibe();
        Reputation::Vibe::SetRank(playerVibe, (unsigned)rank);
    }
    if (SinglePlayer())
    {
        StoryStarSetRankUp(rank);
        return;
    }
    // The rank test of the dealers in multiplayer uses this value.
    if (clientID == playerID && g_DealerRankRequirementInMultiplayer)
    {
        SetPlayerRankLevel(rank);
    }
}

// Retail: 0x0053e1e0
void IClientImpl::SendServerMiscObjUpdatePlayerGroup(unsigned int /*clientID*/, unsigned int playerID,
                                                     unsigned int groupID)
{
    ChatSetPlayerGroupID(playerID, groupID);
}

// Retail: 0x0053e250
void IClientImpl::SendServerMiscObjUpdateSystem(unsigned int /*clientID*/, unsigned int playerID,
                                                unsigned int systemID)
{
    ChatSetPlayerSystemID(playerID, systemID);
}

// The members of the player's formation. Single player ignores them.
// Retail: 0x0053e270
void IClientImpl::SendServerMiscObjUpdateFormation(unsigned int /*clientID*/,
                                                   const std::vector<unsigned int>& memberIDs)
{
    if (SinglePlayer())
    {
        return;
    }
    ClearFormationMembers();
    for (unsigned int index = 0; index < memberIDs.size(); ++index)
    {
        AddFormationMember(memberIDs[index]);
    }
}

// A leader that is not a ship or a solar counts as none, because the behavior of the ship reads
// it as a CEqObj.
// Retail: 0x0053e1a0
void IClientImpl::SendServerFormationUpdate(unsigned int /*clientID*/, unsigned int leaderID, const Vector& offset)
{
    IObjRW* const playerObj = GetPlayerObjRW();
    if (playerObj == nullptr)
    {
        return;
    }
    CClientGameobj* leaderGo = ClientObjDB_FindObject(leaderID, ANY_GAMEOBJ_KIND);
    if (leaderGo != nullptr && !IsEquippedGameobj(leaderGo))
    {
        leaderGo = nullptr;
    }
    IObjRW* const leader = leaderGo;
    playerObj->SetFormationLeader(leader);
    playerObj->SetFormationOffset(offset);
}

// With flag the music plays once.
// Retail: 0x0053e3c0
void IClientImpl::SendServerSetMusic(unsigned int /*clientID*/, unsigned int spaceMusic, unsigned int dangerMusic,
                                     unsigned int battleMusic, unsigned int overrideMusic, bool flag, float fade)
{
    StarSysSetMusicOverride(spaceMusic, dangerMusic, battleMusic, overrideMusic, fade, flag);
}

// Retail: 0x0053e3f0
void IClientImpl::SendServerCancelMusic(unsigned int /*clientID*/)
{
    StarSysClearMusicOverride();
}

// Retail: 0x0053e400
void IClientImpl::SendServerPlaySoundEffect(unsigned int /*clientID*/, unsigned int soundID)
{
    IDString sound;
    sound.ID = soundID;
    PlayClientSoundArch(LookupClientSoundArch(&sound), nullptr, nullptr, false);
}
