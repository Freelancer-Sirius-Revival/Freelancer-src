// Fills the create records of IClient (CreateInfo.h).
//
// Retail: Server.dll.

#include "Server/CreateInfo.h"

#include "Common/Archetype.h"
#include "Common/Equip.h"
#include "Common/Csys.h"
#include "DACOM/DACOM.h"
#include "Common/IObjInspectImpl.h"
#include "Common/CmnMisc.h"
#include "Common/Reputation.h"
#include "X86Math/X86Math.h"
#include "Common/Loot.h"
#include "Common/Projectile.h"
#include "Common/Solar.h"

// Helpers local to this file.
namespace
{
    // At most COSTUME_ACCESSORY_CAPACITY; 0 for a negative count.
    int ClampAccessoryCount(unsigned count)
    {
        if ((int)count < 0)
            return 0;
        if (count > COSTUME_ACCESSORY_CAPACITY)
            return (int)COSTUME_ACCESSORY_CAPACITY;
        return (int)count;
    }
} // namespace

// Damage of the shield is not in the record.
// Retail: 0x06d07690
void __cdecl CShipCreateInfoFill(CShipCreateInfo* info, CShip* ship)
{
    info->UsingTradelane = ship->IsUsingTradelane();

    Archetype::CRootArchetype const* const arch = ship->GetArchetype();
    info->ArchetypeNickname = arch->GetID();

    info->Position = ship->GetPosition();

    info->Orientation = MatrixToQuaternion(ship->GetOrientation());

    info->Velocity = ship->GetVelocity();

    info->AngularVelocity = ship->GetAngularVelocity();

    info->ObjID = ship->GetID();
    info->LoadoutID = 0;

    ship->GetEquipDescList(info->Equipment);

    ship->GetCollisionGroupDescription(info->CollisionGroups);

    info->Throttle = ship->GetThrottle();

    info->VibeHandle = (int)ship->GetVibe();
    info->CostumeHead = ship->GetSpaceCostume().PartIDs[COSTUME_HEAD];
    info->CostumeBody = ship->GetSpaceCostume().PartIDs[COSTUME_BODY];
    info->CostumeLeftHand = ship->GetSpaceCostume().PartIDs[COSTUME_LEFT_HAND];
    info->CostumeRightHand = ship->GetSpaceCostume().PartIDs[COSTUME_RIGHT_HAND];
    info->CostumeAccessoryCount = ClampAccessoryCount(ship->GetSpaceCostume().AccessoryCount);
    for (int index = 0; index < info->CostumeAccessoryCount; ++index)
        info->CostumeAccessory[index] = ship->GetSpaceCostume().AccessoryIDs[index];

    info->VoiceID = ship->VoiceID;
    info->GroupNameID = ship->GetGroupNameID();
    info->OwnerPlayer = ship->GetOwnerPlayer();
    info->DockingBaseID = ship->GetBase();
    info->GroupID = ship->GroupID;

    info->HitPts = (int)ship->GetHitPts();

    Reputation::Vibe::GetRank(info->VibeHandle, info->ReputationRank);
}

// Retail: 0x06d07950
void __cdecl CSolarCreateInfoFill(CSolarCreateInfo* info, CSolar* solar)
{
    info->ArchetypeNickname = solar->GetArchetype()->GetID();

    info->Position = solar->GetPosition();

    info->Orientation = MatrixToQuaternion(solar->GetOrientation());

    info->ObjID = solar->GetID();
    info->LoadoutID = 0;

    solar->GetEquipDescList(info->Equipment);

    solar->GetCollisionGroupDescription(info->CollisionGroups);

    info->VibeHandle = (int)solar->GetVibe();
    info->CostumeHead = solar->GetSpaceCostume().PartIDs[COSTUME_HEAD];
    info->CostumeBody = solar->GetSpaceCostume().PartIDs[COSTUME_BODY];
    info->CostumeLeftHand = solar->GetSpaceCostume().PartIDs[COSTUME_LEFT_HAND];
    info->CostumeRightHand = solar->GetSpaceCostume().PartIDs[COSTUME_RIGHT_HAND];
    info->CostumeAccessoryCount = ClampAccessoryCount(solar->GetSpaceCostume().AccessoryCount);
    for (int index = 0; index < info->CostumeAccessoryCount; ++index)
        info->CostumeAccessory[index] = solar->GetSpaceCostume().AccessoryIDs[index];

    info->VoiceID = solar->VoiceID;
    info->DockingBaseID = solar->GetBase();

    info->Destructible = solar->IsDestructible();
    info->Dynamic = solar->IsDynamic();

    info->HitPts = (int)solar->GetHitPts();
}

