// The calls that clients make: tests against the sender.
//
// Decomp-only.

#include "AntiCheat.h"
#include "ServerInternal.h"
#include "Server/IServerImpl.h"

namespace
{
    // The server as its clients see it. The other functions are those of IServerImpl, which has no
    // data. A call that one of them makes on itself also comes through here. Calls without a
    // session are tested here against the sender of the packet.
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

IServer* Server_GetClientCallInterface()
{
    return &s_ClientCallFilter;
}
