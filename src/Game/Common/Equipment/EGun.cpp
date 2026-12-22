// CEGun and the joints of a turret.
//
// Retail: Common.dll, Common\CEGun.cpp.

#include "Common/Equip.h"
#include "Common/ELauncher.h"
#include "Common/Constants.h"
#include "X86Math/X86Math.h"

#include "Common/AnimDB.h"

#include "Common/Object.h"
#include "Common/Csys.h"
#include "Common/Fuse.h"
#include "Common/IObjInspectImpl.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/PhySys.h"
#include "Common/Spatial.h"
#include "Common/Timing.h"
#include "Common/Universe.h"
#include "Common/DecompExtended.h"
#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "Math/X87Trig.h"
#include "ivp_physics/ivp_real_object.h"
#include "ivp_physics/ivp_controller.h"

#include <cfloat>
#include <cstdarg>
#include <cstdint>
#include <math.h>
#include <new>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "EquipInternal.h"

using namespace CmnCequip;

// Helpers local to this file.
namespace
{
    // 3 degrees in radians: a missile launcher locks only while its target is within this angle.
    const float SEE_TARGET_ANGLE = 0.05235988f;
    const float SEEKER_LEAD_SPEED = 1.0e9f;
    // A joint starts to turn when its aim changes by this part of SEE_TARGET_ANGLE.
    constexpr float JOINT_MOVE_ANGLE_FACTOR = 0.1f;
    // In radians for each tick.
    constexpr double JOINT_SETTLED_ANGLE = 1.0e-4;

    bool s_NpcFireOnlyWhenAimed = true;
    bool s_GunsFireInCruise = false;
    bool s_FixTurretAimWraparound = false;

    const DecompExtended::Key GUN_KEYS[] = {
        DecompExtended::Bool("NPC", "fire_only_when_aimed", &s_NpcFireOnlyWhenAimed, true,
                           DecompExtended::SIDE_SERVER,
                           "On: an NPC fires a gun or launches a missile only while the weapon "
                           "has a lock target inside its fire cone (a turret: inside its joint "
                           "limits). Off: every weapon counts as aimed at the NPC's target."),
        DecompExtended::Bool("Weapons", "guns_fire_in_cruise", &s_GunsFireInCruise, false,
                           DecompExtended::SIDE_MUST_MATCH,
                           "On: guns fire while the ship cruises."),
        DecompExtended::Bool("Fixes", "turret_aim_wraparound", &s_FixTurretAimWraparound, false,
                             DecompExtended::SIDE_BOTH,
                             "The original counts a turret with an unlimited joint as aimed for "
                             "any error below 180 degrees while its target is behind the "
                             "mount. On, the real error is tested: NPC turrets of large ships "
                             "fire a little less while the player circles behind them, and a "
                             "missile lock timer stops while the barrel is off target. Each side "
                             "uses its own value: the server's decides NPC fire, the client's "
                             "the lock timer of the player's own guns."),
    };

    DecompExtended::Registration s_GunKeysRegistration(GUN_KEYS);

    CSimple* DecodeLockWatchable(CWatchable const* watch)
    {
        return CSimple::FromSelfWatchable(watch);
    }

    CWatchable const* EncodeLockWatchable(CSimple* target)
    {
        if (target == nullptr)
            return nullptr;
        return &target->GetSelfWatchable();
    }

} // namespace

float const CEGun::TARGET_POINT_VALID_TIME = 2.0f;

double CEGun::CJointChannel::AbsDelta() const
{
    double delta = fabs((double)m_Current - m_Desired);
    if (m_Limited != 0 || !(PI_FLOAT < delta))
        return delta;
    // The short way around is 2 pi - delta. Freelancer 1.1 uses pi - delta, a negative value that
    // is within every angle.
    if (s_FixTurretAimWraparound)
        return (double)TWO_PI_FLOAT - delta;
    return (double)PI_FLOAT - delta;
}

// Retail: 0x06297560
bool CEGun::CJointChannel::IsWithin(float threshold) const
{
    if (m_EngineIndex == INVALID_INSTANCE_INDEX)
        return true;
    return AbsDelta() < threshold;
}

