// pub::SpaceObj: the functions for objects in space.
//
// Retail: Server.dll, Server\space\pubSpace.cpp.

#include "Server/Pub.h"
#include "Common/Hierarchy.h"
#include "Common/DirectiveOps.h"
#include "Common/FLIDMaker.h"
#include "Common/GoodList.h"
#include "Common/Loadout.h"
#include "Common/Universe.h"
#include "Common/Archetype.h"
#include "Common/Reputation.h"
#include "Common/IObjInspectImpl.h"
#include "Common/IObjDB.h"
#include "Common/Csys.h"
#include "Common/Object.h"
#include "Server/PlayerData.h"
#include "Server/Exports.h"
#include "Server/SpaceObjInfo.h"
#include "Common/PhySys.h"
#include "SrvGameObject.h"
#include "Server/StarSystem.h"
#include "Common/CmnMisc.h"
#include "X86Math/X86Math.h"
#include "Server/CreateInfo.h"
#include "RPC/IClient.h"
#include "RPC/IClientArgs.h"
#include "Common/AsteroidSystem.h"
#include "../ServerInternal.h"
#include "../ServerPluginEvents.h"
#include "Common/Loot.h"
#include "Common/Solar.h"
#include "Common/DecompExtended.h"
#include <windows.h>
#include <cmath>
#include <cstring>
#include <vector>
#include <cstdlib>
#include "Decomp/BitCast.h"

namespace GlobalReputation = ::Reputation;

// Constants and variables local to this file.
namespace
{
    unsigned int const MAX_SCAN_OBJECTS = 1024;
    constexpr float UNLIMITED_SCAN_RADIUS = -1.0f;
    constexpr int POSITION_ATTEMPTS_PER_RADIUS = 10;
    constexpr float MIN_SEARCH_RADIUS = 1.0f;
    constexpr int SPACE_SCRIPTS_DISABLED = -4;
    constexpr int INSTANT_DOCK_RESULT = -2; // also when the docking succeeds

    // [Missions] play_space_scripts of decomp_extended.ini
    bool s_PlaySpaceScripts = true;

    const DecompExtended::Key PUB_SPACE_KEYS[] = {
        DecompExtended::Bool("Missions", "play_space_scripts", &s_PlaySpaceScripts, true,
                           DecompExtended::SIDE_SERVER,
                           "Play mission cutscenes in space, including camera "
                           "movements, effects and audio. Disabling them "
                           "leaves related mission actions active, such "
                           "as temporary invulnerability and NPC silence."),
    };

    DecompExtended::Registration s_PubSpaceKeysRegistration(PUB_SPACE_KEYS);
} // namespace

namespace pub
{
namespace SpaceObj
{

// -1 when the ship archetype does not exist or there is no id. An unknown loadout is left out.
// Retail: 0x06cf7c90
SERVER_API int __cdecl Create(unsigned int& outID, const SpaceObj::ShipInfo& info)
{
    FLIDMaker* const idMaker = FLIDMaker::GetInstance();
    if (idMaker == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
              __FILE__, __LINE__,
              "Failed to grab instance of global ID maker.\n");
        return -1;
    }
    int result = -1;
    CStarSystem* const system = SysDB_LookupSystem(info.SystemID);
    if (system == nullptr) return result;

    CShipCreateRequest request;
    request.EquipStateData = nullptr;
    request.CostumeBody = info.CostumeBody;
    request.CostumeHead = info.CostumeHead;
    request.CostumeRightHand = info.CostumeRightHand;
    request.CostumeLeftHand = info.CostumeLeftHand;
    // Too many accessories are cut.
    request.CostumeAccessoryCount = info.CostumeAccessoryCount;
    if (request.CostumeAccessoryCount > (int)COSTUME_ACCESSORY_CAPACITY)
        request.CostumeAccessoryCount = (int)COSTUME_ACCESSORY_CAPACITY;
    for (int index = 0; index < request.CostumeAccessoryCount; ++index)
        request.CostumeAccessory[index] = info.CostumeAccessory[index];
    request.ReputationRank = info.ReputationRank;
    request.VoiceID = info.VoiceID;
    request.VibeGroupID = info.VibeGroupID;
    request.GroupNameID = info.GroupNameID;
    request.ArchetypeNickname = info.ShipArchID;
    request.Position = info.Position;
    request.Orientation = MatrixToQuaternion(info.Orientation);
    request.Velocity = info.Velocity;
    request.AngularVelocity = info.AngularVelocity;
    request.DockingBaseID = info.DockingBaseID;
    request.LoadoutID = info.LoadoutID;
    request.HitPts = info.HitPts;
    request.MarkPlayerID = info.MarkPlayerID;
    Archetype::CShipArchetype* const shipArch = Archetype::GetShip(info.ShipArchID);
    if (shipArch == nullptr)
    {
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: Ship archetype 0x%08x does not exist; the ship is not created\n",
              __FILE__, __LINE__, info.ShipArchID);
        return result;
    }
    shipArch->GetUndamagedCollisionGroupList(request.CollisionGroups);

    SubObjectID::EquipIDMaker equipIDs;
    if (info.LoadoutID != 0)
    {
        Loadout::Map const* const loadoutMap = Loadout::Get(info.LoadoutID);
        if (loadoutMap == nullptr)
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: Loadout 0x%08x of a ship of archetype 0x%08x does not "
                  "exist; the ship is created without it\n",
                  __FILE__, __LINE__, info.LoadoutID,
                  info.ShipArchID);
            request.LoadoutID = 0;
        }
        else
        {
            equipIDs = loadoutMap->IDMaker;
        }
    }
    SpaceObj_BuildTransportLoadout(shipArch, &equipIDs, &info.Cargo, &request.Equipment);
    request.EquipIDs = equipIDs;

    if (!Server_ControllerExists(info.ControllerID))
    {
        result = PUB_RESULT_INVALID_ARGUMENT;
    }
    else
    {
        request.ObjID = idMaker->AllocateObjectID();
        system->CreateShip(request);
        unsigned int const id = request.ObjID;
        if (IsSetID(id))
        {
            outID = id;
            result = 0;
        }
    }
    return result;
}

// The id is CreateID of the nickname. -1 when the archetype does not exist or the solar cannot be
// created.
// Retail: 0x06cf80d0
SERVER_API int __cdecl CreateSolar(unsigned int& outID, const SpaceObj::SolarInfo& solarInfo)
{
    CStarSystem* const system = SysDB_LookupSystem(solarInfo.SystemID);
    if (system == nullptr) return PUB_RESULT_INVALID_ARGUMENT;

    CSolarCreateInfo request;
    int result;
    if (solarInfo.Nickname[0] == '\0')
    {
        result = PUB_RESULT_INVALID_ARGUMENT;
    }
    else
    {
        unsigned int const id = CreateID(solarInfo.Nickname);
        outID = id;
        request.NicknameSrc.ID = id;
        request.ObjID = id;
        request.HitPts = solarInfo.HitPts;
        request.DockingBaseID = solarInfo.DockingBaseID;
        request.ArchetypeNickname = solarInfo.SolarArchID;
        request.CostumeBody = solarInfo.CostumeBody;
        request.CostumeHead = solarInfo.CostumeHead;
        request.CostumeRightHand = solarInfo.CostumeRightHand;
        request.CostumeLeftHand = solarInfo.CostumeLeftHand;
        // Too many accessories are cut.
        request.CostumeAccessoryCount = solarInfo.CostumeAccessoryCount;
        if (request.CostumeAccessoryCount > (int)COSTUME_ACCESSORY_CAPACITY)
            request.CostumeAccessoryCount = (int)COSTUME_ACCESSORY_CAPACITY;
        for (int index = 0; index < request.CostumeAccessoryCount; ++index)
            request.CostumeAccessory[index] = solarInfo.CostumeAccessory[index];
        request.VoiceID = solarInfo.VoiceID;
        request.VibeGroupID = solarInfo.VibeGroupID;
        request.Position = solarInfo.Position;
        request.Orientation = MatrixToQuaternion(solarInfo.Orientation);
        request.LoadoutID = solarInfo.LoadoutID;
        Archetype::CSolarArchetype* const solarArch = Archetype::GetSolar(solarInfo.SolarArchID);
        if (solarArch == nullptr)
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: Solar %s names archetype 0x%08x, which does not exist; "
                  "the solar is not created\n",
                  __FILE__, __LINE__, solarInfo.Nickname, solarInfo.SolarArchID);
            return -1;
        }
        solarArch->GetUndamagedCollisionGroupList(request.CollisionGroups);
        request.MarkPlayerID = solarInfo.MarkPlayerID;
        request.VisitValue = solarInfo.VisitValue;
        request.Dynamic = true;
        request.Destructible = true;
        ::CSrvSolar* const created = system->CreateSolar(request);
        result = (created != nullptr) ? 0 : -1;
    }
    return result;
}

