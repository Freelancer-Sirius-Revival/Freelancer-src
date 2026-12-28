// The hooks of the calls that clients make (Decomp/PluginServer.h).
//
// Decomp-only.

#include "ServerPlugins.h"

#include "AntiCheat.h"
#include "ServerInternal.h"
#include "Server/IServerImpl.h"
#include "Common/PluginHost.h"

// Types and objects local to this file.
namespace
{
    // One call of a client: the BEFORE hooks run at its start, the AFTER hooks at its end.
    class CClientCall
    {
    public:
        CClientCall(DecompServerHook hookID, GameClientID clientID, unsigned int objectID,
                    unsigned int value, unsigned int secondValue, void const* info)
            : m_HookID(hookID),
              m_Args{sizeof(DecompServerCallArgs), (unsigned int)clientID, objectID, value, secondValue, info, 0}
        {
            m_Args.Skipped = ServerPluginsClientCall(m_HookID, DECOMP_HOOK_BEFORE, m_Args) ? 1 : 0;
        }
        ~CClientCall() { ServerPluginsClientCall(m_HookID, DECOMP_HOOK_AFTER, m_Args); }
        CClientCall(CClientCall const&) = delete;
        CClientCall& operator=(CClientCall const&) = delete;

        bool IsRefused() const { return m_Args.Skipped != 0; }

    private:
        DecompServerHook const m_HookID;
        DecompServerCallArgs m_Args;
    };

    // The server as its clients see it. The other functions are those of IServerImpl, which has no
    // data. A call that one of them makes on itself also comes through here. Calls without a
    // session are tested here against the sender of the packet, because a plugin that calls
    // g_Server may name any player or ship.
    class CClientCallFilter : public IServerImpl
    {
    public:
        void Login(const LoginInfo& info, GameClientID sessionID) override
        {
            CClientCall const call(DECOMP_SERVER_LOGIN, sessionID, 0, 0, 0, &info);
            if (!call.IsRefused())
                IServerImpl::Login(info, sessionID);
        }

        void DisConnect(GameClientID sessionID, FLConnection type) override
        {
            CClientCall const call(DECOMP_SERVER_DISCONNECT, sessionID, 0, (unsigned int)type, 0, nullptr);
            if (!call.IsRefused())
                IServerImpl::DisConnect(sessionID, type);
        }

        void CharacterInfoReq(GameClientID sessionID, bool sendEmpty) override
        {
            CClientCall const call(DECOMP_SERVER_CHARACTER_INFO_REQUEST, sessionID, 0, sendEmpty ? 1 : 0, 0, nullptr);
            if (!call.IsRefused())
                IServerImpl::CharacterInfoReq(sessionID, sendEmpty);
        }

        void CharacterSelect(const CharacterID& charID, GameClientID sessionID) override
        {
            CClientCall const call(DECOMP_SERVER_CHARACTER_SELECT, sessionID, 0, 0, 0, &charID);
            if (!call.IsRefused())
                IServerImpl::CharacterSelect(charID, sessionID);
        }

        void CreateNewCharacter(const CreateCharacterInfo& info, GameClientID sessionID) override
        {
            CClientCall const call(DECOMP_SERVER_CREATE_CHARACTER, sessionID, 0, 0, 0, &info);
            if (!call.IsRefused())
                IServerImpl::CreateNewCharacter(info, sessionID);
        }

        void DestroyCharacter(const CharacterID& charID, GameClientID sessionID) override
        {
            CClientCall const call(DECOMP_SERVER_DESTROY_CHARACTER, sessionID, 0, 0, 0, &charID);
            if (!call.IsRefused())
                IServerImpl::DestroyCharacter(charID, sessionID);
        }

        void BaseEnter(UniverseBaseID baseID, GameClientID sessionID) override
        {
            baseID = AntiCheat::BaseToEnter(baseID, sessionID);
            if (baseID == NO_BASE_ID)
                return;
            CClientCall const call(DECOMP_SERVER_BASE_ENTER, sessionID, (unsigned int)baseID, 0, 0, nullptr);
            if (!call.IsRefused())
                IServerImpl::BaseEnter(baseID, sessionID);
        }

        void BaseExit(UniverseBaseID baseID, GameClientID sessionID) override
        {
            CClientCall const call(DECOMP_SERVER_BASE_EXIT, sessionID, (unsigned int)baseID, 0, 0, nullptr);
            if (!call.IsRefused())
                IServerImpl::BaseExit(baseID, sessionID);
        }

        void GFGoodSell(const GFGoodSellInfo& info, GameClientID sessionID) override
        {
            CClientCall const call(DECOMP_SERVER_GOOD_SELL, sessionID, 0, 0, 0, &info);
            if (!call.IsRefused())
                IServerImpl::GFGoodSell(info, sessionID);
        }

        void PlayerLaunch(WorldObjectID shipID, GameClientID sessionID) override
        {
            CClientCall const call(DECOMP_SERVER_PLAYER_LAUNCH, sessionID, (unsigned int)shipID, 0, 0, nullptr);
            if (call.IsRefused() || !Server_CanLaunch(shipID, sessionID))
                return;
            // On a base the player could go on trading and repairing in space.
            UniverseBaseID const baseID = AntiCheat::BaseToLeave(sessionID);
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
            CClientCall const call(DECOMP_SERVER_LAUNCH_COMPLETE, NO_CLIENT_ID, (unsigned int)objectID, (unsigned int)baseObjID, 0, nullptr);
            if (!call.IsRefused())
                IServerImpl::LaunchComplete(baseObjID, objectID);
        }