// Helpers local to this file.
namespace
{
    // The angles that the joints need, for the lead position of the target or for storedRel, a
    // direction from the turret. The yaw joint turns the other way round, so the yaw is negated.
    void ComputeAimAngles(CEGun const& gun, float& outYaw, float& outPitch, bool useLead,
                          Vector const& storedRel)
    {
        Vector dir;
        if (useLead)
        {
            Vector lead = {0.0f, 0.0f, 0.0f};
            gun.ComputeTgtLeadPosition(lead);
            Vector origin = gun.GetTurretOrigin();
            dir.x = lead.x - origin.x;
            dir.y = lead.y - origin.y;
            dir.z = lead.z - origin.z;
        }
        else
        {
            dir = storedRel;
        }

        long const connector = gun.GetParentConnector(false);
        const Matrix* const ori = DALib::g_Engine->GetInstanceOrientation(
            connector);
        Matrix connectorOri(ori->e[0][0], ori->e[0][1], ori->e[0][2], ori->e[1][0], ori->e[1][1], ori->e[1][2], ori->e[2][0], ori->e[2][1], ori->e[2][2]);
        Matrix const combined = MultiplyMatrices(connectorOri, gun.GetTurretFrame());
        Matrix inv(combined.e[0][0], combined.e[1][0], combined.e[2][0],
                   combined.e[0][1], combined.e[1][1], combined.e[2][1],
                   combined.e[0][2], combined.e[1][2], combined.e[2][2]);
        Vector const local = RotateVector(inv, dir);
        // Each angle is rounded to float once.
        outYaw = -X87Atan2F((double)local.x, -(double)local.z);
        double const horiz = sqrt((double)local.z * local.z + (double)local.x * local.x);
        outPitch = X87AtanF((double)local.y / horiz);
    }
} // namespace

CEGun::CJointChannel::CJointChannel()
    : m_Owner(nullptr)
    , m_EngineIndex(INVALID_INSTANCE_INDEX)
    , m_Limited(1)
    , m_Desired(0.0f)
    , m_Current(0.0f)
    , m_Settled(0)
{
}

void CEGun::CJointChannel::Reset()
{
    m_Owner = nullptr;
    m_EngineIndex = INVALID_INSTANCE_INDEX;
    m_Limited = 1;
    m_Desired = 0.0f;
    m_Current = 0.0f;
    m_Settled = 0;
}

// Retail: 0x06299080
void CEGun::CJointChannel::Bind(CEGun* newOwner, long instance)
{
    m_Owner = newOwner;
    m_EngineIndex = (int)instance;
    // A range of 2 pi or more is a full turn.
    EngineJointBlock const* const rel = InstanceRelative(instance);
    if (rel != nullptr)
    {
        if (fabs((double)rel->Minimum - rel->Maximum) >= (double)TWO_PI_FLOAT)
            m_Limited = 0;
    }
    if (DALib::g_Engine->GetJointParams(m_EngineIndex, 0, &m_Current))
        return;

    g_Fdump(FDUMP_ERROR,
          "%s(%d) : *** ERROR: ID(0x%X) Failed to get_joint_state() for gun.  Get Scott. ARCH(%s) FILE(%s)",
          __FILE__, __LINE__, m_Owner->m_Owner->GetID(), m_Owner->m_Arch->Nickname.GetLogString(),
          m_Owner->m_Arch->DAArchetype.Value);
}

// Retail: 0x06299130
void CEGun::CJointChannel::Tick(float dt)
{
    double delta = (double)m_Desired - (double)m_Current;
    if (m_Limited == 0)
    {
        if (delta > (double)PI_FLOAT)
            delta -= (double)TWO_PI_FLOAT;
        else if (delta < -(double)PI_FLOAT)
            delta += (double)TWO_PI_FLOAT;
    }

    float next = m_Current;
    float const rate =
        (m_Owner != nullptr) ? m_Owner->GunArch()->TurnRate : 0.0f;
    double const step = (double)rate * (double)dt;
    float const stepF = (float)step;
    // The last step ends at the desired angle.
    if (step > fabs(delta))
    {
        next = (float)((double)next + delta);
    }
    else if (delta > 0.0)
    {
        next = stepF + next;
    }
    else
    {
        next = next - stepF;
    }

    if (next > PI_FLOAT)
        next = next - TWO_PI_FLOAT;
    else if (next < -PI_FLOAT)
        next = next + TWO_PI_FLOAT;

    // The engine can limit the angle, so it is read back.
    DALib::g_Engine->SetJointParams(m_EngineIndex, 0, &next);
    DALib::g_Engine->GetJointParams(m_EngineIndex, 0, &next);

    m_Settled = (fabs((double)m_Current - (double)next) < JOINT_SETTLED_ANGLE) ? 1 : 0;
    m_Current = next;
}

// Retail: 0x062a66a0
int CEGun::CJointChannel::GetID() const
{
    return m_EngineIndex;
}

// Retail: 0x06296f40
CEGun::CEGun(CEqObj* ownerObj, unsigned short equipID, Archetype::CGunArchetype const* archObj,
             bool missionFlag)
    : CELauncher(EQUIP_TYPE_GUN, ownerObj, equipID, archObj, missionFlag)
    , m_LockWatcher()
    , m_LockSubID(SUBOBJ_ID_NONE)
    , m_LockElapsed(0.0f)
{
    MatrixSetIdentity(m_TurretFrame);
    m_TargetPoint = {0.0f, 0.0f, 0.0f};
    m_TargetPointAge = FLT_MAX;
}

