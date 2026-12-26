// The archetype database: the CRootArchetype family (ships, equipment, solars, asteroids and simple
// objects) that the INI files under DATA fill, and ArchDB. See docs/re/common.md.
//
// Retail: Common.dll, Common\Archetype.cpp.

#pragma once

#include "Exports.h"

#include "FLIDMaker.h"
#include "PhyArch.h"

#include <cstddef>

struct IEngineInstance;
#include <list>
#include <map>
#include <string>
#include <vector>

struct IFileSystem;

// The id and the health of a collision group.
struct COMMON_API CollisionGroupDesc
{
    unsigned short ID;
    unsigned short Pad02;
    float Health;                 // 0 to 1

    // Compared by ID only.
    bool operator<(const CollisionGroupDesc& other) const { return ID < other.ID; }
    bool operator>(const CollisionGroupDesc& other) const { return other.ID < ID; }
    bool operator==(const CollisionGroupDesc& other) const { return ID == other.ID; }
    bool operator!=(const CollisionGroupDesc& other) const { return ID != other.ID; }
};

// The ids of the equipment, shields and collision groups of an object.
namespace SubObjectID
{
    class COMMON_API CollGroupIDMaker  // retail: CollGroupIdMaker
    {
    public:
        CollGroupIDMaker();
        unsigned short CreateGroupID();
        void Reset();

    private:
        unsigned short m_NextID;
    };

    class COMMON_API EquipIDMaker  // retail: EquipIdMaker
    {
    public:
        EquipIDMaker();
        unsigned short CreateEquipID();
        void Reset();

    private:
        unsigned short m_NextID;
    };

    class COMMON_API ShieldIDMaker  // retail: ShieldIdMaker
    {
    public:
        ShieldIDMaker();
        unsigned short CreateShieldID();
        void Reset();

    private:
        unsigned short m_NextID;
    };

    COMMON_API bool IsArchGroupID(unsigned short id);
    COMMON_API bool IsEquipID(unsigned short id);
    COMMON_API bool IsShieldEquipID(unsigned short id);

    // Shield ids count up from here: the first is SHIELD_ID_BASE + 1.
    constexpr int SHIELD_ID_BASE = 0xfff0;
}

// Exported by Common.dll (ArchetypeShips.cpp). This must come before the first use of the class.
#ifndef COMMON_EXPORTS
extern template class COMMON_API std::list<CollisionGroupDesc>;
#endif

class INIReader;

// A string that the StringCache owns. Clear() sets the shared empty string.
struct CacheString
{
    const char* Value;

    COMMON_API void Clear();  // retail: clear
};

