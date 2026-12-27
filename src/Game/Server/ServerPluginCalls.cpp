// The hooks of the calls that clients make (Decomp/PluginServer.h).
//
// Decomp-only.

#include "ServerPlugins.h"

#include "Server/IServerImpl.h"
#include "Common/PluginHost.h"

// Types and objects local to this file.
namespace
{
    // One call of a client: the BEFORE hooks run at its start, the AFTER hooks at its end.
    class CClientCall
    {
    public:
        CClientCall(DecompServerHook hookID, unsigned int clientID, unsigned int objectID,
                    unsigned int value, unsigned int secondValue, void const* info)
            : m_HookID(hookID),
              m_Args{sizeof(DecompServerCallArgs), clientID, objectID, value, secondValue, info, 0}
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
    // data. A call that one of them makes on itself also comes through here.
    class CClientCallFilter : public IServerImpl
    {
    public:
        void Login(const LoginInfo& info, unsigned int sessionID) override
        {
            CClientCall const call(DECOMP_SERVER_LOGIN, sessionID, 0, 0, 0, &info);
            if (!call.IsRefused())
                IServerImpl::Login(info, sessionID);
        }

        void DisConnect(unsigned int sessionID, FLConnection type) override
        {
            CClientCall const call(DECOMP_SERVER_DISCONNECT, sessionID, 0, (unsigned int)type, 0, nullptr);
            if (!call.IsRefused())
                IServerImpl::DisConnect(sessionID, type);
        }

        void CharacterInfoReq(unsigned int sessionID, bool sendEmpty) override
        {
            CClientCall const call(DECOMP_SERVER_CHARACTER_INFO_REQUEST, sessionID, 0, sendEmpty ? 1 : 0, 0, nullptr);
            if (!call.IsRefused())
                IServerImpl::CharacterInfoReq(sessionID, sendEmpty);
        }

        void CharacterSelect(const CharacterID& charID, unsigned int sessionID) override
        {
            CClientCall const call(DECOMP_SERVER_CHARACTER_SELECT, sessionID, 0, 0, 0, &charID);
            if (!call.IsRefused())
                IServerImpl::CharacterSelect(charID, sessionID);
        }

        void CreateNewCharacter(const CreateCharacterInfo& info, unsigned int sessionID) override
        {
            CClientCall const call(DECOMP_SERVER_CREATE_CHARACTER, sessionID, 0, 0, 0, &info);
            if (!call.IsRefused())
                IServerImpl::CreateNewCharacter(info, sessionID);
        }

        void DestroyCharacter(const CharacterID& charID, unsigned int sessionID) override
        {
            CClientCall const call(DECOMP_SERVER_DESTROY_CHARACTER, sessionID, 0, 0, 0, &charID);
            if (!call.IsRefused())
                IServerImpl::DestroyCharacter(charID, sessionID);
        }

        void BaseEnter(unsigned int baseID, unsigned int sessionID) override
        {
            CClientCall const call(DECOMP_SERVER_BASE_ENTER, sessionID, baseID, 0, 0, nullptr);
            if (!call.IsRefused())
                IServerImpl::BaseEnter(baseID, sessionID);
        }

        void BaseExit(unsigned int baseID, unsigned int sessionID) override
        {
            CClientCall const call(DECOMP_SERVER_BASE_EXIT, sessionID, baseID, 0, 0, nullptr);
            if (!call.IsRefused())
                IServerImpl::BaseExit(baseID, sessionID);
        }

        void GFGoodSell(const GFGoodSellInfo& info, unsigned int sessionID) override
        {
            CClientCall const call(DECOMP_SERVER_GOOD_SELL, sessionID, 0, 0, 0, &info);
            if (!call.IsRefused())
                IServerImpl::GFGoodSell(info, sessionID);
        }

        void PlayerLaunch(unsigned int shipID, unsigned int sessionID) override
        {
            CClientCall const call(DECOMP_SERVER_PLAYER_LAUNCH, sessionID, shipID, 0, 0, nullptr);
            if (!call.IsRefused())
                IServerImpl::PlayerLaunch(shipID, sessionID);
        }

        void LaunchComplete(unsigned int baseObjID, unsigned int objectID) override
        {
            CClientCall const call(DECOMP_SERVER_LAUNCH_COMPLETE, 0, objectID, baseObjID, 0, nullptr);
            if (!call.IsRefused())
                IServerImpl::LaunchComplete(baseObjID, objectID);
        }

        void JumpInComplete(StarSystemID systemID, unsigned int objectID) override
        {
            CClientCall const call(DECOMP_SERVER_JUMP_IN_COMPLETE, 0, objectID, (unsigned int)systemID, 0, nullptr);
            if (!call.IsRefused())
                IServerImpl::JumpInComplete(systemID, objectID);
        }

