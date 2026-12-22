// The explosion of a game object: effects, debris and the break-up into pieces.
//
// Retail: freelancer.exe, Client\space\explosion.cpp.

#include "Action_Explode.h"

#include "DALib/DALib.h"
#include "Common/CliArch.h"
#include "Space/Objects/Debris.h"
#include "Space/Objects/GameObj.h"
#include "Space/Objects/ClientObjDB.h"
#include "Common/CmnMisc.h"
#include "Common/PhySys.h"
#include "Common/Universe.h"
#include "DACOM/DACOM.h"
#include "EngBase/EngBase.h"
#include "Space/HUD/HUD_DamageIndicator.h"
#include "ParticleEffect.h"
#include "Space/PlayerBehavior.h"
#include "Space/Environment/StarSys.h"
#include "Common/Graphics/VisEffectArch.h"
#include "X86Math/X86Math.h"

#include <cmath>
#include <cstdlib>

namespace
{
    constexpr float RAND_SCALE = 1.0f / (RAND_MAX + 1);
    // Kilograms per metre of radius.
    constexpr float PIECE_MASS_PER_RADIUS = 200.0f;
    // The collision sphere of a piece is smaller than the piece.
    constexpr double PIECE_SPHERE_SCALE = 0.65;
    // Closer to the centre a piece flies in a random direction.
    constexpr double PIECE_MIN_DISTANCE = 0.0001;
    // The random part of the speed of a piece, as a share of debris_impulse.
    constexpr float PIECE_SCATTER_SHARE = 0.25f;
    // The largest random spin of a piece and of innards debris, in radians per second.
    constexpr float PIECE_SPIN = 2.0f;
    constexpr float INNARDS_SPIN = 5.0f;
    // In m_Elapsed and m_PrevElapsed.
    constexpr float EXPLODE_NOT_UPDATED = -1.0f;

    CClientGameobj* PlayerGameobj()
    {
        return static_cast<CClientGameobj*>(GetPlayerObjRW());
    }
} // namespace

CAction_Explode::CAction_Explode(Archetype::Explosion* arch, CClientGameobj* gameobj,
                               Vector const& pos)
    : m_Arch(arch), m_Gameobj(gameobj), m_Pos(pos), m_Lifetime(0.0f), m_Elapsed(EXPLODE_NOT_UPDATED),
      m_PrevElapsed(EXPLODE_NOT_UPDATED)
{
    float const lifetimeMin = m_Arch->Lifetime;
    float const lifetimeMax = m_Arch->LifetimeMax;
    m_Lifetime = (float)rand() * RAND_SCALE * (lifetimeMax - lifetimeMin) +
               lifetimeMin;
}

// Retail: 0x00536430
CAction_Explode::~CAction_Explode()
{
}

// On the player's ship, unless it explodes itself, and on all debris and dynamic asteroids.
void CAction_Explode::ApplyImpulses()
{
    CClientGameobj* const player = PlayerGameobj();
    if (player != nullptr)
    {
        unsigned const ownerID = m_Gameobj->GetID();
        if (player->GetID() != ownerID)
            ApplyImpulse(player);
    }
    ApplyImpulseToKind(ClientGameobjKind::DEBRIS);
    ApplyImpulseToKind(ClientGameobjKind::DYNAMIC_ASTEROID);
}

void CAction_Explode::ApplyImpulseToKind(ClientGameobjKind kind)
{
    CClientGameobj* go = ClientObjDB_GetKindHead(&kind);
    while (go != nullptr)
    {
        ApplyImpulse(go);
        go = go->GetListNext();
    }
}

// When the explosion reaches the player's ship and another object explodes.
void CAction_Explode::FlashDamageIndicator() const
{
    CClientGameobj* const player = PlayerGameobj();
    if (player == nullptr)
        return;
    unsigned const playerID = player->GetID();
    if (playerID == m_Gameobj->GetID())
        return;

    float playerRadius = 0.0f;
    Vector playerCenter;
    player->GetPhysicalRadius(playerRadius, playerCenter);
    float const reach = playerRadius + m_Arch->Radius;
    float const dx = m_Pos.x - playerCenter.x;
    float const dy = m_Pos.y - playerCenter.y;
    float const dz = m_Pos.z - playerCenter.z;
    if (!(reach * reach > dx * dx + dz * dz + dy * dy))
        return;
    CHUD_DamageIndicator* const indicator = GetHUDDamageIndicator();
    if (indicator != nullptr)
        indicator->FlashTowardsPoint(&m_Pos, m_Arch->Radius);
}

