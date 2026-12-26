// The live asteroids and mines of the asteroid fields on the server.
//
// Retail: Server.dll, Server\Space\SrvAsteroid.cpp.

#include "Server/Pub.h"
#include "Common/Hierarchy.h"
#include "Common/PhySys.h"
#include "Common/AsteroidSystem.h"
#include "Server/PlayerData.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/Universe.h"
#include "Common/Reputation.h"
#include "Server/StarSystem.h"
#include "SrvGameObject.h"
#include "Common/IObjDB.h"
#include "DALib/DALib.h"
#include "RPC/IClient.h"
#include "../ServerInternal.h"
#include <windows.h>
#include <cstring>
#include <cmath>
#include <list>
#include <map>

// s_SrvAsteroidSystems has the systems that are loaded, a system has its fields, a field has the
// cubes with live objects, and a cube has the server objects for them.

namespace SrvAsteroid
{
// Types and helpers local to this file.
namespace
{

typedef std::map<unsigned int, SrvAsteroidSystem> SrvAsteroidSystemMap;

SrvAsteroidSystemMap s_SrvAsteroidSystems;
constexpr int DEFAULT_CUBE_SIZE = 250;

} // namespace

// Counts the references to the system.
// Retail: 0x06d032b0
void SrvAsteroid_LoadSystem(unsigned int systemID, const char* path)
{
    SrvAsteroidSystemMap::iterator it = s_SrvAsteroidSystems.find(systemID);
    if (it != s_SrvAsteroidSystems.end())
    {
        ++it->second.m_RefCount;
        return;
    }
    SrvAsteroidSystem& system = s_SrvAsteroidSystems[systemID];
    ++system.m_RefCount;
    system.m_SystemID = systemID;
    system.Load(path);
}

// The last call frees the system.
// Retail: 0x06d03410
void SrvAsteroid_UnloadSystem(unsigned int systemID)
{
    SrvAsteroidSystemMap::iterator it = s_SrvAsteroidSystems.find(systemID);
    if (it == s_SrvAsteroidSystems.end())
        return;
    if (--it->second.m_RefCount != 0)
        return;
    s_SrvAsteroidSystems.erase(it);
}

// The live objects of one cube.
struct SrvAsteroidCube
{
    unsigned int SystemID;
    // By asteroid id. Cubes without objects are erased.
    std::map<unsigned long, CSrvGameObject*> Objects;

    SrvAsteroidCube()
        : SystemID(0)
    {
    }

    // The objects delete themselves.
    // Retail: 0x06d048f0
    ~SrvAsteroidCube()
    {
        for (const auto& [asteroidID, object] : Objects)
            object->DestroyNotify();
    }

    void ApplyMarker(const CmnAsteroid::AsteroidMarker* marker);
};

// A field and its cubes with live objects.
struct SrvAsteroidField
{
    CmnAsteroid::AsteroidField* Field;
    std::map<unsigned long, SrvAsteroidCube> Cubes;      // by cube id
    int CubeSize;
    unsigned int SystemID;

    SrvAsteroidField()
        : Field(nullptr)
        , CubeSize(DEFAULT_CUBE_SIZE)
        , SystemID(0)
    {
    }

    // Retail: 0x06d03fc0
    ~SrvAsteroidField()
    {
        if (Field != nullptr)
            Field->Release();
    }