// The hardpoint types of equipment. The types from HP_TYPE_GUN on are the values of the INI keys
// hp_type, hp_gun_type and hp_shield_type, for example "hp_gun". Equipment inside the ship has
// HP_TYPE_INTERNAL, projectiles have HP_TYPE_MUNITION.
enum HPAttachmentType  // retail: HpAttachmentType
{
    HP_TYPE_NONE = 0x00,
    HP_TYPE_COMMODITY = 0x01,
    HP_TYPE_INTERNAL = 0x02,
    HP_TYPE_MUNITION = 0x03,
    HP_TYPE_GUN = 0x04,
    HP_TYPE_SHIELD_GENERATOR = 0x05,
    HP_TYPE_FIGHTER_SHIELD_GENERATOR = 0x06,
    HP_TYPE_ELITE_SHIELD_GENERATOR = 0x07,
    HP_TYPE_FREIGHTER_SHIELD_GENERATOR = 0x08,
    HP_TYPE_THRUSTER = 0x09,
    HP_TYPE_TORPEDO = 0x0a,
    HP_TYPE_MINE_DROPPER = 0x0b,
    HP_TYPE_COUNTERMEASURE_DROPPER = 0x0c,
    HP_TYPE_TURRET = 0x0d,
    HP_TYPE_CARGO_POD = 0x0e,
    HP_TYPE_GUN_SPECIAL1 = 0x0f,
    HP_TYPE_GUN_SPECIAL2 = 0x10,
    HP_TYPE_GUN_SPECIAL3 = 0x11,
    HP_TYPE_GUN_SPECIAL4 = 0x12,
    HP_TYPE_GUN_SPECIAL5 = 0x13,
    HP_TYPE_GUN_SPECIAL6 = 0x14,
    HP_TYPE_GUN_SPECIAL7 = 0x15,
    HP_TYPE_GUN_SPECIAL8 = 0x16,
    HP_TYPE_GUN_SPECIAL9 = 0x17,
    HP_TYPE_GUN_SPECIAL10 = 0x18,
    HP_TYPE_TURRET_SPECIAL1 = 0x19,
    HP_TYPE_TURRET_SPECIAL2 = 0x1a,
    HP_TYPE_TURRET_SPECIAL3 = 0x1b,
    HP_TYPE_TURRET_SPECIAL4 = 0x1c,
    HP_TYPE_TURRET_SPECIAL5 = 0x1d,
    HP_TYPE_TURRET_SPECIAL6 = 0x1e,
    HP_TYPE_TURRET_SPECIAL7 = 0x1f,
    HP_TYPE_TURRET_SPECIAL8 = 0x20,
    HP_TYPE_TURRET_SPECIAL9 = 0x21,
    HP_TYPE_TURRET_SPECIAL10 = 0x22,
    HP_TYPE_TORPEDO_SPECIAL2 = 0x23,
    HP_TYPE_TORPEDO_SPECIAL1 = 0x24,
    HP_TYPE_FIGHTER_SHIELD_SPECIAL1 = 0x25,
    HP_TYPE_FIGHTER_SHIELD_SPECIAL2 = 0x26,
    HP_TYPE_FIGHTER_SHIELD_SPECIAL3 = 0x27,
    HP_TYPE_FIGHTER_SHIELD_SPECIAL4 = 0x28,
    HP_TYPE_FIGHTER_SHIELD_SPECIAL5 = 0x29,
    HP_TYPE_FIGHTER_SHIELD_SPECIAL6 = 0x2a,
    HP_TYPE_FIGHTER_SHIELD_SPECIAL7 = 0x2b,
    HP_TYPE_FIGHTER_SHIELD_SPECIAL8 = 0x2c,
    HP_TYPE_FIGHTER_SHIELD_SPECIAL9 = 0x2d,
    HP_TYPE_FIGHTER_SHIELD_SPECIAL10 = 0x2e,
    HP_TYPE_ELITE_SHIELD_SPECIAL1 = 0x2f,
    HP_TYPE_ELITE_SHIELD_SPECIAL2 = 0x30,
    HP_TYPE_ELITE_SHIELD_SPECIAL3 = 0x31,
    HP_TYPE_ELITE_SHIELD_SPECIAL4 = 0x32,
    HP_TYPE_ELITE_SHIELD_SPECIAL5 = 0x33,
    HP_TYPE_ELITE_SHIELD_SPECIAL6 = 0x34,
    HP_TYPE_ELITE_SHIELD_SPECIAL7 = 0x35,
    HP_TYPE_ELITE_SHIELD_SPECIAL8 = 0x36,
    HP_TYPE_ELITE_SHIELD_SPECIAL9 = 0x37,
    HP_TYPE_ELITE_SHIELD_SPECIAL10 = 0x38,
    HP_TYPE_FREIGHTER_SHIELD_SPECIAL1 = 0x39,
    HP_TYPE_FREIGHTER_SHIELD_SPECIAL2 = 0x3a,
    HP_TYPE_FREIGHTER_SHIELD_SPECIAL3 = 0x3b,
    HP_TYPE_FREIGHTER_SHIELD_SPECIAL4 = 0x3c,
    HP_TYPE_FREIGHTER_SHIELD_SPECIAL5 = 0x3d,
    HP_TYPE_FREIGHTER_SHIELD_SPECIAL6 = 0x3e,
    HP_TYPE_FREIGHTER_SHIELD_SPECIAL7 = 0x3f,
    HP_TYPE_FREIGHTER_SHIELD_SPECIAL8 = 0x40,
    HP_TYPE_FREIGHTER_SHIELD_SPECIAL9 = 0x41,
    HP_TYPE_FREIGHTER_SHIELD_SPECIAL10 = 0x42
};
namespace Archetype
{
    struct ICliObjFactory;

