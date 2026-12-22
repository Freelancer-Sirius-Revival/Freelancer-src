// The loaders of the archetype INI files and Archetype::Free.
// Retail: Common.dll, Common\Archetype.cpp (LoadSimples through Free and the map teardowns;
// LoadExplosion and FreeExplosions).

#include "Common/Archetype.h"
#include "Common/AsteroidArchetype.h"
#include "Common/EqObjArchetype.h"
#include "Common/Explosion.h"
#include "ArchetypeInternal.h"
#include "Common/ICliObjFactory.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "DACOM/DACOM.h"

#include <map>
#include <utility>

// Types and helpers local to this file.
namespace
{
    // The equipment sections. FactoryTypeID is the class type of the archetype.
    struct EquipmentKind
    {
        char const* Name;
        int FactoryTypeID;
    };

    EquipmentKind const EQUIPMENT_KINDS[] = {
        { "LootCrate", Archetype::A_CLASS_LOOT_CRATE },
        { "Commodity", Archetype::A_CLASS_COMMODITY },
        { "Power", Archetype::A_CLASS_POWER },
        { "Engine", Archetype::A_CLASS_ENGINE },
        { "Armor", Archetype::A_CLASS_ARMOR },
        { "Shield", Archetype::A_CLASS_SHIELD },
        { "ShieldGenerator", Archetype::A_CLASS_SHIELD_GENERATOR },
        { "Thruster", Archetype::A_CLASS_THRUSTER },
        { "Gun", Archetype::A_CLASS_GUN },
        { "MineDropper", Archetype::A_CLASS_MINE_DROPPER },
        { "CounterMeasureDropper", Archetype::A_CLASS_COUNTER_MEASURE_DROPPER },
        { "Scanner", Archetype::A_CLASS_SCANNER },
        { "Light", Archetype::A_CLASS_LIGHT },
        { "Tractor", Archetype::A_CLASS_TRACTOR },
        { "CargoPod", Archetype::A_CLASS_CARGO_POD },
        { "AttachedFX", Archetype::A_CLASS_ATTACHED_FX },
        { "InternalFX", Archetype::A_CLASS_INTERNAL_FX },
        { "TradeLane", Archetype::A_CLASS_TRADE_LANE },
        { "RepairDroid", Archetype::A_CLASS_REPAIR_DROID },
        { "RepairKit", Archetype::A_CLASS_REPAIR_KIT },
        { "ShieldBattery", Archetype::A_CLASS_SHIELD_BATTERY },
        { "CloakingDevice", Archetype::A_CLASS_CLOAKING_DEVICE },
        { "Munition", Archetype::A_CLASS_MUNITION },
        { "Mine", Archetype::A_CLASS_MINE },
        { "CounterMeasure", Archetype::A_CLASS_COUNTER_MEASURE },
    };

    EquipmentKind const* MatchEquipmentKind(INIReader& reader)
    {
        unsigned count = sizeof(EQUIPMENT_KINDS) / sizeof(EQUIPMENT_KINDS[0]);
        for (unsigned index = 0; index < count; ++index)
        {
            if (reader.IsHeader(EQUIPMENT_KINDS[index].Name))
                return &EQUIPMENT_KINDS[index];
        }
        return nullptr;
    }

