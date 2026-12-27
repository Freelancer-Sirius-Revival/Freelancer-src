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
bool ServerPluginsAddDamageEntry(CSrvGameObject const& object, DamageList& damage, unsigned short subObjID,
                                 float previousHitPts, float& hitPts);

// The EXPLOSION_HIT hooks. true when the explosion does no damage to the object.
bool ServerPluginsExplosionHit(CSrvEqObj const& object, DamageList& damage);

// Names the damage list for the SHIP_DESTROYED hooks of the next object that is destroyed.
class CServerPluginsDestroyCause
{
public:
    explicit CServerPluginsDestroyCause(DamageList const& damage);
    ~CServerPluginsDestroyCause();
    CServerPluginsDestroyCause(CServerPluginsDestroyCause const&) = delete;
    CServerPluginsDestroyCause& operator=(CServerPluginsDestroyCause const&) = delete;

private:
    DamageList const* const m_Outer;
};

// The SHIP_DESTROYED hooks. true when the players are not told about the death.
bool ServerPluginsShipDestroyed(CSrvEqObj const& object, DestroyType kind, WorldObjectID killerID);

// The DOCK hooks: BEFORE at its start, AFTER at its end.
class CServerPluginsDock
{
public:
    CServerPluginsDock(WorldObjectID shipID, WorldObjectID targetID, int dockPort, int response);
    ~CServerPluginsDock();
    CServerPluginsDock(CServerPluginsDock const&) = delete;
    CServerPluginsDock& operator=(CServerPluginsDock const&) = delete;

private:
    DecompServerDockArgs m_Args;
};
