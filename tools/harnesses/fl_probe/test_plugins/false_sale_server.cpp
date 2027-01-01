// fl_probe_false_sale_server.dll: a test DLL (test_plugin.h) for the scenario mp_false_sale.ini. It
// adds one unit to the first sale that a client announces, so that the removal of the item does not
// fit it.

#include "test_plugin.h"
#include "Server/IServerTypes.h"

namespace
{
    typedef void(__fastcall* GoodSellFn)(void* server, void* unusedEdx, const GFGoodSellInfo& info, unsigned int clientID);

    GoodSellFn s_GoodSell = nullptr;
    bool s_Done = false;

    // IServer::GFGoodSell(info, sessionID).
    void __fastcall OnGoodSell(void* server, void* unusedEdx, const GFGoodSellInfo& info, unsigned int clientID)
    {
        GFGoodSellInfo sale = info;
        if (!s_Done)
        {
            s_Done = true;
            ++sale.Count;
        }
        s_GoodSell(server, unusedEdx, sale, clientID);
    }
} // namespace

int __cdecl TestPluginStart()
{
    s_GoodSell = reinterpret_cast<GoodSellFn>(TestPlugin::ReplaceServerFunction(
        "GetServerInterface", TestPlugin::SLOT_GF_GOOD_SELL, reinterpret_cast<void*>(&OnGoodSell)));
    return s_GoodSell != nullptr ? 1 : 0;
}

void __cdecl TestPluginFrame(float /*deltaSeconds*/)
{
}
