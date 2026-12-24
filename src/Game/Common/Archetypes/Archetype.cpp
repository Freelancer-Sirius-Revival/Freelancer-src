// CRootArchetype, the archetype maps and their Get and Enum functions.
//
// Retail: Common.dll, Common\Archetype.cpp.

#include "Common/Archetype.h"
#include "Common/AsteroidArchetype.h"
#include "Common/Explosion.h"
#include "ArchetypeInternal.h"

#include "Common/Constants.h"
#include "Common/Object.h"
#include "Common/Fuse.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/PhyArch.h"
#include "Common/Universe.h"
#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "ReadFile/ReadFile.h"

#include <cstddef>
#include <list>
#include <map>
#include <math.h>
#include <memory>
#include <set>
#include <vector>

namespace Archetype
{
    namespace
    {
        constexpr int NO_ANIM_SCRIPT = -1;

        // The result of GetID for a class without an ArchDB.
        constexpr GameArchetypeID WRONG_CLASS_ID = (GameArchetypeID)0xFFFFFFFF;

        constexpr int UNKNOWN_ARCH_MAX_HIT_PTS = 1;
    } // namespace

    namespace
    {
        // The names of the hardpoint types in the INI files.
        const NamedValue HP_TYPES[] = {
            {"hp_gun", HP_TYPE_GUN},
            {"hp_shield_generator", HP_TYPE_SHIELD_GENERATOR},
            {"hp_fighter_shield_generator", HP_TYPE_FIGHTER_SHIELD_GENERATOR},
            {"hp_elite_shield_generator", HP_TYPE_ELITE_SHIELD_GENERATOR},
            {"hp_freighter_shield_generator", HP_TYPE_FREIGHTER_SHIELD_GENERATOR},
            {"hp_thruster", HP_TYPE_THRUSTER},
            {"hp_torpedo", HP_TYPE_TORPEDO},
            {"hp_mine_dropper", HP_TYPE_MINE_DROPPER},
            {"hp_turret", HP_TYPE_TURRET},
            {"hp_countermeasure_dropper", HP_TYPE_COUNTERMEASURE_DROPPER},
            {"hp_cargo_pod", HP_TYPE_CARGO_POD},
            {"hp_gun_special_1", HP_TYPE_GUN_SPECIAL1},
            {"hp_gun_special_2", HP_TYPE_GUN_SPECIAL2},
            {"hp_gun_special_3", HP_TYPE_GUN_SPECIAL3},
            {"hp_gun_special_4", HP_TYPE_GUN_SPECIAL4},
            {"hp_gun_special_5", HP_TYPE_GUN_SPECIAL5},
            {"hp_gun_special_6", HP_TYPE_GUN_SPECIAL6},
            {"hp_gun_special_7", HP_TYPE_GUN_SPECIAL7},
            {"hp_gun_special_8", HP_TYPE_GUN_SPECIAL8},
            {"hp_gun_special_9", HP_TYPE_GUN_SPECIAL9},
            {"hp_gun_special_10", HP_TYPE_GUN_SPECIAL10},
            {"hp_turret_special_1", HP_TYPE_TURRET_SPECIAL1},
            {"hp_turret_special_2", HP_TYPE_TURRET_SPECIAL2},
            {"hp_turret_special_3", HP_TYPE_TURRET_SPECIAL3},
            {"hp_turret_special_4", HP_TYPE_TURRET_SPECIAL4},
            {"hp_turret_special_5", HP_TYPE_TURRET_SPECIAL5},
            {"hp_turret_special_6", HP_TYPE_TURRET_SPECIAL6},
            {"hp_turret_special_7", HP_TYPE_TURRET_SPECIAL7},
            {"hp_turret_special_8", HP_TYPE_TURRET_SPECIAL8},
            {"hp_turret_special_9", HP_TYPE_TURRET_SPECIAL9},
            {"hp_turret_special_10", HP_TYPE_TURRET_SPECIAL10},
            {"hp_torpedo_special_1", HP_TYPE_TORPEDO_SPECIAL1},
            {"hp_torpedo_special_2", HP_TYPE_TORPEDO_SPECIAL2},
            {"hp_fighter_shield_special_1", HP_TYPE_FIGHTER_SHIELD_SPECIAL1},
            {"hp_fighter_shield_special_2", HP_TYPE_FIGHTER_SHIELD_SPECIAL2},
            {"hp_fighter_shield_special_3", HP_TYPE_FIGHTER_SHIELD_SPECIAL3},
            {"hp_fighter_shield_special_4", HP_TYPE_FIGHTER_SHIELD_SPECIAL4},
            {"hp_fighter_shield_special_5", HP_TYPE_FIGHTER_SHIELD_SPECIAL5},
            {"hp_fighter_shield_special_6", HP_TYPE_FIGHTER_SHIELD_SPECIAL6},
            {"hp_fighter_shield_special_7", HP_TYPE_FIGHTER_SHIELD_SPECIAL7},
            {"hp_fighter_shield_special_8", HP_TYPE_FIGHTER_SHIELD_SPECIAL8},
            {"hp_fighter_shield_special_9", HP_TYPE_FIGHTER_SHIELD_SPECIAL9},
            {"hp_fighter_shield_special_10", HP_TYPE_FIGHTER_SHIELD_SPECIAL10},
            {"hp_elite_shield_special_1", HP_TYPE_ELITE_SHIELD_SPECIAL1},
            {"hp_elite_shield_special_2", HP_TYPE_ELITE_SHIELD_SPECIAL2},
            {"hp_elite_shield_special_3", HP_TYPE_ELITE_SHIELD_SPECIAL3},
            {"hp_elite_shield_special_4", HP_TYPE_ELITE_SHIELD_SPECIAL4},
            {"hp_elite_shield_special_5", HP_TYPE_ELITE_SHIELD_SPECIAL5},
            {"hp_elite_shield_special_6", HP_TYPE_ELITE_SHIELD_SPECIAL6},
            {"hp_elite_shield_special_7", HP_TYPE_ELITE_SHIELD_SPECIAL7},
            {"hp_elite_shield_special_8", HP_TYPE_ELITE_SHIELD_SPECIAL8},
            {"hp_elite_shield_special_9", HP_TYPE_ELITE_SHIELD_SPECIAL9},
            {"hp_elite_shield_special_10", HP_TYPE_ELITE_SHIELD_SPECIAL10},
            {"hp_freighter_shield_special_1", HP_TYPE_FREIGHTER_SHIELD_SPECIAL1},
            {"hp_freighter_shield_special_2", HP_TYPE_FREIGHTER_SHIELD_SPECIAL2},
            {"hp_freighter_shield_special_3", HP_TYPE_FREIGHTER_SHIELD_SPECIAL3},
            {"hp_freighter_shield_special_4", HP_TYPE_FREIGHTER_SHIELD_SPECIAL4},
            {"hp_freighter_shield_special_5", HP_TYPE_FREIGHTER_SHIELD_SPECIAL5},
            {"hp_freighter_shield_special_6", HP_TYPE_FREIGHTER_SHIELD_SPECIAL6},
            {"hp_freighter_shield_special_7", HP_TYPE_FREIGHTER_SHIELD_SPECIAL7},
            {"hp_freighter_shield_special_8", HP_TYPE_FREIGHTER_SHIELD_SPECIAL8},
            {"hp_freighter_shield_special_9", HP_TYPE_FREIGHTER_SHIELD_SPECIAL9},
            {"hp_freighter_shield_special_10", HP_TYPE_FREIGHTER_SHIELD_SPECIAL10},
        };
    } // namespace

