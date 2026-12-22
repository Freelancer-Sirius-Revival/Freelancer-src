// The fuses on the client: the fuse files and the actions of a burning fuse.
//
// Retail: freelancer.exe, Client\Space (ClientFuse and its action classes).

#include "ClientFuse.h"

#include "CliLauncher.h" // EffectCompanion::Clear
#include "Action_Explode.h"
#include "Space/Objects/GameObj.h"
#include "Space/Objects/ClientObjDB.h"
#include "Common/PhySys.h"
#include "ParticleEffect.h"
#include "Common/Graphics/VisEffectArch.h"
#include "Common/DecompExtended.h"
#include "Common/INIReader.h"
#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "Math/VectorX87.h"
#include "X86Math/X86Math.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace
{
    // A smaller radius or force does nothing. An object closer to the point is pushed straight up.
    double const IMPULSE_MINIMUM = 0.0001;

    // The hardpoint name for the root of the object.
    char* s_FuseRootHardpoint = StringAlloc("ROOT", false);

    float s_FuseImpulseScale = 0.1f;

    const DecompExtended::Key FUSE_KEYS[] = {
        DecompExtended::Float("Effects", "fuse_impulse_scale", &s_FuseImpulseScale, 0.1f,
                              DecompExtended::SIDE_CLIENT, "factor",
                              "Factor on the force of the [impulse] blasts in the fuse files, which "
                              "push debris away from exploding large ships and stations. 0: no "
                              "blasts, as in the original. 1: the full force of the files, which "
                              "throws light parts out of view at once.")
            .AtLeast(0.0),
    };

    DecompExtended::Registration s_FuseKeysRegistration(FUSE_KEYS);
} // namespace

CClientFuse::CClientFuse(IDString const& nickname, float lifetime)
    : CFuse(nickname, lifetime)
    , m_Host(nullptr)
{
}

CClientFuse::CClientFuse(CClientFuse const& other)
    : CFuse(other)
    , m_Host(other.m_Host)
{
}

// Retail: 0x0052aab0
CClientFuse::~CClientFuse()
{
}

// Afterwards the reader is at the next fuse or at the end of the file.
// Retail: 0x00529e10
bool CClientFuse::Read(INIReader& reader)
{
    if (!ReadFuseValues(reader))
        return false;
    if (!reader.ReadHeader())
        return true;

    for (;;)
    {
        CClientFuseAction* action = nullptr;
        if (reader.IsHeader("start_explosion"))
            action = new CStartExplosionAction();
        else if (reader.IsHeader("start_cam_particles"))
            action = new CStartCameraParticlesAction();
        else if (reader.IsHeader("start_effect"))
            action = new CStartEffectAction();
        else if (reader.IsHeader("impulse"))
            action = new CClientImpulseAction();
        else if (reader.IsHeader("ignite_fuse"))
            action = new CClientIgniteFuseAction();
        else if (reader.IsHeader("fuse"))
            return true; // the next fuse starts here

        if (action != nullptr)
        {
            // The action is not freed.
            if (!action->Read(reader))
                return false;
            // By trigger time.
            m_Actions.insert(std::multimap<float, CFuseAction*>::value_type(
                action->GetTriggerTime(), action));
            if (action->ShouldRandomize())
                m_NeedsRandomize = true;
        }

        if (!reader.ReadHeader())
            return true;
    }
}

// Retail: 0x0052a4d0
void CClientFuse::BindHost(CClientGameobj* newHost)
{
    m_Host = newHost;
    for (std::pair<float const, CFuseAction*> const& entry : m_Actions)
        static_cast<CClientFuseAction*>(entry.second)->SetHost(newHost);
}

CClientFuseAction::CClientFuseAction()
    : m_Host(nullptr)
{
}

// Retail: 0x0052a250
CClientFuseAction::~CClientFuseAction()
{
}

void CClientFuseAction::UnTriggerAndSettle(unsigned short subObjID)
{
    std::vector<unsigned short>::iterator it =
        std::find(m_TriggeredSubObjs.begin(), m_TriggeredSubObjs.end(), subObjID);
    if (it != m_TriggeredSubObjs.end())
        m_TriggeredSubObjs.erase(it);
    if (m_TriggeredSubObjs.empty())
        m_Triggered = false;
}