// -1 when the contents are no equipment.
// Retail: 0x06cf84a0
SERVER_API int __cdecl CreateLoot(unsigned int& outID, const SpaceObj::LootInfo& lootInfo)
{
    CStarSystem* const sys = SysDB_LookupSystem(lootInfo.SystemID);
    if (sys == nullptr) return PUB_RESULT_INVALID_ARGUMENT;

    Archetype::CEquipmentArchetype* const contents = Archetype::GetEquipment(lootInfo.EquipArchID);
    if (contents == nullptr)
    {
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: Loot contents 0x%08x are no equipment; the loot is not created\n",
              __FILE__, __LINE__, lootInfo.EquipArchID);
        return -1;
    }

    FLootRecord record = {};

    unsigned int const lootID = FLIDMaker::GetInstance()->AllocateObjectID();
    outID = lootID;
    record.ID = lootID;

    record.ContentsArch = contents;
    record.ContentsHitPts = contents->HitPts;
    record.Count = (int)lootInfo.Units;

    Archetype::CEquipmentArchetype* const appearance = contents->GetLootAppearance();
    record.Arch = appearance;
    record.HitPts = (float)((double)appearance->HitPts *
                                       (double)lootInfo.HitPtsScale);

    record.NameID = lootInfo.NameID;
    record.Velocity = lootInfo.Velocity;
    record.Position = lootInfo.Position;
    record.Orientation = lootInfo.Orientation;
    record.AngularVelocity = lootInfo.AngularVelocity;
    record.CanAITractor = lootInfo.CanAITractor;
    record.Mission = lootInfo.Mission;
    record.MarkForPlayer = lootInfo.MarkForPlayer;

    sys->CreateLoot(lootInfo.OwnerObjID, LOOT_CREATE_SCRIPTED, &record, 1);
    return 0;
}

// Also destroys an object between two systems, but returns PUB_RESULT_NOT_FOUND for it.
// Retail: 0x06cf85f0
SERVER_API int __cdecl Destroy(unsigned int objID, DestroyType destroyType)
{
    if (!IsSetID(objID)) return PUB_RESULT_INVALID_ARGUMENT;
    int result = PUB_RESULT_NOT_FOUND;
    CSrvGameObject* obj = nullptr;
    CStarSystem* system = nullptr;
    if (!Server_FindLiveObject(objID, obj, system))
        return result;

    if (system != nullptr)
    {
        obj->Destroy(destroyType, 0);
        result = 0;
    }
    else
    {
        Server_DestroyInTransit(obj);
    }

    return result;
}

// maxHPLoss is the part of the hull that the object can lose. invincible = false sets it back to
// 1.
// Retail: 0x06cf8700
SERVER_API int __cdecl SetInvincible(unsigned int objID, bool invincible, bool playerCanDamage, float maxHPLoss)
{
    if (objID == 0) return PUB_RESULT_INVALID_ARGUMENT;
    CSrvGameObject* obj = nullptr;
    CStarSystem* system = nullptr;
    if (!Server_FindLiveObject(objID, obj, system)) return PUB_RESULT_NOT_FOUND;
    if (system == nullptr) return PUB_RESULT_NOT_FOUND;

    Invincibility cmd;
    cmd.Type = INVINCIBILITY_SCRIPT;
    if (invincible)
    {
        cmd.Protect = true;
        cmd.FromPlayers = !playerCanDamage;
        cmd.MaxHPLoss = maxHPLoss;
    }
    else
    {
        cmd.Protect = false;
        cmd.FromPlayers = false;
        cmd.MaxHPLoss = 1.0f;
    }
    obj->SetInvincible(cmd);
    return 0;
}

// Like SetInvincible, but maxHPLoss counts even without invincible.
// Retail: 0x06cf87f0
SERVER_API int __cdecl SetInvincible2(unsigned int objID, bool invincible, bool fromPlayers, float maxHPLoss)
{
    if (objID == 0) return PUB_RESULT_INVALID_ARGUMENT;
    CSrvGameObject* obj = nullptr;
    CStarSystem* system = nullptr;
    if (!Server_FindLiveObject(objID, obj, system)) return PUB_RESULT_NOT_FOUND;
    if (system == nullptr) return PUB_RESULT_NOT_FOUND;

    Invincibility cmd;
    cmd.Type = INVINCIBILITY_SCRIPT;
    cmd.Protect = invincible;
    cmd.FromPlayers = fromPlayers;
    cmd.MaxHPLoss = maxHPLoss;
    obj->SetInvincible(cmd);
    return 0;
}

// 0 for an object that exists and is not destroyed.
// Retail: 0x06cf8870
SERVER_API int __cdecl ExistsAndAlive(unsigned int objID)
{
    if (!IsSetID(objID)) return PUB_RESULT_NOT_FOUND;
    CSrvGameObject* obj = Server_LookupLiveObject(objID);
    if (!obj) return PUB_RESULT_NOT_FOUND;
    return 0;
}

// Retail: 0x06cf88a0
SERVER_API int __cdecl GetInvincible(unsigned int objID, bool& outFromPlayers, bool& outProtect,
                                     float& outMaxHPLoss)
{
    if (objID == 0) return PUB_RESULT_INVALID_ARGUMENT;
    CSrvGameObject* obj = nullptr;
    CStarSystem* system = nullptr;
    if (!Server_FindLiveObject(objID, obj, system)) return PUB_RESULT_NOT_FOUND;
    if (system == nullptr) return PUB_RESULT_NOT_FOUND;
    outFromPlayers = obj->IsInvincibleToPlayers();
    outProtect = obj->IsInvincible();
    outMaxHPLoss = obj->GetMaxHPLoss();
    return 0;
}

// -1 for an object without equipment.
// Retail: 0x06cf8930
SERVER_API int __cdecl DrainShields(unsigned int objID)
{
    if (!IsSetID(objID)) return PUB_RESULT_INVALID_ARGUMENT;
    CSrvGameObject* const obj = Server_LookupLiveObject(objID);
    if (obj == nullptr) return PUB_RESULT_NOT_FOUND;
    CObject* const cobj = obj->GetCObject();
    if (cobj == nullptr || !IsObjectClass(cobj, CObject::CLASS_EQ_OBJ)) return -1;
    DamageList damage;
    damage.Cause = DamageCause::DRAIN_SHIELDS;
    static_cast< ::CSrvEqObj*>(obj)->DrainShields(damage);
    obj->ApplyDamageList(damage);
    return 0;
}

// Retail: 0x06cf8a80
SERVER_API int __cdecl GetLocation(unsigned int objID, Vector& outPos, Matrix& outOrient)
{
    outPos = {0.0f, 0.0f, 0.0f};
    if (!IsSetID(objID)) return PUB_RESULT_INVALID_ARGUMENT;
    CSrvGameObject* obj = Server_LookupLiveObject(objID);
    if (!obj) return PUB_RESULT_NOT_FOUND;
    outPos = obj->GetPosition();
    outOrient = obj->GetTransform().rotation;
    return 0;
}

// Retail: 0x06cf8b20
SERVER_API int __cdecl GetMotion(unsigned int objID, Vector& outLinear, Vector& outAngular)
{

    outLinear = {0.0f, 0.0f, 0.0f};
    outAngular = {0.0f, 0.0f, 0.0f};
    if (!IsSetID(objID)) return PUB_RESULT_INVALID_ARGUMENT;
    CSrvGameObject* obj = Server_LookupLiveObject(objID);
    if (!obj) return PUB_RESULT_NOT_FOUND;
    outLinear = obj->GetVelocity();
    outAngular = obj->GetAngularVelocity();
    return 0;
}

