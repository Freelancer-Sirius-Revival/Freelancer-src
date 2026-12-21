// MoviePlayer: builds a filter graph around the WM ASF Reader, subclasses the game window to end
// playback on Shift, Escape or the end of the movie, and runs the movie. Declared in
// MoviePlayer.h.
//
// Retail: movie.dll, Movie\MoviePlayer.cpp.

#include "MoviePlayer.h"

#include <cstdio>
#include <stdlib.h>

using Microsoft::WRL::ComPtr;

// Constants and helpers local to this file.
namespace
{
    // CLSID_FilterGraph {E436EBB3-524F-11CE-9F53-0020AF0BA770}
    const GUID CLSID_FILTER_GRAPH =
        {0xE436EBB3, 0x524F, 0x11CE, {0x9F, 0x53, 0x00, 0x20, 0xAF, 0x0B, 0xA7, 0x70}};

    // CLSID_WMAsfReader {187463A0-5BB7-11D3-ACBE-0080C75E246E}
    const GUID CLSID_WM_ASF_READER =
        {0x187463A0, 0x5BB7, 0x11D3, {0xAC, 0xBE, 0x00, 0x80, 0xC7, 0x5E, 0x24, 0x6E}};

    // The message the graph posts to the game window when it has events.
    const UINT GRAPH_EVENT_MESSAGE = WM_APP + 1;

    // WaitUntilPaused waits this long for the graph state on each pass.
    constexpr LONG PAUSE_STATE_WAIT_MS = 10;

    // Retail: 0x06ac16a0
    bool __cdecl Movie_LogNegativeCode(long code, const char* file, int line)
    {
        char buffer[0x400];
        if (code >= 0)
            return false;

        // Leave room for the trailing newline and terminator.
        const int written = std::snprintf(buffer, sizeof(buffer) - 1,
                                          "Error code = %08lX, file=%s, line=%d",
                                          (unsigned long)code, file, line);
        size_t length = 0;
        if (written > 0)
        {
            length = (size_t)written;
            if (length > sizeof(buffer) - 2)
                length = sizeof(buffer) - 2;
        }
        buffer[length] = '\n';
        buffer[length + 1] = '\0';
        OutputDebugStringA(buffer);
        return true;
    }
} // namespace

MoviePlayer& MoviePlayer::Instance()
{
    static MoviePlayer* const s_Player = new MoviePlayer;
    return *s_Player;
}

// Run() is inside this function; it returns while playback continues.
// Retail: 0x06ac1e50
HRESULT MoviePlayer::Play(HWND window, bool fullscreen, const char* path)
{
    m_Playing = false;
    m_Window = window;
    m_OriginalWndProc = (WNDPROC)SetWindowLongA(window, GWL_WNDPROC, (LONG)(LONG_PTR)WindowProc);

    HRESULT hr = BuildGraph(path);
    if (hr < 0)
    {
        Stop();
        return hr;
    }

    AttachVideoWindow();
    if (!WaitUntilPaused())
    {
        return E_FAIL;
    }
    ShowVideoWindow();
    FitVideo(fullscreen);

    m_Graph.As(&m_Events);
    m_Events->SetNotifyWindow((OAHWND)m_Window, GRAPH_EVENT_MESSAGE, 0);

    hr = m_Control->Run();
    m_Playing = hr >= 0;
    if (!m_Playing)
    {
        Stop();
    }
    return hr;
}

// The graph, the file's streams rendered, and the control interfaces. The graph gets no site,
// so the WM ASF Reader cannot ask for a certificate authorizer (see deviations.md, "movie.dll:
// no authorizer for the Windows Media reader").
HRESULT MoviePlayer::BuildGraph(const char* path)
{
    HRESULT hr = CoCreateInstance(CLSID_FILTER_GRAPH, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&m_Graph));
    if (hr < 0)
    {
        return hr;
    }

    hr = RenderFile(path);
    if (hr < 0)
    {
        return hr;
    }

    m_Graph.As(&m_Control);
    m_Graph.As(&m_VideoWindow);
    m_Graph.As(&m_BasicVideo);
    return hr;
}