// Retail: 0x06297070
CEGun::~CEGun()
{
    // Must run while the object is still a CEGun, so that LoseJoints is called.
    CExternalEquip::Destroy();
}

CEGun* __cdecl CEGun::Cast(CEquip* equip)
{
    if (equip == nullptr || equip->GetType() != EQUIP_TYPE_GUN)
        return nullptr;
    return static_cast<CEGun*>(equip);
}

CEGun const* __cdecl CEGun::Cast(CEquip const* equip)
{
    return Cast(const_cast<CEquip*>(equip));
}

// Retail: 0x062970e0
bool CEGun::Activate(bool on)
{
    bool wasActive = IsActive();
    bool result = CEquip::Activate(on);
    if (wasActive != result && m_Owner != nullptr &&
        IsObjectClass(m_Owner, CObject::CLASS_SHIP))
    {
        static_cast<CShip*>(m_Owner)->SetGunStatsDirty();
    }
    return result;
}

// Retail: 0x06296ce0
bool CEGun::IsGuided() const
{
    return MunitionArch()->Seeker != Archetype::CMunitionArchetype::SEEKER_NONE;
}

// The target must be in the cone of g_MuzzleConeAngle around the first barrel.
// Retail: 0x062976f0
FireResult CEGun::CanFire(Vector const& target) const
{
    FireResult result = CELauncher::CanFire(target);
    if (result != FIRE_OK)
        return result;

    float const coneAngle = g_MuzzleConeAngle * DEGREES_TO_RADIANS_FLOAT;
    Vector muzzle = GetBarrelPosWS(0);
    Vector delta;
    delta.x = target.x - muzzle.x;
    delta.y = target.y - muzzle.y;
    delta.z = target.z - muzzle.z;
    // The server and the client decide with these values whether a gun fires. The components are
    // rounded to float, the length and the products are not.
    double const len = sqrt((double)delta.z * delta.z + (double)delta.y * delta.y +
                            (double)delta.x * delta.x);
    double const inv = 1.0 / len;
    Vector norm;
    norm.x = (float)(delta.x * inv);
    norm.y = (float)(delta.y * inv);
    norm.z = (float)(delta.z * inv);

    Vector dir = GetBarrelDirWS(0);
    double const dot = (double)norm.z * dir.z + (double)norm.y * dir.y + (double)norm.x * dir.x;
    double const coneCos = X87Cos((double)coneAngle);
    if (!(coneCos < dot))
        return FIRE_MUZZLE_CONE;

    if (!s_GunsFireInCruise && m_Owner != nullptr &&
        IsObjectClass(m_Owner, CObject::CLASS_SHIP))
    {
        CShip* ship = static_cast<CShip*>(m_Owner);
        if (ship->IsCruiseActive())
            return FIRE_CRUISE;
    }
    return FIRE_OK;
}

// Retail: 0x06297850
void CEGun::ConsumeFireResources()
{
    CELauncher::ConsumeFireResources();
    m_LockElapsed = 0.0f;
}