// The effects without a delay start at once.
// Retail: 0x005361e0
CAction_Explode* CAction_Explode::Create(Archetype::Explosion* arch, CClientGameobj* gameobj,
                                       Vector const* pos)
{
    CAction_Explode* const action = new CAction_Explode(arch, gameobj, *pos);

    if (arch->Impulse > 0.0f)
        action->ApplyImpulses();

    if (arch->HullDamage > 0.0f || arch->EnergyDamage > 0.0f)
        action->FlashDamageIndicator();

    action->Update(0.0f);
    return action;
}

bool CAction_Explode::LifetimeEndedThisTick() const
{
    // Only in the tick in which the lifetime ends.
    if (!(m_Lifetime <= 0.0f))
        return false;
    if (m_PrevElapsed == EXPLODE_NOT_UPDATED)
        return true;
    return m_Elapsed - m_PrevElapsed + m_Lifetime > 0.0f;
}

bool CAction_Explode::DelayReachedThisTick(float delay) const
{
    // A negative delay means the end of the lifetime.
    if (!(delay >= 0.0f))
        return LifetimeEndedThisTick();
    if (!(m_PrevElapsed < delay))
        return false;
    return m_Elapsed >= delay;
}

// Removes the object when the lifetime ends.
// Retail: 0x00536460
bool CAction_Explode::Update(float dt)
{
    // Something else has removed the object.
    if (m_Gameobj->IsDead())
        return false;

    m_PrevElapsed = m_Elapsed;
    if (m_Elapsed == EXPLODE_NOT_UPDATED)
        m_Elapsed = dt;
    else
        m_Elapsed = dt + m_Elapsed;
    m_Lifetime = m_Lifetime - dt;

    // At the place of the explosion, with the direction and the speed of the object.
    for (Archetype::ExplosionEffect const& effect : m_Arch->Effects)
    {
        if (!DelayReachedThisTick(effect.Strength))
            continue;
        Transform const& gameobjXform = m_Gameobj->GetTransform();
        Transform world;
        world.rotation = gameobjXform.rotation;
        world.translation = m_Pos;
        Vector const velocity = m_Gameobj->GetVelocity();
        if (effect.FX.IsEmpty())
            continue;
        CliCreateEffectWorldOneShot(FindEffectArch(&effect.FX.ID), &world, &velocity,
                                    nullptr);
    }

    if (m_Arch->InnardsDebrisNum > 0.0f &&
        DelayReachedThisTick(m_Arch->InnardsDebrisStartTime))
        SpawnInnardsDebris();

    if (!LifetimeEndedThisTick())
        return !(m_Lifetime <= 0.0f);

    if (m_Arch->Process != Archetype::Explosion::PROCESS_NONE)
        m_Gameobj->MarkForRemoval(true);
    if (m_Arch->Process == Archetype::Explosion::PROCESS_SHATTER)
        Shatter();

    return !(m_Lifetime <= 0.0f);
}

// Retail: 0x005366a0
void CAction_Explode::ApplyImpulse(CClientGameobj* target)
{
    CObject* const simple = GetEffectObject(target);
    Vector const center = simple->GetCenterOfMass();

    float const radius = m_Arch->Radius;
    float const dx = center.x - m_Pos.x;
    float const dy = center.y - m_Pos.y;
    float const dz = center.z - m_Pos.z;
    if (!(radius * radius > dz * dz + dy * dy + dx * dx))
        return;

    // An object exactly at the centre flies in a random direction.
    Vector direction = center - m_Pos;
    float const lengthSq =
        direction.z * direction.z + direction.y * direction.y + direction.x * direction.x;
    if (lengthSq == 0.0f)
    {
        direction = RandomOnUnitSphere();
    }
    else
    {
        direction *= 1.0f / std::sqrt(lengthSq);
    }

    // An object without a physics body does not move.
    if (simple->BodyPtr != nullptr)
        PhySys::AddImpulseAtPoint(simple, direction * m_Arch->Impulse, m_Pos);
}