    struct CRootArchetype;
    struct CEqObjArchetype;
    struct CShipArchetype;
    struct CSolarArchetype;
    struct CEquipmentArchetype;
    struct CLootCrateArchetype;
    struct CAttachedEquipmentArchetype;
    struct CLauncherArchetype;
    struct CPowerArchetype;
    struct CEngineArchetype;
    struct CArmorArchetype;
    struct CShieldArchetype;
    struct CShieldGeneratorArchetype;
    struct CThrusterArchetype;
    struct CGunArchetype;
    struct CMineDropperArchetype;
    struct CCounterMeasureDropperArchetype;
    struct CScannerArchetype;
    struct CLightArchetype;
    struct CTractorArchetype;
    struct CCargoPodArchetype;
    struct CAttachedFXEquipArchetype;
    struct CInternalFXEquipArchetype;
    struct CRepairDroidArchetype;
    struct CCloakingDeviceArchetype;
    struct CCommodityArchetype;
    struct CRepairKitArchetype;
    struct CShieldBatteryArchetype;
    struct CTradeLaneEquipArchetype;
    struct CProjectileArchetype;
    struct CMunitionArchetype;
    struct CMineArchetype;
    struct CCounterMeasureArchetype;
    struct CAsteroidArchetype;
    struct CDynamicAsteroidArchetype;
    struct MotorData;
    struct Explosion;

    enum AClassType
    {
        A_CLASS_ROOT = 0,
        A_CLASS_EQ_OBJ = 1,
        A_CLASS_SOLAR = 2,
        A_CLASS_SHIP = 3,
        A_CLASS_ASTEROID = 4,
        A_CLASS_DYNAMIC_ASTEROID = 5,
        A_CLASS_EQUIPMENT = 6,
        A_CLASS_ATTACHED_EQUIPMENT = 7,
        A_CLASS_LOOT_CRATE = 8,
        A_CLASS_CARGO_POD = 9,
        A_CLASS_COMMODITY = 0xa,
        A_CLASS_POWER = 0xb,
        A_CLASS_ENGINE = 0xc,
        A_CLASS_SHIELD = 0xd,
        A_CLASS_SHIELD_GENERATOR = 0xe,
        A_CLASS_THRUSTER = 0xf,
        A_CLASS_LAUNCHER = 0x10,
        A_CLASS_GUN = 0x11,
        A_CLASS_MINE_DROPPER = 0x12,
        A_CLASS_COUNTER_MEASURE_DROPPER = 0x13,
        A_CLASS_SCANNER = 0x14,
        A_CLASS_LIGHT = 0x15,
        A_CLASS_TRACTOR = 0x16,
        A_CLASS_ATTACHED_FX = 0x17,
        A_CLASS_INTERNAL_FX = 0x18,
        A_CLASS_REPAIR_DROID = 0x19,
        A_CLASS_REPAIR_KIT = 0x1a,
        A_CLASS_SHIELD_BATTERY = 0x1b,
        A_CLASS_CLOAKING_DEVICE = 0x1c,
        A_CLASS_TRADE_LANE = 0x1d,
        A_CLASS_PROJECTILE = 0x1e,
        A_CLASS_MUNITION = 0x1f,
        A_CLASS_MINE = 0x20,
        A_CLASS_COUNTER_MEASURE = 0x21,
        A_CLASS_ARMOR = 0x22
    };