// Dispersion changes the direction, not the speed. A missile gets the target only after its lock.
// Retail: 0x06297870
void CEGun::ComputeLaunchInfoOneBarrel(ProjLaunchInfo& out, int barrel,
                                       Vector const& target) const
{
    Archetype::CMunitionArchetype const* const munition = static_cast<Archetype::CMunitionArchetype const*>(GetProjectile());
    if (munition->Seeker == Archetype::CMunitionArchetype::SEEKER_NONE)
    {
        // A bullet has the velocity of its owner added.
        Vector const ownerVel = m_Owner->GetVelocity();
        Vector dirVel;
        ComputeProjectilePosAndVelocityOneBarrel(out.Pos, dirVel, barrel, target);
        out.Velocity.x = dirVel.x + ownerVel.x;
        out.Velocity.y = dirVel.y + ownerVel.y;
        out.Velocity.z = dirVel.z + ownerVel.z;
        out.Orient = LookMatrix(out.Velocity);
    }
    else
    {
        CELauncher::ComputeLaunchInfoOneBarrel(out, barrel, target);
    }

    // The start velocity goes to the other side in a packet: the values are rounded to float only
    // where they are stored.
    float const spread = GunArch()->DispersionAngle;
    if (spread > 0.0f)
    {
        Vector& vel = out.Velocity;
        Vector const randObject = RandomVector(1.0f);
        Vector perp;
        perp.x = (float)((double)vel.z * randObject.y - (double)randObject.z * vel.y);
        perp.y = (float)((double)randObject.z * vel.x - (double)vel.z * randObject.x);
        perp.z = (float)((double)vel.y * randObject.x - (double)vel.x * randObject.y);
        float const speed = (float)(sqrt(((double)vel.x * vel.x +
                                                     (double)vel.y * vel.y) +
                                                    (double)vel.z * vel.z));
        // 1 / 32768, for rand().
        int const randValue = rand();
        double const lean = X87Tan((double)randValue * (1.0 / 32768.0) * spread) * speed;
        double const scale = lean / sqrt(((double)perp.z * perp.z +
                                          (double)perp.y * perp.y) +
                                         (double)perp.x * perp.x);
        double const leanX = perp.x * scale;
        float const leanY = (float)(perp.y * scale);
        float const leanZ = (float)(perp.z * scale);
        vel.x = (float)(leanX + vel.x);
        vel.y = leanY + vel.y;
        vel.z = leanZ + vel.z;
        // Back to the old speed.
        double const keep = (double)speed /
                            sqrt(((double)vel.x * vel.x + (double)vel.y * vel.y) +
                                 (double)vel.z * vel.z);
        vel.x = (float)(keep * vel.x);
        vel.y = (float)(keep * vel.y);
        vel.z = (float)(keep * vel.z);
        out.Orient = LookMatrix(vel);
    }

    if (munition->Seeker != Archetype::CMunitionArchetype::SEEKER_LOCK)
        return;

    double const remaining = (double)munition->TimeToLock - m_LockElapsed;
    if (!(remaining <= 0.0))
        return;

    CSimple* const locked = DecodeLockWatchable(m_LockWatcher.Target());
    if (locked != nullptr)
    {
        out.LockTarget = locked;
        out.LockSubID = m_LockSubID;
    }
}

// Retail: 0x062981e0
bool CEGun::SetTarget(CSimple* target, unsigned short subID)
{
    // A turret starts to aim at once, unless it has a target point.
    CSimple* current = DecodeLockWatchable(m_LockWatcher.Target());
    if (target == current && subID == m_LockSubID)
        return false;
    m_LockElapsed = 0.0f;
    m_LockWatcher.Set(EncodeLockWatchable(target));
    m_LockSubID = subID;
    if (!((m_Yaw.GetEngineIndex() != INVALID_INSTANCE_INDEX ||
         m_Pitch.GetEngineIndex() != INVALID_INSTANCE_INDEX) &&
        DecodeLockWatchable(m_LockWatcher.Target()) != nullptr && TARGET_POINT_VALID_TIME < m_TargetPointAge))
        return true;

    float yawRad = 0.0f;
    float pitchRad = 0.0f;
    ComputeAimAngles(*this, yawRad, pitchRad, true, m_TargetPoint);
    if (m_Yaw.GetEngineIndex() != INVALID_INSTANCE_INDEX &&
        (double)SEE_TARGET_ANGLE * JOINT_MOVE_ANGLE_FACTOR < fabs((double)yawRad - m_Yaw.GetCurrent()))
        AnimDB::Add(&m_Yaw);
    m_Yaw.SetDesired(yawRad);
    if (m_Pitch.GetEngineIndex() != INVALID_INSTANCE_INDEX &&
        (double)SEE_TARGET_ANGLE * JOINT_MOVE_ANGLE_FACTOR < fabs((double)pitchRad - m_Pitch.GetCurrent()))
        AnimDB::Add(&m_Pitch);
    m_Pitch.SetDesired(pitchRad);
    return true;
}

// Retail: 0x06298440
void CEGun::GetTarget(CSimple*& outTarget, unsigned short& outSubID) const
{
    outTarget = DecodeLockWatchable(m_LockWatcher.Target());
    outSubID = m_LockSubID;
}

// Retail: 0x06298470
void CEGun::SetTargetPoint(Vector const& point)
{
    Vector origin = GetTurretOrigin();
    m_TargetPoint.x = point.x - origin.x;
    m_TargetPoint.y = point.y - origin.y;
    m_TargetPoint.z = point.z - origin.z;
    m_TargetPointAge = 0.0f;
}