// Not written on a failure: the callers rely on the value they have set before.
// Retail: 0x06cf8ba0
SERVER_API int __cdecl GetRep(unsigned int objID, int& outRep)
{
    if (!IsSetID(objID)) return PUB_RESULT_INVALID_ARGUMENT;
    CSrvGameObject* const obj = Server_LookupLiveObject(objID);
    if (obj == nullptr) return PUB_RESULT_NOT_FOUND;
    CObject* const raw = obj->GetCObject();
    if (raw == nullptr || !IsObjectClass(raw, CObject::CLASS_EQ_OBJ))
        return -1;
    outRep = (int)static_cast<CEqObj*>(raw)->GetVibe();
    return 0;
}

// Tests the vibe and returns it.
// Retail: 0x06cf8c00
SERVER_API int __cdecl GetSolarRep(unsigned int vibeID, int& outRep)
{
    bool valid = GlobalReputation::Vibe::Verify(vibeID);
    if (valid)
    {
        outRep = (int)vibeID;
        return 0;
    }
    return PUB_RESULT_NOT_FOUND;
}

// -1 for an object without equipment.
// Retail: 0x06cf8c30
SERVER_API int __cdecl GetSolarArchetypeID(unsigned int objID, unsigned int& outArchID)
{
    outArchID = 0;
    if (!IsSetID(objID)) return PUB_RESULT_INVALID_ARGUMENT;
    CSrvGameObject* const obj = Server_LookupLiveObject(objID);
    if (obj == nullptr) return PUB_RESULT_NOT_FOUND;
    CObject* const raw = obj->GetCObject();
    if (raw == nullptr || !IsObjectClass(raw, CObject::CLASS_EQ_OBJ))
        return -1;
    outArchID = raw->GetArchetype()->GetID();
    return 0;
}

// -1 when outName is too short.
// Retail: 0x06cf8ca0
SERVER_API int __cdecl GetSolarArchetypeNickname(char* outName, int maxLen, unsigned int archID)
{
    if (!outName || maxLen <= 0) return PUB_RESULT_INVALID_ARGUMENT;
    Archetype::CSolarArchetype* solar = Archetype::GetSolar(archID);
    if (!solar) return PUB_RESULT_NOT_FOUND;
    const char* nick = solar->Nickname.GetString();
    if (!nick) return PUB_RESULT_NOT_FOUND;
    int len = 0;
    while (nick[len] != '\0') len++;
    if (len < maxLen)
    {
        for (int i = 0; i <= len; i++) outName[i] = nick[i];
        return 0;
    }
    return -1;
}

// -1 for an object that is no solar.
// Retail: 0x06cf8d00
SERVER_API int __cdecl GetSolarParent(const unsigned int& objIDRef, unsigned int& outParentID)
{
    outParentID = 0;
    if (objIDRef == 0) return PUB_RESULT_INVALID_ARGUMENT;
    CSrvGameObject* const obj = Server_LookupLiveObject(objIDRef);
    if (obj == nullptr) return PUB_RESULT_NOT_FOUND;
    CObject const* const raw = obj->Cobject();
    if (raw == nullptr || !IsObjectClass(raw, CObject::CLASS_SOLAR))
        return -1;
    CSolar const* const cs = static_cast<CSolar const*>(raw);
    IDString const& parent = cs->GetParentNickname();
    if (parent.IsEmpty()) return -3;
    CSrvGameObject* const parentObj = Server_LookupLiveObject(parent.ID);
    if (parentObj == nullptr) return -3;
    outParentID = parentObj->GetID();
    return 0;
}

// 0 on a failure.
// Retail: 0x06cf8da0
SERVER_API int __cdecl GetType(unsigned int objID, unsigned int& outType)
{
    outType = 0;
    if (!IsSetID(objID)) return PUB_RESULT_INVALID_ARGUMENT;
    CSrvGameObject* obj = Server_LookupLiveObject(objID);
    if (!obj) return PUB_RESULT_NOT_FOUND;
    CSimple* cs = obj->Csimple();
    if (cs == nullptr) return 0;
    outType = cs->GetType();
    return 0;
}

// 0 for an object between two systems.
// Retail: 0x06cf8e00
SERVER_API int __cdecl GetSystem(unsigned int objID, unsigned int& outSystemID)
{
    outSystemID = 0;
    if (!IsSetID(objID)) return PUB_RESULT_INVALID_ARGUMENT;
    CSrvGameObject* obj = nullptr;
    CStarSystem* system = nullptr;
    if (!Server_FindLiveObject(objID, obj, system)) return PUB_RESULT_NOT_FOUND;
    if (system != nullptr)
        outSystemID = system->GetSystemInfo()->NicknameID;
    return 0;
}

// -3 when the object has no such hardpoint.
// Retail: 0x06cf8e70
SERVER_API int __cdecl GetHardpoint(const unsigned int& objIDRef, const char* hpName,
                                     Vector* outPos, Matrix* outOrient)
{
    if (!IsSetID(objIDRef)) return PUB_RESULT_INVALID_ARGUMENT;
    CSrvGameObject* obj = Server_LookupLiveObject(objIDRef);
    if (!obj) return PUB_RESULT_NOT_FOUND;
    bool ok = HardpointPosition(obj->GetIndex(), hpName, outPos, outOrient);
    return ok ? 0 : -3;
}

// Retail: 0x06cf8ed0
SERVER_API int __cdecl GetRadius(const unsigned int& objIDRef, float& outRadius, Vector& outCenter)
{
    outRadius = 0.0f;
    outCenter = {0.0f, 0.0f, 0.0f};
    if (!IsSetID(objIDRef)) return PUB_RESULT_INVALID_ARGUMENT;
    CSrvGameObject* obj = Server_LookupLiveObject(objIDRef);
    if (!obj) return PUB_RESULT_NOT_FOUND;
    obj->GetPhysicalRadius(outRadius, outCenter);
    return 0;
}

// The range of the atmosphere.
// Retail: 0x06cf8f60
SERVER_API int __cdecl GetBurnRadius(const unsigned int& objIDRef, float& outRadius, Vector& outCenter)
{
    outRadius = 0.0f;
    outCenter = {0.0f, 0.0f, 0.0f};
    if (!IsSetID(objIDRef)) return PUB_RESULT_INVALID_ARGUMENT;
    CSrvGameObject* obj = Server_LookupLiveObject(objIDRef);
    if (!obj) return PUB_RESULT_NOT_FOUND;
    outCenter = obj->GetPosition();
    obj->GetAtmosphereRange(outRadius);
    return 0;
}

// Retail: 0x06cf9000
SERVER_API int __cdecl GetMass(const unsigned int& objIDRef, float& outMass)
{
    if (!IsSetID(objIDRef)) return PUB_RESULT_INVALID_ARGUMENT;
    CSrvGameObject* obj = Server_LookupLiveObject(objIDRef);
    if (!obj) return PUB_RESULT_NOT_FOUND;
    outMass = obj->GetMass();
    return 0;
}

// Not written on a failure.
// Retail: 0x06cf9040
SERVER_API int __cdecl GetCenterOfMass(const unsigned int& objIDRef, Vector& outCenter)
{

    if (!IsSetID(objIDRef)) return PUB_RESULT_INVALID_ARGUMENT;
    CSrvGameObject* obj = Server_LookupLiveObject(objIDRef);
    if (!obj) return PUB_RESULT_NOT_FOUND;
    // Null when the object is no CSimple.
    CObject* cobj = obj->Cobj();
    if (cobj == nullptr) return PUB_RESULT_NOT_FOUND;
    outCenter = cobj->GetCenterOfMass();
    return 0;
}

// Returns 0 even when the object has no physics body.
// Retail: 0x06cf90b0
SERVER_API int __cdecl AddImpulse(const unsigned int& objIDRef, const Vector& impulse, const Vector& point)
{
    if (!IsSetID(objIDRef)) return PUB_RESULT_INVALID_ARGUMENT;
    CSrvGameObject* obj = Server_LookupLiveObject(objIDRef);
    if (!obj) return PUB_RESULT_NOT_FOUND;
    CObject* cobj = obj->Cobj();
    if (cobj == nullptr) return 0;
    if (cobj->BodyPtr != nullptr)
    {
        PhySys::AddImpulseAtPoint(cobj, impulse, point);
    }
    return 0;
}