    namespace CmnArchetype
    {
        CEquipmentArchetype* LookupLootAppearance(const char* name)
        {
            IDString key;
            key.ID = CreateID(name);
            return GetEquipmentByName(key);
        }

        bool ReadHPType(INIReader& reader, unsigned index, const IDString& nickname, const char* effect,
                        unsigned* outValue)
        {
            const char* const name = reader.GetValueString(index);
            const NamedValue* const type = FindNamedValue(HP_TYPES, name);
            if (type != nullptr)
            {
                *outValue = type->Value;
                return true;
            }
            g_Fdump(FDUMP_ERROR,
                    "%s(%d) : *** ERROR: %s: [%s] %s names %s %s, which does not exist; %s\n",
                    __FILE__, __LINE__, reader.GetFileName(), reader.GetHeaderPtr(),
                    nickname.GetLogString(), reader.GetNamePtr(), name, effect);
            return false;
        }

        GroupFuse ReadGroupFuse(INIReader& reader)
        {
            GroupFuse fuse;
            fuse.Fuse.ID = CreateNicknameID(reader.GetValueString(0));
            fuse.StartOffset = reader.GetValueFloat(1);
            fuse.HitPointThreshold = reader.GetValueFloat(2);
            return fuse;
        }

        HPAttachmentType HPTypeFromID(unsigned nicknameID)
        {
            static std::map<unsigned, HPAttachmentType> s_TypesByID;
            if (s_TypesByID.empty())
            {
                for (const NamedValue& type : HP_TYPES)
                    s_TypesByID[CreateID(type.Name)] = (HPAttachmentType)type.Value;
            }

            const std::map<unsigned, HPAttachmentType>::const_iterator found = s_TypesByID.find(nicknameID);
            return found != s_TypesByID.end() ? found->second : HP_TYPE_NONE;
        }