// A target point that is new enough comes before the target object.
// Retail: 0x06297120
bool CEGun::Update(float dt, unsigned flags)
{
    if (!CELauncher::Update(dt, flags))
        return false;

    if (m_Yaw.GetEngineIndex() != INVALID_INSTANCE_INDEX ||
        m_Pitch.GetEngineIndex() != INVALID_INSTANCE_INDEX)
    {
        double const newAge = (double)dt + m_TargetPointAge;
        m_TargetPointAge = (float)newAge;
        float yawRad = -0.0f;
        float pitchRad = 0.0f;
        if (newAge < TARGET_POINT_VALID_TIME)
        {
            ComputeAimAngles(*this, yawRad, pitchRad, false, m_TargetPoint);
        }
        else if (DecodeLockWatchable(m_LockWatcher.Target()) != nullptr)
        {
            ComputeAimAngles(*this, yawRad, pitchRad, true, m_TargetPoint);
        }
        if (m_Yaw.GetEngineIndex() != INVALID_INSTANCE_INDEX &&
            (double)SEE_TARGET_ANGLE * JOINT_MOVE_ANGLE_FACTOR < fabs((double)yawRad - m_Yaw.GetCurrent()))
            AnimDB::Add(&m_Yaw);
        m_Yaw.SetDesired(yawRad);
        if (m_Pitch.GetEngineIndex() != INVALID_INSTANCE_INDEX &&
            (double)SEE_TARGET_ANGLE * JOINT_MOVE_ANGLE_FACTOR < fabs((double)pitchRad - m_Pitch.GetCurrent()))
            AnimDB::Add(&m_Pitch);
        m_Pitch.SetDesired(pitchRad);
    }

    if (DecodeLockWatchable(m_LockWatcher.Target()) == nullptr)
        return true;
    if (!(MunitionArch()->TimeToLock > 0.0f))
        return true;

    bool increment = false;
    if ((m_Yaw.GetEngineIndex() == INVALID_INSTANCE_INDEX &&
         m_Pitch.GetEngineIndex() == INVALID_INSTANCE_INDEX) ||
        !(TARGET_POINT_VALID_TIME < m_TargetPointAge))
    {
        Vector lead;
        if (ComputeTgtLeadPosition(lead) && CanSeeTargetPoint(lead, SEE_TARGET_ANGLE))
            increment = true;
    }
    else
    {
        if (!m_Yaw.IsWithin(SEE_TARGET_ANGLE))
        {
            m_LockElapsed = 0.0f;
            return true;
        }
        if (m_Pitch.IsWithin(SEE_TARGET_ANGLE))
            increment = true;
    }

    if (increment)
        m_LockElapsed = dt + m_LockElapsed;
    else
        m_LockElapsed = 0.0f;
    return true;
}

void CEGun::BindTurretJoints(long root)
{
    const InstanceIndex rootInst = root;
    if (InstanceRelative(root)->Type == JOINT_TYPE_REV)
        m_Yaw.Bind(this, root);

    long child = DALib::g_Engine->GetRelatedInstance(
        rootInst, RELATED_CHILDREN, INVALID_INSTANCE_INDEX);
    while (child != INVALID_INSTANCE_INDEX)
    {
        EngineJointBlock const* const childRel = InstanceRelative(child);
        if (childRel != nullptr && childRel->Type == JOINT_TYPE_REV)
            m_Pitch.Bind(this, child);
        child = DALib::g_Engine->GetRelatedInstance(rootInst, RELATED_CHILDREN, child);
    }
}

// Retail: 0x062975b0
bool CEGun::Connect(char const* hpName)
{
    if (!CELauncher::Connect(hpName))
        return false;
    BindTurretJoints(GetRootIndex());
    ComputeTurretFrame();
    return true;
}

// Retail: 0x06297670
void CEGun::Disconnect()
{
    LoseJoints();
    CELauncher::Disconnect();
}