// -1 for an object that is no ship. Freelancer 1.1 crashes there.
// Retail: 0x06cf9120
SERVER_API int __cdecl GetTarget(const unsigned int& objIDRef, unsigned int& outTargetID)
{
    outTargetID = 0;
    if (!IsSetID(objIDRef)) return PUB_RESULT_INVALID_ARGUMENT;
    CSrvGameObject* const obj = Server_LookupLiveObject(objIDRef);
    if (obj == nullptr) return PUB_RESULT_NOT_FOUND;
    CObject* const raw = obj->GetCObject();
    if (raw == nullptr || !IsObjectClass(raw, CObject::CLASS_SHIP))
        return -1;
    IObjRW* const target = static_cast<CShip*>(raw)->GetTarget();
    if (target != nullptr)
        outTargetID = target->GetID();
    return 0;
}

// -3 for a destroyed object, PUB_RESULT_INVALID_ARGUMENT for one without equipment.
// Retail: 0x06cf91a0
SERVER_API int __cdecl GetVoiceID(const unsigned int& objIDRef, unsigned int& outVoiceID)
{
    if (objIDRef == 0) return PUB_RESULT_INVALID_ARGUMENT;
    CSrvGameObject* found = nullptr;
    CStarSystem* system = nullptr;
    if (!Server_FindObject(objIDRef, found, system))
        return PUB_RESULT_NOT_FOUND;
    CSrvGameObject* const obj = Server_LookupLiveObject(objIDRef);
    if (obj == nullptr) return -3;
    CObject* const raw = obj->GetCObject();
    if (raw == nullptr || !IsObjectClass(raw, CObject::CLASS_EQ_OBJ))
        return PUB_RESULT_INVALID_ARGUMENT;
    outVoiceID = static_cast<CEqObj*>(raw)->VoiceID;
    return 0;
}

// The players in the system of the target, or else of the sender, hear it. null in costume and 0
// in voiceID take those of the sender.
// Retail: 0x06cf9230
SERVER_API int __cdecl SendComm(unsigned int senderID, unsigned int targetID,
                                 unsigned int voiceID, const Costume* costume,
                                 unsigned int captionIDs, unsigned int* textIDs,
                                 int textCount, unsigned int permutationIDs,
                                 float duration, bool interrupt)
{
    if (textIDs == nullptr) return PUB_RESULT_INVALID_ARGUMENT;
    if (textCount <= 0) return PUB_RESULT_INVALID_ARGUMENT;

    CSrvGameObject* lookupObj = nullptr;
    CStarSystem* system = nullptr;
    if (IsSetID(targetID))
    {
        if (!Server_FindObject(targetID, lookupObj, system))
            system = nullptr;
    }
    if (system == nullptr)
    {
        if (!IsSetID(senderID)) return PUB_RESULT_INVALID_ARGUMENT;
        if (!Server_FindObject(senderID, lookupObj, system))
            system = nullptr;
        if (system == nullptr) return PUB_RESULT_INVALID_ARGUMENT;
    }

    unsigned int voice = voiceID;
    const Costume* cost = costume;
    unsigned int captionIDsCopy = captionIDs;
    if (IsSetID(senderID))
    {
        CBase* const senderBase = Server_LookupLiveObject(senderID);
        if (senderBase != nullptr)
        {
            CObject* const cobj = senderBase->Cobject();
            if (cobj != nullptr && IsObjectClass(cobj, CObject::CLASS_EQ_OBJ))
            {
                CEqObj* const eq = static_cast<CEqObj*>(cobj);
                if (voice == 0)
                    voice = eq->VoiceID;
                if (costume == nullptr)
                    cost = &eq->GetSpaceCostume();
                captionIDsCopy = 0;
            }
        }
    }
    if (cost == nullptr) return PUB_RESULT_NOT_FOUND;

    system->SendComm(senderID, targetID, voice, *cost, captionIDsCopy, textIDs, textCount,
                      permutationIDs, duration, interrupt);
    return 0;
}

// Also for an object destroyed in this update. -3 when the equipment does not exist.
// Retail: 0x06cf9390
SERVER_API int __cdecl JettisonEquipment(const unsigned int& objID,
                                          const unsigned short& equipID, const int& quantity)
{
    CSrvGameObject* obj = Server_LookupGameObject(objID);
    if (!obj) return PUB_RESULT_NOT_FOUND;
    int const result = obj->JettisonCargo(equipID, quantity, 0);
    return (result != OBJ_RESULT_NOT_FOUND) ? 0 : -3;
}

SERVER_API EquipmentRtype __cdecl ActivateEquipment(const unsigned int& objIDRef, EQInfo* eqInfo);

// Cruise, cargo scan, cloak or docking lights.
// Retail: 0x06cf93f0
SERVER_API EquipmentRtype __cdecl ActivateEquipment(const unsigned int& objIDRef, EQInfo* eqInfo)
{
    if (!IsSetID(objIDRef)) return EQUIPMENT_RTYPE_BAD_TYPE;
    CSrvGameObject* obj = nullptr;
    CStarSystem* system = nullptr;
    if (!Server_FindObject(objIDRef, obj, system))
        return EQUIPMENT_RTYPE_INVALID;

    switch (eqInfo->Type)
    {
    case EQINFO_TYPE_CRUISE:
        if (eqInfo->Count != 1) return EQUIPMENT_RTYPE_INVALID;
        return obj->ToggleCruise(true, true, 0) != 0 ? EQUIPMENT_RTYPE_BAD_TYPE
                                                 : EQUIPMENT_RTYPE_OK;
    case EQINFO_TYPE_SCAN_CARGO:
    {
        if (eqInfo->TargetObjID == 0) return EQUIPMENT_RTYPE_INVALID;
        CSrvGameObject* const other = Server_LookupLiveObject(eqInfo->TargetObjID);
        if (other == nullptr) return EQUIPMENT_RTYPE_BAD_TYPE;
        return obj->ScanCargo(other, eqInfo->CargoOut) != 0 ? EQUIPMENT_RTYPE_BAD_TYPE
                                                   : EQUIPMENT_RTYPE_OK;
    }
    case EQINFO_TYPE_CLOAK:
    {
        CObject* const raw = obj->GetCObject();
        if (raw == nullptr || !IsObjectClass(raw, CObject::CLASS_EQ_OBJ))
            return EQUIPMENT_RTYPE_INVALID;
        CEqObj* const ceq = static_cast<CEqObj*>(raw);
        CEquip const* const cloak = ceq->GetEquipManager().FindFirst(EQUIP_TYPE_CLOAK);
        if (cloak == nullptr) return EQUIPMENT_RTYPE_NOT_FOUND;
        unsigned short const subObjID = cloak->GetID();
        obj->ToggleItem(&subObjID, eqInfo->On, 0);
        return EQUIPMENT_RTYPE_OK;
    }
    case EQINFO_TYPE_DOCKING_LIGHTS:
    {
        CObject* const raw = obj->GetCObject();
        if (raw == nullptr || !IsObjectClass(raw, CObject::CLASS_EQ_OBJ))
            return EQUIPMENT_RTYPE_INVALID;
        CEqObj* const ceq = static_cast<CEqObj*>(raw);
        EquipTraverser walk(EQUIP_TYPE_LIGHT);
        CEquip* light = ceq->GetEquipManager().Traverse(walk);
        while (light != nullptr)
        {
            if (static_cast<CELightEquip*>(light)->LightArch()->DockingLight)
            {
                unsigned short const subObjID = light->GetID();
                obj->ToggleItem(&subObjID, eqInfo->On, 0);
            }
            light = ceq->GetEquipManager().Traverse(walk);
        }
        return EQUIPMENT_RTYPE_OK;
    }
    default:
        return EQUIPMENT_RTYPE_INVALID;
    }
}