        bool ReadLootAppearance(INIReader& reader, CEquipmentArchetype*& out)
        {
            if (!reader.IsValue("loot_appearance"))
                return false;
            out = LookupLootAppearance(reader.GetValueString());
            return true;
        }

        bool ReadRotationInertia(INIReader& reader, const char* owner, float& outX, float& outY, float& outZ)
        {
            const float x = reader.GetValueFloat(0);
            const float y = reader.GetValueFloat(1);
            const float z = reader.GetValueFloat(2);
            if (!(x > 0.0f && y > 0.0f && z > 0.0f))
            {
                g_Fdump(FDUMP_ERROR,
                        "%s(%d) : *** ERROR: %s: [%s] rotation_inertia of %s needs three values above 0; "
                        "the line is ignored\n",
                        __FILE__, __LINE__, reader.GetFileName(), reader.GetHeaderPtr(), owner);
                return false;
            }
            outX = x;
            outY = y;
            outZ = z;
            return true;
        }

        void CliObjAddRef(ICliObj* companion)
        {
            if (companion == nullptr)
                return;

            companion->AddRef();
        }

        void CliObjRelease(ICliObj* companion)
        {
            if (companion == nullptr)
                return;

            companion->Release();
        }
    }

    namespace
    {
        // Both tables stay when the archetypes are freed.
        std::map<GameArchetypeID, unsigned short> s_LargeToSmall;
        std::vector<GameArchetypeID> s_SmallToLarge;

        // The archetypes that an error line has named.
        std::set<unsigned> s_ReportedMisses;
        std::set<unsigned> s_ReportedModels;
    } // namespace

    // Small ids start at 1.
    void RegisterLargeID(GameArchetypeID largeID)
    {
        std::map<GameArchetypeID, unsigned short>::iterator existing = s_LargeToSmall.find(largeID);
        if (existing != s_LargeToSmall.end())
            return;

        s_SmallToLarge.push_back(largeID);
        unsigned short smallID = (unsigned short)s_SmallToLarge.size();
        s_LargeToSmall.insert(std::pair<GameArchetypeID, unsigned short>(largeID, smallID));
    }

