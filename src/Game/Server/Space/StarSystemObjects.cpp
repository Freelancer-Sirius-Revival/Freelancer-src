// CStarSystem: creating, damaging and destroying objects, explosions, collisions, and the walk
// GetNext.
//
// Retail: Server.dll, Server\space\StarSys.cpp, class StarSystem.

#include "Server/Pub.h"
#include "Common/GoodList.h"
#include "Common/Hierarchy.h"
#include "Common/Loadout.h"
#include "Server/PlayerDB.h"
#include "Common/PhySys.h"
#include "Common/Equip.h"
#include "Common/FLIDMaker.h"
#include "Server/PlayerData.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Server/StarSystem.h"
#include "SrvGameObject.h"
#include "Server/CreateInfo.h"
#include "RPC/IClient.h"
#include "Decomp/BitCast.h"
#include "../ServerInternal.h"
#include <cstring>
#include <cmath>
#include <vector>
#include <list>
#include <new>
#include <algorithm>
#include "Server/Controller.h"
#include "Common/EShield.h"
#include "Common/Loot.h"
#include "Common/Projectile.h"
#include "Common/Ship.h"
#include "Common/Solar.h"
#include "X86Math/X86Math.h"

// Constants local to this file.
namespace
{
    constexpr float MINED_LOOT_MAX_SPEED = 20.0f;
    constexpr float MINED_LOOT_MAX_ANGULAR_SPEED = 3.0f;
} // namespace

// The solar is deleted later, with m_Deferred.
// Retail: 0x06d08940
bool CStarSystem::RemoveSolar(CSrvGameObject* obj)
{
    unsigned int const objID = obj->GetID();
    Server_LookupCacheForget(objID);

    SystemListNode* node = nullptr;
    for (;;)
    {
        node = (node == nullptr) ? m_Solars.m_Head : node->Next;
        if (node == nullptr)
            return false;
        if (node->Data == obj)
            break;
    }

    m_Solars.Remove(node);

    ISpatialPartition* const bucket = GetBucket(OBJ_SOLAR_NO_WAYPOINT_MASK);
    if (bucket != nullptr)
    {
        bucket->Remove(static_cast<IObjRW*>(obj));
    }

    m_Deferred.Append(obj);
    return true;
}

// Retail: 0x06d08a40
void CStarSystem::CreateLoot(unsigned int sourceObjID, LootCreateKind mode, FLootRecord const* records, int count)
{
    std::vector<ServerLootDesc> items((size_t)count);
    for (ServerLootDesc& item : items)
        item.Init();

    ServerCreateLootRequest request = {};
    request.OwnerID = sourceObjID;
    request.Kind = mode;
    request.Items = items.data();
    request.Count = (unsigned char)count;

    std::vector<CSrvGameObject*> spawned;

    if ((unsigned int)count != 0)
    {
        spawned.reserve((size_t)(count >= 0 ? count : 0));

        FLootRecord const* record = records;
        ServerLootDesc* item = items.data();
        for (unsigned int left = (unsigned int)count; left != 0; --left)
        {
            ::CSrvLoot* const obj = new ::CSrvLoot();

            obj->Create(const_cast<Archetype::CEquipmentArchetype*>(record->Arch));

            CLoot* const lootObject = obj->Cloot();

            CLoot::CreateParms parms;
            parms.ID = record->ID;
            parms.ObjDB = this;
            parms.HitPts = record->HitPts;
            parms.Pos = record->Position;
            parms.Orient = record->Orientation;
            parms.Velocity = record->Velocity;
            parms.AngularVelocity = record->AngularVelocity;
            parms.OwnerID = sourceObjID;
            parms.Units = (unsigned int)record->Count;
            parms.NameID = (int)record->NameID;
            parms.ContentsArch = record->ContentsArch;
            parms.Temporary = record->Mission;
            parms.ContentsHitPts = record->ContentsHitPts;
            parms.CanAITractor = record->CanAITractor;

            lootObject->Init(parms);

            if (IsSetID(record->MarkForPlayer))
                obj->MarkForPlayer(record->MarkForPlayer, MARK_OBJ_MARK);

            obj->EnterSystem(this, nullptr);

            m_Loot.Append(obj);

            spawned.push_back(obj);

            pub::Controller::LootSpawnedMessage msg;
            msg.LootID = parms.ID;
            msg.SourceObjID = sourceObjID;
            msg.GoodID = Arch2Good(record->ContentsArch->GetID());
            msg.Count = record->Count;
            Server_ControllerDispatch(0, pub::Controller::Message::LOOT_SPAWNED, &msg);

            ServerLootDescFill(item, lootObject);

            ++item;
            ++record;
        }
    }

    for (CObserver& view : m_Players)
    {
        CSrvGameObject* const* const first = spawned.empty() ? nullptr : &spawned[0];
        CSrvGameObject* const* const last = first + spawned.size();
        view.CreateLootForPlayer(&request, first, last);
    }
}

