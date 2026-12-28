// The chat input line at the lower edge of the screen. The text begins with the target, which Up
// and Down change.
//
// Retail: freelancer.exe, Client\nn\NN_Chat.cpp, class ChatTextInputDisplay.

#pragma once

#include "Interface/Controls/RichTextEditWin.h"

#include "Server/IServerTypes.h"

#include <string>

class ChatChannelTable;

// The background of the input line: a texture that repeats.
struct ChatBackground
{
    ChatBackground();
    ~ChatBackground();

    // width and height are fractions of the screen. False without a texture.
    bool Draw(Transform const* placement, float width, float height);

    std::string Name;               // the name of the texture
    bool Loaded;
    int LibraryHandle;              // -1 before the texture is loaded
    void* TextureID;
    float TileWidth;
    float TileHeight;

private:
    ChatBackground(ChatBackground const&) = delete;
    ChatBackground& operator=(ChatBackground const&) = delete;
};

class CChatTextInputDisplay : public CRichTextEditWin  // retail: ChatTextInputDisplay
{
public:
    CChatTextInputDisplay();
    ~CChatTextInputDisplay() override;

    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void Draw() override;
    bool OnKeyDown(HUDCmdRecord const* record) override;
    // While the line is active, USER_PAUSE closes it first.
    void OnActivated() override;
    void OnDeactivating() override;
    bool OnEvent(unsigned msgID) override;

    // Changes the prefix, the text style and the colour of the frame. ChatState::InputTarget stays.
    void SetTarget(ChatID const& id);
    void NextTarget();
    void PrevTarget();

    void SetCloseAfterSend(bool value) { m_CloseAfterSend = value; }

private:
    // Sends the text and clears the line.
    void SubmitLine();
    // Ctrl+Up and Ctrl+Down: replaces the text by an older or newer line that starts with the text
    // left of the caret.
    void RecallHistoryLine(bool back);

private:
    ChatChannelTable* m_Table;
    int m_TableGeneration;
    bool m_DrawBackground;
    bool m_CloseAfterSend;
    ChatBackground m_Background;
    CBinaryRDLWriter m_Writer;
    ChatID m_Target;
    RenderDisplayList m_PrefixSystem;
    RenderDisplayList m_PrefixLocal;
    RenderDisplayList m_PrefixGroup;
    RenderDisplayList m_PrefixConsole;
    RenderDisplayList m_PrefixUniverse;

private:
    CChatTextInputDisplay(CChatTextInputDisplay const&) = delete;
    CChatTextInputDisplay& operator=(CChatTextInputDisplay const&) = delete;
};