// Retail: 0x06cf95f0
SERVER_API int __cdecl EnumerateCargo(const unsigned int& objID, CCargoEnumerator& enumerator)
{
    if (!IsSetID(objID)) return PUB_RESULT_INVALID_ARGUMENT;
    CSrvGameObject* const obj = Server_LookupLiveObject(objID);
    if (obj == nullptr) return PUB_RESULT_NOT_FOUND;
    CObject* const raw = obj->GetCObject();
    if (raw == nullptr || !IsObjectClass(raw, CObject::CLASS_EQ_OBJ))
        return PUB_RESULT_NOT_FOUND;
    CEqObj* const ceq = static_cast<CEqObj*>(raw);

    // Items without a good are left out.
    EquipTraverser walk(EQUIP_TYPE_CARGO);
    CEquip* item = ceq->GetEquipManager().Traverse(walk);
    while (item != nullptr)
    {
        unsigned int const goodID = Arch2Good(item->EquipArch()->GetID());
        if (goodID != 0)
        {
            enumerator.NotifyCargo(goodID, static_cast<CECargo*>(item)->GetCount(), item->GetID());
        }
        item = ceq->GetEquipManager().Traverse(walk);
    }
    return 0;
}

// Rounded down. The object must be a ship.
// Retail: 0x06cf96d0
SERVER_API int __cdecl GetCargoSpaceOccupied(const unsigned int& objIDRef, unsigned int& outOccupied)
{
    outOccupied = 0;
    if (!IsSetID(objIDRef)) return PUB_RESULT_INVALID_ARGUMENT;
    CSrvGameObject* const obj = Server_LookupLiveObject(objIDRef);
    if (obj == nullptr) return PUB_RESULT_NOT_FOUND;
    CObject* const raw = obj->Cobj();
    CShip* const shipObj = ObjectCast<CShip>(raw, CObject::CLASS_SHIP);
    Archetype::CShipArchetype const* const arch = static_cast<Archetype::CShipArchetype const*>(shipObj->GetArchetype());
    double const remaining = shipObj->GetCargoHoldRemaining();
    outOccupied = (unsigned int)(long long)(arch->HoldSize - remaining);
    return 0;
}

// -1 for an object that is no ship, -3 for a destroyed scanner. The ranges are not written on a
// failure.
SERVER_API int __cdecl GetScannerRange(unsigned int objID, int& radarRange, int& cargoScanRange)
{
    if (!IsSetID(objID)) return PUB_RESULT_INVALID_ARGUMENT;
    CSrvGameObject* const obj = Server_LookupLiveObject(objID);
    if (obj == nullptr) return PUB_RESULT_NOT_FOUND;
    CObject* const raw = obj->GetCObject();
    if (raw == nullptr || !IsObjectClass(raw, CObject::CLASS_SHIP))
        return -1;
    CShip* const cs = static_cast<CShip*>(raw);
    CEScanner const* const scanner =
        static_cast<CEScanner const*>(cs->GetEquipManager().FindFirst(EQUIP_TYPE_SCANNER));
    if (scanner == nullptr) return PUB_RESULT_NOT_FOUND;
    if (scanner->IsDestroyed()) return -3;
    radarRange = (int)(long)scanner->GetRadarRange();
    cargoScanRange = (int)(long)scanner->GetCargoScanRange();
    return 0;
}

// From the surface. 0 for an object that is no solar.
// Retail: 0x06cf9800
SERVER_API int __cdecl GetAtmosphereRange(const unsigned int& objID, float& outRange)
{
    if (!IsSetID(objID)) return PUB_RESULT_INVALID_ARGUMENT;
    CSrvGameObject* const obj = Server_LookupLiveObject(objID);
    if (obj == nullptr) return PUB_RESULT_NOT_FOUND;
    CObject* const raw = obj->GetCObject();
    if (raw == nullptr || !IsObjectClass(raw, CObject::CLASS_SOLAR))
    {
        outRange = 0.0f;
        return 0;
    }
    CSolar* const cs = static_cast<CSolar*>(raw);
    float const atmo = cs->GetAtmosphereRange();
    outRange = atmo > 0.0f ? atmo - cs->GetRadius() : atmo;
    return 0;
}

// The dock target, or else the base.
// Retail: 0x06cf9880
SERVER_API int __cdecl GetDockingTarget(const unsigned int& objIDRef, unsigned int& outTarget)
{
    outTarget = 0;
    if (!IsSetID(objIDRef)) return PUB_RESULT_INVALID_ARGUMENT;
    CSrvGameObject* const obj = Server_LookupLiveObject(objIDRef);
    if (obj == nullptr) return PUB_RESULT_NOT_FOUND;
    CObject* const raw = obj->GetCObject();
    if (raw == nullptr || !IsObjectClass(raw, CObject::CLASS_EQ_OBJ))
        return 0;
    CEqObj* const ceq = static_cast<CEqObj*>(raw);
    unsigned int secondary = ceq->GetDockTarget();
    if (IsSetID(secondary))
    {
        outTarget = secondary;
    }
    else
    {
        outTarget = ceq->GetBase();
    }
    return 0;
}

// -3 for an invalid index.
// Retail: 0x06cf9900
SERVER_API int __cdecl GetTerminalInfo(const unsigned int& objIDRef, int index, TerminalInfo& outInfo)
{
    if (!IsSetID(objIDRef)) return PUB_RESULT_NOT_FOUND;
    CSrvGameObject* const obj = Server_LookupLiveObject(objIDRef);
    if (obj == nullptr) return PUB_RESULT_NOT_FOUND;
    CObject* const cobj = obj->GetCObject();
    if (cobj == nullptr || !IsObjectClass(cobj, CObject::CLASS_EQ_OBJ)) return PUB_RESULT_NOT_FOUND;
    Archetype::CEqObjArchetype const* const arch =
        static_cast<Archetype::CEqObjArchetype const*>(cobj->GetArchetype());
    if ((unsigned int)index >= arch->DockingSpheres.size()) return -3;
    Archetype::CEqObjArchetype::DockingSphere const& sphere = arch->DockingSpheres[index];
    SafeStrcpy(outInfo.Name, (int)sizeof(outInfo.Name), sphere.HardpointName.c_str());
    outInfo.Type = (TerminalType)sphere.Type;
    return 0;
}

// -1 for an object that is no loot.
// Retail: 0x06cf99a0
SERVER_API int __cdecl GetGoodID(const unsigned int& objIDRef, unsigned int& outGoodID)
{
    if (!IsSetID(objIDRef)) return PUB_RESULT_NOT_FOUND;
    CSrvGameObject* const obj = Server_LookupLiveObject(objIDRef);
    if (obj == nullptr) return PUB_RESULT_NOT_FOUND;
    CObject* const raw = obj->GetCObject();
    if (raw == nullptr || !IsObjectClass(raw, CObject::CLASS_LOOT))
        return -1;
    CLoot* const cl = static_cast<CLoot*>(raw);
    outGoodID = Arch2Good(cl->ContentsArch()->GetID());
    return 0;
}

// 0 in outArchID for an unknown good.
SERVER_API int __cdecl GetArchetypeID(const unsigned int& goodID, unsigned int& outArchID)
{
    unsigned int arch = Good2Arch(goodID);
    outArchID = arch;
    return (arch != 0) ? 0 : PUB_RESULT_NOT_FOUND;
}

// -1 for an object that is no gate or jump hole.
// Retail: 0x06cf9a40
SERVER_API int __cdecl GetJumpTarget(const unsigned int& objIDRef, unsigned int& outSystemID, unsigned int& outGateID)
{
    if (!IsSetID(objIDRef)) return PUB_RESULT_INVALID_ARGUMENT;
    CSrvGameObject* const obj = Server_LookupLiveObject(objIDRef);
    if (obj == nullptr) return PUB_RESULT_NOT_FOUND;
    CObject* const raw = obj->GetCObject();
    if (raw == nullptr || !IsObjectClass(raw, CObject::CLASS_SOLAR))
        return -1;
    CSolar* const cs = static_cast<CSolar*>(raw);
    unsigned int typeBits = cs->GetType();
    if ((typeBits & (OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE)) != typeBits) return -1;
    outSystemID = cs->GetDestSystem();
    outGateID = cs->GetDestGate().ID;
    return 0;
}

