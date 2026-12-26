// The hooks of damage, death and docking (Decomp/PluginServer.h).
//
// Decomp-only.

#pragma once

#include "Decomp/PluginServer.h"
#include "Server/SpaceObjInfo.h"

class CSrvEqObj;
class CSrvGameObject;
struct DamageList;

// Adds new hit points of the hull or of a shield to the list, with the DAMAGE_ENTRY hooks for a ship
// or solar. A hook can change hitPts. false when a hook refused the damage.
bool ServerPluginsAddDamageEntry(const CSrvGameObject& object, DamageList& damage, unsigned short subObjID,
                                 float previousHitPts, float& hitPts);

// The EXPLOSION_HIT hooks. true when the explosion does no damage to the object.
bool ServerPluginsExplosionHit(const CSrvEqObj& object, DamageList& damage);

// Names the damage list for the SHIP_DESTROYED hooks of the next object that is destroyed.
class CServerPluginsDestroyCause
{
public:
    explicit CServerPluginsDestroyCause(const DamageList& damage);
    ~CServerPluginsDestroyCause();
    CServerPluginsDestroyCause(const CServerPluginsDestroyCause&) = delete;
    CServerPluginsDestroyCause& operator=(const CServerPluginsDestroyCause&) = delete;

private:
    const DamageList* const m_Outer;
};

// The SHIP_DESTROYED hooks. true when the players are not told about the death.
bool ServerPluginsShipDestroyed(const CSrvEqObj& object, DestroyType kind, WorldObjectID killerID);

// The DOCK hooks: BEFORE at its start, AFTER at its end.
class CServerPluginsDock
{
public:
    CServerPluginsDock(WorldObjectID shipID, WorldObjectID targetID, int dockPort, int response);
    ~CServerPluginsDock();
    CServerPluginsDock(const CServerPluginsDock&) = delete;
    CServerPluginsDock& operator=(const CServerPluginsDock&) = delete;

private:
    DecompServerDockArgs m_Args;
};