CStartExplosionAction::CStartExplosionAction()
    : m_ExplosionArch(nullptr)
{
    m_Explosion.Clear();
    m_Hardpoint.Clear();
    m_PosOffset = {0.0f, 0.0f, 0.0f};
}

// Retail: 0x0052a0f0
CFuseAction* CStartExplosionAction::Clone() const
{
    CStartExplosionAction* copy = new CStartExplosionAction();
    copy->CopyArchProperties(*this);
    return copy;
}

// Retail: 0x0052b020
bool CStartExplosionAction::Read(INIReader& reader)
{
    while (reader.ReadValue())
    {
        if (ReadFuseActionValue(reader))
            continue;
        if (reader.IsValue("explosion"))
        {
            m_Explosion.ID = CreateID(reader.GetValueString());
        }
        else if (reader.IsValue("hardpoint"))
        {
            m_Hardpoint.Value = StringAlloc(reader.GetValueString(), false);
        }
        else if (reader.IsValue("pos_offset"))
        {
            m_PosOffset = reader.GetVector();
        }
    }
    return true;
}

// Retail: 0x0052b290
int CStartExplosionAction::Load()
{
    m_ExplosionArch = Archetype::GetExplosion(m_Explosion);
    if (m_ExplosionArch != nullptr)
        ExplosionArchAddRef(m_ExplosionArch);
    return CFuseAction::Load();
}

// Retail: 0x0052b2c0
int CStartExplosionAction::UnLoad()
{
    // The pointer is not cleared.
    if (m_ExplosionArch != nullptr)
        ExplosionArchRelease(m_ExplosionArch);
    return CFuseAction::UnLoad();
}

// Retail: 0x0052b150
void CStartExplosionAction::Trigger(unsigned sourceID, unsigned short subObjID)
{
    if (!IsTriggered())
    {
        // Only an explosion with PROCESS_NONE, because the object stays.
        Archetype::Explosion* const arch = Archetype::GetExplosion(m_Explosion);
        if (arch != nullptr && arch->Process == Archetype::Explosion::PROCESS_NONE)
        {
            long hpHandle = 0;
            HardpointInfo info;
            if (FindHardpointOS((long)GetHost()->GetIndex(), m_Hardpoint.Value, hpHandle,
                                 info))
            {
                // Into the world.
                HardpointToWorld(hpHandle, info);

                // pos_offset is in the frame of the hardpoint.
                Vector const turned = RotateVector(info.Orient, m_PosOffset);
                Vector pos;
                pos.x = turned.x + info.Position.x;
                pos.y = turned.y + info.Position.y;
                pos.z = turned.z + info.Position.z;

                CAction_Explode* const explode = CAction_Explode::Create(arch, GetHost(), &pos);
                if (explode != nullptr)
                    GetHost()->AddAction(explode);
            }
        }
    }

    CFuseAction::Trigger(sourceID, subObjID);
}

// Retail: 0x0052b430
void CStartExplosionAction::UnTrigger(unsigned short subObjID)
{
    UnTriggerAndSettle(subObjID);
}

// Retail: 0x0052b110
void CStartExplosionAction::CopyArchProperties(CStartExplosionAction const& other)
{
    // Load must run for the copy.
    CFuseAction::CopyArchProperties(other);
    m_Explosion = other.m_Explosion;
    m_Hardpoint = other.m_Hardpoint;
    m_PosOffset = other.m_PosOffset;
}

CStartCameraParticlesAction::CStartCameraParticlesAction()
    : m_EffectArch(nullptr)
{
    m_Effect.Clear();
}

// Retail: 0x0052a1b0
CFuseAction* CStartCameraParticlesAction::Clone() const
{
    CStartCameraParticlesAction* copy = new CStartCameraParticlesAction();
    copy->CopyArchProperties(*this);
    return copy;
}

// Retail: 0x0052b2e0
bool CStartCameraParticlesAction::Read(INIReader& reader)
{
    while (reader.ReadValue())
    {
        if (ReadFuseActionValue(reader))
            continue;
        if (reader.IsValue("effect"))
            m_Effect.ID = CreateID(reader.GetValueString());
    }
    return true;
}

