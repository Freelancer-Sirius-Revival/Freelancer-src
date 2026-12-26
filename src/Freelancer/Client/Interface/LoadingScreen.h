// The loading screen. Common calls it through ILoadingScreen (RefreshLoadingProgress).
//
// Retail: freelancer.exe, classes LoadingScreen and LoadingProgressBar.

#pragma once

#include "Common/INIReader.h"
#include "WinControl.h"

#include <memory>

struct CUIImage;

// The text and the animated bar.
class CLoadingProgressBar : public CWinControl  // retail: LoadingProgressBar
{
public:
    CLoadingProgressBar();
    ~CLoadingProgressBar() override;

    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void UpdateInactive() override;
    // Empty: CLoadingScreen::Update draws the text and the bar.
    void Draw() override;

    float Phase;             // seconds, below Period
    float Fraction;           // seconds of the last step, at most 1
    float Period;             // seconds
    CWinControl* Text;
    wchar_t Caption[0x20];
    CWinControl* Bar;

private:
    CLoadingProgressBar(const CLoadingProgressBar&) = delete;
    CLoadingProgressBar& operator=(const CLoadingProgressBar&) = delete;
};

class CLoadingScreen : public ILoadingScreen  // retail: LoadingScreen
{
public:
    CLoadingScreen();
    ~CLoadingScreen();

    // Called during loading. Draws a frame at most 20 times per second.
    void Refresh() override;
    // Shows the bar.
    void Start() override;

    void Update(float deltaSeconds);
    void CreateProgressBar();

    // For the only instance:
    static void Reset();
    // Afterwards the screen does nothing.
    static void Shutdown();
    // Returns false when the image does not load.
    static bool SetImage(const char* path);
    static void ReleaseImage();
    static bool HasImage();
    static void SetClear(bool value);

private:
    std::unique_ptr<CUIImage> m_Screen;
    CLoadingProgressBar* m_ProgressBar;
    long long m_ResetTicks;
    long long m_LastUpdateTicks;
    bool m_Clear;            // clear the screen when there is no image
    bool m_Disabled;

private:
    CLoadingScreen(const CLoadingScreen&) = delete;
    CLoadingScreen& operator=(const CLoadingScreen&) = delete;
};

// The bar is visible.
extern bool g_LoadingScreenStarted;

void LoadingScreenCreateProgressBar();
void LoadingScreenRegister();
void LoadingScreenStart();
