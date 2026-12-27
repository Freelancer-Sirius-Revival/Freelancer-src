// The hooks of damage, death, docking and call signs (Decomp/PluginServer.h).
//
// Decomp-only.

#include "ServerPluginEvents.h"

#include "ServerPlugins.h"
#include "Space/SrvGameObject.h"
#include "Common/DamageList.h"
#include "Common/Ship.h"
#include "Server/Pub.h"

// Objects local to this file.
namespace
{
    // The list of the innermost CServerPluginsDestroyCause.
    DamageList const* s_DestroyCause = nullptr;
} // namespace

bool ServerPluginsAddDamageEntry(CSrvGameObject const& object, DamageList& damage, unsigned short subObjID,
                                 float previousHitPts, float& hitPts)
{
    bool const hasHooks = object.Ceqobj() != nullptr;
    DecompServerDamageArgs args = {sizeof(args)};
    if (hasHooks)
    {
        args.ObjectID = (unsigned int)object.GetID();
        args.ClientID = (unsigned int)object.Csimple()->GetOwnerPlayer();
        args.Damage = &damage;
        args.SubObjectID = subObjID;
        args.PreviousHitPts = previousHitPts;
        args.HitPts = hitPts;
        if (ServerPluginsRunHooks(DECOMP_SERVER_DAMAGE_ENTRY, DECOMP_HOOK_BEFORE, &args))
            return false;
        hitPts = args.HitPts;
    }
    damage.AddDamageEntry(subObjID, hitPts, DamageEntry::SubObjFate::NONE);
    if (hasHooks)
        ServerPluginsRunHooks(DECOMP_SERVER_DAMAGE_ENTRY, DECOMP_HOOK_AFTER, &args);
    return true;
}

bool ServerPluginsExplosionHit(CSrvEqObj const& object, DamageList& damage)
{
    DecompServerDamageArgs args = {sizeof(args)};
    args.ObjectID = (unsigned int)object.GetID();
    args.ClientID = (unsigned int)object.OwnerPlayer();
    args.Damage = &damage;
    return ServerPluginsRunHooks(DECOMP_SERVER_EXPLOSION_HIT, DECOMP_HOOK_BEFORE, &args);
}

CServerPluginsDestroyCause::CServerPluginsDestroyCause(DamageList const& damage)
    : m_Outer(s_DestroyCause)
{
    s_DestroyCause = &damage;
}

CServerPluginsDestroyCause::~CServerPluginsDestroyCause()
{
    s_DestroyCause = m_Outer;
}

bool ServerPluginsShipDestroyed(CSrvEqObj const& object, DestroyType kind, WorldObjectID killerID)
{
    // Other objects that this destruction damages have their own cause.
    DamageList const* const cause = s_DestroyCause;
    s_DestroyCause = nullptr;
    if (!IsObjectClass(object.GetCObject(), CObject::CLASS_SHIP))
        return false;
    DecompServerShipDestroyedArgs args = {sizeof(args)};
    args.ObjectID = (unsigned int)object.GetID();
    args.ClientID = (unsigned int)object.OwnerPlayer();
    args.Kind = (unsigned int)kind;
    args.KillerID = (unsigned int)killerID;
    args.Damage = cause;
    ServerPluginsRunHooks(DECOMP_SERVER_SHIP_DESTROYED, DECOMP_HOOK_BEFORE, &args);
    return args.HideDeathMessage != 0;
}

CServerPluginsDock::CServerPluginsDock(WorldObjectID shipID, WorldObjectID targetID, int dockPort, int response)
    : m_Args{sizeof(DecompServerDockArgs), (unsigned int)shipID, (unsigned int)targetID, dockPort, response}
{
    ServerPluginsRunHooks(DECOMP_SERVER_DOCK, DECOMP_HOOK_BEFORE, &m_Args);
}

CServerPluginsDock::~CServerPluginsDock()
{
    ServerPluginsRunHooks(DECOMP_SERVER_DOCK, DECOMP_HOOK_AFTER, &m_Args);
}

void __cdecl pub::Player::ChangeCallSign(DecompServerCallSignArgs& callSign)
{
    ServerPluginsRunHooks(DECOMP_SERVER_CALL_SIGN, DECOMP_HOOK_BEFORE, &callSign);
    callSign.Faction[DECOMP_FACTION_NAME_CHARS - 1] = '\0';
}