    void ArchDBDumpNoNickname(const char* kindName)
    {
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: Loaded '%s' has no nickname .. not adding to database.\n",
              __FILE__, __LINE__, kindName);
    }

    void ArchDBDumpMiss(GameArchetypeID nicknameID)
    {
        if (!s_ReportedMisses.insert((unsigned)nicknameID).second)
            return;
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: ArchDB::Get(%s) failed",
              __FILE__, __LINE__, FormatLogID((unsigned int)nicknameID, true));
    }

    void ArchDBDumpMiss(const IDString& name)
    {
        if (!s_ReportedMisses.insert(name.ID).second)
            return;
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: ArchDB::Get(%s) failed. ID=%d",
              __FILE__, __LINE__, name.GetLogString(), name.ID);
    }

    ArchDB<CRootArchetype> g_SimpleDB(true);
    ArchDB<CShipArchetype> g_ShipDB(true);
    ArchDB<CSolarArchetype> g_SolarDB(true);
    ArchDB<CEquipmentArchetype> g_EquipmentDB(true);
    ArchDB<CAsteroidArchetype> g_AsteroidDB(true);
    ArchDB<CDynamicAsteroidArchetype> g_DynamicAsteroidDB(true);
    ArchDB<MotorData> g_MotorDB(true);

    // Retail: 0x062f94e0
    unsigned short __cdecl LargeIDToSmallID(GameArchetypeID largeID)
    {
        std::map<GameArchetypeID, unsigned short>::const_iterator found = s_LargeToSmall.find(largeID);
        if (found == s_LargeToSmall.end())
            return 0;
        return found->second;
    }

    // Retail: 0x062f9530
    GameArchetypeID __cdecl SmallIDToLargeID(unsigned short smallID)
    {
        if (smallID == 0)
            return NO_ARCHETYPE_ID;

        unsigned count = (unsigned)s_SmallToLarge.size();
        if (smallID > count)
            return NO_ARCHETYPE_ID;

        return s_SmallToLarge[smallID - 1];
    }

    namespace
    {
        const NamedValue OBJECT_TYPES[] = {
            { "NONE", OBJ_NONE },
            { "MOON", OBJ_MOON },
            { "PLANET", OBJ_PLANET },
            { "SUN", OBJ_SUN },
            { "ASTEROID", OBJ_ASTEROID },
            { "BLACKHOLE", OBJ_BLACKHOLE },
            { "SATELLITE", OBJ_SATELLITE },
            { "DOCKING_RING", OBJ_DOCKING_RING },
            { "JUMP_GATE", OBJ_JUMP_GATE },
            { "JUMP_HOLE", OBJ_JUMP_HOLE },
            { "WEAPONS_PLATFORM", OBJ_WEAPONS_PLATFORM },
            { "DESTROYABLE_DEPOT", OBJ_DESTROYABLE_DEPOT },
            { "NON_TARGETABLE", OBJ_NON_TARGETABLE },
            { "MISSION_SATELLITE", OBJ_MISSION_SATELLITE },
            { "AIRLOCK_GATE", OBJ_AIRLOCK_GATE },
            { "TRADELANE_RING", OBJ_TRADELANE_RING },
            { "STATION", OBJ_STATION },
            { "WAYPOINT", OBJ_WAYPOINT },
            { "FIGHTER", OBJ_FIGHTER },
            { "FREIGHTER", OBJ_FREIGHTER },
            { "GUNBOAT", OBJ_GUNBOAT },
            { "CRUISER", OBJ_CRUISER },
            { "TRANSPORT", OBJ_TRANSPORT },
            { "CAPITAL", OBJ_CAPITAL },
            { "MINING", OBJ_MINING },
            { "GUIDED", OBJ_GUIDED },
            { "MINE", OBJ_MINE },
            { "LOOT", OBJ_LOOT },
            { "BULLET", OBJ_BULLET },
        };

        bool CliObjRead(ICliObj* companion, INIReader& reader)
        {
            if (companion == nullptr)
                return false;

            return companion->Read(&reader);
        }

        void CliObjRedefineCompanion(ICliObj* companion, ICliObj* donor)
        {
            if (companion == nullptr)
                return;

            companion->Redefine(donor);
        }
    } // namespace

}  // namespace Archetype

// Retail: 0x062ef3d0
unsigned __cdecl DecodeType(const char* name)
{
    const Archetype::NamedValue* const type = Archetype::FindNamedValue(Archetype::OBJECT_TYPES, name);
    if (type != nullptr)
        return type->Value;

    g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: unknown OBJECT_TYPE = '%s'\n",
          __FILE__, __LINE__, name);
    return 0;
}

namespace Archetype
{
    void CliObjFreeResources(ICliObj* companion)
    {
        if (companion == nullptr)
            return;

        companion->FreeResources();
    }

    void CliObjInherit(ICliObj* companion, ICliObj* donor)
    {
        if (companion == nullptr)
            return;

        companion->Inherit(donor);
    }

    unsigned long CliObjLoad(ICliObj* companion, int loadMode)
    {
        if (companion == nullptr)
            return 0;

        return companion->Load(loadMode);
    }