// Retail: 0x00536800
void CAction_Explode::Shatter()
{
    // At most num_child_pieces.
    long const rootInstance = m_Gameobj->GetIndex();
    std::vector<CObject*> pieces;
    CollectChildPieces(rootInstance, m_Arch->NumChildPieces, pieces);

    for (CObject* const piece : pieces)
    {
        Vector radiusCenter;
        if (!(piece->GetPhysicalRadiusR(radiusCenter) > 0.0f))
        {
            piece->Release();
            continue;
        }

        // From debris_type.
        DebrisArch* const debrisArch = PickExplosionDebrisArch(&m_Arch->DebrisTypes);
        if (debrisArch == nullptr)
            continue;

        // A piece without a physics body gets a sphere.
        if (piece->BodyPtr == nullptr)
        {
            PhySys::CreateParms parms;
            Vector massCenter;
            parms.Mass = piece->GetPhysicalRadiusR(massCenter) * PIECE_MASS_PER_RADIUS;
            parms.SystemID = StarSysGetActiveSystemID();
            // Pieces of one object do not collide with each other. The name is copied without a
            // length test.
            char const* group = PhySys::GetCollisionGroup(GetEffectObject(m_Gameobj));
            char* out = parms.Name;
            char ch = '\0';
            do
            {
                ch = *group;
                ++group;
                *out = ch;
                ++out;
            } while (ch != '\0');
            Vector sphereCenter;
            float const sphereRadius =
                (float)(piece->GetPhysicalRadiusR(sphereCenter) * PIECE_SPHERE_SCALE);
            PhySys::BuildIVPSphere(piece, sphereRadius, parms);
        }

        CreateDebrisGameobjForObject(piece, debrisArch);

        // Away from the centre of the object.
        Vector const gameobjCenter = m_Gameobj->GetCenterOfMass();
        Vector const gameobjVelocity = m_Gameobj->GetVelocity();
        Vector const pieceCenter = PhySys::GetCenterOfMass(piece);
        Vector direction = pieceCenter - gameobjCenter;

        double const dy = direction.y;
        double const dz = direction.z;
        double const dx = direction.x;
        double const distance = std::sqrt(dy * dy + dz * dz + dx * dx);
        if (distance < PIECE_MIN_DISTANCE)
            direction = RandomOnUnitSphere();

        // debris_impulse is the speed, with a random part.
        float const debrisImpulse = m_Arch->DebrisImpulse;
        float const length = std::sqrt(
            direction.y * direction.y + direction.z * direction.z + direction.x * direction.x);
        direction *= debrisImpulse / length;
        direction += RandomInsideSphere(debrisImpulse * PIECE_SCATTER_SHARE);

        PhySys::AddToVelocity(piece, gameobjVelocity);
        if (piece->BodyPtr != nullptr)
            PhySys::LinearImpulse(piece, direction, 1.0f);
        PhySys::AddToAngularVelocityOS(piece, RandomInsideSphere(PIECE_SPIN));
    }
}

// maxPieces: further pieces are destroyed.
// Retail: 0x00536c20
void CAction_Explode::CollectChildPieces(long instance, int maxPieces,
                                        std::vector<CObject*>& pieces)
{
    IEngine* const engine = DALib::g_Engine;
    const InstanceIndex inst = instance;

    // Collecting a child detaches it, so the first child is asked for again.
    InstanceIndex child = engine->GetRelatedInstance(inst, RELATED_CHILDREN, INVALID_INSTANCE_INDEX);
    if (child != INVALID_INSTANCE_INDEX)
    {
        do
        {
            CollectChildPieces(child, maxPieces, pieces);
            child = engine->GetRelatedInstance(inst, RELATED_CHILDREN, INVALID_INSTANCE_INDEX);
        } while (child != INVALID_INSTANCE_INDEX);
        return;
    }

    // The root stays. Any other instance without children becomes a piece.
    const InstanceIndex parent = engine->GetInstanceParent(inst);
    if (parent == INVALID_INSTANCE_INDEX)
        return;
    CObject* const owner = static_cast<CObject*>(engine->GetInstanceUserData(inst));
    CObject* const parentOwner = static_cast<CObject*>(engine->GetInstanceUserData(parent));
    engine->DestroyJoint(parent, inst);

    if (owner == parentOwner)
    {
        // A part of its parent's object gets an object of its own.
        if (pieces.size() < (unsigned)maxPieces)
        {
            CObject* const piece = CObject::Alloc(CObject::CLASS_OBJECT);
            engine->SetInstanceTransform(inst, static_cast<IEngineInstance*>(piece));
            piece->Open(parentOwner->GetArchetype());
            pieces.push_back(piece);
        }
        else
        {
            engine->DestroyInstance(inst);
        }
        return;
    }

    // An object of its own, for example equipment. A body that was merged with the ship is
    // separated and can collide again.
    if (pieces.size() < (unsigned)maxPieces)
    {
        if (owner->PhysicsControlMode == PhySys::ANIM_TECHNIQUE_MERGED)
        {
            PhySys::DetachParms parms;
            Vector center;
            parms.Mass = owner->GetPhysicalRadiusR(center) * PIECE_MASS_PER_RADIUS;
            PhySys::Detach(owner, parms);
            owner->EnableCollisionsR(true);
        }
        else
        {
            PhySys::DeactivatePhysics(owner);
        }
        pieces.push_back(owner);
    }
    else
    {
        owner->Release();
    }
}

