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
#include "Common/Graphics/VisEffectArch.h"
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
    m_Companion.EffectArchetype = nullptr;
    m_Companion.Sound = nullptr;
    m_Companion.Effect = nullptr;
    m_Companion.Light = nullptr;
    m_Active = false;
    m_Placed = false;
    m_Object = nullptr;
}

// Retail: 0x00525140
CCliDynamicAsteroidGameobj::~CCliDynamicAsteroidGameobj()
{
    if (m_Companion.Effect != nullptr)
    {
        static_cast<CParticleEffect*>(m_Companion.Effect)->Release();
        m_Companion.Effect = nullptr;
    }
    if (m_Companion.Sound != nullptr)
    {
        m_Companion.Sound->Release();
        m_Companion.Sound = nullptr;
    }
    if (m_Companion.Light != nullptr)
    {
        m_Companion.Light->Release();
        m_Companion.Light = nullptr;
    }
    m_Companion.EffectArchetype = nullptr;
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
bool CCliDynamicAsteroidGameobj::Find(unsigned const&)
{
    return false;
}

// Only a shot of the player can release loot.
// Retail: 0x00525480
void CCliDynamicAsteroidGameobj::OnCollision(ClientCollisionRecord const* contact,
                                             void const*, CClientGameobj* other,
                                             void const* otherSubObjID)
{
    other->OnSurfaceCollisionHit(contact, otherSubObjID, this,
                   reinterpret_cast<void const*>((uintptr_t)SUBOBJ_ID_NONE));

    if (!m_Active)
        return;
    CObject* const otherObj = other->GetObject();
    if (otherObj == nullptr || !IsObjectClass(otherObj, CObject::CLASS_PROJECTILE))
        return;

    Explode(&contact->Point);

    if (static_cast<CProjectile const*>(otherObj)->GetOwner() != GetPlayerCharacterID())
        return;
    CliDynamicAsteroid* const owner = GetOwner();
    if (owner == nullptr)
        return;

    // The zone at the camera, not at the rock.
    Universe::IZone const* const zone = owner->GetCmnField()->GetLootableZone(owner->GetCameraPos());
    if (zone == nullptr)
        return;
    CmnAsteroid::LootableZoneEntry const* const loot =
        static_cast<CmnAsteroid::LootableZoneEntry const*>(zone->GetLootableInfo());
    if (loot == nullptr)
        return;

    // 1 of dynamic_loot_difficulty hits.
    double const roll = (double)rand() * RAND_SCALE;
    double const chance = 1.0 / loot->DynamicLootDifficulty;
    if (!(chance > roll))
        return;

    float const minimum = (float)loot->DynamicLootCountMin;
    float const invDetail = owner->InvDetailScale;
    float const range = (float)loot->DynamicLootCountMax - minimum;
    double const scaled =
        (double)rand() * invDetail * range * RAND_SCALE + minimum + 0.5f;
    unsigned const quantity = (unsigned)(int)scaled;

    Vector const& pos = GetPosition();
    unsigned const systemID = StarSysGetActiveSystemID();
    // The connection has ended.
    IServer* const server = GetLocalServerInterface();
    if (server == nullptr)
        return;
    server->MineAsteroid(systemID, pos, loot->DynamicLootContainerID.ID,
                         loot->DynamicLootCommodityID.ID, quantity, GetPlayerConnectionID());
}

// Also without an explosion archetype.
// Retail: 0x005255e0
void CCliDynamicAsteroidGameobj::Explode(Vector const* pos)
{
    m_Active = false;
    if (m_Object != nullptr)
        PhySys::SetCollisionState(m_Object, false);
    m_EffectList.Remove(&m_Companion);
    Vector const* const where = (pos != nullptr) ? pos : &GetPosition();
    Vector const copy = *where;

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
void CCliDynamicAsteroidGameobj::Place(Vector const* pos, float maxVelocity,
                                       float maxAngularVelocity)
{
    Matrix const identity(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f);
    _control87(0, 0);
    PhySys::BeamR(m_Object, *pos, identity, true);

    float const x = (float)rand() * RAND_SCALE2 - 1.0f;
    float const y = (float)rand() * RAND_SCALE2 - 1.0f;
    float const z = (float)rand() * RAND_SCALE2 - 1.0f;
    // The square with the sign kept makes slow movements more frequent.
    float signedX = x * x;
    if (!(x > 0.0f))
        signedX = -signedX;
    float signedY = y * y;
    if (!(y > 0.0f))
        signedY = -signedY;
    float signedZ = z * z;
    if (!(z > 0.0f))
        signedZ = -signedZ;

    Vector const target = Vector{signedX, signedY, signedZ} * maxVelocity;
    PhySys::AddToVelocity(m_Object, target - PhySys::GetVelocity(m_Object));

    Vector const angCurrent = PhySys::GetAngularVelocityOS(m_Object);
    float const r1 = (float)rand() * RAND_SCALE;
    float const r2Scaled = (float)rand() * RAND_SCALE * maxAngularVelocity;
    float const angX = (r2Scaled + r2Scaled) - maxAngularVelocity;
    float const r1Scaled = r1 * maxAngularVelocity;
    float const angY = (r1Scaled + r1Scaled) - maxAngularVelocity;
    float const angZ =
        (float)rand() * maxAngularVelocity * RAND_SCALE2 - maxAngularVelocity;
    PhySys::AddToAngularVelocityOS(m_Object, Vector{angX, angY, angZ} - angCurrent);

    if (m_Companion.Effect != nullptr)
        static_cast<CParticleEffect*>(m_Companion.Effect)->SetIntensity(0.0f);
}

CliDynamicAsteroid* CCliDynamicAsteroidGameobj::GetOwner() const
{
    return m_DynamicAsteroidOwner;
}

void CCliDynamicAsteroidGameobj::SetOwner(CliDynamicAsteroid* owner)
{
    m_DynamicAsteroidOwner = owner;
}
