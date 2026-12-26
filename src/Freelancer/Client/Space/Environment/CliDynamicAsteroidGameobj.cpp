// The game object of a dynamic asteroid.
//
// Retail: freelancer.exe, Client\Space\CliAsteroid.cpp.

#include "CliDynamicAsteroidGameobj.h"
#include "Common/Asteroid.h"
#include "Common/Projectile.h"

#include "DALib/DALib.h"
#include "CliAsteroidMed.h"
#include "Space/Effects/CliLauncher.h"
#include "Common/CliArch.h"
#include "Space/Effects/Action_Explode.h"
#include "Space/Objects/ClientObjDB.h"
#include "Common/Archetype.h"
#include "Common/CmnMisc.h"
#include "Common/PhySys.h"
#include "Server/Pub.h"
#include "Server/IServer.h"
#include "Common/Universe.h"
#include "DACOM/DACOM.h"
#include "DACOM/IIDs.h"
#include "EngBase/EngBase.h"
#include "Common/Graphics/GameLight.h"
#include "Common/INIColor.h"
#include "Core/GameOptions.h"
#include "Space/Effects/ParticleEffect.h"
#include "Space/PlayerBehavior.h"
#include "Space/PlayerSpawn.h"
#include "Render/IMaterial.h"
#include "Render/IRenderPipeline.h"
#include "Render/IMesh.h"
#include "RendComp/RendComp.h"
#include "Render/Slots.h"
#include "Network/ServerConnect.h"
#include "SoundManager/SoundManager.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Space/SceneObjDraw.h"
#include "StarSys.h"
#include "X86Math/X86Math.h"

#include <cstdint>
#include <cstdlib>
#include <float.h>

namespace
{
    // To a random number from 0 to 1.
    constexpr float RAND_SCALE = 3.0517578125e-05f;
    // To a random number from 0 to 2.
    constexpr float RAND_SCALE2 = 6.103515625e-05f;
} // namespace

CCliDynamicAsteroidGameobj::CCliDynamicAsteroidGameobj(CliDynamicAsteroid* owner)
    : CClientGameobj(ClientGameobjKind::DYNAMIC_ASTEROID)
{
    SetOwner(owner);
    m_Active = false;
    m_Placed = false;
    m_Health = 0.0f;
    m_Object = nullptr;
}

// Retail: 0x00525690
int CCliDynamicAsteroidGameobj::GetType(Uint& outType) const
{
    outType = OBJ_ASTEROID;
    return 0;
}

// Retail: 0x005251d0
void CCliDynamicAsteroidGameobj::Create(Archetype::CRootArchetype* arch)
{
    CreateOfClass(CObject::CLASS_DYNAMIC_ASTEROID, arch);
    m_Object->Open(arch);
}

// Retail: 0x0053f330
bool CCliDynamicAsteroidGameobj::Find(const unsigned&)
{
    return false;
}

// Only a shot of the player can release loot.
// Retail: 0x00525480
void CCliDynamicAsteroidGameobj::OnCollision(const ClientCollisionRecord* contact,
                                             const void*, CClientGameobj* other,
                                             const void* otherSubObjID)
{
    other->OnSurfaceCollisionHit(contact, otherSubObjID, this,
                   reinterpret_cast<const void*>((uintptr_t)SUBOBJ_ID_NONE));

    if (!m_Active)
        return;
    const CObject* const otherObj = other->GetObject();
    if (otherObj == nullptr || !IsObjectClass(otherObj, CObject::CLASS_PROJECTILE))
        return;

    // The original explodes on any hit. Only munitions have hull damage; mines and
    // countermeasures leave the health as it is.
    const CMunition* const munition =
        ObjectCast<CMunition>(otherObj, CObject::CLASS_MUNITION);
    if (munition != nullptr)
    {
        // Negative hull damage repairs, up to the archetype's hit points.
        const float maximum = m_Object->GetArchetype()->HitPts;
        m_Health -= munition->Munitionarch()->HullDamage;
        if (m_Health > maximum)
            m_Health = maximum;
    }
    if (m_Health > 0.0f)
        return;

    Explode(&contact->Point);

    if (static_cast<const CProjectile*>(otherObj)->GetOwner() != GetPlayerCharacterID())
        return;
    const CliDynamicAsteroid* const owner = GetOwner();
    if (owner == nullptr)
        return;

    // The zone at the camera, not at the rock.
    const Universe::IZone* const zone = owner->GetCmnField()->GetLootableZone(owner->GetCameraPos());
    if (zone == nullptr)
        return;
    const CmnAsteroid::LootableZoneEntry* const loot =
        static_cast<const CmnAsteroid::LootableZoneEntry*>(zone->GetLootableInfo());
    if (loot == nullptr)
        return;

    // 1 of dynamic_loot_difficulty hits.
    const double roll = (double)rand() * RAND_SCALE;
    const double chance = 1.0 / loot->DynamicLootDifficulty;
    if (chance <= roll)
        return;

    const float minimum = (float)loot->DynamicLootCountMin;
    const float invDetail = owner->InvDetailScale;
    const float range = (float)loot->DynamicLootCountMax - minimum;
    const double scaled =
        (double)rand() * invDetail * range * RAND_SCALE + minimum + 0.5f;
    const unsigned quantity = (unsigned)(int)scaled;

    const Vector& pos = GetPosition();
    const unsigned systemID = StarSysGetActiveSystemID();
    // The connection has ended.
    IServer* const server = GetLocalServerInterface();
    if (server == nullptr)
        return;
    server->MineAsteroid(systemID, pos, loot->DynamicLootContainerID.ID,
                         loot->DynamicLootCommodityID.ID, quantity, GetPlayerConnectionID());
}

