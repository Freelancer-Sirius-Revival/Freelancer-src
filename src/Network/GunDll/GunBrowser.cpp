// The request for the server list. The answer reaches the reader as PageRes.
//
// Retail: gundll.dll, CGunConnection browser methods.

#include "GunConnection.h"

#include "GunMessages.h"
#include "GunDll/Protocol.h"
#include "Decomp/TextOrEmpty.h"

// Allowed as soon as Connect was called, also during the handshake.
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