// Retail: 0x06d08ef0
void CStarSystem::CreateMine(ServerLaunchRecord const& rec)
{
    FLIDMaker* const maker = FLIDMaker::GetInstance();
    if (maker == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", __FILE__, __LINE__,
              "Failed to get instance of global ID maker.\n");
        return;
    }

    ::CSrvMine* const obj = new ::CSrvMine();

    Archetype::CEquipmentArchetype* const arch = const_cast<Archetype::CEquipmentArchetype*>(rec.Arch);
    arch->Load();
    obj->Create(arch);
    arch->Release();

    CMine* const mineObject = obj->Cmine();

    CMine::CreateParms parms;

    parms.ID = maker->AllocateObjectID();
    if (!IsSetID(parms.ID))
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
              __FILE__, __LINE__,
              "Failed to allocate valid ID for new mine.\n");
        delete obj;
        return;
    }

    parms.ObjDB = this;
    parms.Pos = rec.Position;
    parms.Orient = rec.Orientation;
    parms.Velocity = rec.Velocity;

    double lengthSq = (double)rec.Velocity.x * (double)rec.Velocity.x +
                      (double)rec.Velocity.y * (double)rec.Velocity.y;
    lengthSq += (double)rec.Velocity.z * (double)rec.Velocity.z;
    float const speed = (float)std::sqrt(lengthSq);
    parms.AngularVelocity = RandomInsideSphere(speed);
    parms.OwnerID = rec.OwnerID;

    mineObject->Init(parms);
    obj->EnterSystem(this, nullptr);
    obj->Arm();

    m_Mines.Append(obj);

    ServerCreateProjectileInfo info;
    info.ObjID = parms.ID;
    info.ArchetypeNickname = arch->GetID();
    info.OwnerID = rec.OwnerID;
    info.SubObjID = rec.EquipID;
    info.Position = parms.Pos;
    info.Orientation = MatrixToQuaternion(parms.Orient);
    info.Velocity = parms.Velocity;
    info.AngularVelocity = parms.AngularVelocity;
    info.OwnerPlayer = 0;

    for (CObserver& view : m_Players)
        view.CreateMineForPlayer(&info, obj);
}

// For a mine of an asteroid field. The asteroid with this id exists already.
// Retail: 0x06d09c80
SrvAsteroid::CSrvMedMine* CStarSystem::CreateMedMine(unsigned int const& objID)
{
    SrvAsteroid::CSrvMedMine* const obj = new SrvAsteroid::CSrvMedMine();
    m_MedAsteroids.Append(obj);
    obj->Find(objID);
    obj->EnterSystem(this, nullptr);
    return obj;
}

// Diverts missiles at once.
// Retail: 0x06d092c0
void CStarSystem::CreateCounterMeasure(ServerLaunchRecord const& rec)
{
    FLIDMaker* const maker = FLIDMaker::GetInstance();
    if (maker == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
              __FILE__, __LINE__,
              "Failed to get instance of global ID maker.\n");
        return;
    }

    ::CSrvCounterMeasure* const obj = new ::CSrvCounterMeasure();

    Archetype::CEquipmentArchetype* const arch = const_cast<Archetype::CEquipmentArchetype*>(rec.Arch);
    arch->Load();
    obj->Create(arch);
    arch->Release();

    CCounterMeasure* const cmObject = obj->Ccountermeasure();

    CCounterMeasure::CreateParms parms;

    parms.ID = maker->AllocateObjectID();
    if (!IsSetID(parms.ID))
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
              __FILE__, __LINE__,
              "Failed to allocate valid ID for new mine.\n");
        delete obj;
        return;
    }

    parms.ObjDB = this;
    parms.Pos = rec.Position;
    parms.Orient = rec.Orientation;
    parms.Velocity = rec.Velocity;

    double lengthSq = (double)rec.Velocity.x * (double)rec.Velocity.x +
                      (double)rec.Velocity.y * (double)rec.Velocity.y;
    lengthSq += (double)rec.Velocity.z * (double)rec.Velocity.z;
    float const speed = (float)std::sqrt(lengthSq);
    parms.AngularVelocity = RandomInsideSphere(speed);
    parms.OwnerID = rec.OwnerID;

    cmObject->Init(parms);
    obj->EnterSystem(this, nullptr);
    obj->DivertMissiles();

    m_CounterMeasures.Append(obj);

    ServerCreateProjectileInfo info;
    info.ObjID = parms.ID;
    info.ArchetypeNickname = arch->GetID();
    info.OwnerID = rec.OwnerID;
    info.SubObjID = rec.EquipID;
    info.Position = parms.Pos;
    info.Orientation = MatrixToQuaternion(parms.Orient);
    info.Velocity = parms.Velocity;
    info.AngularVelocity = parms.AngularVelocity;
    info.OwnerPlayer = 0;

    for (CObserver& view : m_Players)
        view.CreateCounterForPlayer(&info, obj);
}