    Archetype::CEquipmentArchetype* MakeEquipmentRecord(int factoryTypeID, Archetype::ICliObj* companion)
    {
        switch (factoryTypeID)
        {
        case Archetype::A_CLASS_LOOT_CRATE: return new Archetype::CLootCrateArchetype(companion);
        case Archetype::A_CLASS_COMMODITY: return new Archetype::CCommodityArchetype(companion);
        case Archetype::A_CLASS_POWER: return new Archetype::CPowerArchetype(companion);
        case Archetype::A_CLASS_ENGINE: return new Archetype::CEngineArchetype(companion);
        case Archetype::A_CLASS_ARMOR: return new Archetype::CArmorArchetype(companion);
        case Archetype::A_CLASS_SHIELD: return new Archetype::CShieldArchetype(companion);
        case Archetype::A_CLASS_SHIELD_GENERATOR: return new Archetype::CShieldGeneratorArchetype(companion);
        case Archetype::A_CLASS_THRUSTER: return new Archetype::CThrusterArchetype(companion);
        case Archetype::A_CLASS_GUN: return new Archetype::CGunArchetype(companion);
        case Archetype::A_CLASS_MINE_DROPPER: return new Archetype::CMineDropperArchetype(companion);
        case Archetype::A_CLASS_COUNTER_MEASURE_DROPPER: return new Archetype::CCounterMeasureDropperArchetype(companion);
        case Archetype::A_CLASS_SCANNER: return new Archetype::CScannerArchetype(companion);
        case Archetype::A_CLASS_LIGHT: return new Archetype::CLightArchetype(companion);
        case Archetype::A_CLASS_TRACTOR: return new Archetype::CTractorArchetype(companion);
        case Archetype::A_CLASS_CARGO_POD: return new Archetype::CCargoPodArchetype(companion);
        case Archetype::A_CLASS_ATTACHED_FX: return new Archetype::CAttachedFXEquipArchetype(companion);
        case Archetype::A_CLASS_INTERNAL_FX: return new Archetype::CInternalFXEquipArchetype(companion);
        case Archetype::A_CLASS_TRADE_LANE: return new Archetype::CTradeLaneEquipArchetype(companion);
        case Archetype::A_CLASS_REPAIR_DROID: return new Archetype::CRepairDroidArchetype(companion);
        case Archetype::A_CLASS_REPAIR_KIT: return new Archetype::CRepairKitArchetype(companion);
        case Archetype::A_CLASS_SHIELD_BATTERY: return new Archetype::CShieldBatteryArchetype(companion);
        case Archetype::A_CLASS_CLOAKING_DEVICE: return new Archetype::CCloakingDeviceArchetype(companion);
        case Archetype::A_CLASS_MUNITION: return new Archetype::CMunitionArchetype(companion);
        case Archetype::A_CLASS_MINE: return new Archetype::CMineArchetype(companion);
        case Archetype::A_CLASS_COUNTER_MEASURE:
        default:   return new Archetype::CCounterMeasureArchetype(companion);
        }
    }

    void ReadRootValues(INIReader& reader, Archetype::CRootArchetype* record)
    {
        while (reader.ReadValue())
        {
            if (!record->Read(reader))
                SinglePlayer();
        }
    }

    void BindInsertedRecord(Archetype::CRootArchetype* record)
    {
        if (record->Companion != nullptr)
            record->Companion->Bind(record);
    }

