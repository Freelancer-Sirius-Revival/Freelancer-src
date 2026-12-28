// fl_probe_false_sale_server.dll: a plugin of the server for the scenario mp_false_sale.ini. It adds one unit
// to the first sale that a client announces, so that the removal of the item does not fit it.
//
// The runner builds it with cl (build_test_plugin) and stages it beside the EXE (test_plugin).

#include "Decomp/PluginServer.h"
#include "Server/IServerTypes.h"

DECOMP_PLUGIN_DECLARE("fl_probe_false_sale", "");

namespace
{
    bool s_Done = false;

    int __cdecl OnGoodSell(void* context, void* args)
    {
        if (!s_Done)
        {
            s_Done = true;
            DecompServerCallArgs const* const call = static_cast<DecompServerCallArgs*>(args);
            ++const_cast<GFGoodSellInfo*>(static_cast<GFGoodSellInfo const*>(call->Info))->Count;
        }
        return DECOMP_CONTINUE;
    }
} // namespace

int __cdecl DecompPluginAttach(DecompPluginHost const* host)
{
    if (host->Host != DECOMP_HOST_DEDICATED_SERVER)
        return 0;
    host->RegisterHook(host->Plugin, DECOMP_SERVER_GOOD_SELL, DECOMP_HOOK_BEFORE, 0, OnGoodSell, nullptr);
    return 1;
}

void __cdecl DecompPluginDetach(void)
{
}
