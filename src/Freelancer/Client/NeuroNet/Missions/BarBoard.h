// The common part of the two boards of a bar, the job board and the news: a list with a picture in
// front of each row, the text of the selected row with its icon, and the video screen.
// Decomp-only: no retail counterpart.

#pragma once

#include "Interface/EventHandler.h"
#include "Common/Graphics/SwappedMaterial.h"
#include "Interface/WinControl.h"
#include "NeuroNet/ListRow.h"

#include <initializer_list>
#include <stdint.h>
#include <string>

class CNNStaticControl;
class CRichTextWin;
class CUIScroll;

class CBarBoard : public CWinControl, public CEventHandler
{
public:
    ~CBarBoard() override;

    intptr_t OnControlNotify(WinControlNotify event, CWinControl* sender, uintptr_t value) override;
    void CloseFromOutside() override;

    bool OnEvent(unsigned msgID) override;

    void CloseWindow();

protected:
    static constexpr int ROWS = 5;
    // Room for a name of a control with the number of its row.
    static constexpr int NAME_CHARS = 0x100;
    static constexpr char HEADLINE_ICON_MESH[] = "Interface\\NeuroNet\\NewsVendor\\NEWS_headlineicon.3db";

    struct RowIcon
    {
        char const* Mesh;
        int ToolTipIDs;     // 0 without a tool tip
    };

    CBarBoard() = default;

    virtual ListRow& GetRow(int row) = 0;
    virtual void RefreshRows() = 0;
    // Shows the text, the icon and the picture of the selected row.
    virtual void ShowSelected() = 0;
    // A place named in the texts of the selected row becomes known.
    virtual void RevealSelected() = 0;
    virtual void OnClick(CWinControl const* sender);

    // Extents and position of the window, and its background.
    void CreateBackground(char const* name);
    void CreateCloseButton(char const* name, Vector const& offset, Vector const& half, int toolTip);
    // The frames of the list and of the text.
    void CreateFrames(char const* listName, char const* textName);
    void CreateVideoScreen(char const* frameName, char const* screenName, float y);
    void CreateList(char const* scrollName);
    void CreateStory(char const* iconName, char const* textName);

    Vector GetRowPosition(int row) const;
    CNNStaticControl* CreateRowIcon(char const* name, int row);
    void CreateRowFrames(ListRow& row, int index, char const* iconFrameName, char const* boxName,
                         float boxX, int toolTip);
    static void EnableRow(std::initializer_list<CWinControl*> controls, bool enable);

    // Shows texture of library on the video screen, nullptr the original picture of the screen.
    void ShowPicture(char const* texture, char const* library);
    void ShowStoryIcon(RowIcon const& icon);
    // The draw layers of all controls, for Draw.
    void SetDrawLayers();

    Vector m_BasePosition = {0.0f, 0.0f, 0.0f};
    int m_ScrollOffset = 0;             // the entry in the first row
    int m_Selected = 0;                 // an entry, -1 for none
    CUIScroll* m_Scroll = nullptr;
    CRichTextWin* m_StoryText = nullptr;

private:
    // The row of a frame, -1 for another control.
    int FindRow(CWinControl const* control);
    // Both frames of a row are highlighted together.
    void HighlightRowOf(CWinControl const* sender, bool highlighted);

    // The materials of the screen that shows the picture.
    int m_MaterialGroup = -1;           // -1 without the video screen
    std::string m_VideoTexture;         // the texture in m_VideoMaterial
    SwappedMaterial m_VideoMaterial;
    int m_HoveredRow = -1;              // -1 for none
    CWinControl* m_Background = nullptr;
    CWinControl* m_CloseButton = nullptr;
    CNNStaticControl* m_StoryIcon = nullptr;

    CBarBoard(CBarBoard const&) = delete;
    CBarBoard& operator=(CBarBoard const&) = delete;
};