// Also without an explosion archetype.
// Retail: 0x005255e0
void CCliDynamicAsteroidGameobj::Explode(const Vector* pos)
{
    m_Active = false;
    if (m_Object != nullptr)
        PhySys::SetCollisionState(m_Object, false);
    m_EffectList.Remove(&m_Companion);
    const Vector* const where = (pos != nullptr) ? pos : &GetPosition();
    const Vector copy = *where;

    if (m_ExplosionArch == nullptr)
        return;
    if (m_ExplosionArch->Process != Archetype::Explosion::PROCESS_NONE)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", __FILE__, __LINE__,
              "Explosion process for dynamic asteroid should be set to NONE");
        return;
    }
    m_Actions.Add(CAction_Explode::Create(m_ExplosionArch, this, &copy));
}

// At pos, with a random movement and spin.
// Retail: 0x00525200
void CCliDynamicAsteroidGameobj::Place(const Vector* pos, float maxVelocity,
                                       float maxAngularVelocity)
{
    const Matrix identity(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f);
    _control87(0, 0);
    PhySys::BeamR(m_Object, *pos, identity, true);

    const float x = (float)rand() * RAND_SCALE2 - 1.0f;
    const float y = (float)rand() * RAND_SCALE2 - 1.0f;
    const float z = (float)rand() * RAND_SCALE2 - 1.0f;
    // The square with the sign kept makes slow movements more frequent.
    float signedX = x * x;
    if (x <= 0.0f)
        signedX = -signedX;
    float signedY = y * y;
    if (y <= 0.0f)
        signedY = -signedY;
    float signedZ = z * z;
    if (z <= 0.0f)
        signedZ = -signedZ;

    const Vector target = Vector{signedX, signedY, signedZ} * maxVelocity;
    PhySys::AddToVelocity(m_Object, target - PhySys::GetVelocity(m_Object));

    const Vector angCurrent = PhySys::GetAngularVelocityOS(m_Object);
    const float r1 = (float)rand() * RAND_SCALE;
    const float r2Scaled = (float)rand() * RAND_SCALE * maxAngularVelocity;
    const float angX = (r2Scaled + r2Scaled) - maxAngularVelocity;
    const float r1Scaled = r1 * maxAngularVelocity;
    const float angY = (r1Scaled + r1Scaled) - maxAngularVelocity;
    const float angZ =
        (float)rand() * maxAngularVelocity * RAND_SCALE2 - maxAngularVelocity;
    PhySys::AddToAngularVelocityOS(m_Object, Vector{angX, angY, angZ} - angCurrent);

    if (m_Companion.Effect != nullptr)
        static_cast<CParticleEffect*>(m_Companion.Effect)->SetIntensity(0.0f);
}

void CCliDynamicAsteroidGameobj::ResetHealth()
{
    m_Health = m_Object->GetArchetype()->HitPts;
}

CliDynamicAsteroid* CCliDynamicAsteroidGameobj::GetOwner() const
{
    return m_DynamicAsteroidOwner;
}

void CCliDynamicAsteroidGameobj::SetOwner(CliDynamicAsteroid* owner)
{
    m_DynamicAsteroidOwner = owner;
}