// Retail: 0x06d09640
void CStarSystem::CreateGuided(ServerLaunchRecord const& rec)
{
    FLIDMaker* const maker = FLIDMaker::GetInstance();
    if (maker == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
              __FILE__, __LINE__,
              "Failed to get instance of global ID maker.\n");
        return;
    }

    unsigned int const id = maker->AllocateObjectID();
    if (!IsSetID(id))
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
              __FILE__, __LINE__,
              "Failed to allocate valid, dynamic ID for guided object.\n");
        return;
    }

    CSrvGameObject* const target = FindObject(rec.TargetID);

    CSrvGuided* const obj = new CSrvGuided();

    Archetype::CEquipmentArchetype* const arch = const_cast<Archetype::CEquipmentArchetype*>(rec.Arch);
    arch->Load();
    obj->Create(arch);
    arch->Release();

    CGuided* const guidedObject = obj->Cguided();

    CGuided::CreateParms parms;
    parms.ID = id;
    parms.ObjDB = this;
    parms.Pos = rec.Position;
    parms.Orient = rec.Orientation;
    parms.Velocity = rec.Velocity;
    parms.OwnerID = rec.OwnerID;
    parms.Target = static_cast<IObjRW*>(target);
    parms.SubTarget = rec.TargetSubID;

    guidedObject->Init(parms);

    m_GuidedMunitions.Append(obj);

    obj->EnterSystem(this, nullptr);
    obj->Arm();

    std::vector<CSrvGameObject*> spawned;
    spawned.push_back(obj);

    ServerCreateGuidedInfo info;
    info.ObjID = parms.ID;
    info.Position = parms.Pos;
    info.Orientation = MatrixToQuaternion(parms.Orient);
    info.TargetID = rec.TargetID;
    info.TargetSubObjID = rec.TargetSubID;
    info.ArchetypeNickname = arch->GetID();
    info.OwnerPlayer = 0;
    info.OwnerID = rec.OwnerID;
    info.SubObjID = rec.EquipID;

    for (CObserver& view : m_Players)
    {
        CSrvGameObject* const* const first = &spawned[0];
        view.CreateGuidedForPlayer(&info, first, first + spawned.size());
    }

    // The target hears of the missile.
    if (target == nullptr || target->IsDestroyed())
        return;

    CObject* const raw = target->GetCObject();
    if (raw == nullptr || !IsObjectClass(raw, CObject::CLASS_EQ_OBJ))
        return;

    IBehaviorManager* const behavior = static_cast<CEqObj*>(raw)->GetBehaviorInterface();
    if (behavior == nullptr)
        return;

    BehaviorMissileLaunchedEvent missileBlock;
    missileBlock.OwnerID = rec.OwnerID;
    missileBlock.MissileID = id;
    BehaviorManagerEvent missileEvent;
    missileEvent.EventType = BehaviorManagerEvent::EVENT_MISSILE_LAUNCHED;
    missileEvent.Data = &missileBlock;
    behavior->OnEvent(&missileEvent);
}

// The clients are not told: they create their own bullets from FIREWEAPON.
// Retail: 0x06d099e0
void CStarSystem::CreateBullet(ServerBulletRecord const& rec)
{
    CSrvBullet* const obj = new CSrvBullet();

    Archetype::CMunitionArchetype* const arch = const_cast<Archetype::CMunitionArchetype*>(rec.Arch);
    arch->Load();
    obj->Create(arch);
    arch->Release();

    CBeam* const beam = obj->Cbeam();

    CProjectile::CreateParms parms;
    parms.ObjDB = this;
    parms.Pos = rec.Position;
    parms.Orient = rec.Orientation;
    parms.Velocity = rec.Velocity;
    parms.OwnerID = rec.OwnerID;

    beam->Init(parms);
    obj->EnterSystem(this, nullptr);

    m_Beams.Append(obj);
}

// For an asteroid of a field. The asteroid with this id exists already.
// Retail: 0x06d09bb0
SrvAsteroid::CSrvMedAsteroid* CStarSystem::CreateMedAsteroid(unsigned int const& objID)
{
    SrvAsteroid::CSrvMedAsteroid* const obj = new SrvAsteroid::CSrvMedAsteroid();
    m_MedAsteroids.Append(obj);
    obj->Find(objID);
    obj->EnterSystem(this, nullptr);
    return obj;
}

// Helpers local to this file.
namespace
{
    // An unknown loadout is logged and left out.
    void CopyLoadout(EquipDescVector& equipment, unsigned int loadoutID, unsigned int objID)
    {
        if (loadoutID == 0)
            return;
        Loadout::Map const* const map = Loadout::Get(loadoutID);
        if (map == nullptr)
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: Loadout 0x%08x of object 0x%08x does not exist; the "
                  "object is created without it\n",
                  __FILE__, __LINE__, loadoutID, objID);
            return;
        }
        equipment = map->Items;
    }
} // namespace

// Reads an [Object] section. null when the archetype does not exist.
// Retail: 0x06d09d60
CSrvGameObject* CStarSystem::LoadObject(INIReader& reader)
{
    CSolar::CreateParms parms;
    parms.DockingBaseID = 0;
    parms.VibeID = 0;
    parms.SpaceCostume.PartIDs[COSTUME_HEAD] = 0;
    parms.SpaceCostume.PartIDs[COSTUME_BODY] = 0;
    parms.SpaceCostume.PartIDs[COSTUME_LEFT_HAND] = 0;
    parms.SpaceCostume.PartIDs[COSTUME_RIGHT_HAND] = 0;
    for (int index = 0; index < (int)COSTUME_ACCESSORY_CAPACITY; ++index)
        parms.SpaceCostume.AccessoryIDs[index] = 0;
    parms.SpaceCostume.AccessoryCount = 0;
    parms.VoiceID = 0;
    parms.NicknameSrc.ID = 0;
    parms.VisitValue = 0;
    parms.ParentNicknameID = 0;
    parms.Destructible = 0;
    parms.Dynamic = 0;
    parms.DestSystem = 0;
    parms.DestGateID = 0;
    parms.PrevRing = 0;
    parms.NextRing = 0;
    parms.TradelaneSpaceNameID = 0;
    parms.AtmosphereRange = 0.0f;
    parms.DockWithBaseID = 0;

    Archetype::CSolarArchetype* arch;
    CSolar::ReadObj(reader, arch, parms);
    // Init needs it.
    parms.ObjDB = this;

    if (arch == nullptr)
        return nullptr;

    arch->Load();
    ::CSrvSolar* const wrapper = new ::CSrvSolar();
    wrapper->Create(arch);
    wrapper->Csolar()->Init(parms);

    m_Solars.Append(wrapper);

    arch->Release();
    wrapper->EnterSystem(this, nullptr);
    wrapper->CheckFuses();

    return wrapper;
}

