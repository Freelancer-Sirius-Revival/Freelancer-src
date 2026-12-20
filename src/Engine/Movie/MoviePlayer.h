// MoviePlayer, the DirectShow player of movie.dll: a filter graph around the WM ASF Reader that
// plays into a child window of the game window.
//
// Retail: movie.dll, Movie\MoviePlayer.cpp.

#pragma once

#include <windows.h>
#include <dshow.h>
#include <servprov.h>
#include <wrl/client.h>

// Plays one movie at a time. Play subclasses the game window, so Shift, Escape and the end of the
// movie stop it while the game's message loop runs; Stop releases the graph and restores the
// window procedure.
class MoviePlayer
{
public:
    // The player of the exports. It is never destroyed, so no COM object is released while
    // the DLL unloads.
    static MoviePlayer& Instance();

    // Builds the graph, shows the video window and runs the movie; returns while it plays. On
    // failure the graph is released, except when the wait for the paused state fails: the
    // graph and the window procedure then stay until Stop.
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
    Microsoft::WRL::ComPtr<IServiceProvider> m_ServiceProvider;
    HWND m_Window = nullptr;
    WNDPROC m_OriginalWndProc = nullptr;
    bool m_Playing = false;
};
