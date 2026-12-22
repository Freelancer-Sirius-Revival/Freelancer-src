// CSrvLoot: loot in space.
//
// Retail: Server.dll, Server\Space\Loot.cpp, class Loot.

#include "SrvGameObject.h"
#include "Common/Constants.h"
#include "Server/StarSystem.h"
#include "Server/CreateInfo.h"
#include "Server/Controller.h"
#include "Common/CmnMisc.h"
#include "Common/FLIDMaker.h"
#include "DACOM/DACOM.h"
#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "Common/Loot.h"

#include <cstdlib>
#include <list>
#include <vector>

// Constants local to this file.
namespace
{
    constexpr double PLAYER_SCAN_INTERVAL_SECONDS = 3.0;
    constexpr int MAX_SPLIT_CRATES = 5;
    constexpr double SPLIT_KICK_SCALE = 10.0;
    constexpr double SPLIT_SPIN_RANGE = 0.8;
    constexpr double SPLIT_SPIN_OFFSET = 0.4;
} // namespace

// Loot needs Open before its engine instance.
// Retail: 0x06cf2440
bool CSrvLoot::Create(Archetype::CRootArchetype* arch)
{
    m_Object = CObject::Alloc(CObject::CLASS_LOOT);

    CObject* narrowed = m_Object;
    if (narrowed == nullptr || !IsObjectClass(narrowed, CObject::CLASS_LOOT))
    {
        narrowed = nullptr;
    }
    narrowed->Open(arch);

    arch->CreateInstance(static_cast<IEngineInstance*>(m_Object));

    DALib::g_Engine->UpdateInstance(m_Object->GetIndex(), 0, 0.0f);

    return GetIndex() != INVALID_INSTANCE_INDEX;
}

CSrvLoot::~CSrvLoot()
{
}

CSrvLoot::CSrvLoot()
    : m_CheckTimer(0.0f)
    , m_UnseenLife(0.0f)
    , m_DecayAccum(0.0f)
{
}

// Retail: 0x06d02cb0
bool CSrvLoot::Find(unsigned int const& id)
{
    // Loot cannot be found by id.
    (void)id;
    return false;
}

// Vanishes after a time without a player nearby, unless it is invincible.
// Retail: 0x06cf24c0
bool CSrvLoot::Update(float dt)
{
    if (!CSrvGameObject::Update(dt))
        return false;

    // The client of a player moves his loot.
    unsigned int const mode = (Csimple()->GetOwnerPlayer() != 0) ? CObject::UPDATE_DUMB
                                                            : CObject::UPDATE_DEFAULT;
    m_Object->Update(dt, mode);

    UpdateDecay(dt);

    if (IsDestroyed())
        return false;

    if (!IsInvincible())
    {
        double const newCheckTimer = (double)dt + (double)m_CheckTimer;
        m_CheckTimer = (float)newCheckTimer;
        m_UnseenLife = m_UnseenLife - dt;
        if (newCheckTimer > PLAYER_SCAN_INTERVAL_SECONDS)
        {
            float const radiusSq = g_LootUnseenRadius * g_LootUnseenRadius;
            ObjDBCursor cursor(OBJ_SHIP_MASK);
            IObjRW* other = GetOwnerSystem()->GetNext(&cursor);
            while (other != nullptr)
            {
                if (other->IsPlayer())
                {
                    Vector const& mine = GetPosition();
                    Vector const& theirs = other->GetPosition();
                    double const dx = (double)theirs.x - (double)mine.x;
                    double const dy = (double)theirs.y - (double)mine.y;
                    double const dz = (double)theirs.z - (double)mine.z;
                    double const distSq = (dx * dx + dz * dz) + dy * dy;
                    if (distSq < (double)radiusSq)
                        m_UnseenLife = g_LootUnseenLifeTime;
                }
                other = GetOwnerSystem()->GetNext(&cursor);
            }

            if (m_UnseenLife < 0.0f)
                Destroy(DESTROY_VANISH, GetID());
            else
                m_CheckTimer = 0.0f;
        }
    }

    return !IsDestroyed();
}