// An airlock gate cannot be deactivated; the result is still 0.
// Retail: 0x06cf9ac0
SERVER_API int __cdecl Activate(const unsigned int& objID, bool activate, int param)
{
    if (!IsSetID(objID)) return PUB_RESULT_INVALID_ARGUMENT;
    CSrvGameObject* obj = nullptr;
    CStarSystem* owner = nullptr;
    if (!Server_FindLiveObject(objID, obj, owner)) return PUB_RESULT_NOT_FOUND;
    unsigned int flags;
    obj->GetType(flags);
    if (!activate && (flags & OBJ_AIRLOCK_GATE) != 0) return 0;
    return owner->ActivateObject(obj, activate, (unsigned int)param) ? 0 : -3;
}

// Starts a cutscene on the client. scriptName must not be null.
// Retail: 0x06cf9b40
SERVER_API int __cdecl RequestSpaceScript(const unsigned int& objIDRef, const Vector& pos,
                                          RequestSpaceScriptCameraMode cameraMode, unsigned int clientID,
                                          const char* scriptName)
{
    if (!s_PlaySpaceScripts) return SPACE_SCRIPTS_DISABLED;
    if (!IsSetID(objIDRef)) return PUB_RESULT_INVALID_ARGUMENT;
    ServerRequestSpaceScriptInfo payload;
    payload.ObjectID = objIDRef;
    BitCopy(payload.Position, pos);
    payload.CameraMode = cameraMode;
    SafeStrcpy(payload.Name, (int)REQUEST_SPACE_SCRIPT_NAME_SIZE, scriptName);
    g_ClientInterface->SendServerRequestSpaceScript(clientID, payload);
    return 0;
}

// Tries random places at the distance startRadius, and doubles the distance after 10 attempts.
// selectionType limits the directions. When the place at distance 0 is occupied, the next distance
// is the clearance, but at least MIN_SEARCH_RADIUS.
// Retail: 0x06cf9bd0
SERVER_API int __cdecl GetEmptyPos(const unsigned int& systemIDRef, const Transform& baseTransform,
                                   const float& startRadius, const float& clearance,
                                   const PosSelectionType& selectionType, Vector& outPos)
{
    int result = PUB_RESULT_INVALID_ARGUMENT;
    if (!(startRadius >= 0.0f)) return result;
    if (!(clearance >= 0.0f)) return result;
    float radius = startRadius;
    unsigned int ids[MAX_SCAN_OBJECTS];
    bool empty = false;
    do
    {
        unsigned int count = 0;
        CStarSystem* system = SysDB_LookupSystem(systemIDRef);
        if (system != nullptr)
            count = system->ScanObjects(ids, MAX_SCAN_OBJECTS, &baseTransform.translation, radius,
                                         ALL_OBJECT_TYPES);
        if (count == 0)
        {
            system = SysDB_LookupSystem(systemIDRef);
            if (system != nullptr)
                count = system->ScanObjects(ids, MAX_SCAN_OBJECTS, &baseTransform.translation,
                                             UNLIMITED_SCAN_RADIUS, OBJ_PLANET);
        }
        int attempts = 0;
        for (;;)
        {
            unsigned int const selection = (unsigned int)selectionType;
            if (selection > POS_SEL_3D_VOLUME) return result;
            Vector offset;
            double const twoPi = TWO_PI_FLOAT;
            if (selection == POS_SEL_3D_VOLUME)
            {
                double const u1 = (double)rand() * RAND_SCALE_DOUBLE;
                double const u2 = (double)rand() * RAND_SCALE_DOUBLE;
                offset.x = (float)((double)rand() * RAND_SCALE_DOUBLE * (double)radius);
                offset.y = (float)((double)radius * u2);
                offset.z = (float)((double)radius * u1);
            }
            else
            {
                double const angle = (double)rand() * RAND_SCALE_DOUBLE * twoPi;
                float const c = (float)(std::cos(angle) * (double)radius);
                float const s = (float)(std::sin(angle) * (double)radius);
                if (selection == POS_SEL_XY_PLANE)
                {
                    offset = {c, s, 0.0f};
                }
                else if (selection == POS_SEL_YZ_PLANE)
                {
                    offset = {0.0f, c, s};
                }
                else
                {
                    offset = {c, 0.0f, s};
                }
            }

            outPos = TransformPoint(baseTransform, offset);

            empty = true;
            result = 0;
            bool collided = false;
            for (unsigned int index = 0; index < count; ++index)
            {
                unsigned int const id = ids[index];
                unsigned int bits = 0;
                if (IsSetID(id))
                {
                    CSrvGameObject* const probe = Server_LookupLiveObject(id);
                    if (probe != nullptr)
                    {
                        CObject* const raw = probe->GetCObject();
                        if (raw != nullptr && IsObjectClass(raw, CObject::CLASS_SIMPLE))
                            bits = static_cast<CSimple*>(raw)->GetType();
                    }
                }
                float otherRadius = 0.0f;
                Vector other = {0.0f, 0.0f, 0.0f};
                if (IsSetID(id))
                {
                    CSrvGameObject* const obj = Server_LookupLiveObject(id);
                    if (obj != nullptr)
                    {
                        if ((bits & OBJ_PLANET) != 0)
                        {
                            other = obj->GetPosition();
                            obj->GetAtmosphereRange(otherRadius);
                        }
                        else
                        {
                            obj->GetPhysicalRadius(otherRadius, other);
                        }
                    }
                }
                double const dx = (double)outPos.x - other.x;
                double const dy = (double)outPos.y - other.y;
                double const dz = (double)outPos.z - other.z;
                double const dist = std::sqrt((dz * dz + dy * dy) + dx * dx);
                double const gap = (dist - (double)otherRadius)
                                   - (double)clearance;
                if (gap <= 0.0)
                {
                    collided = true;
                    break;
                }
            }
            if (!collided)
                break;
            ++attempts;
            empty = false;
            result = -1;
            if (attempts >= POSITION_ATTEMPTS_PER_RADIUS)
                break;
        }
        if (radius > 0.0f)
            radius = (float)((double)radius + (double)radius);
        else
            radius = (clearance > MIN_SEARCH_RADIUS) ? clearance : MIN_SEARCH_RADIUS;
    } while (!empty);
    return result;
}

// Also tests the atmospheres of the planets. -1 and outEmpty = true for an unknown system.
// Retail: 0x06cfa060
SERVER_API int __cdecl IsPosEmpty(const unsigned int& systemIDRef, const Vector& pos,
                                  const float& radius, bool& outEmpty)
{
    outEmpty = true;
    float searchRadius = radius;
    bool hit = false;
    CStarSystem* system = SysDB_LookupSystem(systemIDRef);
    if (system == nullptr)
        return -1;
    unsigned int ids[MAX_SCAN_OBJECTS];
    unsigned int const nearbyCount =
        system->ScanObjects(ids, MAX_SCAN_OBJECTS, &pos, searchRadius, ALL_OBJECT_TYPES);
    if (nearbyCount == 0)
    {
        searchRadius = UNLIMITED_SCAN_RADIUS;
        system = SysDB_LookupSystem(systemIDRef);
        if (system != nullptr)
        {
            unsigned int const planetCount =
                system->ScanObjects(ids, MAX_SCAN_OBJECTS, &pos, searchRadius, OBJ_PLANET);
            for (unsigned int index = 0; index < planetCount; ++index)
            {
                Vector other = {0.0f, 0.0f, 0.0f};
                float otherRadius = 0.0f;
                unsigned int const id = ids[index];
                if (IsSetID(id))
                {
                    CSrvGameObject* const obj = Server_LookupLiveObject(id);
                    if (obj != nullptr)
                    {
                        other = obj->GetPosition();
                        obj->GetAtmosphereRange(otherRadius);
                    }
                }
                double const dx = (double)pos.x - other.x;
                double const dy = (double)pos.y - other.y;
                double const dz = (double)pos.z - other.z;
                double const dist = std::sqrt((dz * dz + dy * dy) + dx * dx);
                double const gap = dist - (double)otherRadius;
                if (gap <= 0.0)
                {
                    hit = true;
                    break;
                }
            }
        }
    }
    if (nearbyCount != 0 || hit)
        outEmpty = false;
    return 0;
}

