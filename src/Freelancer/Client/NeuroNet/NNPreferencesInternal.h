// What the files NNPreferences*.cpp share.
//
// Retail: freelancer.exe, Client\nn\NN_Preferences.cpp, class NN_Preferences.

#pragma once

#include "NNPreferences.h"
#include "Decomp/DecompStrings.h"
#include "Interface/Win3D.h"

// Sets an option without changing a control or playing a preview sound. Also stands for no
// resolution row and no conflict.
constexpr int NO_ROW = -1;
constexpr int REFRESH_ALL_ROWS = -1;
// UpdateDirty without a changed option.
constexpr int NO_CHANGED_OPTION = -1;
constexpr float NO_CHANGED_VALUE = -1.0f;

constexpr float OPTION_ROW_PITCH = 0.035f;

inline constexpr char KEY_LIST_PATH[] = "../Data/interface/keylist.ini";

// Decomp-only: the options for the display mode. No text of the game has such an id.
constexpr int OPTION_WINDOWED = 0x7fff0000;
constexpr int OPTION_BORDERLESS = 0x7fff0001;

struct ModeOptionTexts
{
    int ID;
    DecompStrings::Text Caption;
    DecompStrings::Text Tip;
};

// Null for an option of the game.
ModeOptionTexts const* FindModeOptionTexts(int id);

void StopPreviewSounds();

// A disabled button is grey.
void SetButtonEnabled(CWireButtonControl* button, CNNTextControl* text, bool enabled);

// The size and colour depth that the display has now.
PrefVideoMode DisplayedMode();

// The list can hold two heights of one width, for example 1280x720 and 1280x960.
inline bool IsSameMode(PrefVideoMode const& a, PrefVideoMode const& b)
{
    return a.Width == b.Width && a.Height == b.Height && a.Bpp == b.Bpp;
}

inline void SetPosition3(CWin3D* control, float x, float y, float z)
{
    Vector const position = {x, y, z};
    control->SetPosition(&position);
}