// Changes req.
// Retail: 0x06d0a200
::CSrvSolar* CStarSystem::CreateSolar(CSolarCreateInfo& req)
{
    ::CSrvSolar* const wrapper = new ::CSrvSolar();

    Archetype::CSolarArchetype* const arch = Archetype::GetSolar(req.ArchetypeNickname);
    arch->Load();
    wrapper->Create(arch);
    arch->Release();

    CObject* const raw = wrapper->GetCObject();
    CSolar* const cs = ObjectCast<CSolar>(raw, CObject::CLASS_SOLAR);

    CSolar::CreateParms parms;
    parms.ParentNicknameID = 0;
    parms.DestSystem = 0;
    parms.DestGateID = 0;
    parms.PrevRing = 0;
    parms.NextRing = 0;
    parms.TradelaneSpaceNameID = 0;
    parms.AtmosphereRange = 0.0f;

    parms.HitPts = (float)req.HitPts;
    parms.ID = req.ObjID;
    parms.ObjDB = this;
    parms.Pos = req.Position;
    parms.Orient = QuaternionToMatrix(req.Orientation);

    parms.VisitValue = req.VisitValue;
    parms.DockingBaseID = req.DockingBaseID;
    parms.DockWithBaseID = req.DockingBaseID;
    parms.VibeID = (unsigned int)req.VibeGroupID;
    parms.SpaceCostume.PartIDs[COSTUME_HEAD] = req.CostumeHead;
    parms.VoiceID = req.VoiceID;
    parms.SpaceCostume.PartIDs[COSTUME_BODY] = req.CostumeBody;
    parms.SpaceCostume.PartIDs[COSTUME_LEFT_HAND] = req.CostumeLeftHand;
    parms.SpaceCostume.PartIDs[COSTUME_RIGHT_HAND] = req.CostumeRightHand;
    // Too many accessories are cut.
    if (req.CostumeAccessoryCount > (int)COSTUME_ACCESSORY_CAPACITY)
        req.CostumeAccessoryCount = (int)COSTUME_ACCESSORY_CAPACITY;
    parms.SpaceCostume.AccessoryCount = req.CostumeAccessoryCount;
    for (int index = 0; index < (int)parms.SpaceCostume.AccessoryCount; ++index)
        parms.SpaceCostume.AccessoryIDs[index] = req.CostumeAccessory[index];

    CopyLoadout(parms.Equipment, req.LoadoutID, req.ObjID);
    parms.Equipment.Append(req.Equipment);

    parms.ArchGroupDescs = req.CollisionGroups;

    parms.NicknameSrc = req.NicknameSrc;
    parms.Destructible = 1;
    parms.Dynamic = req.Dynamic;
    cs->Init(parms);

    if (IsSetID(req.MarkPlayerID))
        wrapper->MarkForPlayer(req.MarkPlayerID, MARK_OBJ_MARK);

    wrapper->EnterSystem(this, nullptr);
    wrapper->CheckFuses();

    m_Solars.Append(wrapper);

    ISpatialPartition* const bucket = GetBucket(OBJ_SOLAR_NO_WAYPOINT_MASK);
    if (bucket != nullptr)
    {
        CObject* const bucketRaw = wrapper->GetCObject();
        CSolar* const bucketSolar = ObjectCast<CSolar>(bucketRaw, CObject::CLASS_SOLAR);
        float const radius = bucketSolar->GetRadius();
        Vector const& position = wrapper->GetPosition();
        SpatialEntry entry;
        entry.Position = position;
        entry.Radius = radius;
        entry.Object = static_cast<IObjRW*>(wrapper);
        bucket->Add(&entry);
    }

    cs->EnableCollisionsR(true);

    // A multiplayer client does not get the loadout id. Without the list its solar has no guns.
    EquipDescVector equipment;
    cs->GetEquipDescList(equipment);
    req.Equipment = equipment;
    req.LoadoutID = 0;

    for (CObserver& view : m_Players)
    {
        req.MarkedBy = wrapper->IsMarkedBy(view.GetPlayerID());
        req.VibeOtherGroupID = g_Players[view.GetPlayerID()].RepVibe;
        view.CreateSolarForPlayer(&req, wrapper);
    }

    return wrapper;
}