    // Retail: 0x062efff0
    CRootArchetype::CRootArchetype(ICliObj* companion)
        : Companion(companion)
        , ObjectType(0)
        , IDsName(0)
        , IDsInfo(0)
        , HitPts(100.0f)
        , Mass(1.0f)
        , ExplosionResistance(1.0f)
        , RotationInertiaX(0.0f)
        , RotationInertiaY(0.0f)
        , RotationInertiaZ(0.0f)
        , RotationInertiaSet(false)
        , PhantomPhysics(false)
        , LoadCount(0)
        , EngineIndex(INVALID_ARCHETYPE_INDEX)
        , AnimIndex(NO_ANIM_SCRIPT)
    {
        Nickname.Clear();
        DAArchetype.Clear();
        ExplosionArch.Clear();
    }

    // Retail: 0x062f01f0
    CRootArchetype::CRootArchetype(const CRootArchetype& other)
    {
        Companion = nullptr;
        operator=(other);
    }

    CRootArchetype::~CRootArchetype()
    {
        if (Companion != nullptr)
            Companion->Release();
    }

    // Unknown keys go to the client's companion. mission_property has no effect.
    bool CRootArchetype::Read(INIReader& reader)
    {
        if (reader.IsValue("nickname"))
        {
            Nickname.ID = CreateNicknameID(reader.GetValueString(0));
            return true;
        }

        if (reader.IsValue("DA_archetype") || reader.IsValue("attachment_archetype"))
        {
            DAArchetype.Value = StringAlloc(reader.GetValueString(0), true);
            return true;
        }

        if (reader.IsValue("type"))
        {
            ObjectType = DecodeType(reader.GetValueString(0));
            return true;
        }

        if (reader.IsValue("ids_name"))
        {
            IDsName = reader.GetValueInt(0);
            return true;
        }

        if (reader.IsValue("ids_info"))
        {
            IDsInfo = reader.GetValueInt(0);
            return true;
        }

        if (reader.IsValue("explosion_arch"))
        {
            ExplosionArch.ID = CreateNicknameID(reader.GetValueString(0));
            return true;
        }

        if (reader.IsValue("explosion_resistance"))
        {
            ExplosionResistance = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("hit_pts"))
        {
            HitPts = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("mass"))
        {
            Mass = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("rotation_inertia"))
        {
            if (ReadRotationInertia(reader, Nickname.GetLogString(), RotationInertiaX, RotationInertiaY,
                                    RotationInertiaZ))
                RotationInertiaSet = true;
            return true;
        }

        if (reader.IsValue("phantom_physics"))
        {
            PhantomPhysics = reader.GetValueBool(0);
            return true;
        }

        if (reader.IsValue("mission_property"))
            return true;

        return CliObjRead(Companion, reader);
    }

    // The nickname and the mesh stay.
    void CRootArchetype::Redefine(const CRootArchetype& other)
    {
        CliObjRedefineCompanion(Companion, other.Companion);

        IDsName = other.IDsName;
        IDsInfo = other.IDsInfo;
        HitPts = other.HitPts;
        ExplosionArch.ID = other.ExplosionArch.ID;
        ExplosionResistance = other.ExplosionResistance;
        Mass = other.Mass;
        RotationInertiaX = other.RotationInertiaX;
        RotationInertiaY = other.RotationInertiaY;
        RotationInertiaZ = other.RotationInertiaZ;
    }

    // The engine and animation handles are copied without a new reference.
    const CRootArchetype& CRootArchetype::operator=(const CRootArchetype& other)
    {
        CliObjRelease(Companion);
        Companion = other.Companion;
        CliObjAddRef(Companion);

        PhyParts = other.PhyParts;

        Nickname = other.Nickname;
        DAArchetype = other.DAArchetype;
        ObjectType = other.ObjectType;
        IDsName = other.IDsName;
        IDsInfo = other.IDsInfo;
        HitPts = other.HitPts;
        Mass = other.Mass;
        ExplosionArch = other.ExplosionArch;
        ExplosionResistance = other.ExplosionResistance;
        RotationInertiaX = other.RotationInertiaX;
        RotationInertiaY = other.RotationInertiaY;
        RotationInertiaZ = other.RotationInertiaZ;
        RotationInertiaSet = other.RotationInertiaSet;
        PhantomPhysics = other.PhantomPhysics;
        LoadCount = other.LoadCount;
        EngineIndex = other.EngineIndex;
        AnimIndex = other.AnimIndex;

        return *this;
    }