    void LogSectionWithoutNickname(INIReader& reader, char const* sectionName)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s: [%s] has no nickname; the section is left out\n",
              __FILE__, __LINE__, reader.GetFileName(), sectionName);
    }

    // The existing archetype takes the values of the new one.
    template <typename T>
    void RedefineLiveRecord(INIReader& reader, Archetype::ArchDB<T>& db, T* record,
                            char const* sectionName)
    {
        T* live = db.Find(record->Nickname.ID);
        if (live == nullptr)
        {
            LogSectionWithoutNickname(reader, sectionName);
            return;
        }
        live->Redefine(*record);
    }

    // A known nickname always changes the existing motor.
    void LoadMotorSection(INIReader& reader)
    {
        Archetype::MotorData* record = new Archetype::MotorData();
        while (reader.ReadValue())
            record->Read(reader);

        if (Archetype::g_MotorDB.Insert(record, record->Nickname, "Motor"))
            return;

        RedefineLiveRecord(reader, Archetype::g_MotorDB, record, "Motor");
        delete record;
    }

    // With reload a known nickname changes the existing archetype. Without it the section is
    // ignored with a warning.
    // Retail: 0x062f0dc0
    bool LoadSimpleSection(INIReader& reader, bool reload, Archetype::ICliObjFactory* factory)
    {
        Archetype::ICliObj* companion = nullptr;
        if (factory != nullptr)
            factory->Create(Archetype::A_CLASS_ROOT, &companion);
        Archetype::CRootArchetype* record = new Archetype::CRootArchetype(companion);

        ReadRootValues(reader, record);

        if (Archetype::g_SimpleDB.Insert(record, record->Nickname, "Simple"))
        {
            BindInsertedRecord(record);
            return true;
        }

        bool result = false;
        if (reload)
        {
            RedefineLiveRecord(reader, Archetype::g_SimpleDB, record, "Simple");
            result = true;
        }
        else
        {
            g_Fdump(FDUMP_WARNING,
                  "%s(%d) : *** WARNING: [Simple] nickname = %s value is not unique. Aborted second version.",
                  __FILE__, __LINE__, record->Nickname.GetLogString());
        }
        delete record;
        return result;
    }

    // Releases the archetype until it is unloaded, logs the number of open references and deletes
    // it.
    void FreeRootRecord(Archetype::CRootArchetype* record, char const* format, int line)
    {
        if (record == nullptr)
            return;

        int dangling = 0;
        if (record->EngineIndex != INVALID_ARCHETYPE_INDEX)
        {
            do
            {
                record->Release();
                ++dangling;
            } while (record->EngineIndex != INVALID_ARCHETYPE_INDEX);

            g_Fdump(FDUMP_WARNING, format, __FILE__, line, record->Nickname.GetLogString(), dangling);
        }
        delete record;
    }

    void FreeSolarRecord(Archetype::CSolarArchetype* entry)
    {
        FreeRootRecord(entry,
                       "%s(%d) : *** WARNING: Archetype::Solar %s has %d dangling references.\n",
                       __LINE__);
    }

    void FreeShipRecord(Archetype::CShipArchetype* entry)
    {
        FreeRootRecord(entry,
                       "%s(%d) : *** WARNING: Archetype::Ship %s has %d dangling references.\n",
                       __LINE__);
    }

    void FreeEquipmentRecord(Archetype::CEquipmentArchetype* entry)
    {
        FreeRootRecord(entry,
                       "%s(%d) : *** WARNING: Archetype::Equipment %s has %d dangling references.\n",
                       __LINE__);
    }

    // Retail: 0x062fabb0
    void FreeSimpleRecord(Archetype::CRootArchetype* entry)
    {
        FreeRootRecord(entry,
                       "%s(%d) : *** WARNING: Archetype::SimpleDB %s has %d dangling references.\n",
                       __LINE__);
    }

    void FreeAsteroidRecord(Archetype::CAsteroidArchetype* entry)
    {
        FreeRootRecord(entry,
                       "%s(%d) : *** WARNING: Archetype::Asteroid %s has %d dangling references.",
                       __LINE__);
    }

    void FreeDynamicAsteroidRecord(Archetype::CDynamicAsteroidArchetype* entry)
    {
        FreeRootRecord(entry,
                       "%s(%d) : *** WARNING: Archetype::DynamicAsteroid %s has %d dangling references.",
                       __LINE__);
    }

    // Retail: 0x062facf0
    void FreeMotorRecord(Archetype::MotorData* entry)
    {
        delete entry;
    }

    // The "inherit" key of ships, solars and asteroids: the record takes the values of the donor
    // and keeps its nickname and its companion. The companion needs a second reference, because
    // operator= releases it.

    void ReadShipValues(INIReader& reader, Archetype::CShipArchetype* record, Archetype::ICliObj* companion)
    {
        while (reader.ReadValue())
        {
            if (!reader.IsValue("inherit"))
            {
                if (!record->Read(reader))
                    SinglePlayer();
                continue;
            }

            IDString donorID;
            donorID.ID = CreateNicknameID(reader.GetValueString());
            Archetype::CShipArchetype* donor = Archetype::g_ShipDB.Get(donorID.ID);
            if (donor == nullptr)
            {
                g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: 'inherit' failed. couldn't find %s",
                      __FILE__, __LINE__, donorID.GetLogString());
                continue;
            }

            IDString const savedNickname = record->Nickname;
            if (companion != nullptr)
            {
                companion->AddRef();
                companion->Inherit(donor->Companion);
            }

            record->CEqObjArchetype::operator=(*donor);
            record->SetMsgIDPrefix(donor->GetStoredMsgIDPrefix().Data);
            record->BayDoorAnim = donor->BayDoorAnim;
            record->HPBaySurface = donor->HPBaySurface;
            record->HPBayExternal = donor->HPBayExternal;
            record->HPTractorSource = donor->HPTractorSource;
            record->IDsInfo1 = donor->IDsInfo1;
            record->IDsInfo2 = donor->IDsInfo2;
            record->IDsInfo3 = donor->IDsInfo3;
            record->ShipClass = donor->ShipClass;
            record->NumExhaustNozzles = donor->NumExhaustNozzles;
            record->HoldSize = donor->HoldSize;
            record->LinearDrag = donor->LinearDrag;
            record->AngularDragX = donor->AngularDragX;
            record->AngularDragY = donor->AngularDragY;
            record->AngularDragZ = donor->AngularDragZ;
            record->SteeringTorqueX = donor->SteeringTorqueX;
            record->SteeringTorqueY = donor->SteeringTorqueY;
            record->SteeringTorqueZ = donor->SteeringTorqueZ;
            record->NudgeForce = donor->NudgeForce;
            record->StrafeForce = donor->StrafeForce;
            record->StrafePowerUsage = donor->StrafePowerUsage;
            record->MaxBankAngle = donor->MaxBankAngle;
            record->LegalHps = donor->LegalHps;
            record->NanobotLimit = donor->NanobotLimit;
            record->ShieldBatteryLimit = donor->ShieldBatteryLimit;

            if (record->Companion != nullptr)
                record->Companion->Release();
            record->Companion = companion;
            record->Nickname = savedNickname;
        }
    }

    void ReadSolarValues(INIReader& reader, Archetype::CSolarArchetype* record, Archetype::ICliObj* companion)
    {
        while (reader.ReadValue())
        {
            if (!reader.IsValue("inherit"))
            {
                if (!record->Read(reader))
                    SinglePlayer();
                continue;
            }

            IDString donorID;
            donorID.ID = CreateNicknameID(reader.GetValueString());
            Archetype::CSolarArchetype* donor = Archetype::g_SolarDB.Get(donorID);
            if (donor == nullptr)
                continue;

            IDString const savedNickname = record->Nickname;
            if (companion != nullptr)
            {
                companion->AddRef();
                if (donor->Companion != nullptr)
                    companion->Inherit(donor->Companion);
            }

            record->CEqObjArchetype::operator=(*donor);
            record->Destructible = donor->Destructible;
            record->SolarRadius = donor->SolarRadius;
            record->Toughness = donor->Toughness;
            record->OpenAnim = donor->OpenAnim;
            record->JumpOutHP = donor->JumpOutHP;
            record->Loadout = donor->Loadout;

            if (record->Companion != nullptr)
                record->Companion->Release();
            record->Nickname = savedNickname;
            record->Companion = companion;
        }
    }

    void ReadAsteroidValues(INIReader& reader, Archetype::CAsteroidArchetype* record, Archetype::ICliObj* companion)
    {
        while (reader.ReadValue())
        {
            if (!reader.IsValue("inherit"))
            {
                record->Read(reader);
                continue;
            }

            IDString donorID;
            donorID.ID = CreateNicknameID(reader.GetValueString());
            Archetype::CAsteroidArchetype* donor = Archetype::g_AsteroidDB.Get(donorID.ID);
            if (donor == nullptr)
            {
                g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: 'inherit' failed. couldn't find %s",
                      __FILE__, __LINE__, donorID.GetLogString());
                continue;
            }

            IDString const savedNickname = record->Nickname;
            if (companion != nullptr)
            {
                companion->AddRef();
                companion->Inherit(donor->Companion);
            }

            record->CRootArchetype::operator=(*donor);
            record->DetectRadius = donor->DetectRadius;
            record->ExplosionOffset = donor->ExplosionOffset;
            record->RechargeTime = donor->RechargeTime;

            if (record->Companion != nullptr)
                record->Companion->Release();
            record->Nickname = savedNickname;
            record->Companion = companion;
        }
    }

    // A [LOD] section belongs to the archetype before it.
    void ApplyLODHeader(INIReader& reader, Archetype::CRootArchetype* current)
    {
        if (current == nullptr || current->Companion == nullptr)
            return;
        current->Companion->ReadLODSection(&reader);
    }

    // Null for a known nickname. With reload the existing archetype then takes the new values.
    Archetype::CEquipmentArchetype* LoadEquipmentSection(INIReader& reader, EquipmentKind const& kind,
                                                         bool reload, Archetype::ICliObjFactory* factory)
    {
        Archetype::ICliObj* companion = nullptr;
        if (factory != nullptr)
            factory->Create(kind.FactoryTypeID, &companion);

        Archetype::CEquipmentArchetype* record = MakeEquipmentRecord(kind.FactoryTypeID, companion);
        ReadRootValues(reader, record);

        if (!Archetype::g_EquipmentDB.Insert(record, record->Nickname, "Equipment"))
        {
            if (reload)
                RedefineLiveRecord(reader, Archetype::g_EquipmentDB, record, kind.Name);
            delete record;
            return nullptr;
        }

        BindInsertedRecord(record);
        return record;
    }

    // What projectile_archetype of a launcher must be. A_CLASS_ROOT for any other equipment.
    Archetype::AClassType ProjectileClassOf(Archetype::AClassType launcherClass)
    {
        switch (launcherClass)
        {
        case Archetype::A_CLASS_GUN:
            return Archetype::A_CLASS_MUNITION;
        case Archetype::A_CLASS_MINE_DROPPER:
            return Archetype::A_CLASS_MINE;
        case Archetype::A_CLASS_COUNTER_MEASURE_DROPPER:
            return Archetype::A_CLASS_COUNTER_MEASURE;
        default:
            return Archetype::A_CLASS_ROOT;
        }
    }

    // A launcher with a projectile of another kind loses it. The projectile can be in a later file
    // than the launcher, so a missing one is no error here.
    void CheckLauncherProjectile(Archetype::CEquipmentArchetype* record)
    {
        Archetype::AClassType const projectileClass = ProjectileClassOf(record->GetClassType());
        if (projectileClass == Archetype::A_CLASS_ROOT)
            return;

        Archetype::CLauncherArchetype* const launcher = static_cast<Archetype::CLauncherArchetype*>(record);
        Archetype::CEquipmentArchetype const* const projectile =
            Archetype::g_EquipmentDB.Find(launcher->ProjectileArchetype.ID);
        if (projectile == nullptr || projectile->GetClassType() == projectileClass)
            return;

        g_Fdump(FDUMP_ERROR,
                "%s(%d) : *** ERROR: projectile_archetype of launcher %s names %s, which is no "
                "projectile of this launcher; the launcher has no projectile\n",
                __FILE__, __LINE__, launcher->Nickname.GetLogString(),
                launcher->ProjectileArchetype.GetLogString());
        launcher->ProjectileArchetype.Clear();
    }
} // namespace