// Retail: 0x0052b4a0
int CStartCameraParticlesAction::Load()
{
    m_EffectArch = FindEffectArch(&m_Effect.ID);
    if (m_EffectArch != nullptr)
        m_EffectArch->AddRef(0);
    return CFuseAction::Load();
}

// Retail: 0x0052b4d0
int CStartCameraParticlesAction::UnLoad()
{
    // The pointer is not cleared.
    if (m_EffectArch != nullptr)
        m_EffectArch->Release();
    return CFuseAction::UnLoad();
}

// Retail: 0x0052b370
void CStartCameraParticlesAction::Trigger(unsigned sourceID, unsigned short subObjID)
{
    if (!IsTriggered())
    {
        Vector const velocity = {0.0f, 0.0f, 0.0f};
        Transform const& hostXform = GetHost()->GetTransform();

        if (!m_Effect.IsEmpty())
        {
            CLI_EFFECT_FACTORY_CAMERA_PARTICLES.CreateEffectWorldOneShotOn(FindEffectArch(&m_Effect.ID),
                                                                         &hostXform, &velocity,
                                                                         nullptr);
        }
    }

    CFuseAction::Trigger(sourceID, subObjID);
}

// Retail: 0x0052b430
void CStartCameraParticlesAction::UnTrigger(unsigned short subObjID)
{
    UnTriggerAndSettle(subObjID);
}

// Retail: 0x0052b350
void CStartCameraParticlesAction::CopyArchProperties(CStartCameraParticlesAction const& other)
{
    CFuseAction::CopyArchProperties(other);
    m_Effect = other.m_Effect;
}

CStartEffectAction::CStartEffectAction()
    : m_Attached(false)
    , m_EffectArch(nullptr)
{
    m_Effect.Clear();
    m_Companion.EffectArchetype = nullptr;
    m_Companion.Sound = nullptr;
    m_Companion.Effect = nullptr;
    m_Companion.Light = nullptr;
}

// Retail: 0x0052b510
CStartEffectAction::~CStartEffectAction()
{
    m_Companion.Clear();
}

// Retail: 0x0052a280
CFuseAction* CStartEffectAction::Clone() const
{
    CStartEffectAction* copy = new CStartEffectAction();
    copy->CopyArchProperties(*this);
    return copy;
}

// An offset belongs to the hardpoint before it.
// Retail: 0x0052b5f0
bool CStartEffectAction::Read(INIReader& reader)
{
    while (reader.ReadValue())
    {
        if (ReadFuseActionValue(reader))
            continue;
        if (reader.IsValue("effect"))
        {
            m_Effect.ID = CreateID(reader.GetValueString());
        }
        else if (reader.IsValue("attached"))
        {
            m_Attached = reader.GetValueBool(0);
        }
        else if (reader.IsValue("hardpoint"))
        {
            StartEffectHardpoint entry;
            entry.Hardpoint.Clear();
            MatrixSetIdentity(entry.Orientation);
            entry.PosOffset = {0.0f, 0.0f, 0.0f};
            entry.Hardpoint.Value = StringAlloc(reader.GetValueString(), false);
            m_Hardpoints.insert(m_Hardpoints.end(), 1, entry);
        }
        else if (reader.IsValue("pos_offset"))
        {
            if (!m_Hardpoints.empty())
            {
                float const x = reader.GetValueFloat(0);
                float const y = reader.GetValueFloat(1);
                float const z = reader.GetValueFloat(2);
                StartEffectHardpoint& last = m_Hardpoints.back();
                last.PosOffset = {x, y, z};
            }
        }
        else if (reader.IsValue("ori_offset"))
        {
            if (!m_Hardpoints.empty())
            {
                // Degrees, about x, z and y in this order of the values. The turn about y comes
                // first, then x, then z.
                Matrix const x =
                    RotationX((float)reader.GetValueFloat(0) * DEGREES_TO_RADIANS_FLOAT);
                Matrix const z =
                    RotationZ((float)reader.GetValueFloat(1) * DEGREES_TO_RADIANS_FLOAT);
                Matrix const y =
                    RotationY((float)reader.GetValueFloat(2) * DEGREES_TO_RADIANS_FLOAT);
                m_Hardpoints.back().Orientation = MultiplyMatrices(z, MultiplyMatrices(x, y));
            }
        }
    }
    return true;
}

