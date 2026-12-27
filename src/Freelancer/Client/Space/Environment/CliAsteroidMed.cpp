// The real asteroids of a field, in cubes around the camera.
//
// Retail: freelancer.exe, Client\Space\CliAsteroid.cpp.

#include "CliAsteroidMed.h"

#include "CliAsteroid.h"
#include "Space/Effects/Action_Explode.h"
#include "Space/Objects/ClientObjDB.h"
#include "Server/Pub.h"
#include "Server/IServer.h"
#include "Server/IServerTypes.h"
#include "Common/CmnMisc.h"
#include "DACOM/DACOM.h"
#include "Space/PlayerSpawn.h"
#include "Network/ServerConnect.h"

#include <cstdint>
#include <utility>

CCliMedAsteroidGameobj::CCliMedAsteroidGameobj()
    : CClientGameobj(ClientGameobjKind::MED_ASTEROID)
{
}

// Retail: 0x00524ee0
bool CCliMedAsteroidGameobj::Find(WorldObjectID const& id)
{
    m_Object = CObject::Find(id, CObject::CLASS_ASTEROID);
    return m_Object != nullptr;
}

// Retail: 0x00524f20
void CCliMedAsteroidGameobj::OnSurfaceCollisionHit(ClientCollisionRecord const* contact,
                                                   void const* subObjID, CClientGameobj const* other,
                                                   void const* otherSubObjID)
{
    if (m_WatchListed != 0 && other != nullptr && other->GetObject() != nullptr &&
        IsObjectClass(other->GetObject(), CObject::CLASS_SHIP))
    {
        Explode(&contact->Point);
        return;
    }
    CClientGameobj::OnSurfaceCollisionHit(contact, subObjID, other, otherSubObjID);
}

// Retail: 0x00524f80
void CCliMedAsteroidGameobj::ReportCollisionToServer(ClientCollisionRecord const* contact,
                                                     void const* subObjID, CClientGameobj const* other,
                                                     void const* otherSubObjID)
{
    if (m_WatchListed == 0)
    {
        CClientGameobj::ReportCollisionToServer(contact, subObjID, other, otherSubObjID);
        return;
    }

    if (other->GetID() == NO_OBJECT_ID)
        return;

    // In multiplayer only for objects of the local player. An object that is no CSimple belongs to
    // the player.
    if (!SinglePlayer())
    {
        CObject const* const otherObj = other->GetObject();
        GameClientID owner = NO_CLIENT_ID;
        if (otherObj != nullptr && IsObjectClass(otherObj, CObject::CLASS_SIMPLE))
            owner = static_cast<CSimple const*>(otherObj)->GetOwnerPlayer();
        else
            owner = GetPlayerConnectionID();
        if (owner != GetPlayerConnectionID())
            return;
    }

    // The connection has ended.
    IServer* const server = GetLocalServerInterface();
    if (server == nullptr)
        return;
    SPBadLandsObjCollisionInfo info;
    info.BadLandsObjID = GetID();
    info.ObjectID = other->GetID();
    info.SubObjID = (unsigned short)reinterpret_cast<uintptr_t>(otherSubObjID);
    server->SPBadLandsObjCollision(info, GetPlayerConnectionID());
}

// Once; while another action waits, nothing happens.
// Retail: 0x00525040
void CCliMedAsteroidGameobj::Explode(Vector const* pos)
{
    if (m_Actions.GetActionCount() != 0)
        return;

    if (m_ExplosionArch == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", __FILE__, __LINE__,
              "asteroid_mine told to explode but has no explosion archetype");
        return;
    }
    if (m_ExplosionArch->Process != Archetype::Explosion::PROCESS_NONE)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", __FILE__, __LINE__,
              "Explosion process for asteroid should be set to none");
        return;
    }
    Vector const* const where = (pos != nullptr) ? pos : &GetPosition();
    m_Actions.Add(CAction_Explode::Create(m_ExplosionArch, this, where));
}

CliAsteroidCube::CliAsteroidCube()
    : CubeID(0)
{
}

// The object database deletes the asteroids later.
// Retail: 0x00524af0
CliAsteroidCube::~CliAsteroidCube()
{
    for (std::pair<unsigned long const, CCliMedAsteroidGameobj*> const& entry : Asteroids)
        entry.second->MarkForRemoval(true);
}

// A new asteroid goes into the object database, one that is gone is removed later.
// Retail: 0x00524cb0
void CliAsteroidCube::ApplyEvent(CmnAsteroid::AsteroidMarker const* event)
{
    std::map<unsigned long, CCliMedAsteroidGameobj*>::iterator const it =
        Asteroids.find(event->AsteroidID);

    if (event->CubeActive)
    {
        if (it != Asteroids.end())
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", __FILE__, __LINE__,
                  "asteroid cube told to create asteroid that already exists");
            return;
        }
        CCliMedAsteroidGameobj* const med = new CCliMedAsteroidGameobj();
        Asteroids.insert(std::pair<unsigned long const, CCliMedAsteroidGameobj*>(
            event->AsteroidID, med));
        med->Find(event->ObjID);
        med->PostCreateInit();
        // PostCreateInit must run without the flag.
        med->SetWatchListed(event->InstantKill);
        ClientObjDB_RegisterGameobj(med, false);
        return;
    }

    if (it == Asteroids.end())
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", __FILE__, __LINE__,
              "asteroid cube told to delete asteroid that does not exist");
        return;
    }
    it->second->MarkForRemoval(true);
    Asteroids.erase(it);
}