// Adds the WM ASF Reader for the file and renders each of its output pins. A pin whose Render
// returns anything but S_OK makes the result E_ABORT.
HRESULT MoviePlayer::RenderFile(const char* path)
{
    wchar_t widePath[0x400];
    mbstowcs(widePath, path, sizeof(widePath) / sizeof(widePath[0]));

    ComPtr<IBaseFilter> asfReader;
    HRESULT hr = CoCreateInstance(CLSID_WM_ASF_READER, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&asfReader));
    if (hr < 0)
    {
        return hr;
    }
    hr = m_Graph->AddFilter(asfReader.Get(), L"MovieSource");
    if (hr < 0)
    {
        return hr;
    }
    ComPtr<IFileSourceFilter> fileSource;
    hr = asfReader.As(&fileSource);
    if (hr < 0)
    {
        return hr;
    }
    hr = fileSource->Load(widePath, nullptr);
    if (hr < 0)
    {
        return hr;
    }
    ComPtr<IEnumPins> pins;
    hr = asfReader->EnumPins(&pins);
    if (hr < 0)
    {
        return hr;
    }

    bool renderFailed = false;
    PIN_DIRECTION direction = PINDIR_INPUT;
    ComPtr<IPin> pin;
    HRESULT nextHr = pins->Next(1, &pin, nullptr);
    if (nextHr < 0)
    {
        return nextHr;
    }
    while (nextHr == S_OK)
    {
        pin->QueryDirection(&direction);
        if (direction == PINDIR_OUTPUT && m_Graph->Render(pin.Get()) != S_OK)
        {
            renderFailed = true;
        }
        pin.Reset();
        nextHr = pins->Next(1, &pin, nullptr);
    }
    if (renderFailed)
    {
        hr = E_ABORT;
    }
    return hr;
}

// The video window stays hidden while the graph pauses.
void MoviePlayer::AttachVideoWindow()
{
    m_VideoWindow->put_AutoShow(OAFALSE);
    m_VideoWindow->put_Visible(OAFALSE);
    m_VideoWindow->put_Owner((OAHWND)m_Window);
}

// Pauses the graph. When the pause has not completed (S_FALSE), dispatches the thread's messages
// until the graph reports the paused state. False when the graph cannot cue, when WM_QUIT
// arrives (it is taken from the queue), or when a key stopped the movie meanwhile.
bool MoviePlayer::WaitUntilPaused()
{
    HRESULT hr = m_Control->Pause();
    Movie_LogNegativeCode(hr, __FILE__, __LINE__);
    if (hr != S_FALSE)
    {
        return true;
    }

    for (;;)
    {
        OAFilterState state = 0;
        HRESULT stateHr = m_Control->GetState(PAUSE_STATE_WAIT_MS, &state);
        Movie_LogNegativeCode(stateHr, __FILE__, __LINE__);
        if (stateHr == E_FAIL || stateHr == VFW_S_CANT_CUE)
        {
            return false;
        }
        bool const paused = stateHr == S_OK && state == State_Paused;

        MSG message;
        while (PeekMessageA(&message, nullptr, 0, 0, PM_NOREMOVE) != 0)
        {
            if (GetMessageA(&message, nullptr, 0, 0) == 0)
            {
                return false;
            }
            TranslateMessage(&message);
            DispatchMessageA(&message);
            Sleep(0);
        }

        if (m_Graph == nullptr)
        {
            return false;
        }
        if (paused)
        {
            return true;
        }
    }
}

// Shows the video window as a child without caption or frame, in front.
void MoviePlayer::ShowVideoWindow()
{
    LockWindowUpdate(m_Window);
    m_VideoWindow->put_Visible(OATRUE);
    long style = 0;
    m_VideoWindow->get_WindowStyle(&style);
    style = (style & ~(long)(WS_CAPTION | WS_THICKFRAME)) | (long)(WS_CHILD | WS_CLIPSIBLINGS | WS_CLIPCHILDREN);
    m_VideoWindow->put_WindowStyle(style);
    LockWindowUpdate(nullptr);
    HRESULT hr = m_VideoWindow->SetWindowForeground(OATRUE);
    Movie_LogNegativeCode(hr, __FILE__, __LINE__);
}