// Retail: 0x062f7c50
int __cdecl Archetype::LoadEquipment(char const* path, bool reload, ICliObjFactory* factory)
{
    unsigned saved = g_EquipmentDB.Size() + g_MotorDB.Size();

    INIReader reader;
    if (reader.Open(path, false))
    {
        CRootArchetype* current = nullptr;
        while (reader.ReadHeader())
        {
            if (reader.IsHeader("Motor"))
            {
                current = nullptr;
                LoadMotorSection(reader);
            }
            else if (reader.IsHeader("Explosion"))
            {
                current = nullptr;
                LoadExplosion(reader, reload);
            }
            else
            {
                EquipmentKind const* kind = MatchEquipmentKind(reader);
                if (kind != nullptr)
                {
                    current = LoadEquipmentSection(reader, *kind, reload, factory);
                }
                else if (reader.IsHeader("LOD"))
                {
                    ApplyLODHeader(reader, current);
                }
            }
        }
    }

    g_EquipmentDB.ForEach(CheckLauncherProjectile);
    CMunitionArchetype::LoadBeamArchIdx();
    return (int)(g_EquipmentDB.Size() + g_MotorDB.Size() - saved);
}

// Retail: 0x062f35b0
int __cdecl Archetype::LoadSolar(char const* path, bool reload, ICliObjFactory* factory)
{
    unsigned saved = g_SolarDB.Size();

    INIReader reader;
    if (!reader.Open(path, false))
        return 0;

    SubObjectID::CollGroupIDMaker groupIDs;
    CSolarArchetype* current = nullptr;
    while (reader.ReadHeader())
    {
        if (reader.IsHeader("Solar"))
        {
            ICliObj* companion = nullptr;
            if (factory != nullptr)
                factory->Create(Archetype::A_CLASS_SOLAR, &companion);

            CSolarArchetype* record = new CSolarArchetype(companion);
            groupIDs.Reset();
            ReadSolarValues(reader, record, companion);
            if (g_SolarDB.Insert(record, record->Nickname, "Solar"))
            {
                BindInsertedRecord(record);
                current = record;
            }
            else
            {
                // A known nickname changes the existing solar, also without reload.
                RedefineLiveRecord(reader, g_SolarDB, record, "Solar");
                delete record;
                current = nullptr;
            }
        }
        else if (reader.IsHeader("CollisionGroup"))
        {
            if (current == nullptr)
            {
                g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", __FILE__, __LINE__,
                      "Attempt to load a solar group into a solar that wasn't loaded.\n");
            }
            else
            {
                unsigned short const groupID = groupIDs.CreateGroupID();
                ReadCollisionGroup(reader, current, groupID);
            }
        }
        else if (reader.IsHeader("Explosion"))
        {
            LoadExplosion(reader, reload);
        }
        else if (reader.IsHeader("LOD"))
        {
            ApplyLODHeader(reader, current);
        }
    }

    return (int)(g_SolarDB.Size() - saved);
}

