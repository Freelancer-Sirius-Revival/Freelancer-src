// The debris game object (a flying piece of a wreck) and the [Debris] archetypes.
//
// Retail: freelancer.exe, Client\space\Debris.cpp.

#include "Debris.h"

#include "Space/Effects/Action_Explode.h"
#include "ClientObjDB.h"
#include "Common/Csys.h"
#include "Common/INIReader.h"
#include "Common/PhySys.h"
#include "Common/Universe.h"
#include "DACOM/DACOM.h"
#include "GameFlow/ObjectShip.h"
#include "Space/Effects/ParticleEffect.h"
#include "Space/Environment/StarSys.h"
#include "Common/Graphics/VisEffectArch.h"
#include "X86Math/X86Math.h"

#include <cfloat>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <map>
#include <utility>

// Helpers local to this file.
namespace
{
    constexpr float RAND_SCALE = 3.0517578125e-05f;

    std::map<unsigned, DebrisArch> s_DebrisArchDB;

    DebrisArch s_DefaultDebrisArch;
} // namespace

DebrisArch::DebrisArch()
{
    LifetimeMin = 0.0f;
    LifetimeMax = FLT_MAX;
    DeathMethod = DEBRIS_VANISHING;
    Explosion.Clear();
    Trail.Clear();
    LinearDrag = 0.0f;
    AngularDrag = {0.0f, 0.0f, 0.0f};
}

// A second section with the same nickname is dropped. The warning says the opposite.
// Retail: 0x00530a20
bool ReadDebrisArch(INIReader* reader, bool quiet)
{
    DebrisArch arch;
    IDString nickname;
    nickname.Clear();

    while (reader->ReadValue())
    {
        if (reader->IsValue("nickname"))
        {
            nickname.ID = CreateID(reader->GetValueString());
        }
        else if (reader->IsValue("trail"))
        {
            arch.Trail.ID = CreateID(reader->GetValueString());
        }
        else if (reader->IsValue("lifetime"))
        {
            arch.LifetimeMin = reader->GetValueFloat(0);
            if (reader->IsValueEmpty(1))
                arch.LifetimeMax = arch.LifetimeMin;
            else if (reader->GetValueFloat(1) < arch.LifetimeMin)
                arch.LifetimeMax = arch.LifetimeMin;
            else
                arch.LifetimeMax = reader->GetValueFloat(1);
        }
        else if (reader->IsValue("explosion"))
        {
            arch.Explosion.ID = CreateID(reader->GetValueString());
        }
        else if (reader->IsValue("death_method"))
        {
            char const* const method = reader->GetValueString();
            if (method != nullptr)
            {
                if (_stricmp(method, "exploding") == 0)
                    arch.DeathMethod = DEBRIS_EXPLODING;
                else if (_stricmp(method, "vanishing") == 0)
                    arch.DeathMethod = DEBRIS_VANISHING;
            }
        }
        else if (reader->IsValue("linear_drag"))
        {
            arch.LinearDrag = reader->GetValueFloat(0);
        }
        else if (reader->IsValue("angular_drag"))
        {
            arch.AngularDrag = reader->GetVector();
        }
    }

    if (nickname.IsEmpty())
        return false;
    std::pair<std::map<unsigned, DebrisArch>::iterator, bool> const inserted =
        s_DebrisArchDB.insert(std::make_pair(nickname.ID, arch));
    if (inserted.second)
        return true;
    if (!quiet)
    {
        g_Fdump(FDUMP_WARNING,
              "%s(%d) : *** WARNING: Duplicate [Debris] name(%s).  First overwritten with second!",
              __FILE__, __LINE__, nickname.GetLogString());
    }
    return false;
}

// Retail: 0x00530d20
int LoadDebrisArchFile(char const* path, bool quiet)
{
    size_t const sizeBefore = s_DebrisArchDB.size();
    INIReader reader;
    if (reader.Open(path, false))
    {
        while (reader.ReadHeader())
        {
            if (reader.IsHeader("Debris"))
                ReadDebrisArch(&reader, quiet);
        }
    }
    else
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Failed to open debris file[%s].",
              __FILE__, __LINE__, path);
    }
    return (int)(s_DebrisArchDB.size() - sizeBefore);
}