// Retail: 0x06d07b90
void __cdecl ServerLootDescFill(ServerLootDesc* desc, CLoot* loot)
{
    desc->LootID = loot->GetID();

    Archetype::CEquipmentArchetype const* const contents = loot->ContentsArch();
    desc->ContentsNickname = contents->GetID();

    desc->ContentsHitPts = loot->GetContentsHitPts();
    desc->Units = loot->GetUnits();

    Archetype::CRootArchetype const* const container = loot->GetArchetype();
    desc->ContainerNickname = container->GetID();

    desc->HitPts = loot->GetHitPts();

    // Only a name that differs from that of the contents is sent.
    unsigned int const name = loot->GetName();
    if (name != (unsigned int)contents->IDsName)
        desc->NameOverride = name;

    desc->Position = loot->GetPosition();
    desc->Orientation = MatrixToQuaternion(loot->GetOrientation());
    desc->Velocity = loot->GetVelocity();
    desc->Temporary = (unsigned char)(loot->IsLootTemporary() ? 1 : 0);
}

// For countermeasures and mines.
// Retail: 0x06d07c80
void __cdecl ServerCreateProjectileInfoFill(ServerCreateProjectileInfo* info,
                                             CProjectile const* projectile)
{
    info->ObjID = projectile->GetID();

    Archetype::CRootArchetype const* const arch = projectile->GetArchetype();
    info->ArchetypeNickname = arch->GetID();

    info->SubObjID = SUBOBJ_ID_NONE;

    info->Orientation = MatrixToQuaternion(projectile->GetOrientation());
    info->OwnerID = projectile->GetOwner();
    info->Position = projectile->GetPosition();
    info->OwnerPlayer = NO_CLIENT_ID;
    info->Velocity = projectile->GetVelocity();
}

// Retail: 0x06d07d40
void __cdecl ServerCreateGuidedInfoFill(ServerCreateGuidedInfo* info, CGuided const* guided)
{
    Archetype::CRootArchetype const* const arch = guided->GetArchetype();
    info->ArchetypeNickname = arch->GetID();
    info->OwnerPlayer = NO_CLIENT_ID;
    info->ObjID = guided->GetID();
    info->Position = guided->GetPosition();
    info->Orientation = MatrixToQuaternion(guided->GetOrientation());
    info->OwnerID = guided->GetOwner();

    IObjRW const* const target = static_cast<IObjRW*>(guided->GetTarget());
    info->TargetID = (target != nullptr) ? target->GetID() : NO_OBJECT_ID;

    info->TargetSubObjID = guided->GetSubTarget();
    info->SubObjID = SUBOBJ_ID_NONE;
}

// Leaves position, orientation and velocity as they are.
// Retail: 0x06d08e80
void ServerLootDesc::Init()
{
    LootID = NO_OBJECT_ID;
    ContentsNickname = NO_ARCHETYPE_ID;
    ContentsHitPts = 0.0f;
    Units = 0;
    ContainerNickname = NO_ARCHETYPE_ID;
    HitPts = 0.0f;
    NameOverride = 0;
    Temporary = false;
    MarkedBy = false;
}