// The video window covers the client area of the game window, or of the desktop in full screen.
// The picture keeps the largest ideal size of the stream, cut to that area, and is centred.
void MoviePlayer::FitVideo(bool fullscreen)
{
    HWND const frameWindow = fullscreen ? GetDesktopWindow() : m_Window;
    RECT client;
    GetClientRect(frameWindow, &client);

    long idealWidth = 0;
    long idealHeight = 0;
    HRESULT hr = m_VideoWindow->GetMaxIdealImageSize(&idealWidth, &idealHeight);
    Movie_LogNegativeCode(hr, __FILE__, __LINE__);
    hr = m_VideoWindow->SetWindowPosition(0, 0, client.right, client.bottom);
    Movie_LogNegativeCode(hr, __FILE__, __LINE__);

    long const width = client.right < idealWidth ? client.right : idealWidth;
    long const height = client.bottom < idealHeight ? client.bottom : idealHeight;
    long const left = (client.right - width) / 2;
    long const top = (client.bottom - height) / 2;
    hr = m_BasicVideo->SetDestinationPosition(left, top, width, height);
    Movie_LogNegativeCode(hr, __FILE__, __LINE__);
}

// Disables graph notifications before stopping playback and detaching the video window.
// Retail: 0x06ac1be0
void MoviePlayer::Stop()
{
    if (m_Events != nullptr)
    {
        m_Events->SetNotifyWindow(0, 0, 0);
        m_Events.Reset();
    }
    if (m_Control != nullptr)
    {
        m_Control->Stop();
    }
    if (m_VideoWindow != nullptr)
    {
        m_VideoWindow->put_Visible(OAFALSE);
        m_VideoWindow->put_Owner(0);
    }
    m_Control.Reset();
    m_BasicVideo.Reset();
    m_VideoWindow.Reset();
    m_Graph.Reset();

    if (m_OriginalWndProc != nullptr)
    {
        SetWindowLongA(m_Window, GWL_WNDPROC, (LONG)reinterpret_cast<LONG_PTR>(m_OriginalWndProc));
        m_OriginalWndProc = nullptr;
    }
    m_Playing = false;
}

// Retail: 0x06ac1cf0
LRESULT CALLBACK MoviePlayer::WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
    return Instance().HandleMessage(window, message, wParam, lParam);
}

// Shift and Escape stop playback; activation, painting and system commands are swallowed.
// Other messages go to the video window and then to DefWindowProcA, not to the game.
LRESULT MoviePlayer::HandleMessage(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
    switch (message)
    {
    case WM_ACTIVATE:
    case WM_NCACTIVATE:
    case WM_ERASEBKGND:
    case WM_SYSCOMMAND:
        return 0;
    case WM_PAINT:
        if (GetUpdateRect(window, nullptr, FALSE) != 0)
        {
            PAINTSTRUCT paint;
            BeginPaint(window, &paint);
            EndPaint(window, &paint);
        }
        return 0;
    case WM_KEYDOWN:
        if (wParam == VK_SHIFT || wParam == VK_ESCAPE)
        {
            Stop();
        }
        return 0;
    case GRAPH_EVENT_MESSAGE:
        HandleGraphEvents();
        return 0;
    }

    if (m_VideoWindow != nullptr)
    {
        m_VideoWindow->NotifyOwnerMessage((OAHWND)window, (long)message, (LONG_PTR)wParam, (LONG_PTR)lParam);
    }
    return DefWindowProcA(window, message, wParam, lParam);
}

// Reads the graph's events until none is left; the end of the movie or an abort stops it.
void MoviePlayer::HandleGraphEvents()
{
    if (m_Events == nullptr)
    {
        return;
    }
    long code = 0;
    LONG_PTR param1 = 0;
    LONG_PTR param2 = 0;
    while (m_Events->GetEvent(&code, &param1, &param2, 0) >= 0)
    {
        m_Events->FreeEventParams(code, param1, param2);
        if (code == EC_COMPLETE || code == EC_USERABORT)
        {
            Stop();
            return;
        }
    }
}