// Retail: 0x062f29d0
int __cdecl Archetype::LoadShips(char const* path, bool reload, ICliObjFactory* factory)
{
    unsigned saved = g_ShipDB.Size();

    INIReader reader;
    if (!reader.Open(path, false))
        return 0;

    SubObjectID::CollGroupIDMaker groupIDs;
    CShipArchetype* current = nullptr;
    while (reader.ReadHeader())
    {
        if (reader.IsHeader("Ship"))
        {
            ICliObj* companion = nullptr;
            if (factory != nullptr)
                factory->Create(Archetype::A_CLASS_SHIP, &companion);

            CShipArchetype* record = new CShipArchetype(companion);
            groupIDs.Reset();
            ReadShipValues(reader, record, companion);
            if (g_ShipDB.Insert(record, record->Nickname, "Ship"))
            {
                BindInsertedRecord(record);
                current = record;
            }
            else
            {
                if (reload)
                    RedefineLiveRecord(reader, g_ShipDB, record, "Ship");
                else
                    g_Fdump(FDUMP_WARNING,
                          "%s(%d) : *** WARNING: [Ship] nickname = %s value is not unique. Aborted second version.",
                          __FILE__, __LINE__, record->Nickname.GetLogString());
                delete record;
                current = nullptr;
            }
        }
        else if (reader.IsHeader("CollisionGroup"))
        {
            // SUBOBJ_ID_NONE: all ids are used.
            if (current != nullptr)
            {
                unsigned short const groupID = groupIDs.CreateGroupID();
                if (groupID == SUBOBJ_ID_NONE)
                {
                    g_Fdump(FDUMP_WARNING,
                          "%s(%d) : *** WARNING: [Ship] nickname = %s: Exceeds maximum collision group",
                          __FILE__, __LINE__, current->Nickname.GetLogString());
                }
                else
                    ReadCollisionGroup(reader, current, groupID);
            }
        }
        else if (reader.IsHeader("LOD"))
        {
            ApplyLODHeader(reader, current);
        }
        else if (reader.IsHeader("Simple"))
        {
            LoadSimpleSection(reader, reload, factory);
        }
        else if (reader.IsHeader("Explosion"))
        {
            LoadExplosion(reader, reload);
        }
    }

    return (int)(g_ShipDB.Size() - saved);
}