// The ship arrives at the gate. It can come from another system or from between two systems.
// Retail: 0x06cfa220
SERVER_API int __cdecl JumpIn(const unsigned int& shipID, const unsigned int& gateID)
{
    if (!IsSetID(shipID)) return PUB_RESULT_INVALID_ARGUMENT;
    CSrvGameObject* shipObj = nullptr;
    CStarSystem* shipSystem = nullptr;
    if (!Server_FindLiveObject(shipID, shipObj, shipSystem))
        return PUB_RESULT_NOT_FOUND;
    CSrvGameObject* gateObj = nullptr;
    CStarSystem* gateSystem = nullptr;
    if (!Server_FindLiveObject(gateID, gateObj, gateSystem))
        return -3;

    PhySys::CreateParms parms;
    if (shipSystem == nullptr)
        Server_TakeInTransit(shipObj, parms);
    else if (gateSystem != shipSystem)
        shipSystem->RemoveShip(shipObj, &parms);

    Vector pos;
    Matrix orient;
    static_cast<CSrvSolar*>(gateObj)->ChooseSystemArrivalLocation(shipObj, pos, orient);
    if (gateSystem != shipSystem)
        gateSystem->AddShip(shipObj, &parms, pos, orient);
    gateSystem->ArriveShip(shipObj, gateObj, pos, orient);
    return 0;
}

// systemID 0 keeps the object between two systems. A ship that changes the system can be
// controlled again.
// Retail: 0x06cfa370
SERVER_API int __cdecl Relocate(const unsigned int& objID, const unsigned int& systemID,
                                 const Vector& pos, const Matrix& orient)
{
    if (!IsSetID(objID)) return PUB_RESULT_INVALID_ARGUMENT;
    CSrvGameObject* obj = nullptr;
    CStarSystem* ownSystem = nullptr;
    if (!Server_FindLiveObject(objID, obj, ownSystem))
        return PUB_RESULT_NOT_FOUND;

    CStarSystem* targetSystem = nullptr;
    if (IsSetID(systemID))
        targetSystem = SysDB_LookupSystem(systemID);

    PhySys::CreateParms parms;
    if (ownSystem == nullptr)
        Server_TakeInTransit(obj, parms);
    else if (targetSystem != ownSystem)
        ownSystem->RemoveShip(obj, &parms);

    if (targetSystem == nullptr)
    {
        Server_PushInTransit(obj, parms);
        return 0;
    }
    if (targetSystem == ownSystem)
    {
        CObject* raw = obj->GetCObject();
        if (raw != nullptr && !IsObjectClass(raw, CObject::CLASS_OBJECT))
            raw = nullptr;
        raw->BeamObject(pos, orient, false);
        return 0;
    }
    targetSystem->AddShip(obj, &parms, pos, orient);
    CObject* const shipRaw = obj->GetCObject();
    if (shipRaw != nullptr && IsObjectClass(shipRaw, CObject::CLASS_SHIP))
        static_cast<CShip*>(shipRaw)->SetControlExclusion(0);
    return 0;
}

// launchObjID is the ship. When it is in another system, it is moved to the system of the dock
// first. Both must have the right class.
// Retail: 0x06cfa520
SERVER_API int __cdecl Launch(const unsigned int& launchObjID, const unsigned int& dockObjID,
                               int launchType)
{
    if (!IsSetID(launchObjID)) return PUB_RESULT_INVALID_ARGUMENT;
    CSrvGameObject* launchObj = nullptr;
    CStarSystem* launchSystem = nullptr;
    if (!Server_FindLiveObject(launchObjID, launchObj, launchSystem))
        return PUB_RESULT_NOT_FOUND;
    CSrvGameObject* dockObj = nullptr;
    CStarSystem* dockSystem = nullptr;
    if (!Server_FindLiveObject(dockObjID, dockObj, dockSystem))
        return -3;

    ::CSrvEqObj* const dockEq = dynamic_cast< ::CSrvEqObj*>(dockObj);
    ::CSrvShip* const shipRw = dynamic_cast< ::CSrvShip*>(launchObj);

    if (dockSystem != launchSystem)
    {
        PhySys::CreateParms parms;
        launchSystem->RemoveShip(shipRw, &parms);
        Vector pos = {0.0f, 0.0f, 0.0f};
        Matrix const orient(1.0f, 0.0f, 0.0f,
                            0.0f, 1.0f, 0.0f,
                            0.0f, 0.0f, 1.0f);
        dockSystem->AddShip(shipRw, &parms, pos, orient);
    }
    dockSystem->Launch(shipRw, dockEq, launchType);
    return 0;
}

// 0 for an unknown object, otherwise the result of RequestEvent.
// Retail: 0x06cfa6b0
SERVER_API int __cdecl DockRequest(const unsigned int& objID, const unsigned int& targetID)
{
    CSrvGameObject* obj = Server_LookupLiveObject(objID);
    if (!obj) return 0;
    static unsigned const zeroSecondID = 0;
    return obj->RequestEvent(REQUEST_EVENT_DOCK, &targetID, &zeroSecondID, true, nullptr);
}

// The answer of a dock to a ship. The followers of the ship are told, too. -3 when targetID
// cannot be a dock.
// Retail: 0x06cfa6e0
SERVER_API int __cdecl Dock(const unsigned int& shipID, const unsigned int& targetID,
                             int dockPort, DockHostResponse dockHostResponse)
{
    CServerPluginsDock const pluginHooks(shipID, targetID, dockPort, (int)dockHostResponse);

    if (!IsSetID(shipID)) return PUB_RESULT_INVALID_ARGUMENT;
    int result = PUB_RESULT_NOT_FOUND;
    CSrvGameObject* const obj = Server_LookupLiveObject(shipID);
    if (obj != nullptr)
    {
        ::CSrvShip* const shipRw = dynamic_cast< ::CSrvShip*>(obj);
        if (shipRw != nullptr && shipRw->GetDockInUse())
        {
            shipRw->RequestReturned(REQUEST_EVENT_DOCK, (int)dockHostResponse, dockPort);
            result = 0;
        }

        EQInfo dockEquip;
        dockEquip.Type = EQINFO_TYPE_DOCKING_LIGHTS;
        dockEquip.On = dockHostResponse == DOCK_HOST_RESPONSE_PROCEED || dockHostResponse == DOCK_HOST_RESPONSE_BUSY;
        ActivateEquipment(shipID, &dockEquip);

        if (dockHostResponse == DOCK_HOST_RESPONSE_BUSY) return result;

        CObject* const raw = obj->GetCObject();
        if (raw != nullptr && IsObjectClass(raw, CObject::CLASS_SHIP))
        {
            CShip* const cship = static_cast<CShip*>(raw);
            for (std::vector<ObjRWWatcher>::const_iterator entry = cship->GetFollowFollowerSlots().begin();
                 entry != cship->GetFollowFollowerSlots().end(); ++entry)
            {
                IObjRW* const follower = entry->Get();
                if (follower == nullptr) continue;
                IBehaviorManager* const manager = GetBehaviorManager(follower);
                if (manager == nullptr) continue;
                CSrvGameObject* const target = Server_LookupLiveObject(targetID);
                if (target == nullptr) continue;

                BehaviorDockRequestEvent block;
                memset(&block, 0, sizeof(block));
                block.ShipID = shipID;
                block.TargetID = targetID;
                target->GetType(block.TargetType);
                block.PortSet = (dockPort != pub::AI::NO_DOCK_PORT) ? 1 : 0;
                BehaviorManagerEvent event;
                event.EventType = BehaviorManagerEvent::EVENT_DOCK_REQUEST;
                event.Data = &block;
                manager->OnEvent(&event);
            }
        }
    }
    if (dockHostResponse == DOCK_HOST_RESPONSE_BUSY) return result;

    CSrvGameObject* const host = Server_LookupLiveObject(targetID);
    if (host == nullptr) return -3;
    ::CSrvEqObj* const hostEq = dynamic_cast< ::CSrvEqObj*>(host);
    if (hostEq == nullptr)
    {
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: Ship 0x%08x asks to dock with object 0x%08x, which is not a "
              "ship or solar; the request is refused\n",
              __FILE__, __LINE__, shipID, targetID);
        return -3;
    }
    if (dockPort >= 0)
        hostEq->QueueDockRequest(dockPort, shipID);
    else
        hostEq->DequeueDockRequest(dockPort, shipID);
    return 0;
}