    // The callback of the Enum functions. Return true to continue.
    struct CArchEnumerator  // retail: ArchEnumerator
    {
        virtual bool Enumerate(CRootArchetype* record) = 0;
    };

    // The client's part of an archetype, implemented in freelancer.exe (Common/CliArch.h).
    struct ICliObj
    {
        virtual void AddRef() = 0;
        virtual void Release() = 0;
        virtual bool Read(INIReader* reader) = 0;
        virtual void ReadLODSection(INIReader* reader) = 0;
        virtual void Redefine(ICliObj* donor) = 0;
        virtual void Bind(CRootArchetype* record) = 0;
        virtual void FreeResources() = 0;
        virtual void Inherit(ICliObj* donor) = 0;
        virtual unsigned long Load(int loadMode) = 0;
        virtual ~ICliObj() {}
        virtual void RealizeMaterials() = 0;
        virtual void ReleaseResources() = 0;
        virtual void LoadHitEffects() = 0;
        virtual void ReleaseHitEffects() = 0;
    };

    // A null companion is skipped.
    void CliObjFreeResources(ICliObj* companion);
    void CliObjInherit(ICliObj* companion, ICliObj* donor);
    unsigned long CliObjLoad(ICliObj* companion, int loadMode);

    // The common part of all archetypes.
    struct COMMON_API CRootArchetype  // retail: Root
    {
    public:
        explicit CRootArchetype(ICliObj* companion = nullptr);
        virtual ~CRootArchetype();

        CRootArchetype(const CRootArchetype& other);

        // For the "inherit" key.
        const CRootArchetype& operator=(const CRootArchetype& other);

        // Reads one key of the section. False for an unknown key.
        virtual bool Read(INIReader& reader);  // retail: read

        virtual void Redefine(const CRootArchetype& other);  // retail: redefine

        // Loads the mesh and, unless it is a .sph file, its .sur file. LoadCount counts every call,
        // also a failed one.
        virtual bool Load();  // retail: load

        virtual AClassType GetClassType() const;  // retail: get_class_type

        bool IsLoaded() const;  // retail: is_loaded
        long GetEngineIndex() const { return EngineIndex; }  // retail: get_engine_index
        int GetScriptIndex() const { return AnimIndex; }  // retail: get_script_index
        GameArchetypeID GetID() const { return (GameArchetypeID)Nickname.ID; }  // retail: get_id
        void AddRef();
        int Release();
        int GetRef() const;
        const PhyArch::Part* GetPhyPart(unsigned partID) const;  // retail: get_phy_part
        // engineInstance is the EngineObject of the instance; without one the instance stands
        // alone. Returns -1 if the mesh is not loaded.
        long CreateInstance(IEngineInstance* engineInstance) const;  // retail: create_instance

        ICliObj* Companion;
        IDString Nickname;
        CacheString DAArchetype;
        unsigned ObjectType;                // bits of ObjectType
        int IDsName;
        int IDsInfo;
        float HitPts;
        float Mass;
        IDString ExplosionArch;
        float ExplosionResistance;
        float RotationInertiaX;
        float RotationInertiaY;
        float RotationInertiaZ;
        bool RotationInertiaSet;
        bool PhantomPhysics;
        int LoadCount;                      // the number of Load and AddRef calls
        long EngineIndex;                   // -1 while it is not loaded
        int AnimIndex;
        // The contents of the .sur file.
        std::map<unsigned int, PhyArch::Part> PhyParts;

    protected:
        // Reads the .sur file again. False if the mesh is not loaded.
        bool InitPhysicalRepresentation();  // retail: init_physical_representation

        virtual void FreeResources();  // retail: free_resources
        // Frees only the contents of the .sur file.
        void FreePhysicalRepresentation();  // retail: free_physical_representation
    };

