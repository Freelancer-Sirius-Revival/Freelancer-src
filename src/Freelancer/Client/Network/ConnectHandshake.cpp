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

// The DirectPlay connect HRESULT HandleConnectError records; zeroed and polled by
// WaitForServerResponse.
long g_ConnectResult = 0;

// The original also keeps a flag that is true while WaitForServerResponse runs; nothing reads it.

// Retail: 0x005a8760
extern "C" __declspec(dllexport) void __cdecl HandleConnectError(long result)
{
    g_ConnectResult = result;
}

// Helpers local to this file.
namespace
{
    // Wait on behind the NN_NetworkOperation dialog, which the player can dismiss. The timeout
    // counts from startTime.
    ServerWaitResult WaitWithNetworkDialog(bool const* response, float startTime, float timeout)
    {
        ServerWaitResult result = SERVER_WAIT_ANSWERED;
        NNNetworkOperationOpen(IDS_MP_PLEASE_WAIT);
        int exitCode = 0;              // PumpMessages' exit code
        while (!*response)
        {
            // A drop or a DirectPlay error ends the wait as it is.
            if (g_ServerDisconnected || g_ConnectResult != 0)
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
            // x87, against the float start: equal or unordered goes on.
            double const elapsed = Timing::Read() - (double)startTime;
            if ((double)timeout < elapsed)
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
ServerWaitResult WaitForServerResponse(bool* response, float mpTimeout, float spTimeout)
{
    ServerWaitResult result = SERVER_WAIT_ANSWERED;
    g_ConnectResult = 0;
    float const startTime = (float)Timing::Read();

    if (!SinglePlayer())
    {
        BlockingDialogOpen();
    }

    // x87: the loop ends only when Timeout < Elapsed; equal or unordered keeps pumping.
    while (!*response && !g_ServerDisconnected && g_ConnectResult == 0 && g_Server != nullptr)
    {
        g_Server->Update();
        double const elapsed = Timing::Read() - (double)startTime;
        double const timeout = (double)(SinglePlayer() ? spTimeout : mpTimeout);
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
        else if (g_ConnectResult == 0)
        {
            result = WaitWithNetworkDialog(response, startTime, spTimeout);
        }
    }
    else if (g_ServerDisconnected)
    {
        result = SERVER_WAIT_FAILED;
    }

    if (g_ConnectResult != 0)
    {
        // DPNERR HRESULTs.
        if (g_ConnectResult == DPNERR_INVALIDPASSWORD)
        {
            result = SERVER_WAIT_WRONG_PASSWORD;
        }
        else
        {
            result = (g_ConnectResult != DPNERR_SESSIONFULL) ? SERVER_WAIT_CONNECT_ERROR : SERVER_WAIT_SESSION_FULL;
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