    void SetField(CmnAsteroid::AsteroidField* field);
    void Load(const char* path);
    void Update();
};

// Retail: 0x06d03480
void SrvAsteroid_UpdateSystem(const IObjDB* db)
{
    const Universe::ISystem* info = db->GetZoneDB();
    unsigned int systemID = info->NicknameID;
    SrvAsteroidSystemMap::iterator it = s_SrvAsteroidSystems.find(systemID);
    if (it == s_SrvAsteroidSystems.end())
        return;
    for (SrvAsteroidField* field : it->second.m_Fields)
        field->Update();
}

// Single player: uses the fields of the client. Do not call it twice for a system: the fields
// would be there twice.
// Retail: 0x06d03500
void SrvAsteroid_MapSystem(unsigned int systemID)
{
    CmnAsteroid::AsteroidSystem* cmn = CmnAsteroid::Find(systemID);
    if (cmn == nullptr)
        return;
    cmn->AddRef();
    SrvAsteroidSystem& system = s_SrvAsteroidSystems[systemID];
    ++system.m_RefCount;
    system.SetCmnSystem(cmn);
    system.MapAsteroidFields();
    cmn->Release();
}

// Retail: 0x06d03710
SrvAsteroidSystem::SrvAsteroidSystem()
    : m_CmnSystem(nullptr)
    , m_SystemID(0)
    , m_RefCount(0)
{
}

// Retail: 0x06d03740
SrvAsteroidSystem::~SrvAsteroidSystem()
{
    if (m_CmnSystem != nullptr)
        m_CmnSystem->Release();
    for (SrvAsteroidField* field : m_Fields)
        delete field;
}

// Helpers local to this file.
namespace
{

// A longer text is cut.
// Retail: 0x06d03cf0
unsigned int SrvAsteroid_CopyBounded(char* dst, unsigned int size, const char* src)
{
    unsigned int length = (unsigned int)strlen(src);
    if (length >= size)
        length = size - 1;
    memcpy(dst, src, length);
    dst[length] = '\0';
    return length;
}

} // namespace

// Each [Asteroids] section with "file" and "zone".
// Retail: 0x06d038c0
void SrvAsteroidSystem::Load(const char* path)
{
    INIReader reader;
    char fullPath[0x100];
    GetFileSysPath(fullPath, path, DALib::g_DataFileSystem);
    if (!reader.Open(fullPath, false))
        return;

    while (reader.ReadHeader())
    {
        if (!reader.IsHeader("Asteroids"))
            continue;

        unsigned int fileLen = 0;
        char fileName[0x100];
        fileName[0] = '\0';
        unsigned int zoneLen = 0;
        char zoneName[0x40];
        zoneName[0] = '\0';

        while (reader.ReadValue())
        {
            if (reader.IsValue("file"))
            {
                const char* value = reader.GetValueString();
                if (value == nullptr)
                {
                    fileLen = 0;
                    fileName[0] = '\0';
                }
                else
                {
                    fileLen = SrvAsteroid_CopyBounded(fileName, sizeof(fileName), value);
                }
            }
            else if (reader.IsValue("zone"))
            {
                const char* value = reader.GetValueString();
                if (value == nullptr)
                {
                    zoneLen = 0;
                    zoneName[0] = '\0';
                }
                else
                {
                    zoneLen = SrvAsteroid_CopyBounded(zoneName, sizeof(zoneName), value);
                }
            }
        }

        if (fileLen == 0 || zoneLen == 0)
            continue;

        // the field is placed relative to its zone
        const Universe::IZone* zone = Universe::GetZone(zoneName);
        if (zone == nullptr)
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: %s: [Asteroids] file %s names zone %s, which does not "
                  "exist; the field is left out\n",
                  __FILE__, __LINE__, reader.GetFileName(), fileName, zoneName);
            continue;
        }

        CmnAsteroid::AsteroidField* field = CmnAsteroid::CreateAsteroidField(m_SystemID);
        m_Fields.push_back(new SrvAsteroidField());
        SrvAsteroidField* entry = m_Fields.back();
        entry->Field = field;
        if (field != nullptr)
        {
            field->AddRef();
            entry->CubeSize = entry->Field->GetCubeSize();
        }
        entry->SystemID = m_SystemID;

        field->SetZone(zone);
        entry->Load(fileName);
    }
}

// Retail: 0x06d03d40
void SrvAsteroidSystem::Update()
{
    for (SrvAsteroidField* field : m_Fields)
        field->Update();
}

// Retail: 0x06d03d70
void SrvAsteroidSystem::SetSysID(unsigned int systemID)
{
    m_SystemID = systemID;
}

// The earlier system is not released.
// Retail: 0x06d03d80
void SrvAsteroidSystem::SetCmnSystem(CmnAsteroid::AsteroidSystem* sys)
{
    m_CmnSystem = sys;
    if (sys == nullptr)
    {
        m_SystemID = 0;
        return;
    }
    sys->AddRef();
    m_SystemID = m_CmnSystem->GetSysID();
}

// Retail: 0x06d03db0
void SrvAsteroidSystem::MapAsteroidFields()
{
    CmnAsteroid::AsteroidField* field = m_CmnSystem->FindFirst();
    while (field != nullptr)
    {
        field->AddRef();
        m_Fields.push_back(new SrvAsteroidField());
        SrvAsteroidField* entry = m_Fields.back();
        entry->SetField(field);
        entry->SystemID = m_SystemID;
        field->Release();
        field = m_CmnSystem->FindNext();
    }
}

// Retail: 0x06d03ed0
int SrvAsteroidSystem::AddRef()
{
    return ++m_RefCount;
}

// Retail: 0x06d03ee0
int SrvAsteroidSystem::Release()
{
    return --m_RefCount;
}

