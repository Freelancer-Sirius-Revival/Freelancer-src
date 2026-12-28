// The chat input line at the lower edge of the screen. The text begins with the target, which Up
// and Down change.
//
// Retail: freelancer.exe, Client\nn\NN_Chat.cpp, class ChatTextInputDisplay.

#pragma once

#include "Interface/Controls/RichTextEditWin.h"

#include "Server/IServerTypes.h"

class ChatChannelTable;

// The background of the input line: a texture that repeats.
struct ChatBackground
{
    ChatBackground() = default;
    ~ChatBackground();

    // Loads the texture at the first call.
    void Load();
    // width and height are fractions of the screen. False without a texture.
    bool Draw(Transform const* placement, float width, float height);

    bool Loaded = false;
    bool LoadFailed = false;        // it is not tried again
    int LibraryHandle = -1;         // -1 before the texture is loaded
    void* TextureID = nullptr;
    float TileWidth = 0.08f;
    float TileHeight = 0.0533f;

private:
    ChatBackground(ChatBackground const&) = delete;
    ChatBackground& operator=(ChatBackground const&) = delete;
};

// How a chat channel looks in the input line and in the list of channels.
struct ChatChannelLook
{
    unsigned Channel;               // a ChatID
    unsigned short InputStyle;
    unsigned short ListStyle;
    ColorRGBA8 FrameColor;
    unsigned NameIDs;               // 0 for a player
    wchar_t const* DebugName;       // when the string is missing
    unsigned ToolTipIDs;            // 0 without a tool tip
};

// The look of a player for an id that is no channel.
ChatChannelLook const& FindChatChannelLook(unsigned channel);

class CChatTextInputDisplay : public CRichTextEditWin  // retail: ChatTextInputDisplay
{
public:
    CChatTextInputDisplay() = default;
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
    ChatChannelTable* m_Table = nullptr;
    int m_TableGeneration = 0;
    bool m_CloseAfterSend = false;
    ChatBackground m_Background;
    CBinaryRDLWriter m_Writer;
    ChatID m_Target = ChatID(0);

private:
    CChatTextInputDisplay(CChatTextInputDisplay const&) = delete;
    CChatTextInputDisplay& operator=(CChatTextInputDisplay const&) = delete;
};