    // One "shield_link" line: the shield, its hardpoint and the hardpoints of its generator.
    struct COMMON_API ShieldLink
    {
        ShieldLink();

        IDString ShieldArch;
        unsigned short EquipID;               // counted from CEqObjArchetype::ShieldIDNext
        CacheString Hardpoint;
        std::vector<CacheString> GeneratorHps;
    };

    // One pair of dmg_hp and dmg_obj, or of group_dmg_hp and group_dmg_obj.
    struct COMMON_API DamageObjInfo
    {
        DamageObjInfo();

        CacheString Hardpoint;
        IDString Arch;

        // Compared by Arch only.
        bool operator<(const DamageObjInfo& other) const;
        bool operator==(const DamageObjInfo& other) const;
        bool operator!=(const DamageObjInfo& other) const;
        bool operator>(const DamageObjInfo& other) const;
    };

    // One "fuse" line.
    struct GroupFuse
    {
        IDString Fuse;
        float StartOffset;       // the fuse time at which it starts
        float HitPointThreshold; // the fuse is lit at this number of hit points or less
    };

    struct COMMON_API DamageObjInfoList
    {
        // True if every entry has a hardpoint and an archetype.
        bool IsValid() const;

        std::vector<DamageObjInfo> Items;
    };

    // One [CollisionGroup] of a ship or solar.
    struct COMMON_API CollisionGroup
    {
        CollisionGroup();

        CollisionGroup* Next;
        unsigned short ID;
        CacheString ObjName;                          // "obj"
        // The values of the "type" key.
        enum GroupType : unsigned
        {
            GROUP_TYPE_NONE = 0,   // damage that is not for a collision group
            GROUP_TYPE_FIN = 0x2,
            GROUP_TYPE_TOP_FIN = 0x4,
            GROUP_TYPE_PORT_FIN = 0x8,
            GROUP_TYPE_STARBOARD_FIN = 0x10,
            GROUP_TYPE_PORT_WING = 0x20,
            GROUP_TYPE_STARBOARD_WING = 0x40,
            GROUP_TYPE_MIDDLE_WING = 0x80,
            GROUP_TYPE_ENGINE = 0x100,
            GROUP_TYPE_PORT_ENGINE = 0x200,
            GROUP_TYPE_MIDDLE_ENGINE = 0x400,
            GROUP_TYPE_STARBOARD_ENGINE = 0x800,
            GROUP_TYPE_TOP_ENGINE = 0x1000,
            GROUP_TYPE_BOTTOM_ENGINE = 0x2000,
            GROUP_TYPE_SPOILER = 0x4000,
            GROUP_TYPE_TAIL = 0x8000,
            GROUP_TYPE_PORT_SIDE_PANEL = 0x10000,
            GROUP_TYPE_STARBOARD_SIDE_PANEL = 0x20000,
            GROUP_TYPE_PORT_ARM = 0x40000,
            GROUP_TYPE_STARBOARD_ARM = 0x80000,
        };
        unsigned Type;                                // GroupType, or 1 without a known "type"
        int HitPts;
        bool Separable;
        bool DestroyParent;
        bool RootHealthProxy;
        float ParentImpulse;
        float ChildImpulse;
        float Mass;
        bool RotationInertiaSet;
        float RotationInertiaX;
        float RotationInertiaY;
        float RotationInertiaZ;
        IDString SeparationExplosion;
        IDString DebrisType;
        float ExplosionResistance;
        DamageObjInfoList DmgObjs;                    // dmg_hp and dmg_obj
        DamageObjInfoList GroupDmgObjs;               // group_dmg_hp and group_dmg_obj
        std::vector<GroupFuse> Fuses;
        unsigned LinkedEquipType;
        float LinkedEquipHealth;
    };

    // Reads a [CollisionGroup] and appends it to the groups of owner.
    void ReadCollisionGroup(INIReader& reader, CEqObjArchetype* owner, unsigned short groupID);

}