// Retail: 0x06297c70
void CEGun::ComputeTurretFrame()
{
    // The axes of the turret, in the space of the connector: pitch axis, yaw axis and their cross
    // product.
    long const root = GetRootIndex();
    long const conn = GetParentConnector(false);
    Matrix const connOri = *DALib::g_Engine->GetInstanceOrientation(conn);

    // Without a yaw joint it is the y axis of the root.
    Vector localYaw;
    if (m_Yaw.GetEngineIndex() != INVALID_INSTANCE_INDEX)
    {
        localYaw = InstanceRelative(root)->Axis;
    }
    else
    {
        EngineJointBlock const* const rel = InstanceRelative(root);
        Vector up = {0.0f, 1.0f, 0.0f};
        localYaw = RotateVector(rel->Orient, up);
    }
    Vector const yawAxisWS = RotateVector(connOri, localYaw);

    // Without a pitch joint it is the x axis of the root.
    Vector pitchAxisWS;
    if (m_Pitch.GetEngineIndex() != INVALID_INSTANCE_INDEX)
    {
        const InstanceIndex parent = DALib::g_Engine->GetInstanceParent((long)m_Pitch.GetEngineIndex());
        Matrix const parentOri = *DALib::g_Engine->GetInstanceOrientation(parent);
        EngineJointBlock const* const rel = InstanceRelative(m_Pitch.GetEngineIndex());
        pitchAxisWS = RotateVector(parentOri, rel->Axis);
    }
    else
    {
        Matrix const rootOri = *DALib::g_Engine->GetInstanceOrientation(root);
        Vector right = {1.0f, 0.0f, 0.0f};
        pitchAxisWS = RotateVector(rootOri, right);
    }

    Vector crossAxisWS;
    crossAxisWS.x = (float)((double)yawAxisWS.z * pitchAxisWS.y -
                                       (double)pitchAxisWS.z * yawAxisWS.y);
    crossAxisWS.y = (float)((double)pitchAxisWS.z * yawAxisWS.x -
                                       (double)yawAxisWS.z * pitchAxisWS.x);
    crossAxisWS.z = (float)((double)yawAxisWS.y * pitchAxisWS.x -
                                       (double)pitchAxisWS.y * yawAxisWS.x);

    Matrix const connOriT(connOri.e[0][0], connOri.e[1][0], connOri.e[2][0],
                          connOri.e[0][1], connOri.e[1][1], connOri.e[2][1],
                          connOri.e[0][2], connOri.e[1][2], connOri.e[2][2]);
    Matrix const basis(pitchAxisWS.x, yawAxisWS.x, crossAxisWS.x,
                       pitchAxisWS.y, yawAxisWS.y, crossAxisWS.y,
                       pitchAxisWS.z, yawAxisWS.z, crossAxisWS.z);
    m_TurretFrame = MultiplyMatrices(connOriT, basis);
}

// CanPointAt negates the yaw before it compares it with the limits of the joint.
// Retail: 0x06297fc0
void CEGun::DecomposeJointMotion(Vector const& dir, float& outYaw, float& outPitch) const
{
    long conn = GetParentConnector(false);
    const Matrix* ori = DALib::g_Engine->GetInstanceOrientation(conn);
    Matrix connOri(ori->e[0][0], ori->e[0][1], ori->e[0][2], ori->e[1][0], ori->e[1][1], ori->e[1][2], ori->e[2][0], ori->e[2][1], ori->e[2][2]);

    Matrix const combined = MultiplyMatrices(connOri, m_TurretFrame);
    Matrix inv(combined.e[0][0], combined.e[1][0], combined.e[2][0],
               combined.e[0][1], combined.e[1][1], combined.e[2][1],
               combined.e[0][2], combined.e[1][2], combined.e[2][2]);

    Vector const local = RotateVector(inv, dir);

    outYaw = X87Atan2F((double)local.x, -(double)local.z);
    double horiz = sqrt((double)local.z * local.z + (double)local.x * local.x);
    outPitch = X87AtanF((double)local.y / horiz);
}

// Retail: 0x062980d0
void CEGun::LocateJoints()
{
    BindTurretJoints(GetRootIndex());
    ComputeTurretFrame();
}

// The pitch joint, else the yaw joint, else the root, in world space.
// Retail: 0x06297b20
Vector CEGun::GetTurretOrigin() const
{
    if (m_Pitch.GetEngineIndex() != INVALID_INSTANCE_INDEX)
    {
        const InstanceIndex pitchInst = (long)m_Pitch.GetEngineIndex();
        Matrix const pitchOri = *DALib::g_Engine->GetInstanceOrientation(pitchInst);
        Vector const pitchPos = *DALib::g_Engine->GetInstancePosition(pitchInst);
        EngineJointBlock const* const rel = InstanceRelative(m_Pitch.GetEngineIndex());
        Vector const offset = RotateVector(pitchOri, rel->ChildPos);
        Vector origin;
        origin.x = pitchPos.x - offset.x;
        origin.y = pitchPos.y - offset.y;
        origin.z = pitchPos.z - offset.z;
        return origin;
    }
    if (m_Yaw.GetEngineIndex() != INVALID_INSTANCE_INDEX)
        return *DALib::g_Engine->GetInstancePosition((long)m_Yaw.GetEngineIndex());
    return *DALib::g_Engine->GetInstancePosition(GetRootIndex());
}

// Retail: 0x06297b00
bool CEGun::IsJointInMotion() const
{
    // True if both joints have stopped, although the name says the opposite.
    return m_Yaw.IsSettled() && m_Pitch.IsSettled();
}

// Retail: 0x06297c50
bool CEGun::IsMovable() const
{
    return !(m_Yaw.GetEngineIndex() == INVALID_INSTANCE_INDEX && m_Pitch.GetEngineIndex() == INVALID_INSTANCE_INDEX);
}