// In single player the ship of the player exists already and is found by its id.
// Retail: 0x06d0a880
::CSrvShip* CStarSystem::CreateShip(CShipCreateRequest const& req)
{
    ::CSrvShip* const wrapper = new ::CSrvShip();

    CShipCreateInfo copy(static_cast<CShipCreateInfo const&>(req));
    // Too many accessories are cut.
    if (copy.CostumeAccessoryCount > (int)COSTUME_ACCESSORY_CAPACITY)
        copy.CostumeAccessoryCount = (int)COSTUME_ACCESSORY_CAPACITY;

    CShip* cs = nullptr;
    if (copy.OwnerPlayer != 0 && SinglePlayer())
    {
        wrapper->Find(req.ObjID);
        CObject* const raw = wrapper->GetCObject();
        cs = ObjectCast<CShip>(raw, CObject::CLASS_SHIP);
    }
    else
    {
        Archetype::CShipArchetype* const arch = Archetype::GetShip(copy.ArchetypeNickname);
        arch->Load();
        wrapper->Create(arch);
        arch->Release();

        CObject* const raw = wrapper->GetCObject();
        cs = ObjectCast<CShip>(raw, CObject::CLASS_SHIP);

        CShip::CreateParms parms;

        parms.HitPts = (float)copy.HitPts;
        parms.OwnerPlayer = copy.OwnerPlayer;
        parms.ID = copy.ObjID;
        parms.Pos = copy.Position;
        parms.ObjDB = this;
        parms.Orient = QuaternionToMatrix(copy.Orientation);
        parms.Velocity = copy.Velocity;
        parms.AngularVelocity = copy.AngularVelocity;
        parms.VibeID = (unsigned int)copy.VibeGroupID;
        parms.UsingTradelane = copy.UsingTradelane;
        parms.SpaceCostume.PartIDs[COSTUME_HEAD] = copy.CostumeHead;
        parms.VoiceID = copy.VoiceID;
        parms.SpaceCostume.PartIDs[COSTUME_RIGHT_HAND] = copy.CostumeRightHand;
        parms.Rank = copy.ReputationRank;
        parms.SpaceCostume.PartIDs[COSTUME_LEFT_HAND] = copy.CostumeLeftHand;
        parms.SpaceCostume.PartIDs[COSTUME_BODY] = copy.CostumeBody;
        parms.SpaceCostume.AccessoryCount = copy.CostumeAccessoryCount;
        for (int index = 0; index < (int)parms.SpaceCostume.AccessoryCount; ++index)
            parms.SpaceCostume.AccessoryIDs[index] = copy.CostumeAccessory[index];

        CopyLoadout(parms.Equipment, copy.LoadoutID, copy.ObjID);
        parms.Equipment.Append(copy.Equipment);

        parms.ArchGroupDescs = copy.CollisionGroups;

        parms.GroupNameID = copy.GroupNameID;
        parms.DockingBaseID = copy.DockingBaseID;
        cs->Init(parms);

        if (copy.OwnerPlayer != 0)
        {
            CPlayerGroup* const group =
                g_Players[copy.OwnerPlayer].Group;
            if (group != nullptr)
            {
                unsigned int const groupID = group->GetID();
                cs->GroupID = groupID;
            }
        }
    }

    ::CSrvShip::EquipState state;
    state.EquipIDs = req.EquipIDs;
    state.Data = req.EquipStateData;

    if (IsSetID(req.MarkPlayerID))
        wrapper->MarkForPlayer(req.MarkPlayerID, MARK_OBJ_MARK);

    wrapper->EnterSystem(this, nullptr);
    wrapper->SetEquipState(state);

    m_Ships.Append(wrapper);

    if (!SinglePlayer() || copy.OwnerPlayer == 0)
        cs->EnableCollisionsR(true);

    // not to the owner
    for (CObserver& view : m_Players)
    {
        if (view.GetPlayerID() == copy.OwnerPlayer)
            continue;
        copy.MarkedBy = wrapper->IsMarkedBy(view.GetPlayerID());
        view.CreateShipForPlayer(&copy, wrapper);
    }

    return wrapper;
}

// Ends the trade of the player when it was his present ship.
// Retail: 0x06d0b160
void CStarSystem::OnObjectDestroyed(CSrvGameObject* obj, DestroyType kind)
{
    unsigned int const sessionID = obj->Csimple()->GetOwnerPlayer();

    if (sessionID != 0)
    {
        unsigned int const objID = obj->GetID();

        PlayerSlot* const slot = PlayerDB_GetPlayer(sessionID);

        if (slot != nullptr && slot->ShipObjectID == objID)
        {
            slot->TerminateTrade();
            slot->CancelTradeRequest(/*bDropPartnerEntry*/true);
            if (kind == DESTROY_FUSE)
                slot->SetRelativeHealth(0.0f, /*bNotify*/false);
            slot->ShipObjectID = 0;
            pub::Controller::SpaceExitMessage payload;
            payload.SystemID = slot->SystemID;
            payload.PlayerID = sessionID;
            Server_ControllerDispatch(0, pub::Controller::Message::SPACE_EXIT, &payload);
        }
    }

    {
        for (CObserver& view : m_Players)
        {
            view.OnObjectDestroyed(obj, kind);
        }
    }
}

// Damages each object in range once, and pushes it once for each part in range. Objects of
// players are not pushed. Players damage each other only with g_AllowPvp.
// Retail: 0x06d0b260
void CStarSystem::Explode(ExplosionDamageEvent const& blast)
{
    CSrvGameObject* const inflictor = FindObject(blast.InflictorID);

    int const MAX_BLAST_PARTS = 60;
    CObject* parts[MAX_BLAST_PARTS];
    int const count = PhySys::FindSphereCollisions(m_SystemInfo->NicknameID, blast.Position,
                                                   blast.ExplosionArch->Radius, parts, MAX_BLAST_PARTS);

    std::vector<CObject*> roots;
    if (count != 0)
        roots.reserve(count < 0 ? 0 : (size_t)count);

    for (int index = 0; index < count; ++index)
    {
        char const* const group = PhySys::GetCollisionGroup(parts[index]);
        if (blast.SkipCollisionGroup != nullptr && group != nullptr &&
            _stricmp(blast.SkipCollisionGroup, group) == 0)
            continue;
        roots.push_back(GetRoot(parts[index]));
    }

    Archetype::Explosion const* const explosion = blast.ExplosionArch;

    if (explosion->HullDamage > 0.0f || explosion->EnergyDamage > 0.0f)
    {
        std::vector<unsigned int> damaged;

        for (CObject* root : roots)
        {
            if (root == nullptr || !IsObjectClass(root, CObject::CLASS_SIMPLE))
                continue;
            unsigned int const id = static_cast<CSimple*>(root)->GetID();
            // the exploding object itself
            if (id == blast.ExplodingObjID)
                continue;
            if (std::find(damaged.begin(), damaged.end(), id) != damaged.end())
                continue;
            damaged.push_back(id);

            CSrvGameObject* const obj = FindObject(id);
            if (obj == nullptr)
                continue;
            if (obj->IsDestroyed())
                continue;
            if (!g_AllowPvp && inflictor != nullptr && inflictor->IsPlayer() &&
                obj->IsPlayer())
                continue;

            DamageList damage;
            damage.SetCause(blast.Cause);
            damage.SetInflictorID(blast.InflictorID);
            if (inflictor != nullptr)
                damage.SetInflictorOwnerPlayer(inflictor->Csimple()->GetOwnerPlayer());

            obj->ExplosionHit(blast, damage);
            obj->ApplyDamageList(damage);
        }
    }

    if (explosion->Impulse == 0.0f)
        return;

    for (CObject* root : roots)
    {
        if (root == nullptr || !IsObjectClass(root, CObject::CLASS_SIMPLE))
            continue;
        CSimple* const simple = static_cast<CSimple*>(root);
        if (simple->GetOwnerPlayer() != 0)
            continue;
        Vector const center = root->GetCenterOfMass();
        Vector dir;
        dir.x = center.x - blast.Position.x;
        dir.y = center.y - blast.Position.y;
        dir.z = center.z - blast.Position.z;

        float const lengthSq = (dir.y * dir.y + dir.z * dir.z) + dir.x * dir.x;
        if (!(lengthSq == 0.0f))
        {
            float const inverse = 1.0f / sqrtf(lengthSq);
            dir.x = dir.x * inverse;
            dir.y = dir.y * inverse;
            dir.z = dir.z * inverse;
        }
        else
        {
            dir = RandomOnUnitSphere();
        }

        float const impulse = blast.ExplosionArch->Impulse;
        dir.x = dir.x * impulse;
        dir.y = dir.y * impulse;
        dir.z = dir.z * impulse;

        if (root->BodyPtr != nullptr)
            PhySys::AddImpulseAtPoint(root, dir, blast.Position);
    }
}

