// The chat input line "CTID": a rich-text edit box with a target prefix (system, local, group,
// console, universe or a player) and a drawn background, which sends the typed line to the
// chosen chat target.
//
// ChatBackground, the background, is defined in ChatTextInputDisplay.cpp.
//
// Retail: freelancer.exe, Client\nn\NN_Chat.cpp, class ChatTextInputDisplay.

#pragma once

#include "Interface/Controls/RichDisplay.h"

#include "Server/IServerTypes.h"

#include <string>

class ChatChannelTable;

// The textured background quad behind the input line, only ever embedded in it.
struct ChatBackground
{
    ChatBackground();
    // With a loaded texture, releases the texture record and the texture library; Loaded = false.
    ~ChatBackground();

    // Draw the tiled quad at the placement with the control's normalised width and height;
    // false (no draw) with a zero tile size or no texture.
    bool Draw(Transform const* placement, float width, float height);

    std::string Name;               // "ChatBackground"
    bool Loaded;
    int LibraryHandle;              // -1 until loaded
    void* TextureID;                // the texture record FindTextureByCRC returns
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
    // (Un)register USER_PAUSE.
    void OnActivated() override;
    void OnDeactivating() override;
    bool OnEvent(unsigned msgID) override;

    // The prefix, fixed style and frame colour for id.
    void SetTarget(ChatID const& id);
    // Down: the next player / channel.
    void NextTarget();
    // Up: the previous player / channel.
    void PrevTarget();

    void SetCloseAfterSend(bool value) { m_CloseAfterSend = value; }

private:
    // Enter: remember, send and clear the typed line.
    void SubmitLine();
    // Ctrl+Up / Ctrl+Down with [Chat] input_history_keys: the next older / newer sent line
    // that starts with the text left of the caret replaces the text; the caret stays.
    void RecallHistoryLine(bool back);

private:
    ChatChannelTable* m_Table;
    int m_TableGeneration;
    bool m_DrawBackground;
    bool m_CloseAfterSend;
    ChatBackground m_Background;
    CBinaryRDLWriter m_Writer;
    ChatID m_Target;
    RenderDisplayList m_PrefixSystem;     // CHAT_ID_SYSTEM
    RenderDisplayList m_PrefixLocal;      // CHAT_ID_LOCAL
    RenderDisplayList m_PrefixGroup;      // CHAT_ID_GROUP
    RenderDisplayList m_PrefixConsole;    // CHAT_ID_NONE
    RenderDisplayList m_PrefixUniverse;   // CHAT_ID_UNIVERSE

private:
    CChatTextInputDisplay(CChatTextInputDisplay const&) = delete;
    CChatTextInputDisplay& operator=(CChatTextInputDisplay const&) = delete;
};