// A section with a known nickname is ignored.
// Retail: 0x062fa0d0
int __cdecl Archetype::LoadAsteroids(char const* path, ICliObjFactory* factory)
{
    unsigned savedAsteroids = g_AsteroidDB.Size();
    unsigned savedDynamic = g_DynamicAsteroidDB.Size();

    INIReader reader;
    if (!reader.Open(path, false))
        return 0;

    while (reader.ReadHeader())
    {
        if (reader.IsHeader("Asteroid") || reader.IsHeader("AsteroidMine"))
        {
            ICliObj* companion = nullptr;
            if (factory != nullptr)
                factory->Create(Archetype::A_CLASS_ASTEROID, &companion);

            CAsteroidArchetype* record = new CAsteroidArchetype(companion);
            ReadAsteroidValues(reader, record, companion);
            if (g_AsteroidDB.Insert(record, record->Nickname, "Asteroid"))
                BindInsertedRecord(record);
            else
                delete record;
        }
        else if (reader.IsHeader("DynamicAsteroid"))
        {
            ICliObj* companion = nullptr;
            if (factory != nullptr)
                factory->Create(Archetype::A_CLASS_DYNAMIC_ASTEROID, &companion);

            CDynamicAsteroidArchetype* record = new CDynamicAsteroidArchetype(companion);
            while (reader.ReadValue())
                record->Read(reader);
            if (g_DynamicAsteroidDB.Insert(record, record->Nickname, "DynamicAsteroid"))
                BindInsertedRecord(record);
            else
                delete record;
        }
    }

    return (int)((g_AsteroidDB.Size() - savedAsteroids) +
                 (g_DynamicAsteroidDB.Size() - savedDynamic));
}