// Also updates the PlayerData of the owner when it is his present ship.
// Retail: 0x06d0b800
void CStarSystem::DamageObject(CSrvGameObject* obj, DamageList* damage)
{
    if (damage->Entries.empty())
        return;

    unsigned int const objID = obj->GetID();

    unsigned int const ownerPlayer = obj->Csimple()->GetOwnerPlayer();

    CObject* const raw = obj->Cobj();
    CEqObj* const eqObj = ObjectCast<CEqObj>(raw, CObject::CLASS_EQ_OBJ);

    bool const mirror =
        g_Players.IsValid(ownerPlayer) &&
        g_Players[ownerPlayer].ShipObjectID == objID &&
        eqObj != nullptr;

    if (mirror)
    {
        PlayerSlot& slot = g_Players[ownerPlayer];
        for (DamageEntry const& entry : damage->Entries)
        {
            if (SubObjectID::IsEquipID(entry.SubObjID))
            {
                if (entry.Fate == DamageEntry::SubObjFate::NONE)
                {
                    EquipDesc desc;
                    CEquip* const equip =
                        eqObj->GetEquipManager().FindByID(entry.SubObjID);
                    if (equip == nullptr)
                        continue;
                    if (!equip->GetEquipDesc(desc))
                        continue;
                    slot.ModifyEquipment(desc.GetID(), desc.GetHardpoint(), desc.GetCount(),
                                          desc.GetStatus(), desc.IsEquipped());
                }
                else
                {
                    slot.RemoveEquipment(entry.SubObjID, REMOVE_WHOLE_STACK,
                                          /*bNotify*/false);
                }
            }
            else if (SubObjectID::IsArchGroupID(entry.SubObjID))
            {
                ArchGroup* const group =
                    eqObj->GetArchGroups().FindByID(entry.SubObjID);
                if (group == nullptr)
                    continue;
                slot.SetCollisionGroupHealth(entry.SubObjID,
                                                (float)group->GetRelativeHealth());
            }
            else if (entry.SubObjID == SUBOBJ_ID_ROOT)
            {
                slot.SetRelativeHealth(eqObj->GetRelativeHealth(),
                                         /*bNotify*/false);
            }
        }
    }

    DamageList reduced;

    // the lost parts of a solar
    bool const isSolar =
        raw != nullptr && IsObjectClass(raw, CObject::CLASS_SOLAR);
    if (isSolar)
    {
        for (DamageEntry const& entry : damage->Entries)
        {
            if (entry.Fate != DamageEntry::SubObjFate::NONE)
                reduced.Entries.push_back(entry);
        }
        reduced.Count = (int)reduced.Entries.size();
    }

    for (CObserver& view : m_Players)
    {
        view.DamageObject(objID, damage, &reduced);
    }
}

// Players damage each other only with g_AllowPvp.
// Retail: 0x06d0d500
void CStarSystem::MunitionCollision(SPMunitionCollisionInfo const& info)
{
    CSrvGameObject* const target = FindObject(info.ObjectID);
    CSrvGameObject* const shooter = FindObject(info.AttackerID);

    if (target == nullptr)
        return;
    if (!g_AllowPvp && shooter != nullptr && shooter->IsPlayer() && target->IsPlayer())
        return;
    if (target->IsDestroyed())
        return;

    Archetype::CEquipmentArchetype* const munitionArch = Archetype::GetEquipment(info.ProjectileArchID);
    // Freelancer 1.1 crashes when the archetype is no munition.
    if (munitionArch == nullptr || munitionArch->GetClassType() != Archetype::A_CLASS_MUNITION)
        return;
    MunitionImpact impact;
    impact.Munition = static_cast<Archetype::CMunitionArchetype const*>(munitionArch);
    impact.SubObjID = info.SubObjID;
    BitCopy(impact.HitPos, info.HitPos);

    DamageList damage;

    unsigned int const objectType = munitionArch->ObjectType;
    if (objectType == OBJ_BULLET)
        damage.SetCause(DamageCause::GUN);
    else
        damage.SetCause((objectType == OBJ_GUIDED) ? DamageCause::GUIDED_HIT : DamageCause::COLLISION);

    damage.SetInflictorID(info.AttackerID);

    if (shooter != nullptr)
        damage.SetInflictorOwnerPlayer(shooter->Csimple()->GetOwnerPlayer());

    target->MunitionHit(impact, damage);
    target->ApplyDamageList(damage);
}