// Retail: 0x00530fa0
void ShutdownDebrisArchDB()
{
    s_DebrisArchDB.clear();
}

// Retail: 0x005309c0
DebrisArch* FindDebrisArch(IDString const* nickname)
{
    std::map<unsigned, DebrisArch>::iterator const it = s_DebrisArchDB.find(nickname->ID);
    if (it == s_DebrisArchDB.end())
        return nullptr;
    return &it->second;
}

// Retail: 0x00530a10
DebrisArch* GetDefaultDebrisArch()
{
    return &s_DefaultDebrisArch;
}

CClientDebrisGameobj::CClientDebrisGameobj()
    : CClientGameobj(ClientGameobjKind::DEBRIS)
{
    m_Explosion = nullptr;
    m_Remaining = 0.0f;
    m_NeverCulled = true;
}

// Retail: 0x00530160
CClientDebrisGameobj::~CClientDebrisGameobj()
{
    if (m_Explosion != nullptr)
        ExplosionArchRelease(m_Explosion);
}

// Retail: 0x00530610
int CClientDebrisGameobj::GetType(Uint& outType) const
{
    outType = OBJ_DEBRIS;
    return 0;
}

// Retail: 0x005304b0
void CClientDebrisGameobj::Create(Archetype::CRootArchetype* arch)
{
    CreateOfClass(CObject::CLASS_OBJECT, arch);
    m_Object->Open(arch);
}

// Retail: 0x0053f330
bool CClientDebrisGameobj::Find(unsigned const&)
{
    return false;
}

// Vanishing debris that was out of view once can go after the minimum lifetime.
// Retail: 0x005304d0
void CClientDebrisGameobj::Update(float dt)
{
    m_Object->Update(dt, CObject::UPDATE_DEFAULT);
    CClientGameobj::Update(dt);

    if (!(m_Remaining > 0.0f))
        return;
    m_Remaining = m_Remaining - dt;

    DebrisDeathMethod const method = m_DeathMethod;
    if (method == DEBRIS_VANISHING && !m_NeverCulled)
    {
        if (m_LifetimeMax - m_Remaining > m_LifetimeMin)
            m_Remaining = 0.0f;
    }

    if (!(m_Remaining <= 0.0f))
        return;

    if (method == DEBRIS_EXPLODING)
    {
        Explode(nullptr);
        return;
    }
    if (method == DEBRIS_VANISHING)
        MarkForRemoval(true);
}

// The flag stays cleared when the debris comes back into view.
// Retail: 0x005300f0
unsigned* CClientDebrisGameobj::PickLOD(unsigned* outLOD, CSpaceCamera* camera,
                                        unsigned const* cachedLOD)
{
    unsigned lod = 0;
    CClientGameobj::PickLOD(&lod, camera, cachedLOD);
    unsigned short const lowWord = (unsigned short)(lod & 0xffff);
    short const highWord = (short)(unsigned short)(lod >> 16);
    if (lowWord < (unsigned)SPHERE_STRADDLING || highWord >= LOD_GROUP_CULLED)
        m_NeverCulled = false;
    *outLOD = lod;
    return outLOD;
}

// Retail: 0x005305a0
void CClientDebrisGameobj::Explode(Vector const* pos)
{
    if (m_Explosion == nullptr)
    {
        CClientGameobj::Explode(pos);
        return;
    }
    Vector const* const where = (pos != nullptr) ? pos : &GetPosition();
    Vector const copy = *where;
    m_Actions.Add(CAction_Explode::Create(m_Explosion, this, &copy));
}