// Retail: 0x0052bf40
int CStartEffectAction::Load()
{
    m_EffectArch = FindEffectArch(&m_Effect.ID);
    if (m_EffectArch != nullptr)
        m_EffectArch->AddRef(0);
    return CFuseAction::Load();
}

// Retail: 0x0052bf70
int CStartEffectAction::UnLoad()
{
    // The pointer is not cleared.
    if (m_EffectArch != nullptr)
        m_EffectArch->Release();
    return CFuseAction::UnLoad();
}

// False when the host has no such hardpoint; outEngineIndex can change all the same.
bool CStartEffectAction::ResolveHardpoint(StartEffectHardpoint const& entry, long& outEngineIndex,
                                          Transform& outLocal) const
{
    if (_stricmp(entry.Hardpoint.Value, s_FuseRootHardpoint) == 0)
    {
        outEngineIndex = GetHost()->GetIndex();
        outLocal.rotation = entry.Orientation;
        outLocal.translation = entry.PosOffset;
        return true;
    }

    HardpointInfo info;
    if (!FindHardpointOS(GetHost()->GetIndex(), entry.Hardpoint.Value, outEngineIndex, info))
        return false;

    // pos_offset is in the frame of the hardpoint.
    Vector const turned = RotateVector(info.Orient, entry.PosOffset);
    outLocal.translation.x = turned.x + info.Position.x;
    outLocal.translation.y = turned.y + info.Position.y;
    outLocal.translation.z = turned.z + info.Position.z;
    outLocal.rotation = MultiplyMatrices(info.Orient, entry.Orientation);
    return true;
}

// A random hardpoint that the host has, or the root when the action names none. False when the host
// has none of them.
bool CStartEffectAction::PickHardpoint(long& outEngineIndex, Transform& outLocal) const
{
    int const count = (int)m_Hardpoints.size();
    if (count == 0)
    {
        outEngineIndex = GetHost()->GetIndex();
        return true;
    }

    int const start = (std::rand() * count) / (RAND_MAX + 1);
    int index = start;
    do
    {
        if (ResolveHardpoint(m_Hardpoints[index], outEngineIndex, outLocal))
            return true;
        ++index;
        if (index == count)
            index = 0;
    } while (index != start);
    return false;
}

// attached: the effect moves with the host.
void CStartEffectAction::StartOnHost()
{
    long engineIndex = INVALID_INSTANCE_INDEX;
    Transform local;
    TransformSetIdentity(local);
    if (!PickHardpoint(engineIndex, local))
        return;

    if (m_Attached && engineIndex != INVALID_INSTANCE_INDEX)
    {
        if (!m_Effect.IsEmpty())
        {
            CliCreateEffectOneShot(FindEffectArch(&m_Effect.ID), GetHost(),
                                   (int)engineIndex, &local, &m_Companion);
        }
        return;
    }

    Transform const* const instanceXform = DALib::g_Engine->GetInstanceTransform(engineIndex);
    Transform world = MultiplyTransforms(*instanceXform, local);
    Vector const velocity = GetHost()->GetVelocity();
    // It keeps the speed of the host.
    if (!m_Effect.IsEmpty())
        CliCreateEffectWorldOneShot(FindEffectArch(&m_Effect.ID), &world, &velocity, nullptr);
}

// At a random hardpoint.
// Retail: 0x0052bb00
void CStartEffectAction::Trigger(unsigned sourceID, unsigned short subObjID)
{
    if (!IsTriggered())
        StartOnHost();

    CFuseAction::Trigger(sourceID, subObjID);
}

