// The hooks of damage (Decomp/PluginServer.h).
//
// Decomp-only.

#include "ServerPluginEvents.h"

#include "ServerPlugins.h"
#include "Space/SrvGameObject.h"
#include "Common/DamageList.h"

bool ServerPluginsAddDamageEntry(const CSrvGameObject& object, DamageList& damage, unsigned short subObjID,
                                 float previousHitPts, float& hitPts)
{
    const bool hasHooks = object.Ceqobj() != nullptr;
    DecompServerDamageArgs args = {sizeof(args)};
    if (hasHooks)
    {
        args.ObjectID = (unsigned int)object.GetID();
        args.ClientID = (unsigned int)object.OwnerPlayer();
        args.Damage = &damage;
        args.SubObjectID = subObjID;
        args.PreviousHitPts = previousHitPts;
        args.HitPts = hitPts;
        if (ServerPluginsRunHooks(DECOMP_SERVER_DAMAGE_ENTRY, DECOMP_HOOK_BEFORE, &args))
            return false;
        hitPts = args.HitPts;
    }
    if (hitPts > previousHitPts)
        damage.AddRepairEntry(subObjID, hitPts);
    else
        damage.AddDamageEntry(subObjID, hitPts, DamageEntry::SubObjFate::NONE);
    if (hasHooks)
        ServerPluginsRunHooks(DECOMP_SERVER_DAMAGE_ENTRY, DECOMP_HOOK_AFTER, &args);
    return true;
}
