// The browser side of the connection object: the server list request. It sends one Page with
// the caller's Cx; the answer reaches the reader as PageRes.
//
// Retail: gundll.dll, CGunConnection browser methods.

#include "GunConnection.h"

#include "GunMessages.h"
#include "GunDll/Protocol.h"
#include "Decomp/TextOrEmpty.h"

// Needs a sink only, not STATUS_CONNECTED: a request made while the handshake runs is sent.
// A null str is sent as "".
// Retail: 0x10006ce0
long __stdcall CGunConnection::RequestPage(unsigned long viewID, unsigned long pageNo, unsigned long num,
                                           const wchar_t* str, unsigned long cx)
{
    CGunPageMsg request;
    if (m_Sink == nullptr)
        return GUN_E_NOTCONNECTED;
    HRESULT result = request.Init(cx, (int)viewID, (int)pageNo, (int)num,
                                  TextOrEmpty(str));
    if (result >= 0)
        result = SendGunMessage(&request);
    return result;
}
