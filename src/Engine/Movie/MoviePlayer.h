// MoviePlayer, the DirectShow player of movie.dll.
//
// Retail: movie.dll, Movie\MoviePlayer.cpp.

#pragma once

#include <windows.h>
#include <dshow.h>
#include <wrl/client.h>

// Plays one movie at a time in a child window of the game window. Shift, Escape and the end of the
// movie stop it while the game's message loop runs.
class MoviePlayer
{
public:
    // Never destroyed, so that no COM object is released while the DLL unloads.
    static MoviePlayer& Instance();

    // Returns while the movie plays. After a failure to pause the graph, call Stop; other failures
    // clean up.
    HRESULT Play(HWND window, bool fullscreen, const char* path);
    void Stop();
    bool IsPlaying() const { return m_Playing; }

private:
    static LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
    LRESULT HandleMessage(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
    void HandleGraphEvents();

    HRESULT BuildGraph(const char* path);
    HRESULT RenderFile(const char* path);
    void AttachVideoWindow();
    bool WaitUntilPaused();
    void ShowVideoWindow();
    void FitVideo(bool fullscreen);

    Microsoft::WRL::ComPtr<IGraphBuilder> m_Graph;
    Microsoft::WRL::ComPtr<IMediaEventEx> m_Events;
    Microsoft::WRL::ComPtr<IMediaControl> m_Control;
    Microsoft::WRL::ComPtr<IBasicVideo> m_BasicVideo;
    Microsoft::WRL::ComPtr<IVideoWindow> m_VideoWindow;
    HWND m_Window = nullptr;
    WNDPROC m_OriginalWndProc = nullptr;
    bool m_Playing = false;
};