// The effect stays until the last sub-object of the fuse is gone.
// Retail: 0x0052be90
void CStartEffectAction::UnTrigger(unsigned short subObjID)
{
    std::vector<unsigned short>::iterator it =
        std::find(m_TriggeredSubObjs.begin(), m_TriggeredSubObjs.end(), subObjID);
    if (it != m_TriggeredSubObjs.end())
        m_TriggeredSubObjs.erase(it);
    if (!m_TriggeredSubObjs.empty())
        return;
    // An effect that is not in the list of the host is released here.
    if (!GetHost()->RemoveEffect(&m_Companion))
        m_Companion.Clear();
    m_Triggered = false;
}

// Retail: 0x0052b8c0
void CStartEffectAction::CopyArchProperties(CStartEffectAction const& other)
{
    CFuseAction::CopyArchProperties(other);
    m_Effect = other.m_Effect;
    m_Attached = other.m_Attached;
    if (&m_Hardpoints != &other.m_Hardpoints)
        m_Hardpoints = other.m_Hardpoints;
}

CClientImpulseAction::CClientImpulseAction()
    : m_Force(0.0f)
    , m_Radius(0.0f)
{
    m_Hardpoint.Clear();
    m_PosOffset = {0.0f, 0.0f, 0.0f};
}

// Retail: 0x0052a360
CFuseAction* CClientImpulseAction::Clone() const
{
    CClientImpulseAction* copy = new CClientImpulseAction();
    copy->CopyArchProperties(*this);
    return copy;
}

// Retail: 0x0052bf90
bool CClientImpulseAction::Read(INIReader& reader)
{
    while (reader.ReadValue())
    {
        if (ReadFuseActionValue(reader))
            continue;
        if (reader.IsValue("hardpoint"))
        {
            m_Hardpoint.Value = StringAlloc(reader.GetValueString(), false);
        }
        else if (reader.IsValue("force"))
        {
            m_Force = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("radius"))
        {
            m_Radius = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("pos_offset"))
        {
            m_PosOffset = reader.GetVector();
        }
    }
    return true;
}

// The force falls to 0 at the radius.
void CClientImpulseAction::PushAway(CObject* obj, Vector const& pos) const
{
    float const force = m_Force * s_FuseImpulseScale;
    Vector impulse = obj->GetPosition() - pos;
    float const distance = (float)LengthX87(impulse);

    if (!(force > 0.0f && distance < m_Radius))
        return;

    // The object is exactly at the point.
    if (distance < IMPULSE_MINIMUM)
    {
        impulse = {0.0f, force, 0.0f};
    }
    else
    {
        double const scale = (1.0 - (double)distance / m_Radius) * force / distance;
        impulse.x = (float)(impulse.x * scale);
        impulse.y = (float)(impulse.y * scale);
        impulse.z = (float)(impulse.z * scale);
    }
    // An object without a physics body does not move.
    if (obj->BodyPtr != nullptr)
        PhySys::LinearImpulse(obj, impulse, 1.0f);
}

// Around the hardpoint.
void CClientImpulseAction::PushNearbyDebris() const
{
    // In the frame of the host.
    long hpHandle = -1;
    HardpointInfo info;
    if (!FindHardpointPS(GetHost()->GetIndex(), m_Hardpoint.Value, hpHandle, info))
        return;

    // Into the world.
    HardpointToWorld(GetHost()->GetIndex(), info);

    // The offset is turned the other way round than in the other actions.
    Vector const turned = InverseRotateVector(info.Orient, m_PosOffset);
    Vector pos;
    pos.x = turned.x + info.Position.x;
    pos.y = turned.y + info.Position.y;
    pos.z = turned.z + info.Position.z;

    // A NaN from the file does nothing either.
    if (!(m_Radius > IMPULSE_MINIMUM && m_Force > IMPULSE_MINIMUM))
        return;

    ClientGameobjKind kind = ClientGameobjKind::DEBRIS;
    CClientGameobj* go = ClientObjDB_GetKindHead(&kind);
    while (go != nullptr)
    {
        CObject* const obj = GetEffectObject(go);
        if (obj != nullptr)
            PushAway(obj, pos);
        go = go->GetListNext();
    }
}

// Only debris is pushed.
// Retail: 0x0052c0c0
void CClientImpulseAction::Trigger(unsigned sourceID, unsigned short subObjID)
{
    if (!IsTriggered())
        PushNearbyDebris();

    CFuseAction::Trigger(sourceID, subObjID);
}

