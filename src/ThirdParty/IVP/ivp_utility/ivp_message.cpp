// Implementation of ivp_message (ivp_message.h), the IVP library's message sink.
//
// Retail: Common.dll (Ipion physics).

#include "ivp_message.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <windows.h>

// vsprintf into a 10000-byte stack buffer, then OutputDebugStringA.
//
// As in the original: the "ERROR: " prefix is sprintf'd into the same buffer
// address vsprintf then overwrites, so it never reaches the output; and only
// the first 1000 bytes of the buffer are zeroed.
// Retail: 0x06356960
void ivp_message(const char* Format, ...)
{
    char Buffer[10000];
    memset(Buffer, 0, 1000); // only the first 1000 bytes, as in the original
    sprintf(Buffer, "ERROR: "); // dead write, as in the original
    va_list Args;
    va_start(Args, Format);
    vsprintf(Buffer, Format, Args);
    va_end(Args);
    OutputDebugStringA(Buffer);
}