namespace Archetype
{

    // The packets carry small ids. They count from 1 in the order in which the archetypes are
    // loaded; 0 is no id.
    COMMON_API unsigned short __cdecl LargeIDToSmallID(GameArchetypeID largeID);
    COMMON_API GameArchetypeID __cdecl SmallIDToLargeID(unsigned short smallID);

    void ArchDBDumpNoNickname(const char* kindName);
    // Once for each id.
    void ArchDBDumpMiss(GameArchetypeID nicknameID);
    void ArchDBDumpMiss(const IDString& name);
    void RegisterLargeID(GameArchetypeID largeID);

    // Logs each explosion_arch and separation_explosion that names no [Explosion]. For the time
    // when all files are loaded.
    void CheckExplosionNames();

    // The archetypes of one kind by nickname id. Archetype::Free deletes them, not this class.
    template <typename T>
    class ArchDB
    {
    public:
        // indexIDsIn: Insert gives each record a small id.
        explicit ArchDB(bool indexIDsIn)
            : m_IndexIDs(indexIDsIn)
        {
        }

        ArchDB(const ArchDB&) = delete;
        ArchDB& operator=(const ArchDB&) = delete;

        // False for a nickname id of 0, which is logged, and for a nickname that exists already.
        // The caller then keeps the record.
        bool Insert(T* record, const IDString& nickname, const char* kindName)
        {
            const GameArchetypeID nicknameID = (GameArchetypeID)nickname.ID;
            if (nicknameID == NO_ARCHETYPE_ID)
            {
                ArchDBDumpNoNickname(kindName);
                return false;
            }
            if (!m_Records.insert(std::pair<const GameArchetypeID, T*>(nicknameID, record)).second)
                return false;
            if (m_IndexIDs)
                RegisterLargeID(nicknameID);
            return true;
        }

        // A miss is not logged.
        T* Find(GameArchetypeID nicknameID) const
        {
            typename std::map<GameArchetypeID, T*>::const_iterator found = m_Records.find(nicknameID);
            if (found == m_Records.end())
                return nullptr;
            return found->second;
        }
        T* Find(const char* nickname) const { return Find((GameArchetypeID)CreateID(nickname)); }

        // A miss is logged.
        T* Get(GameArchetypeID nicknameID) const
        {
            T* record = Find(nicknameID);
            if (record == nullptr)
                ArchDBDumpMiss(nicknameID);
            return record;
        }
        T* Get(const IDString& name) const
        {
            T* record = Find((GameArchetypeID)name.ID);
            if (record == nullptr)
                ArchDBDumpMiss(name);
            return record;
        }

        // Does not delete the records.
        void Clear() { m_Records.clear(); }

        unsigned Size() const { return (unsigned)m_Records.size(); }

        // The id at index in the order of the ids, 0 if there is none.
        GameArchetypeID KeyAt(unsigned index) const
        {
            if (index >= Size())
                return NO_ARCHETYPE_ID;
            unsigned count = 0;
            for (const auto& [id, record] : m_Records)
            {
                if (count == index)
                    return id;
                count += 1;
            }
            return NO_ARCHETYPE_ID;
        }

        // fn may delete the record.
        void ForEach(void (*fn)(T* record)) const
        {
            if (fn == nullptr)
                return;
            for (const auto& [id, record] : m_Records)
                fn(record);
        }

        // In the order of the ids, until Enumerate returns false.
        void Enumerate(CArchEnumerator* enumerator) const
        {
            for (const auto& [id, record] : m_Records)
            {
                if (!enumerator->Enumerate(record))
                    return;
            }
        }

    private:
        std::map<GameArchetypeID, T*> m_Records;
        bool m_IndexIDs;
    };