// Destroys the object at once, unless it is invincible.
// Retail: 0x06d0d6e0
void CStarSystem::BadlandsCollision(SPBadLandsObjCollisionInfo const& info)
{
    CSrvGameObject* const obj = FindObject(info.ObjectID);
    if (obj == nullptr)
        return;
    if (obj->IsDestroyed())
        return;
    if (obj->IsInvincible())
        return;
    obj->Destroy(DESTROY_FUSE, info.BadLandsObjID);
}

// Players damage each other only with g_AllowPvp.
// Retail: 0x06d0d730
void CStarSystem::CollisionDamage(CollisionDamageInfo const& rec, CSrvGameObject* target)
{
    CSrvGameObject* const source = FindObject(rec.SourceID);

    if (target == nullptr)
        return;
    if (!g_AllowPvp && source != nullptr && source->IsPlayer() && target->IsPlayer())
        return;
    if (target->IsDestroyed())
        return;

    SubObjDamage hit;
    hit.InflictorID = rec.SourceID;
    hit.SubObjID = rec.TargetSubObjID;
    hit.Damage = rec.Damage;

    DamageList damage;
    damage.Cause = DamageCause::COLLISION;
    damage.InflictorID = rec.SourceID;
    if (source != nullptr)
        damage.InflictorOwner = source->Csimple()->GetOwnerPlayer();

    target->DamageSubObj(hit, damage);
    target->ApplyDamageList(damage);
}

// Finds the object and the part that was hit. A working shield takes the hit for the other parts.
// Retail: 0x06ce3360
void CStarSystem::ResolveCollisionSide(CObject* part, unsigned int partID, CSrvGameObject** outObj,
                                        unsigned short* outSubObjID)
{
    *outSubObjID = SUBOBJ_ID_NONE;

    CSrvGameObject* found = nullptr;
    CObject* const root = GetRoot(part);
    if (root != nullptr)
    {
        unsigned int const classValue = (unsigned int)root->ObjectClass;
        if ((classValue & CObject::CLASS_SIMPLE) == CObject::CLASS_SIMPLE)
        {
            if ((classValue & CObject::CLASS_BEAM) != CObject::CLASS_BEAM)
            {
                found = FindObject(static_cast<CSimple*>(root)->GetID());
            }
            else
            {
                // found by its CObject, not by an id
                SystemListNode* node = nullptr;
                while (m_Beams.Traverse(node, true))
                {
                    CSrvGameObject* const data = node->Data;
                    if (data->Cobject() == part)
                    {
                        found = data;
                        break;
                    }
                }
            }
        }
    }

    *outObj = found;
    if (found == nullptr)
        return;

    CObject* const obj = found->GetCObject();
    if (obj == nullptr || !IsObjectClass(obj, CObject::CLASS_EQ_OBJ))
    {
        *outSubObjID = SUBOBJ_ID_ROOT;
        return;
    }

    long inst = part->PartToInst(partID);
    if (inst == INVALID_INSTANCE_INDEX)
        inst = part->GetIndex();

    CEqObj* const eq = static_cast<CEqObj*>(obj);
    unsigned short const subObjID = eq->InstToSubobjID(inst);
    *outSubObjID = subObjID;

    if (SubObjectID::IsShieldEquipID(subObjID))
        return;

    CEShield* const shield = CEShield::Cast(eq->GetEquipManager().FindFirst(EQUIP_TYPE_SHIELD));
    if (shield == nullptr)
        return;
    if (!shield->IsFunctioning())
        return;
    *outSubObjID = shield->GetID();
}

// Both objects of a collision get OnCollision.
// Retail: 0x06ce34d0
void CStarSystem::ProcessCollisions()
{
    SystemListNode* node = nullptr;
    while (m_Beams.Traverse(node, true))
    {
        CSrvGameObject* const data = node->Data;
        CBeam* const beam = (data != nullptr)
                                ? ObjectCast<CBeam>(data->GetCObject(), CObject::CLASS_BEAM)
                                : nullptr;
        PhySys::GenerateCollisions(beam);
    }

    PhySys::CollisionEvent const* begin = nullptr;
    PhySys::CollisionEvent const* end = nullptr;
    PhySys::GetCollisions(m_SystemInfo->NicknameID, begin, end);

    for (PhySys::CollisionEvent const* event = begin; event != end; ++event)
    {
        // An earlier collision can destroy an object of this one.
        if (event->ObjectA == nullptr || event->ObjectB == nullptr)
            continue;

        CSrvGameObject* objA;
        unsigned short subA;
        ResolveCollisionSide(event->ObjectA, event->PartIDA, &objA, &subA);
        if (objA == nullptr)
            continue;

        CSrvGameObject* objB;
        unsigned short subB;
        ResolveCollisionSide(event->ObjectB, event->PartIDB, &objB, &subB);
        if (objB == nullptr)
            continue;

        CollisionEvent hitA;
        hitA.SubObjID = subA;
        hitA.Other = objB;
        hitA.OtherSubObjID = subB;
        hitA.Point = event->Point;
        hitA.SurfaceNormal = event->SurfaceNormal;
        hitA.RelativeVelocity = event->RelativeVelocity;
        objA->OnCollision(hitA);

        CollisionEvent hitB;
        hitB.SubObjID = subB;
        hitB.Other = objA;
        hitB.OtherSubObjID = subA;
        hitB.Point = event->Point;
        hitB.SurfaceNormal.x = -event->SurfaceNormal.x;
        hitB.SurfaceNormal.y = -event->SurfaceNormal.y;
        hitB.SurfaceNormal.z = -event->SurfaceNormal.z;
        hitB.RelativeVelocity.x = -event->RelativeVelocity.x;
        hitB.RelativeVelocity.y = -event->RelativeVelocity.y;
        hitB.RelativeVelocity.z = -event->RelativeVelocity.z;
        objB->OnCollision(hitB);
    }
}

