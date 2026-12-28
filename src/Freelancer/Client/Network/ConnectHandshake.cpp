// The connect handshake: the exported HandleConnectError that remoteserver.dll calls with the
// DirectPlay connect result, and WaitForServerResponse, which polls for the server's answer.
//
// Retail: freelancer.exe.

#include "ConnectHandshake.h"

#include "Core/RenderMgr.h"
#include "Server/Pub.h"
#include "Server/IServer.h"
#include "SDK/DPlay8Min.h"
#include "Common/CmnMisc.h"
#include "Common/Timing.h"
#include "Core/FrameTimer.h"
#include "Interface/EventHandler.h"
#include "LoginMgr.h"
#include "Interface/Pages/MenuNavState.h"
#include "ServerConnect.h"
#include "NeuroNet/Dialogs/BlockingDialog.h"
#include "NeuroNet/Dialogs/NNNetworkOperation.h"
#include "Interface/Win3D.h"
#include "Resources/StringIDs.h"

namespace
{
    // The DirectPlay connect HRESULT HandleConnectError records; zeroed and polled by
    // WaitForServerResponse.
    long s_ConnectResult = 0;

    // From the start of the request: the multiplayer dialog opens, the wait ends.
    constexpr float DIALOG_SECONDS = 5.0f;
    constexpr float LIMIT_SECONDS = 60.0f;
} // namespace

// Retail: 0x005a8760
extern "C" __declspec(dllexport) void __cdecl HandleConnectError(long result)
{
    s_ConnectResult = result;
}

// Helpers local to this file.
namespace
{
    // Wait on behind the NN_NetworkOperation dialog, which the player can dismiss. The timeout
    // counts from startTime.
    ServerWaitResult WaitWithNetworkDialog(bool const* response, float startTime)
    {
        ServerWaitResult result = SERVER_WAIT_ANSWERED;
        NNNetworkOperationOpen(IDS_MP_PLEASE_WAIT);
        int exitCode = 0;              // PumpMessages' exit code
        while (!*response)
        {
            // A drop or a DirectPlay error ends the wait as it is.
            if (g_ServerDisconnected || s_ConnectResult != 0)
            {
                break;
            }
            // The dialog was dismissed, or WM_QUIT.
            if (!NNNetworkOperationIsOpen() || !PumpMessages(&exitCode))
            {
                result = SERVER_WAIT_CANCELLED;
                break;
            }
            if (g_Server == nullptr)
            {
                result = SERVER_WAIT_FAILED;
                break;
            }
            g_Server->Update();
            // Goes on when both are equal.
            double const elapsed = Timing::Read() - startTime;
            if (LIMIT_SECONDS < elapsed)
            {
                result = SERVER_WAIT_FAILED;
                break;
            }
            Win3DUpdateAll(GetClientFrameTimeCapped());
            if (BeginClientRenderFrame())
            {
                Win3DDrawAll();
                EndClientRenderFrame();
            }
        }
        NNNetworkOperationClose();
        if (g_ServerDisconnected)
        {
            result = SERVER_WAIT_FAILED;
        }
        return result;
    }
} // namespace

// After the first multiplayer wait, the player can cancel. Both waits use the same start time.
// Retail: 0x005a89b0
ServerWaitResult WaitForServerResponse(bool const* response)
{
    ServerWaitResult result = SERVER_WAIT_ANSWERED;
    s_ConnectResult = 0;
    float const startTime = (float)Timing::Read();

    if (!SinglePlayer())
    {
        BlockingDialogOpen();
    }

    // Goes on when the timeout and the elapsed time are equal.
    while (!*response && !g_ServerDisconnected && s_ConnectResult == 0 && g_Server != nullptr)
    {
        g_Server->Update();
        double const elapsed = Timing::Read() - startTime;
        float const timeout = SinglePlayer() ? LIMIT_SECONDS : DIALOG_SECONDS;
        if (timeout < elapsed)
        {
            break;
        }
    }

    if (!SinglePlayer())
    {
        BlockingDialogClose();
    }

    if (!SinglePlayer() && !*response)
    {
        if (g_ServerDisconnected)
        {
            result = SERVER_WAIT_FAILED;
        }
        else if (s_ConnectResult == 0)
        {
            result = WaitWithNetworkDialog(response, startTime);
        }
    }
    else if (g_ServerDisconnected)
    {
        result = SERVER_WAIT_FAILED;
    }

    if (s_ConnectResult != 0)
    {
        // DPNERR HRESULTs.
        if (s_ConnectResult == DPNERR_INVALIDPASSWORD)
        {
            result = SERVER_WAIT_WRONG_PASSWORD;
        }
        else
        {
            result = (s_ConnectResult != DPNERR_SESSIONFULL) ? SERVER_WAIT_CONNECT_ERROR
                                                             : SERVER_WAIT_SESSION_FULL;
        }
        return result;
    }

    if (result == SERVER_WAIT_CANCELLED && !SinglePlayer())
    {
        // The player dismissed the NN_NetworkOperation wait. Unless the server-select page is
        // up, drop the connection and send the menu back to server select.
        if (!MenuNavIsServerSelectActive())
        {
            ShutdownServerConnection();
            MenuNavSetIntroModeRequest(INTRO_MODE_SERVER_SELECT);
            HUDPostCommand(USER_EXIT_GAME, false);
        }
    }

    return result;
}