// Retail: 0x00536fb0
void CAction_Explode::SpawnInnardsDebris()
{
    // innards_debris_radius is optional.
    CObject* const simple = GetEffectObject(m_Gameobj);
    Vector radiusCenter;
    float spawnRadius = simple->GetPhysicalRadiusR(radiusCenter);
    if (m_Arch->InnardsDebrisRadius > 0.0f)
        spawnRadius = m_Arch->InnardsDebrisRadius;

    // innards_debris_object is missing.
    std::vector<unsigned> const& objects = m_Arch->InnardsDebrisObjects;
    int const objectCount = (int)objects.size();
    if (objectCount <= 0)
    {
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: [Explosion] %s has innards_debris_num = %d, but has no "
              "'innards_debris_object =' entries",
              __FILE__, __LINE__, m_Arch->Nickname.GetLogString(),
              (int)m_Arch->InnardsDebrisNum);
        return;
    }

    // The caller has checked innards_debris_num.
    int spawned = 0;
    do
    {
        int const pick = (rand() * objectCount) / (RAND_MAX + 1);
        Vector const offset = RandomInsideSphere(spawnRadius);
        Vector spawnPos = offset + m_Pos;
        IDString objectName;
        objectName.ID = objects[pick];
        Archetype::CRootArchetype* const objectArch =
            Archetype::GetSimple(Archetype::GetSimpleID(objectName));
        DebrisArch* const debrisArch = PickExplosionDebrisArch(&m_Arch->DebrisTypes);
        if (debrisArch != nullptr)
        {
            // Debris of one object does not collide with it.
            CClientDebrisGameobj* const debris =
                CreateDebrisGameobjFromArch(objectArch, debrisArch, &spawnPos);
            CObject* const debrisObject = GetEffectObject(debris);
            CObject* const source = GetEffectObject(m_Gameobj);
            PhySys::SetCollisionGroup(debrisObject, PhySys::GetCollisionGroup(source));
            Archetype::HookUpInstanceTreeMaterials(debrisObject->GetIndex());

            // Away from the centre, at a random part of twice debris_impulse.
            float const speed2 = m_Arch->DebrisImpulse + m_Arch->DebrisImpulse;
            Vector velocity = offset;
            float const scale =
                (float)rand() * RAND_SCALE * speed2 /
                std::sqrt(velocity.y * velocity.y + velocity.z * velocity.z +
                          velocity.x * velocity.x);
            velocity *= scale;
            velocity += m_Gameobj->GetVelocity();
            PhySys::AddToVelocity(debrisObject, velocity);
            PhySys::AddToAngularVelocityOS(debrisObject, RandomInsideSphere(INNARDS_SPIN));
        }
        ++spawned;
    } while ((float)spawned < m_Arch->InnardsDebrisNum);
}

// Retail: 0x00536b50
DebrisArch* PickExplosionDebrisArch(std::vector<Archetype::ExplosionDebrisType> const* types)
{
    float const roll = (float)rand() * RAND_SCALE;
    double sum = 0.0;
    int const count = (int)types->size();
    int index = 0;
    for (index = 0; index < count; ++index)
    {
        sum += (*types)[index].Count;
        if (roll < sum)
            break;
    }
    // The weights add up to less than 1.
    if (index >= count)
        return GetDefaultDebrisArch();

    // An unknown name gives the default.
    Archetype::ExplosionDebrisType const& drawn = (*types)[index];
    DebrisArch* const found = FindDebrisArch(&drawn.Debris);
    if (found != nullptr)
        return found;
    g_Fdump(FDUMP_WARNING,
          "%s(%d) : *** WARNING: Exploding: Couldn't find debris_type[%s]. using default.",
          __FILE__, __LINE__, drawn.Debris.GetLogString());
    return GetDefaultDebrisArch();
}