// Retail: 0x062f1000
int __cdecl Archetype::LoadSimples(char const* path, bool reload, ICliObjFactory* factory)
{
    unsigned saved = g_SimpleDB.Size();

    INIReader reader;
    if (reader.Open(path, false))
    {
        while (reader.ReadHeader())
        {
            if (reader.IsHeader("Simple"))
                LoadSimpleSection(reader, reload, factory);
            else if (reader.IsHeader("Explosion"))
                LoadExplosion(reader, reload);
        }
    }

    return (int)(g_SimpleDB.Size() - saved);
}

// Retail: 0x0630bd60
bool __cdecl Archetype::LoadExplosion(INIReader& reader, bool reload)
{
    // Keys before the nickname are ignored. With reload a known explosion starts from the default
    // values.
    Explosion* live = nullptr;
    while (reader.ReadValue())
    {
        if (reader.IsValue("nickname"))
        {
            if (live != nullptr)
                continue;

            IDString recordNickname;
            recordNickname.ID = CreateNicknameID(reader.GetValueString());
            std::pair<std::map<unsigned, Explosion>::iterator, bool> inserted =
                g_ExplosionDB.insert(std::pair<unsigned const, Explosion>(
                    recordNickname.ID, Explosion(recordNickname)));
            live = &inserted.first->second;

            if (!inserted.second && reload)
            {
                live->Reset();
                live->Nickname = recordNickname;
            }
        }
        else if (live != nullptr)
        {
            live->Read(reader);
        }
    }

    return live != nullptr;
}

// Retail: 0x062fa980
void __cdecl Archetype::Free()
{
    g_SolarDB.ForEach(FreeSolarRecord);
    g_SolarDB.Clear();
    g_ShipDB.ForEach(FreeShipRecord);
    g_ShipDB.Clear();
    g_EquipmentDB.ForEach(FreeEquipmentRecord);
    g_EquipmentDB.Clear();
    g_MotorDB.ForEach(FreeMotorRecord);
    g_MotorDB.Clear();
    CMunitionArchetype::FreeBeamArchIdx();
    g_SimpleDB.ForEach(FreeSimpleRecord);
    g_SimpleDB.Clear();
    g_AsteroidDB.ForEach(FreeAsteroidRecord);
    g_DynamicAsteroidDB.ForEach(FreeDynamicAsteroidRecord);
    g_AsteroidDB.Clear();
    g_DynamicAsteroidDB.Clear();
}

// Retail: 0x0630c080
void __cdecl Archetype::FreeExplosions()
{
    g_ExplosionDB.clear();
}
