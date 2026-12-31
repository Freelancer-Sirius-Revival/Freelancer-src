// The hooks of damage (Decomp/PluginServer.h).
//
// Decomp-only.

#pragma once

class CSrvGameObject;
struct DamageList;

// Adds new hit points of the hull or of a shield to the list, with the DAMAGE_ENTRY hooks for a ship
// or solar. A hook can change hitPts. false when a hook refused the damage.
bool ServerPluginsAddDamageEntry(const CSrvGameObject& object, DamageList& damage, unsigned short subObjID,
                                 float previousHitPts, float& hitPts);