// Docks without a flight. INSTANT_DOCK_RESULT for all valid ids, also when the request is
// refused.
// Retail: 0x06cfa8d0
SERVER_API int __cdecl InstantDock(const unsigned int& shipID, const unsigned int& targetID,
                                    int dockPort)
{
    if (!IsSetID(shipID) || !IsSetID(targetID))
        return PUB_RESULT_INVALID_ARGUMENT;
    CSrvGameObject* const obj = Server_LookupLiveObject(shipID);
    if (obj == nullptr) return INSTANT_DOCK_RESULT;

    ::CSrvShip* const shipRw = dynamic_cast< ::CSrvShip*>(obj);
    if (shipRw == nullptr)
    {
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: Object 0x%08x asked to dock instantly with 0x%08x is not a ship; "
              "the request is refused\n",
              __FILE__, __LINE__, shipID, targetID);
        return INSTANT_DOCK_RESULT;
    }
    CSrvGameObject* host = nullptr;
    CStarSystem* owner = nullptr;
    Server_FindLiveObject(targetID, host, owner);
    ::CSrvEqObj* const hostEq = dynamic_cast< ::CSrvEqObj*>(host);
    if (hostEq == nullptr) return INSTANT_DOCK_RESULT;
    if (owner == nullptr) return INSTANT_DOCK_RESULT;

    unsigned int const flags = hostEq->GetTypeBits();
    if (flags == (flags & (OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE)))
    {
        owner->CompleteDock(shipRw, hostEq);
        return INSTANT_DOCK_RESULT;
    }

    CEqObj* const hostCeq = hostEq->Ceqobj();
    Archetype::CEqObjArchetype const* const arch =
        static_cast<Archetype::CEqObjArchetype const*>(hostCeq->GetArchetype());
    if (dockPort < 0 || (unsigned int)dockPort >= (unsigned int)arch->DockingSpheres.size())
    {
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: Ship 0x%08x asks to dock instantly at port %d of object 0x%08x, "
              "which has %u docking spheres; the request is refused\n",
              __FILE__, __LINE__, shipID, dockPort, targetID,
              (unsigned int)arch->DockingSpheres.size());
        return INSTANT_DOCK_RESULT;
    }
    unsigned int const kind = arch->DockingSpheres[dockPort].Type;
    bool const land = !(kind == TERM_MOOR_SMALL || kind == TERM_MOOR_MEDIUM || kind == TERM_MOOR_LARGE);
    owner->QueueDock(shipRw, hostEq, &hostCeq->GetDockTarget(), &land);
    return INSTANT_DOCK_RESULT;
}

// Retail: 0x06cfa9f0
SERVER_API int __cdecl FormationResponse(const unsigned int& objID, FormationRtype responseType)
{
    if (!IsSetID(objID)) return PUB_RESULT_INVALID_ARGUMENT;
    CSrvGameObject* const obj = Server_LookupLiveObject(objID);
    if (obj == nullptr) return PUB_RESULT_NOT_FOUND;
    ::CSrvShip* const shipRw = dynamic_cast< ::CSrvShip*>(obj);
    shipRw->RequestReturned(REQUEST_EVENT_FORMATION, (int)responseType, 0);
    return 0;
}

// The object must be a ship.
// Retail: 0x06cfaa50
SERVER_API int __cdecl LaneResponse(const unsigned int& objID, DockHostResponse response)
{
    if (!IsSetID(objID)) return PUB_RESULT_INVALID_ARGUMENT;
    CSrvGameObject* const obj = Server_LookupLiveObject(objID);
    if (obj == nullptr) return PUB_RESULT_NOT_FOUND;
    ::CSrvShip* const shipRw = dynamic_cast< ::CSrvShip*>(obj);
    shipRw->RequestReturned(REQUEST_EVENT_TRADELANE, response, 0);
    return 0;
}

// Retail: 0x06cfaab0
SERVER_API int __cdecl GetRelativeHealth(const unsigned int& objIDRef, float& outRatio)
{
    outRatio = 0.0f;
    if (objIDRef == 0) return PUB_RESULT_INVALID_ARGUMENT;
    CSrvGameObject* obj = Server_LookupLiveObject(objIDRef);
    if (!obj) return PUB_RESULT_NOT_FOUND;
    obj->GetStatus(outRatio);
    return 0;
}

// ratio must be between 0 and 1.
// Retail: 0x06cfaaf0
SERVER_API int __cdecl SetRelativeHealth(const unsigned int& objIDRef, float ratio)
{
    if (!(ratio >= 0.0f)) return PUB_RESULT_INVALID_ARGUMENT;
    if (!(ratio <= 1.0f)) return PUB_RESULT_INVALID_ARGUMENT;
    if (objIDRef == 0) return PUB_RESULT_INVALID_ARGUMENT;
    CSrvGameObject* const obj = Server_LookupLiveObject(objIDRef);
    if (obj == nullptr) return PUB_RESULT_NOT_FOUND;
    obj->SetRelativeHealth(ratio);
    return 0;
}

// Retail: 0x06cfab50
SERVER_API int __cdecl GetHealth(const unsigned int& objIDRef, float& outCurrent, float& outMax)
{
    outCurrent = 0.0f; outMax = 0.0f;
    if (!IsSetID(objIDRef)) return PUB_RESULT_INVALID_ARGUMENT;
    CSrvGameObject* obj = Server_LookupLiveObject(objIDRef);
    if (!obj) return PUB_RESULT_NOT_FOUND;
    obj->GetStatus(outCurrent, outMax);
    return 0;
}

// Retail: 0x06cfabb0
SERVER_API int __cdecl GetShieldHealth(const unsigned int& objIDRef, float& outCurrent,
                                        float& outMax, bool& outActive)
{
    if (!IsSetID(objIDRef)) return PUB_RESULT_INVALID_ARGUMENT;
    CSrvGameObject* obj = Server_LookupLiveObject(objIDRef);
    if (!obj) return PUB_RESULT_NOT_FOUND;
    obj->GetShieldStatus(outCurrent, outMax, outActive);
    return 0;
}

// -1 for an object that is no solar.
// Retail: 0x06cfac00
SERVER_API int __cdecl GetTradelaneNextAndPrev(const unsigned int& objIDRef,
                                                unsigned int& outNext, unsigned int& outPrev)
{

    if (!IsSetID(objIDRef)) return PUB_RESULT_INVALID_ARGUMENT;
    CSrvGameObject* const obj = Server_LookupLiveObject(objIDRef);
    if (obj == nullptr) return PUB_RESULT_NOT_FOUND;
    CObject* const raw = obj->GetCObject();
    if (raw == nullptr || !IsObjectClass(raw, CObject::CLASS_SOLAR))
        return -1;
    CSolar* const cs = static_cast<CSolar*>(raw);
    outNext = cs->GetNextTradeRing();
    outPrev = cs->GetPrevTradeRing();
    return 0;
}

// The object must have equipment.
// Retail: 0x06cfac70
SERVER_API int __cdecl LightFuse(const unsigned int& objIDRef, const char* fuseName, float delay)
{
    if (objIDRef == 0) return PUB_RESULT_INVALID_ARGUMENT;
    CSrvGameObject* const obj = Server_LookupLiveObject(objIDRef);
    if (obj == nullptr) return PUB_RESULT_NOT_FOUND;
    IDString fuseID;
    fuseID.ID = CreateID(fuseName);
    bool const lit = static_cast< ::CSrvEqObj*>(obj)->LightFuse(0, fuseID, SUBOBJ_ID_NONE,
                                                              delay, FUSE_KEEP_LIFETIME);
    return lit ? 0 : PUB_RESULT_INVALID_ARGUMENT;
}

} // namespace SpaceObj
} // namespace pub

// Exports the members of this template from the server.
OWNERLIST_CARGODESC_EXPORTS