// Reads [Field] of the file. empty_cube_frequency must be the same as on the client, so that both
// leave the same cubes empty.
// Retail: 0x06d04140
void SrvAsteroidField::Load(const char* path)
{
    int fillDist = 0;
    float emptyFreq = 0.0f;
    INIReader reader;
    char fullPath[0x100];
    GetFileSysPath(fullPath, path, DALib::g_DataFileSystem);
    if (!reader.Open(fullPath, false))
    {
        g_Fdump(FDUMP_ERROR,
                "%s(%d) : *** ERROR: [Asteroids] of system %s names file %s, which cannot be opened; the "
                "field has no asteroids\n",
                __FILE__, __LINE__, FormatLogID(SystemID, true), path);
        return;
    }

    INIReader::State start;
    reader.GetState(start);
    while (reader.ReadHeader())
    {
        if (!reader.IsHeader("Field"))
            continue;
        while (reader.ReadValue())
        {
            if (reader.IsValue("cube_size"))
                CmnAsteroid::ReadCubeSize(reader, CubeSize);
            else if (reader.IsValue("fill_dist"))
                fillDist = (int)(long long)reader.GetValueFloat(0);
            else if (reader.IsValue("empty_cube_frequency"))
                emptyFreq = reader.GetValueFloat(0);
        }
    }

    if (Field == nullptr)
        return;
    reader.SetState(start);
    Field->Load(reader, CubeSize);
    Field->SetFillDist(fillDist);
    Field->SetEmptyFreq(emptyFreq);
}

// Creates and destroys the objects of the cubes that have changed.
// Retail: 0x06d04480
void SrvAsteroidField::Update()
{
    for (const CmnAsteroid::AsteroidMarker& marker : Field->GetChanges())
    {
        SrvAsteroidCube* record;
        std::map<unsigned long, SrvAsteroidCube>::iterator it = Cubes.find(marker.CubeID);
        if (it == Cubes.end())
        {
            it = Cubes.insert(std::make_pair(marker.CubeID, SrvAsteroidCube())).first;
            record = &it->second;
            if (Field->FindCube(marker.CubeID) != nullptr)
                record->SystemID = SystemID;
        }
        else
        {
            record = &it->second;
        }
        record->ApplyMarker(&marker);
    }

    std::map<unsigned long, SrvAsteroidCube>::iterator it = Cubes.begin();
    while (it != Cubes.end())
    {
        if (it->second.Objects.size() == 0)
            it = Cubes.erase(it);
        else
            ++it;
    }
}

// The earlier field is not released.
// Retail: 0x06d04810
void SrvAsteroidField::SetField(CmnAsteroid::AsteroidField* field)
{
    Field = field;
    if (field != nullptr)
    {
        field->AddRef();
        CubeSize = Field->GetCubeSize();
    }
}

// Creates or destroys the object of an asteroid. The system must be loaded.
// Retail: 0x06d04ab0
void SrvAsteroidCube::ApplyMarker(const CmnAsteroid::AsteroidMarker* marker)
{
    std::map<unsigned long, CSrvGameObject*>::iterator it = Objects.find(marker->AsteroidID);
    if (!marker->CubeActive)
    {
        if (it != Objects.end())
        {
            it->second->DestroyNotify();
            Objects.erase(it);
        }
        return;
    }
    if (it == Objects.end())
    {
        CStarSystem& system = SysDB::g_SysMap.find(SystemID)->second;
        CSrvGameObject* obj = nullptr;
        if (marker->Mine)
        {
            CSrvMedMine* const mine = system.CreateMedMine(marker->ObjID);
            const Archetype::CAsteroidArchetype* const arch =
                static_cast<const Archetype::CAsteroidArchetype*>(mine->Cobject()->GetArchetype());
            mine->Arm(arch->DetectRadius, SystemID);
            obj = mine;
        }
        else
        {
            obj = system.CreateMedAsteroid(marker->ObjID);
        }
        Objects.insert(std::map<unsigned long, CSrvGameObject*>::value_type(marker->AsteroidID, obj));
    }
}

// Retail: 0x06d04ba0
CSrvMedAsteroid::CSrvMedAsteroid()
{
}

// Retail: 0x06d04c00
CSrvMedAsteroid::~CSrvMedAsteroid()
{
}

// Retail: 0x06d02cb0
bool CSrvMedAsteroid::Create(Archetype::CRootArchetype* arch)
{
    (void)arch;
    return false;
}

// Retail: 0x06d02cb0
bool CSrvMedMine::Create(Archetype::CRootArchetype* arch)
{
    (void)arch;
    return false;
}

// Retail: 0x06d04c30
bool CSrvMedAsteroid::Find(const unsigned int& id)
{
    m_Object = CObject::Find(id, CObject::CLASS_ASTEROID);
    return m_Object != nullptr;
}

// Retail: 0x06d04c30
bool CSrvMedMine::Find(const unsigned int& id)
{
    m_Object = CObject::Find(id, CObject::CLASS_ASTEROID);
    return m_Object != nullptr;
}

// Asteroids take no damage.
// Retail: 0x06d28880
void CSrvMedAsteroid::DamageSubObj(const SubObjDamage& hit, DamageList& damage)
{
    (void)hit;
    (void)damage;
}