// Retail: 0x0052c080
void CClientImpulseAction::CopyArchProperties(CClientImpulseAction const& other)
{
    CFuseAction::CopyArchProperties(other);
    m_Hardpoint = other.m_Hardpoint;
    m_Force = other.m_Force;
    m_Radius = other.m_Radius;
    m_PosOffset = other.m_PosOffset;
}

CClientIgniteFuseAction::CClientIgniteFuseAction()
    : m_FuseLoaded(false)
{
    m_FuseID.Clear();
}

// Retail: 0x0052a430
CFuseAction* CClientIgniteFuseAction::Clone() const
{
    CClientIgniteFuseAction* copy = new CClientIgniteFuseAction();
    copy->CopyArchProperties(*this);
    return copy;
}

// Retail: 0x0052c340
bool CClientIgniteFuseAction::Read(INIReader& reader)
{
    while (reader.ReadValue())
    {
        if (ReadFuseActionValue(reader))
            continue;
        if (reader.IsValue("fuse"))
            m_FuseID.ID = CreateID(reader.GetValueString());
    }
    return true;
}

// The flag is set first, because fuses can ignite each other in a circle.
// Retail: 0x0052c3b0
int CClientIgniteFuseAction::Load()
{
    if (!m_FuseLoaded)
    {
        m_FuseLoaded = true;
        CClientFuse* target = ClientFuseDB::Find(m_FuseID.ID);
        if (target != nullptr)
            target->Load();
    }
    return CFuseAction::Load();
}

// Retail: 0x0052c420
int CClientIgniteFuseAction::UnLoad()
{
    if (m_FuseLoaded)
    {
        m_FuseLoaded = false;
        CClientFuse* target = ClientFuseDB::Find(m_FuseID.ID);
        if (target != nullptr)
            target->UnLoad();
    }
    return CFuseAction::UnLoad();
}

// Retail: 0x0052b350
void CClientIgniteFuseAction::CopyArchProperties(CClientIgniteFuseAction const& other)
{
    // Load must run for the copy.
    CFuseAction::CopyArchProperties(other);
    m_FuseID = other.m_FuseID;
}

std::map<unsigned, CClientFuse*> ClientFuseDB::s_Fuses;

// Retail: 0x0052a680
std::map<unsigned, CClientFuse*>& ClientFuseDB::Get()
{
    return s_Fuses;
}

CClientFuse* ClientFuseDB::Find(unsigned fuseID)
{
    std::map<unsigned, CClientFuse*>::iterator it = s_Fuses.find(fuseID);
    if (it == s_Fuses.end())
        return nullptr;
    return it->second;
}

// Retail: 0x0052a690
void ClientFuseDB::Clear()
{
    for (std::pair<unsigned const, CClientFuse*> const& entry : s_Fuses)
    {
        delete entry.second;
    }
    s_Fuses.clear();
}

// Retail: 0x0052a7a0
void ClientFuseDB::LoadAll()
{
    for (FixedString<260> const& path : s_FuseINIFiles)
        LoadFile(path.Data);
}

// Retail: 0x0052a7d0
void ClientFuseDB::LoadFile(char const* path)
{
    INIReader reader;
    if (!reader.Open(path, false))
        return;
    reader.ReadHeader(); // the file starts with a section
    while (!reader.IsEnd())
    {
        if (reader.IsHeader("fuse"))
        {
            CClientFuse* newFuse = new CClientFuse(IDString{CreateID("")}, FUSE_NO_LIFETIME);
            // The first fuse with a nickname counts.
            if (!newFuse->Read(reader))
            {
                delete newFuse;
            }
            else if (!s_Fuses.insert(std::map<unsigned, CClientFuse*>::value_type(newFuse->Name().ID, newFuse)).second)
            {
                g_Fdump(FDUMP_WARNING,
                      "%s(%d) : *** WARNING: %s: fuse 0x%08x is defined a second time; the first "
                      "definition is used\n",
                      __FILE__, __LINE__, path, newFuse->Name().ID);
                delete newFuse;
            }
        }
        else
        {
            reader.ReadHeader();
        }
    }
}