// The loot appearance of the contents replaces an unknown container.
// Retail: 0x06d0d9b0
void CStarSystem::SpawnMinedLoot(Vector const& pos, unsigned int containerArchID,
                                  unsigned int contentsArchID, int count)
{
    FLootRecord rec;
    rec.MarkForPlayer = 0;
    rec.NameID = 0;
    rec.CanAITractor = true;
    rec.Mission = false;

    rec.ID = FLIDMaker::GetInstance()->AllocateObjectID();

    Archetype::CEquipmentArchetype* const contents = Archetype::GetEquipment(contentsArchID);
    if (contents == nullptr)
        return;
    rec.ContentsArch = contents;
    rec.ContentsHitPts = contents->HitPts;
    rec.Count = count;

    Archetype::CEquipmentArchetype* container = nullptr;
    if (containerArchID != 0)
        container = Archetype::GetEquipment(containerArchID);
    if (container == nullptr)
    {
        container = contents->GetLootAppearance();
        if (container == nullptr)
            return;
    }
    rec.Arch = container;
    rec.HitPts = container->HitPts;

    rec.Position = pos;

    MatrixSetIdentity(rec.Orientation);

    rec.Velocity = RandomInsideSphere(MINED_LOOT_MAX_SPEED);

    rec.AngularVelocity = RandomInsideSphere(MINED_LOOT_MAX_ANGULAR_SPEED);

    CreateLoot(0, LOOT_CREATE_MINED, &rec, 1);
}

// Helpers local to this file.
namespace
{
    // One step of GetNext in one list. null when the walk is in another list. filter: test the
    // type of each object.
    // Retail: 0x06d0dd50
    CSrvGameObject* StarSystem_ObjDBStep(unsigned int mask, CObjectList* list,
                                            void** cursorNode,
                                            void** cursorList, bool filter)
    {
        if (*cursorList != nullptr && *cursorList != list)
            return nullptr;

        SystemListNode* node = static_cast<SystemListNode*>(*cursorNode);
        for (;;)
        {
            node = (node == nullptr) ? list->m_Head : node->Next;
            if (node == nullptr)
                break;
            CSrvGameObject* const data = node->Data;
            if (filter)
            {
                unsigned int bits = 0;
                if (data->GetType(bits) != 0)
                    continue;
                if ((bits & mask) == 0)
                    continue;
            }
            if (data == nullptr)
                break;
            *cursorNode = node;
            *cursorList = list;
            return data;
        }
        *cursorNode = nullptr;
        *cursorList = nullptr;
        return nullptr;
    }
} // namespace

// The lists follow in this order.
// Retail: 0x06d0dde0
IObjRW* __thiscall CStarSystem::GetNext(ObjDBCursor* cursor)
{
    CSrvGameObject* found = nullptr;

    unsigned int const mask = cursor->Mask;
    if ((mask & OBJ_SHIP_MASK) != 0)
    {
        found = StarSystem_ObjDBStep(mask, &m_Ships, &cursor->Node, &cursor->List,
                                     (mask & OBJ_SHIP_MASK) != OBJ_SHIP_MASK);
        if (found != nullptr)
            return found;
    }
    if ((mask & OBJ_SOLAR_NO_WAYPOINT_MASK) != 0)
    {
        found = StarSystem_ObjDBStep(mask, &m_Solars, &cursor->Node, &cursor->List,
                                     (mask & OBJ_SOLAR_NO_WAYPOINT_MASK) != OBJ_SOLAR_NO_WAYPOINT_MASK);
        if (found != nullptr)
            return found;
    }
    if ((mask & OBJ_LOOT) != 0)
    {
        found = StarSystem_ObjDBStep(mask, &m_Loot, &cursor->Node, &cursor->List, false);
        if (found != nullptr)
            return found;
    }
    if ((mask & OBJ_GUIDED) != 0)
    {
        found = StarSystem_ObjDBStep(mask, &m_GuidedMunitions, &cursor->Node, &cursor->List, false);
        if (found != nullptr)
            return found;
    }
    if ((mask & OBJ_BULLET) != 0)
    {
        found = StarSystem_ObjDBStep(mask, &m_Beams, &cursor->Node, &cursor->List, false);
        if (found != nullptr)
            return found;
    }
    if ((mask & OBJ_MINE) != 0)
    {
        found = StarSystem_ObjDBStep(mask, &m_Mines, &cursor->Node, &cursor->List, false);
        if (found != nullptr)
            return found;
    }
    if ((mask & OBJ_COUNTERMEASURE) != 0)
    {
        found = StarSystem_ObjDBStep(mask, &m_CounterMeasures, &cursor->Node, &cursor->List, false);
        if (found != nullptr)
            return found;
    }
    if ((mask & OBJ_ASTEROID) != 0)
        found = StarSystem_ObjDBStep(mask, &m_MedAsteroids, &cursor->Node, &cursor->List, false);
    return found;
}