        void JumpInComplete(StarSystemID systemID, WorldObjectID objectID) override
        {
            if (!AntiCheat::AcceptJumpInComplete(systemID, objectID))
                return;
            CClientCall const call(DECOMP_SERVER_JUMP_IN_COMPLETE, NO_CLIENT_ID, (unsigned int)objectID, (unsigned int)systemID, 0, nullptr);
            if (!call.IsRefused())
                IServerImpl::JumpInComplete(systemID, objectID);
        }

        void SystemSwitchOutComplete(WorldObjectID shipObjectID, GameClientID sessionID) override
        {
            CClientCall const call(DECOMP_SERVER_SYSTEM_SWITCH_OUT_COMPLETE, sessionID, (unsigned int)shipObjectID, 0, 0, nullptr);
            if (!call.IsRefused())
                IServerImpl::SystemSwitchOutComplete(shipObjectID, sessionID);
        }

        void SPObjUpdate(const SPObjUpdateInfo& info, GameClientID sessionID) override
        {
            CClientCall const call(DECOMP_SERVER_SHIP_UPDATE, sessionID, (unsigned int)info.ObjectID, 0, 0, &info);
            if (!call.IsRefused())
                IServerImpl::SPObjUpdate(info, sessionID);
        }

        void SPMunitionCollision(const SPMunitionCollisionInfo& info, GameClientID sessionID) override
        {
            CClientCall const call(DECOMP_SERVER_MUNITION_COLLISION, sessionID, (unsigned int)info.ObjectID, 0, 0, &info);
            if (!call.IsRefused())
                IServerImpl::SPMunitionCollision(info, sessionID);
        }

        void SetTarget(GameClientID playerID, const SetTargetInfo& info) override
        {
            CClientCall const call(DECOMP_SERVER_SET_TARGET, playerID, (unsigned int)info.ObjectID, 0, 0, &info);
            if (!call.IsRefused())
                IServerImpl::SetTarget(playerID, info);
        }

        void ActivateEquip(GameClientID playerID, const ActivateEquipInfo& info) override
        {
            CClientCall const call(DECOMP_SERVER_ACTIVATE_EQUIP, playerID, (unsigned int)info.ObjectID, 0, 0, &info);
            if (!call.IsRefused())
                IServerImpl::ActivateEquip(playerID, info);
        }

        void ActivateCruise(GameClientID playerID, const ActivateCruiseInfo& info) override
        {
            CClientCall const call(DECOMP_SERVER_ACTIVATE_CRUISE, playerID, (unsigned int)info.ObjectID, 0, 0, &info);
            if (!call.IsRefused())
                IServerImpl::ActivateCruise(playerID, info);
        }

        void ActivateThrusters(GameClientID playerID, const ActivateThrustersInfo& info) override
        {
            CClientCall const call(DECOMP_SERVER_ACTIVATE_THRUSTERS, playerID, (unsigned int)info.ObjectID, 0, 0, &info);
            if (!call.IsRefused())
                IServerImpl::ActivateThrusters(playerID, info);
        }

        void GoTradelane(GameClientID playerID, const GoTradelaneInfo& info) override
        {
            CClientCall const call(DECOMP_SERVER_GO_TRADELANE, playerID, (unsigned int)info.ObjectID, 0, 0, &info);
            if (!call.IsRefused())
                IServerImpl::GoTradelane(playerID, info);
        }

        void StopTradelane(GameClientID sessionID, WorldObjectID shipID, WorldObjectID tradelaneRing1,
                           WorldObjectID tradelaneRing2) override
        {
            CClientCall const call(DECOMP_SERVER_STOP_TRADELANE, sessionID, (unsigned int)shipID, (unsigned int)tradelaneRing1,
                                   (unsigned int)tradelaneRing2, nullptr);
            if (!call.IsRefused())
                IServerImpl::StopTradelane(sessionID, shipID, tradelaneRing1, tradelaneRing2);
        }

        void TractorObjects(GameClientID playerID, const TractorObjectsInfo& info) override
        {
            CClientCall const call(DECOMP_SERVER_TRACTOR_OBJECTS, playerID, (unsigned int)info.ObjectID, 0, 0, &info);
            if (!call.IsRefused())
                IServerImpl::TractorObjects(playerID, info);
        }

        void JettisonCargo(GameClientID playerID, const JettisonCargoInfo& info) override
        {
            CClientCall const call(DECOMP_SERVER_JETTISON_CARGO, playerID, (unsigned int)info.ObjectID, 0, 0, &info);
            if (!call.IsRefused())
                IServerImpl::JettisonCargo(playerID, info);
        }

        void RequestBestPath(GameClientID sessionID, unsigned char* data, int size) override
        {
            CClientCall const call(DECOMP_SERVER_REQUEST_BEST_PATH, sessionID, 0, (unsigned int)size, 0, data);
            if (!call.IsRefused())
                IServerImpl::RequestBestPath(sessionID, data, size);
        }

        void InitiateTrade(GameClientID sessionID, GameClientID targetSessionID) override
        {
            CClientCall const call(DECOMP_SERVER_INITIATE_TRADE, sessionID, (unsigned int)targetSessionID, 0, 0, nullptr);
            if (!call.IsRefused())
                IServerImpl::InitiateTrade(sessionID, targetSessionID);
        }

        void TerminateTrade(GameClientID sessionID, TradeEndReason reason) override
        {
            CClientCall const call(DECOMP_SERVER_TERMINATE_TRADE, sessionID, 0, (unsigned int)reason, 0, nullptr);
            if (!call.IsRefused())
                IServerImpl::TerminateTrade(sessionID, reason);
        }

        // These have no hook.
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