    // Retail: 0x062efd80
    bool __cdecl LoadMesh(IFileSystem* filesys, long* engineIndex, int* animIndex)
    {
        IAnimation2* anim = DALib::g_Anim;
        if (anim != nullptr && animIndex != nullptr && *animIndex == NO_ANIM_SCRIPT)
        {
            *animIndex = (int)(ptrdiff_t)anim->OpenScript(filesys);
        }

        if (engineIndex == nullptr)
            return true;

        char pathBuf[0x100];
        filesys->GetFileSysPath(pathBuf, sizeof(pathBuf));
        NameKey name = MakeNameKey(pathBuf);
        *engineIndex = DALib::g_Engine->FindArchetype(&name);
        if (*engineIndex == INVALID_ARCHETYPE_INDEX)
        {
            *engineIndex = DALib::g_Engine->CreateArchetypeHandle(&name, filesys);
        }
        return true;
    }

    // Without animIndex a mesh that is already loaded needs no file.
    // Retail: 0x062efe40
    bool __cdecl LoadMesh(const char* path, long* engineIndex, int* animIndex)
    {
        if (engineIndex != nullptr && animIndex == nullptr)
        {
            NameKey name = MakeNameKey(path);
            *engineIndex = DALib::g_Engine->FindArchetype(&name);
            if (*engineIndex != INVALID_ARCHETYPE_INDEX)
                return true;
        }

        FileSystemDesc desc;
        desc.Init(path, "FileSystem");

        IFileSystem* filesys = nullptr;
        if (DALib::g_DataFileSystem->CreateInstance(&desc, reinterpret_cast<void**>(&filesys)) != 0)
        {
            g_Fdump(FDUMP_WARNING,
                  "%s(%d) : *** WARNING: failed to open archetype (%s) file system\n",
                  __FILE__, __LINE__, path);
            return false;
        }

        LoadMesh(filesys, engineIndex, animIndex);

        filesys->Release();
        return true;
    }

    void __cdecl ReportMissingModel(const CRootArchetype& arch)
    {
        const char* const path = arch.DAArchetype.Value;
        if (path[0] == '\0' || !s_ReportedModels.insert(arch.Nickname.ID).second)
            return;
        g_Fdump(FDUMP_ERROR,
                "%s(%d) : *** ERROR: [%s] %s names DA_archetype %s, which cannot be loaded; it has no "
                "model\n",
                __FILE__, __LINE__, SectionNameOf(arch.GetClassType()), arch.Nickname.GetLogString(), path);
    }

    // False if the mesh was loaded before.
    bool CRootArchetype::Load()
    {
        bool loaded = false;
        if (EngineIndex == INVALID_ARCHETYPE_INDEX)
        {
            const char* path = DAArchetype.Value;
            if (path[0] != '\0')
            {
                loaded = LoadMesh(path, &EngineIndex, &AnimIndex);
                if (!loaded)
                {
                    ReportMissingModel(*this);
                    LoadCount += 1;
                    return false;
                }
                InitPhysicalRepresentation();
            }
        }

        LoadCount += 1;
        return loaded;
    }

    // Retail: 0x062f0be0
    bool CRootArchetype::InitPhysicalRepresentation()
    {
        if (EngineIndex == INVALID_ARCHETYPE_INDEX)
            return false;

        const char* path = DAArchetype.Value;
        char drive[4];
        char dir[MAX_PATH];
        char name[256];
        char ext[256];
        char surPath[MAX_PATH];
        _splitpath(path, drive, dir, name, ext);
        if (CallDacomStricmp(ext, ".sph") == 0)
            return true;

        _makepath(surPath, drive, dir, name, "sur");
        return PhyArch::LoadSurfaces(surPath, PhyParts);
    }

    // Retail: 0x062f0c90
    void CRootArchetype::FreePhysicalRepresentation()
    {
        PhyParts.clear();
    }

    AClassType CRootArchetype::GetClassType() const
    {
        return A_CLASS_ROOT;
    }

    bool CRootArchetype::IsLoaded() const
    {
        return EngineIndex != INVALID_ARCHETYPE_INDEX;
    }