// A missile that locks its target has the range of its seeker.
// Retail: 0x06298e70
float CEGun::GetMunitionRange() const
{
    if (IsDestroyed())
        return 0.0f;
    Archetype::CMunitionArchetype const* const proj = static_cast<Archetype::CMunitionArchetype const*>(GetProjectile());
    if (proj->Seeker == Archetype::CMunitionArchetype::SEEKER_LOCK && proj->SeekerRange > 0.0f && proj->SeekerFovCos < 1.0f)
        return proj->SeekerRange;
    return GunArch()->GetMunitionRange();
}

// Retail: 0x06298ee0
float CEGun::GetSecondsTillLock() const
{
    Archetype::CMunitionArchetype const* const proj = static_cast<Archetype::CMunitionArchetype const*>(GetProjectile());
    if (proj->Seeker != Archetype::CMunitionArchetype::SEEKER_LOCK)
        return 0.0f;
    double const remaining = (double)proj->TimeToLock - m_LockElapsed;
    if (0.0 > remaining)
        return 0.0f;
    return (float)remaining;
}

// Retail: 0x062984d0
bool CEGun::CanSeeTargetPoint(Vector const& point, float angle) const
{
    Vector muzzle = GetBarrelPosWS(0);
    double const dx = (double)point.x - muzzle.x;
    double const dy = (double)point.y - muzzle.y;
    double const dzRetained = (double)point.z - muzzle.z;
    float const dz = (float)dzRetained;
    double const len = sqrt((dzRetained * dz + dx * dx) + dy * dy);
    float const inv = (float)(1.0 / len);
    float const nx = (float)(dx * inv);
    float const ny = (float)(dy * inv);
    float const nz = (float)((double)dz * inv);
    Vector dir = GetBarrelDirWS(0);
    double const dot = (double)dir.z * nz + (double)dir.y * ny + (double)nx * dir.x;
    double const coneCos = X87Cos((double)angle);
    return coneCos < dot;
}

// Retail: 0x06298590
bool CEGun::CanSeeTargetObject(float angle) const
{
    if (!s_NpcFireOnlyWhenAimed)
        return true;

    if (DecodeLockWatchable(m_LockWatcher.Target()) == nullptr)
        return false;

    // A turret with a target object answers from its joints.
    if ((m_Pitch.GetEngineIndex() != INVALID_INSTANCE_INDEX || m_Yaw.GetEngineIndex() != INVALID_INSTANCE_INDEX) &&
        TARGET_POINT_VALID_TIME < m_TargetPointAge)
    {
        if (!m_Yaw.IsWithin(angle))
            return false;
        if (!m_Pitch.IsWithin(angle))
            return false;
        return true;
    }

    Vector lead;
    if (!ComputeTgtLeadPosition(lead))
        return false;
    return CanSeeTargetPoint(lead, angle);
}

// Helpers local to this file.
namespace
{
    // True if value is within the limits of a joint, widened by angle on both sides.
    bool JointWindowContains(int engineIndex, float angle, float negAngle, float value)
    {
        float lo = negAngle;
        double hi = (double)angle;
        if (engineIndex != INVALID_INSTANCE_INDEX)
        {
            EngineJointBlock const* const rel = InstanceRelative(engineIndex);
            lo = (float)((double)negAngle + rel->Minimum);
            hi = (double)angle + rel->Maximum;
        }
        double const twoPi = (double)TWO_PI_FLOAT;
        double loX = (double)lo;
        while (loX > 0.0)
            loX -= twoPi;
        while (hi < 0.0)
            hi += twoPi;
        if (!(loX <= (double)value))
            return false;
        if (!((double)value <= hi))
            return false;
        return true;
    }
} // namespace

// Retail: 0x06298860
bool CEGun::CanPointAt(Vector const& point, float angle) const
{
    if (IsDestroyed())
        return false;

    Vector origin = GetTurretOrigin();
    Vector dir;
    dir.x = point.x - origin.x;
    dir.y = point.y - origin.y;
    dir.z = point.z - origin.z;
    float yawRad = 0.0f;
    float pitchRad = 0.0f;
    DecomposeJointMotion(dir, yawRad, pitchRad);

    float const negAngle = -angle;
    if (!JointWindowContains(m_Yaw.GetEngineIndex(), angle, negAngle, -yawRad))
        return false;
    if (!JointWindowContains(m_Pitch.GetEngineIndex(), angle, negAngle, pitchRad))
        return false;
    return true;
}

// Retail: 0x06298750
bool CEGun::GetTargetObjectPos(Vector& out) const
{
    CSimple* target = DecodeLockWatchable(m_LockWatcher.Target());
    if (target == nullptr)
        return false;
    if (m_LockSubID != SUBOBJ_ID_NONE &&
        IsObjectClass(target, CObject::CLASS_EQ_OBJ))
    {
        CEqObj const* eqTarget = static_cast<CEqObj const*>(target);
        if (eqTarget->GetSubObjCenterOfMass(m_LockSubID, out))
            return true;
    }
    out = target->GetCenterOfMass();
    return true;
}