// Picks the lifetime, starts the trail and applies the drag.
// Retail: 0x005301d0
void CClientDebrisGameobj::Init(DebrisArch const* arch)
{
    CClientGameobj::PostCreateInit();

    // The contact lists of the HUD read this flag.
    m_DeathMethod = arch->DeathMethod;
    m_WatchListed = (unsigned char)(m_DeathMethod & 0xff);
    m_LifetimeMin = arch->LifetimeMin;
    m_LifetimeMax = arch->LifetimeMax;

    if (!arch->Explosion.IsEmpty())
    {
        m_Explosion = Archetype::GetExplosion(arch->Explosion);
        if (m_Explosion != nullptr)
            ExplosionArchAddRef(m_Explosion);
    }
    else
    {
        m_Explosion = nullptr;
    }

    float const minimum = m_LifetimeMin;
    float const maximum = m_LifetimeMax;
    m_Remaining = (float)rand() * RAND_SCALE * (maximum - minimum) + minimum;

    // The trail starts at the centre of mass and points along the velocity.
    if (!arch->Trail.IsEmpty())
    {
        Vector where;
        if (m_Object->BodyPtr != nullptr)
            where = m_Object->GetCenterOfMass();
        else
            where = GetPosition();
        Vector const velocity = GetVelocity();
        Matrix const look = LookMatrix(velocity);
        Transform world;
        world.rotation = look;
        world.translation = where;

        // The effect is placed in the frame of the object.
        Transform const& objectFrame = GetTransform();
        Matrix const& rotation = objectFrame.rotation;
        Vector objectPos = objectFrame.translation;
        Vector const rotated = InverseRotateVector(rotation, objectPos);
        Transform inverse;
        for (int row = 0; row < 3; ++row)
        {
            for (int col = 0; col < 3; ++col)
                inverse.rotation.e[row][col] = rotation.e[col][row];
        }
        inverse.translation.x = -rotated.x;
        inverse.translation.y = -rotated.y;
        inverse.translation.z = -rotated.z;

        Transform local = MultiplyTransforms(inverse, world);

        int const index = (int)GetIndex();
        CliCreateEffectOneShot(FindEffectArch(&arch->Trail.ID), this, index, &local, nullptr);
    }

    if (m_Object->BodyPtr != nullptr)
    {
        float const linear = arch->LinearDrag / m_Object->GetMass();
        Vector const inertia = PhySys::GetMomentOfInertia(m_Object);
        Vector angular;
        angular.x = arch->AngularDrag.x / inertia.x;
        angular.y = arch->AngularDrag.y / inertia.y;
        angular.z = arch->AngularDrag.z / inertia.z;
        PhySys::SetDamping(m_Object, linear, angular);
    }

    CNebulaEffect* const nebula =
        StarSysFindNebula(&GetPosition(), &m_NebulaFogFactor, nullptr);
    m_CurrentNebula = nebula;
}

// Retail: 0x00530620
CClientDebrisGameobj* CreateDebrisGameobjForObject(CObject* object, DebrisArch const* arch)
{
    CClientDebrisGameobj* const debris = new CClientDebrisGameobj();
    debris->CBase::Cobject(object);
    debris->Init(arch);
    ClientObjDB_RegisterGameobj(debris, false);
    return debris;
}

// For debris that has no object yet. The object gets its own physics body.
// Retail: 0x005306e0
CClientDebrisGameobj* CreateDebrisGameobjFromArch(Archetype::CRootArchetype* arch,
                                                  DebrisArch const* debrisArch,
                                                  Vector const* pos)
{
    CClientDebrisGameobj* const debris = new CClientDebrisGameobj();
    arch->Load();
    arch->Companion->Load(1);
    debris->Create(arch);
    arch->Release();

    CObject* const simple = GetEffectObject(debris);
    simple->SetPosition(*pos);

    PhySys::CreateParms parms;
    parms.SystemID = StarSysGetActiveSystemID();
    PhySys::BuildIVPReal(simple, parms);

    debris->Init(debrisArch);
    ClientObjDB_RegisterGameobj(debris, false);
    return debris;
}