// Retail: 0x06d28880
void CSrvMedAsteroid::MunitionHit(const MunitionImpact& hit, DamageList& damage)
{
    (void)hit;
    (void)damage;
}

// Retail: 0x06d28880
void CSrvMedAsteroid::ExplosionHit(const ExplosionDamageEvent& blast, DamageList& damage)
{
    (void)blast;
    (void)damage;
}

// Retail: 0x06ce1050
void CSrvMedAsteroid::ApplyDamageList(DamageList& damage)
{
    (void)damage;
}

// Retail: 0x06d04c70
CSrvMedMine::CSrvMedMine()
    : m_Phantom(nullptr)
    , m_IntruderCount(0)
    , m_Explosion(nullptr)
    , m_RechargeTimer(1.0f)
    , m_RechargeTime(1.0f)
    , m_ExplosionOffset(0.0f)
{
    m_Direction = {0.0f, 0.0f, 0.0f};
}

// Retail: 0x06d04ce0
CSrvMedMine::~CSrvMedMine()
{
    PhySys::DestroyPhantom(m_Phantom);
}

// Mines take no damage from hits.
// Retail: 0x06d28880
void CSrvMedMine::DamageSubObj(const SubObjDamage& hit, DamageList& damage)
{
    (void)hit;
    (void)damage;
}

// Retail: 0x06d28880
void CSrvMedMine::MunitionHit(const MunitionImpact& hit, DamageList& damage)
{
    (void)hit;
    (void)damage;
}

// Retail: 0x06d28880
void CSrvMedMine::ExplosionHit(const ExplosionDamageEvent& blast, DamageList& damage)
{
    (void)blast;
    (void)damage;
}

// Creates the volume that detects ships.
// Retail: 0x06d04d60
void CSrvMedMine::Arm(float detectRadius, unsigned int systemID)
{
    m_IntruderCount = 0;

    PhySys::PhantomParms parms;
    parms.PhysicalUnmoveable = 0;
    parms.ResolveCompoundMindists = 0;
    parms.Name[0] = '\0';
    MatrixSetIdentity(parms.Orientation);
    parms.SystemID = systemID;
    parms.Position = GetPosition();
    parms.Listener = static_cast<PhySys::CObjectCB*>(this);

    PhySys::CreatePhantom(parms, detectRadius, m_Phantom);
    PhySys::AttachPhantom(m_Object, m_Phantom);
    PhySys::SetCollisionStatePhantom(m_Phantom, true);

    const Archetype::CAsteroidArchetype* const arch =
        static_cast<const Archetype::CAsteroidArchetype*>(m_Object->GetArchetype());
    m_Explosion = Archetype::GetExplosion(arch->ExplosionArch);
    m_ExplosionOffset = arch->ExplosionOffset;
    m_RechargeTime = arch->RechargeTime;
    m_RechargeTimer = arch->RechargeTime;
}

// Explodes again after each recharge time as long as a ship is inside.
// Retail: 0x06d04e50
bool CSrvMedMine::Update(float dt)
{
    if (m_RechargeTimer < m_RechargeTime)
        m_RechargeTimer = dt + m_RechargeTimer;

    if (m_IntruderCount != 0 && m_RechargeTimer >= m_RechargeTime)
    {
        SetOffExplosion(m_Explosion, DamageCause::MINE, GetID());

        MineExplosion rec;
        rec.Offset = m_Direction * m_ExplosionOffset;
        rec.MineID = GetID();
        GetOwnerSystem()->SendMineExplosion(rec);
        m_RechargeTimer = 0.0f;
    }
    return !IsDestroyed();
}

// Only ships count.
// Retail: 0x06d04fb0
void CSrvMedMine::Added(CObject* obj)
{
    const CObject* const root = GetRoot(obj);
    if (root == nullptr)
        return;
    if (!IsObjectClass(root, CObject::CLASS_SHIP))
        return;

    const Vector& minePos = GetPosition();
    m_Direction.x = obj->GetPosition().x - minePos.x;
    m_Direction.y = obj->GetPosition().y - minePos.y;
    m_Direction.z = obj->GetPosition().z - minePos.z;

    const float length = sqrtf((m_Direction.x * m_Direction.x + m_Direction.y * m_Direction.y) +
                               m_Direction.z * m_Direction.z);
    const float inverse = 1.0f / length;
    m_Direction *= inverse;

    ++m_IntruderCount;
}

// Retail: 0x06d05070
void CSrvMedMine::Deleted(CObject* obj)
{
    const CObject* const root = GetRoot(obj);
    if (root == nullptr)
        return;
    if (!IsObjectClass(root, CObject::CLASS_SHIP))
        return;
    --m_IntruderCount;
}

} // namespace SrvAsteroid