        void SystemSwitchOutComplete(unsigned int shipObjectID, unsigned int sessionID) override
        {
            CClientCall const call(DECOMP_SERVER_SYSTEM_SWITCH_OUT_COMPLETE, sessionID, shipObjectID, 0, 0, nullptr);
            if (!call.IsRefused())
                IServerImpl::SystemSwitchOutComplete(shipObjectID, sessionID);
        }

        void SPObjUpdate(const SPObjUpdateInfo& info, unsigned int sessionID) override
        {
            CClientCall const call(DECOMP_SERVER_SHIP_UPDATE, sessionID, info.ObjectID, 0, 0, &info);
            if (!call.IsRefused())
                IServerImpl::SPObjUpdate(info, sessionID);
        }

        void SPMunitionCollision(const SPMunitionCollisionInfo& info, unsigned int sessionID) override
        {
            CClientCall const call(DECOMP_SERVER_MUNITION_COLLISION, sessionID, info.ObjectID, 0, 0, &info);
            if (!call.IsRefused())
                IServerImpl::SPMunitionCollision(info, sessionID);
        }

        void SetTarget(unsigned int playerID, const SetTargetInfo& info) override
        {
            CClientCall const call(DECOMP_SERVER_SET_TARGET, playerID, info.ObjectID, 0, 0, &info);
            if (!call.IsRefused())
                IServerImpl::SetTarget(playerID, info);
        }

        void ActivateEquip(unsigned int playerID, const ActivateEquipInfo& info) override
        {
            CClientCall const call(DECOMP_SERVER_ACTIVATE_EQUIP, playerID, info.ObjectID, 0, 0, &info);
            if (!call.IsRefused())
                IServerImpl::ActivateEquip(playerID, info);
        }

        void ActivateCruise(unsigned int playerID, const ActivateCruiseInfo& info) override
        {
            CClientCall const call(DECOMP_SERVER_ACTIVATE_CRUISE, playerID, info.ObjectID, 0, 0, &info);
            if (!call.IsRefused())
                IServerImpl::ActivateCruise(playerID, info);
        }

        void ActivateThrusters(unsigned int playerID, const ActivateThrustersInfo& info) override
        {
            CClientCall const call(DECOMP_SERVER_ACTIVATE_THRUSTERS, playerID, info.ObjectID, 0, 0, &info);
            if (!call.IsRefused())
                IServerImpl::ActivateThrusters(playerID, info);
        }

        void GoTradelane(unsigned int playerID, const GoTradelaneInfo& info) override
        {
            CClientCall const call(DECOMP_SERVER_GO_TRADELANE, playerID, info.ObjectID, 0, 0, &info);
            if (!call.IsRefused())
                IServerImpl::GoTradelane(playerID, info);
        }

        void StopTradelane(unsigned int sessionID, unsigned int shipID, unsigned int tradelaneRing1,
                           unsigned int tradelaneRing2) override
        {
            CClientCall const call(DECOMP_SERVER_STOP_TRADELANE, sessionID, shipID, tradelaneRing1, tradelaneRing2, nullptr);
            if (!call.IsRefused())
                IServerImpl::StopTradelane(sessionID, shipID, tradelaneRing1, tradelaneRing2);
        }

        void TractorObjects(unsigned int playerID, const TractorObjectsInfo& info) override
        {
            CClientCall const call(DECOMP_SERVER_TRACTOR_OBJECTS, playerID, info.ObjectID, 0, 0, &info);
            if (!call.IsRefused())
                IServerImpl::TractorObjects(playerID, info);
        }

        void JettisonCargo(unsigned int playerID, const JettisonCargoInfo& info) override
        {
            CClientCall const call(DECOMP_SERVER_JETTISON_CARGO, playerID, info.ObjectID, 0, 0, &info);
            if (!call.IsRefused())
                IServerImpl::JettisonCargo(playerID, info);
        }

        void RequestBestPath(unsigned int sessionID, unsigned char* data, int size) override
        {
            CClientCall const call(DECOMP_SERVER_REQUEST_BEST_PATH, sessionID, 0, (unsigned int)size, 0, data);
            if (!call.IsRefused())
                IServerImpl::RequestBestPath(sessionID, data, size);
        }

        void InitiateTrade(unsigned int sessionID, unsigned int targetSessionID) override
        {
            CClientCall const call(DECOMP_SERVER_INITIATE_TRADE, sessionID, targetSessionID, 0, 0, nullptr);
            if (!call.IsRefused())
                IServerImpl::InitiateTrade(sessionID, targetSessionID);
        }

        void TerminateTrade(unsigned int sessionID, TradeEndReason reason) override
        {
            CClientCall const call(DECOMP_SERVER_TERMINATE_TRADE, sessionID, 0, (unsigned int)reason, 0, nullptr);
            if (!call.IsRefused())
                IServerImpl::TerminateTrade(sessionID, reason);
        }
    };

    CClientCallFilter s_ClientCallFilter;
} // namespace

IServer* ServerPluginsClientInterface()
{
    return &s_ClientCallFilter;
}