// Retail: 0x06298f40
bool CEGun::ComputeTimeToTgt(Vector const& relPos, Vector const& relVel, float speed,
                             float& outTime)
{
    double const dot = (double)relPos.y * relVel.y +
                       (double)relPos.z * relVel.z +
                       (double)relPos.x * relVel.x;
    float const vel2 = (float)((double)relVel.x * relVel.x +
                                         (double)relVel.y * relVel.y +
                                         (double)relVel.z * relVel.z -
                                         (double)speed * speed);
    double const pos2 = (double)relPos.x * relPos.x +
                        (double)relPos.y * relPos.y +
                        (double)relPos.z * relPos.z;
    double const disc = dot * dot - pos2 * vel2;
    if (!(disc >= 0.0))
        return false;
    double const root = sqrt(disc);
    double const inv = 1.0 / vel2;
    float const t1 = (float)((root - dot) * inv);
    float const t2 = (float)((-dot - root) * inv);
    bool const firstPositive = t1 > 0.0f;
    bool const secondPositive = t2 > 0.0f;
    if (!firstPositive && !secondPositive)
        return false;
    outTime = firstPositive && (!secondPositive || t1 < t2) ? t1 : t2;
    return true;
}

// out is the target's position if no projectile can reach it.
// Retail: 0x06298b10
bool CEGun::ComputeTgtLeadPosition(Vector& out) const
{
    CSimple* target = DecodeLockWatchable(m_LockWatcher.Target());
    if (target == nullptr)
        return false;
    if (IsDestroyed())
        return false;

    Vector tgtPos;
    Vector tgtVel;
    if (m_LockSubID != SUBOBJ_ID_NONE &&
        IsObjectClass(target, CObject::CLASS_EQ_OBJ))
    {
        CEqObj const* eqTarget = static_cast<CEqObj const*>(target);
        if (!eqTarget->GetSubObjCenterOfMass(m_LockSubID, tgtPos))
            tgtPos = target->GetCenterOfMass();
        if (!eqTarget->GetSubObjVelocity(m_LockSubID, tgtVel))
            tgtVel = target->GetVelocity();
    }
    else
    {
        tgtPos = target->GetCenterOfMass();
        tgtVel = target->GetVelocity();
    }

    // The object that carries the first barrel, else the owner.
    CObject* shooter = static_cast<CObject*>(DALib::g_Engine->GetInstanceUserData(
        (long)(GetBarrels()[0].EngineIndex)));
    if (shooter == nullptr)
        shooter = m_Owner;
    Vector relPos;
    relPos.x = tgtPos.x - shooter->GetPosition().x;
    relPos.y = tgtPos.y - shooter->GetPosition().y;
    relPos.z = tgtPos.z - shooter->GetPosition().z;
    Vector shootVel = shooter->GetVelocity();
    Vector relVel;
    relVel.x = tgtVel.x - shootVel.x;
    relVel.y = tgtVel.y - shootVel.y;
    relVel.z = tgtVel.z - shootVel.z;

    // A missile steers, so it is aimed at the target itself.
    float speed = GunArch()->MuzzleVelocity;
    if (MunitionArch()->Seeker != Archetype::CMunitionArchetype::SEEKER_NONE)
        speed = SEEKER_LEAD_SPEED;

    float time = 0.0f;
    if (!ComputeTimeToTgt(relPos, relVel, speed, time))
    {
        out = tgtPos;
        return true;
    }
    out.x = (float)((double)relVel.x * time + tgtPos.x);
    out.y = (float)((double)relVel.y * time + tgtPos.y);
    out.z = (float)((double)relVel.z * time + tgtPos.z);
    return true;
}

// Retail: 0x0629fb90
Archetype::CGunArchetype const* CEGun::GunArch() const
{
    return static_cast<Archetype::CGunArchetype const*>(m_Arch);
}

// Retail: 0x062969c0
Archetype::CMunitionArchetype const* CEGun::MunitionArch() const
{
    return static_cast<Archetype::CMunitionArchetype const*>(GetProjectile());
}

// Retail: 0x06298170
void CEGun::LoseJoints()
{
    if (m_Yaw.GetEngineIndex() != INVALID_INSTANCE_INDEX)
        AnimDB::Rem(&m_Yaw);
    m_Yaw.Reset();
    if (m_Pitch.GetEngineIndex() != INVALID_INSTANCE_INDEX)
        AnimDB::Rem(&m_Pitch);
    m_Pitch.Reset();
}