// Only DESTROY_FUSE sets off the explosion and drops the contents.
// Retail: 0x06cf2660
bool CSrvLoot::Destroy(DestroyType kind, unsigned int objID)
{
    ObjectDestroyedMessage event;
    event.ObjID = GetID();
    event.KillerID = objID;
    event.SystemID = GetOwnerSystem()->GetSystemInfo()->NicknameID;
    event.OwnerPlayer = 0;
    event.Kind = kind;
    event.Position = GetPosition();
    Server_ControllerDispatch(0, pub::Controller::Message::OBJECT_DESTROYED, &event);

    CSrvGameObject::Destroy(kind, objID);

    if (kind == DESTROY_FUSE)
    {
        ExplodeOnDestroy();
        SplitStack();
    }

    return true;
}

// An entry that is not for the root belongs to the contents: HitPts 0 takes one unit away.
// Retail: 0x06cf2750
void CSrvLoot::ApplyDamageList(DamageList& damage)
{
    // reported, but not refused
    if (IsInDamageCallback())
    {
        char const* const causeName = DamageList::DmgCauseToString(damage.Cause);
        char const* const archName = Cloot()->GetArchetype()->Nickname.GetLogString();
        unsigned int const id = GetID();
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: ID(0x%X) Arch(%s): Tried to apply damage of type %s within "
              "another damage callback.",
              __FILE__, __LINE__, id, archName, causeName);
    }

    SetInDamageCallback(true);

    if (damage.Count != 0)
    {
        for (DamageEntry const& entry : damage.Entries)
        {
            if (entry.SubObjID == SUBOBJ_ID_ROOT)
            {
                ApplyRootDamage(entry);
            }
            else if (entry.HitPts > 0.0f)
            {
                Cloot()->SetContentsHitPts(entry.HitPts);
            }
            else
            {
                // the next unit is intact
                Cloot()->SetUnits(Cloot()->GetUnits() - 1);
                Cloot()->SetContentsHitPts(Cloot()->ContentsArch()->HitPts);
            }
        }
        GetOwnerSystem()->DamageObject(this, &damage);
    }

    if (damage.Destroyed && !IsDamageBlocked(damage) && !IsDestroyed())
        Destroy(DESTROY_FUSE, damage.InflictorID);

    SetInDamageCallback(false);
}

// At most one unit in each update. false when the last unit is gone.
// Retail: 0x06cf2910
bool CSrvLoot::UpdateDecay(float dt)
{
    Archetype::CEquipmentArchetype const* const contents = Cloot()->ContentsArch();
    if (contents->GetClassType() != Archetype::A_CLASS_COMMODITY)
        return true;

    double const decay =
        (double)static_cast<Archetype::CCommodityArchetype const*>(Cloot()->ContentsArch())
                                ->GetDecayPerSecond() *
        (double)dt;
    if (!(decay > 0.0))
        return true;

    double const newAccum = decay + (double)m_DecayAccum;
    m_DecayAccum = (float)newAccum;
    if (!(newAccum > (double)Cloot()->ContentsArch()->HitPts))
        return true;

    if (Cloot()->GetUnits() == 1)
    {
        Destroy(DESTROY_FUSE, GetID());
        return false;
    }

    // takes one unit away
    {
        DamageList damage;
        damage.Cause = DamageCause::LOOT_DECAY;
        damage.AddDamageEntry(SUBOBJ_ID_POWER, 0.0f, DamageEntry::SubObjFate::NONE);
        ApplyDamageList(damage);
    }

    m_DecayAccum = m_DecayAccum - Cloot()->ContentsArch()->HitPts;
    return true;
}

// Retail: 0x06cf2b10
void CSrvLoot::ExplodeOnDestroy()
{
    Archetype::CRootArchetype* const arch = Cloot()->GetArchetype();
    IDString const& explosionID = arch->ExplosionArch;
    if (explosionID.IsEmpty())
        return;

    Archetype::Explosion* const explosion = Archetype::GetExplosion(explosionID);
    if (explosion == nullptr)
        return;

    // An explosion needs a radius and an effect.
    if (!((double)explosion->Radius > EXPLOSION_THRESHOLD))
        return;
    if (!((double)explosion->Impulse > EXPLOSION_THRESHOLD) &&
        !((double)explosion->HullDamage > EXPLOSION_THRESHOLD) &&
        !((double)explosion->EnergyDamage > EXPLOSION_THRESHOLD))
    {
        return;
    }

    ExplosionDamageEvent blast;
    blast.InflictorID = 0;
    blast.SkipCollisionGroup = nullptr;
    blast.ExplodingObjID = GetID();
    blast.Cause = DamageCause::EXPLOSION;
    blast.Position = GetPosition();
    blast.ExplosionArch = explosion;
    GetOwnerSystem()->Explode(blast);
}