    const PhyArch::Part* CRootArchetype::GetPhyPart(unsigned partID) const
    {
        std::map<unsigned int, PhyArch::Part>::const_iterator it = PhyParts.find(partID);
        if (it == PhyParts.end())
            return nullptr;
        return &it->second;
    }

    // Retail: 0x062f05d0
    long CRootArchetype::CreateInstance(IEngineInstance* engineInstance) const
    {
        if (EngineIndex != INVALID_ARCHETYPE_INDEX)
        {
            return DALib::g_Engine->CreateInstance(EngineIndex, engineInstance);
        }

        const char* path = DAArchetype.Value;
        if (path[0] == '\0')
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: Cannot create_instance(). Archetype (%s) has no file assigned. NOT IGNORABLE!\n",
                  __FILE__, __LINE__, Nickname.GetLogString());
            return INVALID_INSTANCE_INDEX;
        }
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: Cannot create_instance(). Archetype (%s) file isn't loaded/valid: %s.  NOT IGNORABLE!\n",
              __FILE__, __LINE__, Nickname.GetLogString(), path);
        return INVALID_INSTANCE_INDEX;
    }

    void CRootArchetype::AddRef()
    {
        ++LoadCount;
    }

    int CRootArchetype::GetRef() const
    {
        return LoadCount;
    }

    // The archetype stays in its map.
    // Retail: 0x062f0d50
    int CRootArchetype::Release()
    {
        const int count = LoadCount - 1;
        LoadCount = count;
        if (count == 0)
            FreeResources();
        return count;
    }

    // Retail: 0x062f0af0
    void CRootArchetype::FreeResources()
    {
        if (AnimIndex != NO_ANIM_SCRIPT)
        {
            DALib::g_Anim->CloseScript((void*)(ptrdiff_t)AnimIndex);
            AnimIndex = NO_ANIM_SCRIPT;
        }

        if (EngineIndex != INVALID_ARCHETYPE_INDEX)
            DALib::g_Engine->ReleaseHandle(EngineIndex);

        PhyParts.clear();

        EngineIndex = INVALID_ARCHETYPE_INDEX;

        CliObjFreeResources(Companion);
    }

    CShipArchetype* __cdecl GetShip(GameArchetypeID nicknameID)
    {
        return g_ShipDB.Get(nicknameID);
    }

    CShipArchetype* __cdecl GetShipByName(const IDString& name)
    {
        return g_ShipDB.Get(name);
    }

    CSolarArchetype* __cdecl GetSolar(GameArchetypeID nicknameID)
    {
        return g_SolarDB.Get(nicknameID);
    }

    CSolarArchetype* __cdecl GetSolarByName(const IDString& name)
    {
        return g_SolarDB.Get(name);
    }

    CEquipmentArchetype* __cdecl GetEquipment(GameArchetypeID nicknameID)
    {
        return g_EquipmentDB.Get(nicknameID);
    }

    CEquipmentArchetype* __cdecl GetEquipmentByName(const IDString& name)
    {
        return g_EquipmentDB.Get(name);
    }

    int __cdecl GetAmmoLimit(GameArchetypeID nicknameID)
    {
        // Find, because Get logs an ID that is no equipment.
        const CEquipmentArchetype* const equip = g_EquipmentDB.Find(nicknameID);
        if (equip == nullptr)
            return g_GameConsts.MaxPlayerAmmo;

        switch (equip->GetClassType())
        {
        case A_CLASS_MUNITION:
        case A_CLASS_MINE:
        case A_CLASS_COUNTER_MEASURE:
        {
            const int limit = static_cast<const CProjectileArchetype*>(equip)->AmmoLimit;
            return limit != AMMO_LIMIT_DEFAULT ? limit : g_GameConsts.MaxPlayerAmmo;
        }
        default:
            return g_GameConsts.MaxPlayerAmmo;
        }
    }

    CRootArchetype* __cdecl GetSimple(GameArchetypeID nicknameID)
    {
        return g_SimpleDB.Get(nicknameID);
    }

    CRootArchetype* __cdecl GetSimpleByName(const IDString& name)
    {
        return g_SimpleDB.Get(name);
    }

    CAsteroidArchetype* __cdecl GetAsteroid(GameArchetypeID nicknameID)
    {
        return g_AsteroidDB.Get(nicknameID);
    }

    CAsteroidArchetype* __cdecl GetAsteroidByName(const IDString& name)
    {
        return g_AsteroidDB.Get(name);
    }

    CDynamicAsteroidArchetype* __cdecl GetDynamicAsteroid(GameArchetypeID nicknameID)
    {
        return g_DynamicAsteroidDB.Get(nicknameID);
    }

    CDynamicAsteroidArchetype* __cdecl GetDynamicAsteroidByName(const IDString& name)
    {
        return g_DynamicAsteroidDB.Get(name);
    }

    const MotorData* __cdecl GetMotor(GameArchetypeID nicknameID)
    {
        return g_MotorDB.Get(nicknameID);
    }

    // Retail: 0x0630bd10
    Explosion* __cdecl GetExplosion(const IDString& name)
    {
        std::map<unsigned, Explosion>::iterator found = g_ExplosionDB.find(name.ID);
        if (found == g_ExplosionDB.end())
            return nullptr;
        return &found->second;
    }

    // Retail: 0x062f3310
    void __cdecl EnumShips(CArchEnumerator* enumerator)
    {
        g_ShipDB.Enumerate(enumerator);
    }

    // Retail: 0x062f3dc0
    void __cdecl EnumSolars(CArchEnumerator* enumerator)
    {
        g_SolarDB.Enumerate(enumerator);
    }

    // Retail: 0x062f9690
    void __cdecl EnumEquipment(CArchEnumerator* enumerator)
    {
        g_EquipmentDB.Enumerate(enumerator);
    }

    // Retail: 0x062f12e0
    void __cdecl EnumSimples(CArchEnumerator* enumerator)
    {
        g_SimpleDB.Enumerate(enumerator);
    }

    // Retail: 0x062fa8a0
    void __cdecl EnumAsteroids(CArchEnumerator* enumerator)
    {
        g_AsteroidDB.Enumerate(enumerator);
    }

    // Retail: 0x062fa910
    void __cdecl EnumDynamicAsteroids(CArchEnumerator* enumerator)
    {
        g_DynamicAsteroidDB.Enumerate(enumerator);
    }

    // Retail: 0x062efba0
    GameArchetypeID __cdecl GetID(AClassType classType, unsigned index)
    {
        switch (classType)
        {
        case A_CLASS_ROOT:             return g_SimpleDB.KeyAt(index);
        case A_CLASS_SOLAR:            return g_SolarDB.KeyAt(index);
        case A_CLASS_SHIP:             return g_ShipDB.KeyAt(index);
        case A_CLASS_ASTEROID:         return g_AsteroidDB.KeyAt(index);
        case A_CLASS_DYNAMIC_ASTEROID:  return g_DynamicAsteroidDB.KeyAt(index);
        case A_CLASS_EQUIPMENT:        return g_EquipmentDB.KeyAt(index);
        default:                     return WRONG_CLASS_ID;
        }
    }

    // Retail: 0x062efb40
    unsigned __cdecl GetIDCount(AClassType classType)
    {
        switch (classType)
        {
        case A_CLASS_ROOT:             return g_SimpleDB.Size();
        case A_CLASS_SOLAR:            return g_SolarDB.Size();
        case A_CLASS_SHIP:             return g_ShipDB.Size();
        case A_CLASS_ASTEROID:         return g_AsteroidDB.Size();
        case A_CLASS_DYNAMIC_ASTEROID:  return g_DynamicAsteroidDB.Size();
        case A_CLASS_EQUIPMENT:        return g_EquipmentDB.Size();
        default:                     return 0;
        }
    }

    // Retail: 0x062f9570
    int __cdecl GetArchMaxHitPts(GameArchetypeID largeID)
    {
        // Only the last lookup logs a miss.
        const CRootArchetype* record = g_ShipDB.Find(largeID);
        if (record == nullptr)
            record = g_SolarDB.Find(largeID);
        if (record == nullptr)
            record = g_EquipmentDB.Get(largeID);

        return record != nullptr ? (int)record->HitPts : UNKNOWN_ARCH_MAX_HIT_PTS;
    }
}