    extern ArchDB<CRootArchetype> g_SimpleDB;
    extern ArchDB<CShipArchetype> g_ShipDB;
    extern ArchDB<CSolarArchetype> g_SolarDB;
    extern ArchDB<CEquipmentArchetype> g_EquipmentDB;
    extern ArchDB<CAsteroidArchetype> g_AsteroidDB;
    extern ArchDB<CDynamicAsteroidArchetype> g_DynamicAsteroidDB;
    extern ArchDB<MotorData> g_MotorDB;

    extern std::map<unsigned, Explosion> g_ExplosionDB;

    // A miss is logged, except by GetExplosion.
    COMMON_API CShipArchetype* __cdecl GetShip(GameArchetypeID nicknameID);
    COMMON_API CShipArchetype* __cdecl GetShipByName(const IDString& name);
    COMMON_API CSolarArchetype* __cdecl GetSolar(GameArchetypeID nicknameID);
    COMMON_API CSolarArchetype* __cdecl GetSolarByName(const IDString& name);
    COMMON_API CEquipmentArchetype* __cdecl GetEquipment(GameArchetypeID nicknameID);
    COMMON_API CEquipmentArchetype* __cdecl GetEquipmentByName(const IDString& name);
    // Most units of this munition, mine or countermeasure a ship carries: its ammo_limit, else
    // MaxPlayerAmmo of g_GameConsts, also for an unknown ID. Not in the original.
    COMMON_API int __cdecl GetAmmoLimit(GameArchetypeID nicknameID);
    COMMON_API CRootArchetype* __cdecl GetSimple(GameArchetypeID nicknameID);
    COMMON_API CRootArchetype* __cdecl GetSimpleByName(const IDString& name);
    COMMON_API CAsteroidArchetype* __cdecl GetAsteroid(GameArchetypeID nicknameID);
    COMMON_API CAsteroidArchetype* __cdecl GetAsteroidByName(const IDString& name);
    COMMON_API CDynamicAsteroidArchetype* __cdecl GetDynamicAsteroid(GameArchetypeID nicknameID);
    COMMON_API CDynamicAsteroidArchetype* __cdecl GetDynamicAsteroidByName(const IDString& name);
    COMMON_API const MotorData* __cdecl GetMotor(GameArchetypeID nicknameID);
    COMMON_API Explosion* __cdecl GetExplosion(const IDString& name);

    COMMON_API void __cdecl EnumShips(CArchEnumerator* enumerator);
    COMMON_API void __cdecl EnumSolars(CArchEnumerator* enumerator);
    COMMON_API void __cdecl EnumEquipment(CArchEnumerator* enumerator);
    COMMON_API void __cdecl EnumSimples(CArchEnumerator* enumerator);
    COMMON_API void __cdecl EnumAsteroids(CArchEnumerator* enumerator);
    COMMON_API void __cdecl EnumDynamicAsteroids(CArchEnumerator* enumerator);

    // The id at index of the archetypes of one class, in the order of the ids, and their number.
    COMMON_API GameArchetypeID __cdecl GetID(AClassType classType, unsigned index);  // retail: GetId
    COMMON_API unsigned __cdecl GetIDCount(AClassType classType);  // retail: GetIdCount

    // An error line with the section of an archetype whose DA_archetype cannot be loaded, once for
    // each archetype. An archetype without DA_archetype is no error.
    COMMON_API void __cdecl ReportMissingModel(const CRootArchetype& arch);

    // The hit points of a ship, a solar or equipment, without the fraction. 1 for any other id.
    COMMON_API int __cdecl GetArchMaxHitPts(GameArchetypeID largeID);

    // Loads the mesh, or takes the one that is already loaded from this path. The .sur file is not
    // read.
    // retail: Load
    COMMON_API bool __cdecl LoadMesh(const char* path, long* engineIndex, int* animIndex);
    // Always returns true. The indices show whether something is missing.
    // retail: Load
    COMMON_API bool __cdecl LoadMesh(IFileSystem* filesys, long* engineIndex, int* animIndex);

