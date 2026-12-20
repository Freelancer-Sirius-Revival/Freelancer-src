// The seven exported MediaPlayer functions of movie.dll and the module state they share.
//
// PlayMovie hands off to BuildAndRunWmAsfGraph (MoviePlayer.cpp). UpdateMovie returns true while
// the movie plays, and Movie_ReleaseComAndRestoreWndProc tears the graph down and restores the
// window procedure. Declared in MediaPlayer.h.
//
// Retail: movie.dll, namespace MediaPlayer.

#include "MediaPlayer.h"
#include "MoviePlayer.h"
#include <dshow.h>

// Global state variables initialization
IGraphBuilder* g_GraphBuilder = nullptr;
IMediaEventEx* g_MediaEventEx = nullptr;
IMediaControl* g_MediaControl = nullptr;
IBasicVideo* g_BasicVideo = nullptr;
IVideoWindow* g_VideoWindow = nullptr;
int g_InitSuccess = 0;
unsigned char g_Playing = 0;
HWND g_HwndParent = nullptr;
WNDPROC g_OriginalWndProc = nullptr;
IUnknown* g_ServiceProvider = nullptr;

// Retail: 0x06ac16a0
bool __cdecl Movie_LogNegativeCode(long code, const char* file, int line)
{
    char buffer[0x400];
    if (code >= 0)
        return code < 0;

    wsprintfA(buffer, "Error code = %08X, file=%s, line=%d", code, file, line);
    char* end = buffer;
    while (*end != 0)
    {
        end++;
    }
    *reinterpret_cast<unsigned short*>(end) = 0x000A;
    OutputDebugStringA(buffer);
    return code < 0;
}

// Retail: 0x06ac1bd0
bool __cdecl Movie_IsPlaying()
{
    return g_Playing != 0;
}

// Disable graph notifications before stopping playback and detaching the video window.
// Retail: 0x06ac1be0
void __cdecl Movie_ReleaseComAndRestoreWndProc()
{
    IMediaEventEx* video = g_MediaEventEx;
    if (video != nullptr)
    {
        video->SetNotifyWindow(0, 0, 0);
        video = g_MediaEventEx;
        video->Release();
        g_MediaEventEx = nullptr;
    }

    IMediaControl* media = g_MediaControl;
    if (media != nullptr)
    {
        media->Stop();
        media = g_MediaControl;
    }

    IVideoWindow* window = g_VideoWindow;
    if (window != nullptr)
    {
        window->put_Visible(OAFALSE);
        window = g_VideoWindow;
        window->put_Owner(0);
        media = g_MediaControl;
        window = g_VideoWindow;
    }

    if (media != nullptr)
    {
        media->Release();
        window = g_VideoWindow;
        g_MediaControl = nullptr;
    }

    IBasicVideo* basic = g_BasicVideo;
    if (basic != nullptr)
    {
        basic->Release();
        window = g_VideoWindow;
        g_BasicVideo = nullptr;
    }

    if (window != nullptr)
    {
        window->Release();
        g_VideoWindow = nullptr;
    }

    IGraphBuilder* graph = g_GraphBuilder;
    if (graph != nullptr)
    {
        graph->Release();
        g_GraphBuilder = nullptr;
    }

    IUnknown* callback = g_ServiceProvider;
    if (callback != nullptr)
    {
        callback->Release();
        g_ServiceProvider = nullptr;
    }

    if (g_OriginalWndProc != nullptr)
    {
        SetWindowLongA(g_HwndParent, GWL_WNDPROC, (LONG)reinterpret_cast<LONG_PTR>(g_OriginalWndProc));
        g_OriginalWndProc = nullptr;
    }

    g_Playing = 0;
}

// Exported function implementations

namespace MediaPlayer
{

void __cdecl Startup()
{
}

// Wait 300 milliseconds before each poll, including the final one.
bool __cdecl UpdateMovie()
{
    Sleep(300);
    return Movie_IsPlaying();
}

void __cdecl StopMovie()
{
    Movie_ReleaseComAndRestoreWndProc();
}

long __cdecl PlayMovie(HWND hwnd, bool fullscreen, const char* path)
{
    return BuildAndRunWmAsfGraph(hwnd, (int)fullscreen, path);
}

void __cdecl FreeMovie()
{
}

void __cdecl Shutdown()
{
}

// Ignores its argument: the decomp has only the DirectShow player.
void __cdecl SetApproach(Approach)
{
}

} // namespace MediaPlayer
