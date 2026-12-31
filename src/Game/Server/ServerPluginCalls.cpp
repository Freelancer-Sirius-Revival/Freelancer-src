// The calls that clients make: tests against the sender, and the hooks of Decomp/PluginServer.h.
//
// Decomp-only.

#include "ServerPlugins.h"

#include "AntiCheat.h"
#include "ServerInternal.h"
#include "Server/IServerImpl.h"
#include "Common/PluginHost.h"

namespace
{
    // One call of a client with hooks: the BEFORE hooks run at its start, the AFTER hooks at its end.
    class CClientCall
    {
    public:
        CClientCall(DecompServerHook hookID, GameClientID clientID, unsigned int objectID,
                    unsigned int value, const void* info)
            : m_HookID(hookID),
              m_Args{sizeof(DecompServerCallArgs), (unsigned int)clientID, objectID, value, info, 0}
        {
            m_Args.Skipped = ServerPluginsClientCall(m_HookID, DECOMP_HOOK_BEFORE, m_Args) ? 1 : 0;
        }
        ~CClientCall() { ServerPluginsClientCall(m_HookID, DECOMP_HOOK_AFTER, m_Args); }
        CClientCall(const CClientCall&) = delete;
        CClientCall& operator=(const CClientCall&) = delete;

        bool IsRefused() const { return m_Args.Skipped != 0; }

    private:
        const DecompServerHook m_HookID;
        DecompServerCallArgs m_Args;
    };

    // The server as its clients see it. The other functions are those of IServerImpl, which has no
    // data. A call that one of them makes on itself also comes through here. Calls without a
    // session are tested here against the sender of the packet, because a plugin that calls
    // g_Server may name any player or ship.
    class CClientCallFilter : public IServerImpl
    {
    public:
        void BaseEnter(UniverseBaseID baseID, GameClientID sessionID) override
        {
            baseID = AntiCheat::BaseToEnter(baseID, sessionID);
            if (baseID == NO_BASE_ID)
                return;
            IServerImpl::BaseEnter(baseID, sessionID);
        }

        void GFGoodSell(const GFGoodSellInfo& info, GameClientID sessionID) override
        {
            const CClientCall call(DECOMP_SERVER_GOOD_SELL, sessionID, 0, 0, &info);
            if (!call.IsRefused())
                IServerImpl::GFGoodSell(info, sessionID);
        }

        void PlayerLaunch(WorldObjectID shipID, GameClientID sessionID) override
        {
            if (!Server_CanLaunch(shipID, sessionID))
                return;
            // On a base the player could go on trading and repairing in space.
            const UniverseBaseID baseID = AntiCheat::BaseToLeave(sessionID);
            if (baseID != NO_BASE_ID)
            {
                IServerImpl::BaseEnter(baseID, sessionID);
                IServerImpl::BaseExit(baseID, sessionID);
            }
            IServerImpl::PlayerLaunch(shipID, sessionID);
        }

        void LaunchComplete(WorldObjectID baseObjID, WorldObjectID objectID) override
        {
            if (!AntiCheat::AcceptLaunchComplete(baseObjID, objectID))
                return;
            const CClientCall call(DECOMP_SERVER_LAUNCH_COMPLETE, NO_CLIENT_ID, (unsigned int)objectID, (unsigned int)baseObjID, nullptr);
            if (!call.IsRefused())
                IServerImpl::LaunchComplete(baseObjID, objectID);
        }

        void JumpInComplete(StarSystemID systemID, WorldObjectID objectID) override
        {
            if (!AntiCheat::AcceptJumpInComplete(systemID, objectID))
                return;
            IServerImpl::JumpInComplete(systemID, objectID);
        }

        void Hail(WorldObjectID shipID, WorldObjectID targetID, StarSystemID systemID) override
        {
            if (AntiCheat::AcceptHail(shipID))
                IServerImpl::Hail(shipID, targetID, systemID);
        }

        void StopTradeRequest(GameClientID sessionID) override
        {
            if (AntiCheat::AcceptStopTradeRequest(sessionID))
                IServerImpl::StopTradeRequest(sessionID);
        }
    };

    CClientCallFilter s_ClientCallFilter;
} // namespace

IServer* ServerPluginsClientInterface()
{
    return &s_ClientCallFilter;
}