// Drops the contents of a cargo pod as at most five loot objects. The rest is lost.
// Retail: 0x06cf2c10
void CSrvLoot::SplitStack()
{
    if (Cloot()->GetArchetype()->GetClassType() != Archetype::A_CLASS_CARGO_POD)
        return;

    unsigned int remaining = Cloot()->GetUnits();
    unsigned int const perContainer =
        (unsigned int)Cloot()->ContentsArch()->UnitsPerContainer;
    if (!(perContainer < remaining))
        return;

    std::vector<FLootRecord> records;
    FLIDMaker* const maker = FLIDMaker::GetInstance();

    int index = 0;
    while (remaining != 0 && index <= MAX_SPLIT_CRATES - 1)
    {
        ++index;

        FLootRecord templateObject = {};
        templateObject.CanAITractor = true;
        records.push_back(templateObject);
        FLootRecord& record = records.back();

        record.ID = maker->AllocateObjectID();
        record.ContentsArch = Cloot()->ContentsArch();
        record.ContentsHitPts = Cloot()->GetContentsHitPts();
        record.Count = (int)((remaining > perContainer) ? perContainer : remaining);
        Archetype::CEquipmentArchetype* const appearance =
            const_cast<Archetype::CEquipmentArchetype*>(record.ContentsArch)->GetLootAppearance();
        record.Arch = appearance;
        record.HitPts = appearance->HitPts;
        record.Position = GetPosition();
        record.Orientation = GetTransform().rotation;
        record.Velocity = GetVelocity();

        // Pushes it in a random direction.
        int const speedRoll = rand();
        double const speed = (double)speedRoll * RAND_SCALE_DOUBLE;
        Vector const direction = RandomOnUnitSphere();
        double const speed2 = speed + speed;
        Vector push;
        push.x = (float)(speed2 * (double)direction.x);
        push.y = (float)(speed2 * (double)direction.y);
        push.z = (float)(speed2 * (double)direction.z);
        Vector kick;
        kick.x = (float)((double)push.x * SPLIT_KICK_SCALE);
        kick.y = (float)((double)push.y * SPLIT_KICK_SCALE);
        kick.z = (float)((double)push.z * SPLIT_KICK_SCALE);
        record.Velocity.x = (float)((double)kick.x +
                                               (double)record.Velocity.x);
        record.Velocity.y = (float)((double)kick.y +
                                               (double)record.Velocity.y);
        record.Velocity.z = (float)((double)kick.z +
                                               (double)record.Velocity.z);

        // Spins it around the X and Z axes.
        Matrix const& rot = record.Orientation;
        int const spinRollA = rand();
        float const spinA = (float)(
            (double)spinRollA * RAND_SCALE_DOUBLE * SPLIT_SPIN_RANGE - SPLIT_SPIN_OFFSET);
        Vector spinX = {(float)((double)rot.e[0][0] * (double)spinA),
                        (float)((double)rot.e[1][0] * (double)spinA),
                        (float)((double)rot.e[2][0] * (double)spinA)};

        int const spinRollB = rand();
        float const spinB = (float)(
            (double)spinRollB * RAND_SCALE_DOUBLE * SPLIT_SPIN_RANGE - SPLIT_SPIN_OFFSET);
        Vector spinZ = {(float)((double)rot.e[0][2] * (double)spinB),
                        (float)((double)rot.e[1][2] * (double)spinB),
                        (float)((double)rot.e[2][2] * (double)spinB)};

        record.AngularVelocity.x =
            (float)((double)spinX.x + (double)spinZ.x);
        record.AngularVelocity.y =
            (float)((double)spinX.y + (double)spinZ.y);
        record.AngularVelocity.z =
            (float)((double)spinX.z + (double)spinZ.z);

        remaining = remaining - (unsigned int)record.Count;
    }

    if (!records.empty())
    {
        int const count = (int)records.size();
        GetOwnerSystem()->CreateLoot(GetID(), LOOT_CREATE_DROPPED, &records[0], count);
    }
}

// Retail: 0x06d08eb0
unsigned int CSrvLoot::GetTypeBits() const
{
    return OBJ_LOOT;
}

CLoot* CSrvLoot::Cloot() const
{
    CObject* obj = Cobj();
    if (obj == nullptr)
        return nullptr;
    if (!IsObjectClass(obj, CObject::CLASS_LOOT))
        return nullptr;
    return static_cast<CLoot*>(obj);
}