    // These return the number of new archetypes. With reload a section with a known nickname
    // changes the existing archetype.
    COMMON_API int __cdecl LoadEquipment(const char* path, bool reload, ICliObjFactory* factory);
    COMMON_API int __cdecl LoadSolar(const char* path, bool reload, ICliObjFactory* factory);
    COMMON_API int __cdecl LoadShips(const char* path, bool reload, ICliObjFactory* factory);
    COMMON_API int __cdecl LoadAsteroids(const char* path, ICliObjFactory* factory);
    COMMON_API int __cdecl LoadSimples(const char* path, bool reload, ICliObjFactory* factory);
    // Reads one [Explosion].
    COMMON_API bool __cdecl LoadExplosion(INIReader& reader, bool reload);
    COMMON_API void __cdecl Free();
    COMMON_API void __cdecl FreeExplosions();
}

// The bit of an ObjectType name, for example "FIGHTER". 0 for an unknown name.
COMMON_API unsigned __cdecl DecodeType(const char* name);

// The kinds of objects.
enum ObjectType : unsigned int
{
    OBJ_NONE = 0x0,
    OBJ_MOON = 0x1,
    OBJ_PLANET = 0x2,
    OBJ_SUN = 0x4,
    OBJ_BLACKHOLE = 0x8,
    OBJ_SATELLITE = 0x10,
    OBJ_DOCKING_RING = 0x20,
    OBJ_JUMP_GATE = 0x40,
    OBJ_TRADELANE_RING = 0x80,
    OBJ_STATION = 0x100,
    OBJ_WAYPOINT = 0x200,
    OBJ_AIRLOCK_GATE = 0x400,
    OBJ_JUMP_HOLE = 0x800,
    OBJ_WEAPONS_PLATFORM = 0x1000,
    OBJ_DESTROYABLE_DEPOT = 0x2000,
    OBJ_NON_TARGETABLE = 0x4000,
    OBJ_MISSION_SATELLITE = 0x8000,
    OBJ_FIGHTER = 0x10000,
    OBJ_FREIGHTER = 0x20000,
    OBJ_GUNBOAT = 0x40000,
    OBJ_CRUISER = 0x80000,
    OBJ_TRANSPORT = 0x100000,
    OBJ_CAPITAL = 0x200000,
    OBJ_MINING = 0x400000,
    OBJ_GUIDED = 0x1000000,
    OBJ_BULLET = 0x2000000,
    OBJ_MINE = 0x4000000,
    OBJ_COUNTERMEASURE = 0x8000000,
    OBJ_LOOT = 0x10000000,
    OBJ_ASTEROID = 0x20000000,
    OBJ_DYNAMIC_ASTEROID = 0x40000000,
    OBJ_DEBRIS = 0x80000000,            // debris in the client
    // OBJ_FIGHTER to OBJ_MINING.
    OBJ_SHIP_MASK = 0x7f0000,
    // The objects that lead to another system.
    OBJ_JUMP_MASK = OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE,
    // OBJ_MOON to OBJ_MISSION_SATELLITE without OBJ_WAYPOINT.
    OBJ_SOLAR_NO_WAYPOINT_MASK = 0xfdff,
};

struct IEngine;

namespace Archetype
{
    // All return name.ID.
    COMMON_API GameArchetypeID __cdecl GetAsteroidID(const IDString& name);
    COMMON_API GameArchetypeID __cdecl GetDynamicAsteroidID(const IDString& name);
    COMMON_API GameArchetypeID __cdecl GetEquipmentID(const IDString& name);
    COMMON_API GameArchetypeID __cdecl GetShipID(const IDString& name);
    COMMON_API GameArchetypeID __cdecl GetSimpleID(const IDString& name);
    COMMON_API GameArchetypeID __cdecl GetSolarID(const IDString& name);
}
