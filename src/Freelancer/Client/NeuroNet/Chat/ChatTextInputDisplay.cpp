// The chat input line.
//
// Retail: freelancer.exe, Client\nn\NN_Chat.cpp, class ChatTextInputDisplay.

#include "ChatTextInputDisplay.h"

#include "ChatInit.h"
#include "Core/ClientPlugins.h"
#include "Space/Effects/EffectVertexBatch.h"
#include "Interface/EventHandler.h"
#include "Interface/KeyMap.h"
#include "Common/Fonts/IDsRdl.h"
#include "Network/LoginMgr.h"
#include "Interface/Win3D.h"
#include "Common/MiscUtil.h"
#include "NeuroNet/NNGroupControl.h"
#include "Space/PlayerSpawn.h"
#include "Interface/Win3DRenderables.h"
#include "Interface/WinFactory.h"

#include "DALib/DALib.h"
#include "Server/Pub.h"
#include "Server/IServer.h"
#include "DACOM/DACOM.h"
#include "Shading/Shading.h"
#include "Resources/StringIDs.h"
#include "Common/DecompExtended.h"

#include <string.h>
#include <string>
#include <vector>

namespace
{
    CWinfactory<CChatTextInputDisplay> s_ChatTextInputDisplayFactory("ChatTextInputDisplay");

    constexpr unsigned IDS_TIP_SYSTEM_CHAT_CHANNEL = 0x1b76;     // "System chat channel"
    constexpr unsigned IDS_TIP_LOCAL_CHAT_CHANNEL = 0x1b77;      // "Local area chat channel"
    constexpr unsigned IDS_TIP_GROUP_CHAT_CHANNEL = 0x1b78;      // "Group chat channel"
    constexpr unsigned IDS_TIP_CONSOLE_CHAT_CHANNEL = 0x1b8c;    // "Console chat channel"

    const char CHAT_TEXTURE_LIBRARY[] = "Interface\\NeuroNet\\Chat\\chat.txm";
    const char CHAT_TEXTURE[] = "ChatBackground";

    const wchar_t TARGET_SPACE[] = L" ";
    const wchar_t TARGET_UNKNOWN[] = L" ????";
    const wchar_t TARGET_ARROW[] = L"->";

    bool ChatGroupIsEmpty()
    {
        const CNNGroupControl* const group = g_Chat->GroupControl;
        return group == nullptr || group->GetGroupMembers().empty();
    }

    // As fractions of the screen.
    float s_ChatInputWidth = 0.46f;
    float s_ChatInputHeight = 0.065f;
    bool s_InputHistoryKeys = true;

    const DecompExtended::Key CHAT_INPUT_KEYS[] = {
        DecompExtended::Float("Chat", "input_width", &s_ChatInputWidth, 0.46f,
                            DecompExtended::SIDE_CLIENT, "screen units",
                            "Width of the chat input line. It stays centred.")
            .AtLeast(0.0),
        DecompExtended::Float("Chat", "input_height", &s_ChatInputHeight, 0.065f,
                            DecompExtended::SIDE_CLIENT, "screen units",
                            "Height of the chat input line.")
            .AtLeast(0.0),
        DecompExtended::Bool("Chat", "input_history_keys", &s_InputHistoryKeys, true,
                           DecompExtended::SIDE_CLIENT,
                           "Ctrl+Up and Ctrl+Down in the chat input line show lines sent earlier "
                           "in this session. If there is text left of the cursor, only lines "
                           "that start with it are shown. false: both keys switch the chat "
                           "target like Up and Down, as in the original."),
    };

    DecompExtended::Registration s_ChatInputKeysRegistration(CHAT_INPUT_KEYS);

    // The sent lines, oldest first, and the one that is shown (the size of the list for none).
    constexpr size_t CHAT_INPUT_HISTORY_MAX = 64;
    std::vector<std::wstring> s_InputHistory;
    size_t s_InputHistoryPos = 0;

    // Lines of one character are not kept.
    void RememberSentLine(const wchar_t* text)
    {
        if (wcslen(text) < 2)
            return;
        if (s_InputHistory.size() >= CHAT_INPUT_HISTORY_MAX)
            s_InputHistory.erase(s_InputHistory.begin());
        s_InputHistory.push_back(text);
        s_InputHistoryPos = s_InputHistory.size();
    }

    // Searches from s_InputHistoryPos for a line that starts with prefix.
    bool FindHistoryLine(const std::wstring& prefix, bool back, size_t* found)
    {
        size_t position = s_InputHistoryPos;
        for (;;)
        {
            if (back)
            {
                if (position == 0)
                    return false;
                --position;
            }
            else
            {
                if (position + 1 >= s_InputHistory.size())
                    return false;
                ++position;
            }
            if (s_InputHistory[position].compare(0, prefix.size(), prefix) == 0)
            {
                *found = position;
                return true;
            }
        }
    }
} // namespace

const ChatChannelLook& FindChatChannelLook(unsigned channel)
{
    static const ChatChannelLook looks[] = {
        {CHAT_ID_SYSTEM.ID, TEXT_STYLE_CHAT_SYSTEM, TEXT_STYLE_CHAT_SYSTEM,
         {0x87, 0xc3, 0xe0, 0xff}, IDS_CHAT_SYSTEM, L"DEBUG - system", IDS_TIP_SYSTEM_CHAT_CHANNEL},
        {CHAT_ID_LOCAL.ID, TEXT_STYLE_CHAT_LOCAL, TEXT_STYLE_CHAT_LOCAL,
         {0x3b, 0xbf, 0x1d, 0xff}, IDS_CHAT_LOCAL, L"DEBUG - local", IDS_TIP_LOCAL_CHAT_CHANNEL},
        {CHAT_ID_GROUP.ID, TEXT_STYLE_CHAT_GROUP, TEXT_STYLE_CHAT_SYSTEM,
         {0xff, 0x7e, 0xfd, 0xff}, IDS_CHAT_GROUP, L"DEBUG - group", IDS_TIP_GROUP_CHAT_CHANNEL},
        {CHAT_ID_UNIVERSE.ID, TEXT_STYLE_CHAT_UNIVERSE, TEXT_STYLE_CHAT_UNIVERSE,
         {0xff, 0xff, 0xff, 0xff}, IDS_CHAT_UNIVERSE, L"DEBUG - universe", 0},
        {CHAT_ID_NONE.ID, TEXT_STYLE_CHAT_CONSOLE, TEXT_STYLE_CHAT_CONSOLE,
         {0x3b, 0xbf, 0x1d, 0xff}, IDS_CHAT_CONSOLE, L"DEBUG - console",
         IDS_TIP_CONSOLE_CHAT_CHANNEL},
        // A player; stays last.
        {0, TEXT_STYLE_CHAT_PLAYER, TEXT_STYLE_CHAT_PLAYER, {0x3b, 0xbf, 0x1d, 0xff}, 0, L"", 0},
    };
    for (const ChatChannelLook& look : looks)
    {
        if (look.NameIDs == 0 || look.Channel == channel)
            return look;
    }
    return looks[0];
}

void ChatBackground::Load()
{
    if (Loaded || LoadFailed)
        return;
    LibraryHandle = MiscUtilLoadTextureLibrary(CHAT_TEXTURE_LIBRARY);
    const NameKey query = MakeNameKey(CHAT_TEXTURE);
    Loaded = DALib::g_TextureLib->FindTextureByCRC(&query, &TextureID) == 0;
    LoadFailed = !Loaded;
    if (LoadFailed)
        MiscUtilReleaseTextureLibrary(LibraryHandle);
}

// Retail: 0x0045e3e0
ChatBackground::~ChatBackground()
{
    if (Loaded)
    {
        DALib::g_TextureLib->ReleaseTextureRecord(TextureID);
        MiscUtilReleaseTextureLibrary(LibraryHandle);
        Loaded = false;
    }
}

namespace
{
    // Texture times colour, for both colour and alpha.
    struct ChatBgStageState
    {
        int Type;
        int Value;
    };
    const ChatBgStageState CHAT_BG_STAGE0[] = {{D3DTSS_COLOROP, D3DTOP_MODULATE}, {D3DTSS_COLORARG1, D3DTA_TEXTURE},
                                                 {D3DTSS_COLORARG2, D3DTA_DIFFUSE}, {D3DTSS_ALPHAOP, D3DTOP_MODULATE},
                                                 {D3DTSS_ALPHAARG1, D3DTA_TEXTURE}, {D3DTSS_ALPHAARG2, D3DTA_DIFFUSE}};
    const ChatBgStageState CHAT_BG_STAGE1[] = {{D3DTSS_COLOROP, D3DTOP_DISABLE}, {D3DTSS_COLORARG1, D3DTA_TEXTURE},
                                                 {D3DTSS_COLORARG2, D3DTA_CURRENT}, {D3DTSS_ALPHAOP, D3DTOP_DISABLE},
                                                 {D3DTSS_ALPHAARG1, D3DTA_TEXTURE}, {D3DTSS_ALPHAARG2, D3DTA_CURRENT}};

    const unsigned char CHAT_BG_COLOR[4] = {0x00, 0x00, 0x80, 0xb0};
} // namespace

// Retail: 0x0045e470
bool ChatBackground::Draw(const Transform* placement, float width, float height)
{
    if (!Loaded)
        return false;

    DALib::g_Pipeline->SetRenderState(D3DRS_ZENABLE, 0);
    DALib::g_Pipeline->SetRenderState(D3DRS_ZWRITEENABLE, 0);
    DALib::g_Pipeline->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
    DALib::g_Pipeline->SetRenderState(D3DRS_LIGHTING, 0);
    DALib::g_Pipeline->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
    DALib::g_Pipeline->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    DALib::g_Pipeline->SetRenderState(D3DRS_ALPHABLENDENABLE, 1);

    for (const ChatBgStageState& state : CHAT_BG_STAGE0)
        DALib::g_Pipeline->SetTextureStageState(0, state.Type, state.Value);
    for (const ChatBgStageState& state : CHAT_BG_STAGE1)
        DALib::g_Pipeline->SetTextureStageState(1, state.Type, state.Value);
    DALib::g_Pipeline->SetTextureStageState(0, D3DTSS_ADDRESSU, D3DTADDRESS_WRAP);
    DALib::g_Pipeline->SetTextureStageState(0, D3DTSS_ADDRESSV, D3DTADDRESS_WRAP);

    TextureFrame frame;
    if (DALib::g_TextureLib->GetTextureFrame(TextureID, 0, &frame) == GR_OK)
        DALib::g_Pipeline->SetTextureStageTexture(0, frame.Handle);

    DALib::g_Pipeline->SetModelview(placement);

    EffectVertexBatch batch;
    batch.SetColorBytes(CHAT_BG_COLOR[0], CHAT_BG_COLOR[1], CHAT_BG_COLOR[2], CHAT_BG_COLOR[3]);

    // Four vertices per quad. The texture repeats with the size of a tile.
    const float v1 = height / TileHeight;
    batch.SetType(D3DPT_TRIANGLELIST);
    batch.SetCloseLoop(false);
    batch.SetStripMode(true);
    batch.SetU(0.0f);
    batch.SetV(v1);
    batch.Append(0.0f, 0.0f, 0.0f);

    batch.SetU(width / TileWidth);
    batch.SetV(v1);
    batch.Append(width, 0.0f, 0.0f);

    batch.SetV(0.0f);
    batch.SetU(width / TileWidth);
    const float bottom = -height;
    batch.Append(width, bottom, 0.0f);

    batch.SetU(0.0f);
    batch.SetV(0.0f);
    batch.Append(0.0f, bottom, 0.0f);

    batch.DrawPrimitive();
    return true;
}

// Retail: 0x0046c640
CChatTextInputDisplay::~CChatTextInputDisplay()
{
}

// Retail: 0x0045eee0
bool CChatTextInputDisplay::Create(CWin3D* newParent, void* /*Data*/)
{
    const bool result = CRichTextWin::Create(newParent, nullptr);

    m_DrawFrame = true;

    m_NormWidth = s_ChatInputWidth;
    m_NormHeight = s_ChatInputHeight;

    if (g_Chat != nullptr)
        m_Table = &g_Chat->Channels;
    SetFixedStyle(true);
    SetTarget(CHAT_ID_SYSTEM);
    RebuildDisplay();

    const float halfW = m_NormWidth * 0.5f;
    const float halfH = m_NormHeight * 0.5f;
    HalfExtents = {halfW, halfH, 0.0f};
    m_HitOffset = {halfW, halfH, 0.0f};
    DrawLayer = 7;
    DrawSubLayer = 7;
    return result;
}

// Retail: 0x0045eaf0
void CChatTextInputDisplay::SetTarget(const ChatID& id)
{
    const ChatChannelLook& look = FindChatChannelLook(id.ID);
    RenderDisplayList channelName;
    const RenderDisplayList* name = &channelName;
    const wchar_t* text = TARGET_SPACE;
    if (look.NameIDs != 0)
        LoadIDsTextIntoRdl(look.NameIDs, channelName, look.DebugName);
    else if (m_Table != nullptr)
        name = m_Table->FindName(id);
    else
        text = TARGET_UNKNOWN;

    SetFrameColor(look.FrameColor);
    m_Target = id;

    m_Prefix.Clear();
    m_Prefix.Append(CStyleNode(look.InputStyle));
    {
        const CTextNode node(text, -1);
        m_Prefix.Append(node);
    }

    if (name != nullptr)
        m_Prefix.Append(*name);

    {
        const CTextNode node(TARGET_ARROW, -1);
        m_Prefix.Append(node);
    }

    m_FixedStyle.Clear();
    m_FixedStyle.Append(CStyleNode(look.InputStyle));
}

// The order is that of ChatChannelTable::NameMap. The player is skipped.
// Retail: 0x0045e800
void CChatTextInputDisplay::NextTarget()
{
    const ChatID own = ChatIDForPlayer(GetPlayerConnectionID());
    ChatID result(0);

    if (m_Target.ID == CHAT_ID_SYSTEM.ID)
    {
        // The first other player, or the console before them.
        result = CHAT_ID_SYSTEM;
        for (auto& [key, name] : m_Table->Names)
        {
            if (ChatIsChannel(key))
                continue;
            if (key == own.ID)
                continue;
            result = ChatID(key);
            break;
        }
    }
    else if (m_Target.ID == CHAT_ID_GROUP.ID)
    {
        result = CHAT_ID_SYSTEM;
    }
    else
    {
        // The next entry, and the group after the last one.
        ChatChannelTable::NameMap::iterator it = m_Table->Names.find(m_Target.ID);
        if (it != m_Table->Names.end())
        {
            for (;;)
            {
                ++it;
                if (it == m_Table->Names.end())
                {
                    result = CHAT_ID_GROUP;
                    break;
                }
                if (it->first == own.ID)
                    continue;
                result = ChatID(it->first);
                break;
            }
        }
    }

    // An empty group is no target.
    if (result.ID == CHAT_ID_GROUP.ID && ChatGroupIsEmpty())
        result = CHAT_ID_SYSTEM;
    SetTarget(result);
}

// Channels end the search, so only players and the group are reached this way.
// Retail: 0x0045e940
void CChatTextInputDisplay::PrevTarget()
{
    const ChatID own = ChatIDForPlayer(GetPlayerConnectionID());
    ChatID result(0);

    if (m_Target.ID == CHAT_ID_SYSTEM.ID && !ChatGroupIsEmpty())
    {
        result = CHAT_ID_GROUP;
    }
    else
    {
        // The player before this one, or the last one when the target is a channel. The console is
        // met before a channel.
        const bool fromEnd = m_Target.ID == CHAT_ID_GROUP.ID || m_Target.ID == CHAT_ID_SYSTEM.ID;
        const ChatChannelTable::NameMap& names = m_Table->Names;
        ChatChannelTable::NameMap::const_iterator it =
            fromEnd ? names.end() : names.find(m_Target.ID);
        result = CHAT_ID_SYSTEM;
        while ((fromEnd || it != names.end()) && it != names.begin())
        {
            --it;
            if (ChatIsChannel(it->first))
                break;
            if (it->first != own.ID)
            {
                result = ChatID(it->first);
                break;
            }
        }
    }

    if (result.ID == CHAT_ID_GROUP.ID && ChatGroupIsEmpty())
        result = CHAT_ID_SYSTEM;
    SetTarget(result);
}

// Retail: 0x0045f5e0
void CChatTextInputDisplay::Update()
{
    // A target that has left the table is replaced by the system channel.
    const ChatChannelTable* const current = m_Table;
    if (current != nullptr && m_TableGeneration != current->Generation)
    {
        if (current->Names.find(m_Target.ID) == current->Names.end())
        {
            ChatSetInputTarget(CHAT_ID_SYSTEM);
            RebuildDisplay();
        }
        m_TableGeneration = m_Table->Generation;
    }
    CRichTextEditWin::Update();
}

// Retail: 0x0045f4f0
void CChatTextInputDisplay::Draw()
{
    Win3DFlushBeforeOverlayDraw();
    m_Background.Load();
    m_Background.Draw(&Placement, m_NormWidth, m_NormHeight);
    CRichTextEditWin::Draw();
}

// An empty line is not sent.
void CChatTextInputDisplay::SubmitLine()
{
    if (GetText(nullptr, 0) > 0)
    {
        if (s_InputHistoryKeys)
        {
            wchar_t sent[0x200];
            GetText(sent, (int)_countof(sent));
            RememberSentLine(sent);
        }
        // Not in Freelancer 1.1: a plugin can take the line or change its target (ClientPlugins.h).
        ChatID target = m_Target;
        bool send = true;
        if (ClientPluginsHaveHook(DECOMP_CLIENT_CHAT_SUBMIT, DECOMP_HOOK_BEFORE))
        {
            wchar_t line[0x200];
            GetText(line, (int)_countof(line));
            DecompChatSubmitArgs args = {sizeof(args), line, target.ID};
            send = !ClientPluginsRun(DECOMP_CLIENT_CHAT_SUBMIT, DECOMP_HOOK_BEFORE, &args);
            target = ChatID(args.Target);
        }
        char buffer[0x400];
        unsigned outSize = 0;
        if (send &&
            m_Writer.WriteBuffer(m_TextDisplay, buffer, sizeof(buffer), outSize))
        {
            IChatServer* const chatServer = g_ChatServer;
            if (chatServer != nullptr)
            {
                chatServer->SubmitChat(ChatIDForPlayer(GetPlayerConnectionID()), outSize,
                                       buffer, target, NO_CHAT_SYSTEM_ID);
            }
        }
    }
    ClearText();
    if (m_CloseAfterSend)
    {
        ChatSetInputOpen(false);
        m_CloseAfterSend = false;
    }
}

// Retail: 0x0045f700
bool CChatTextInputDisplay::OnKeyDown(const HUDCmdRecord* record)
{
    if (record->KeyDown && HasFlag(WIN3D_ACTIVE))
    {
        switch (record->Key)
        {
        case VK_RETURN:
            SubmitLine();
            return true;
        case VK_ESCAPE:
            ClearText();
            ChatSetInputOpen(false);
            return true;
        case VK_UP:
        case VK_DOWN:
            if (s_InputHistoryKeys && (record->Modifiers & KEY_MOD_CONTROL) != 0)
            {
                RecallHistoryLine(record->Key == VK_UP);
                return true;
            }
            if (record->Key == VK_UP)
                PrevTarget();
            else
                NextTarget();
            RebuildDisplay();
            return true;
        default:
            break;
        }
    }
    return CRichTextEditWin::OnKeyDown(record);
}

void CChatTextInputDisplay::RecallHistoryLine(bool back)
{
    wchar_t text[0x200];
    GetText(text, (int)_countof(text));
    int caret = m_Caret;
    if (caret < 0)
        caret = 0;
    if (caret > (int)wcslen(text))
        caret = (int)wcslen(text);
    const std::wstring prefix(text, (size_t)caret);

    size_t found = 0;
    if (!FindHistoryLine(prefix, back, &found))
        return;
    s_InputHistoryPos = found;
    SetText(s_InputHistory[found].c_str(), nullptr);
    SetCaret(caret);
}

// Retail: 0x0045f6a0
void CChatTextInputDisplay::OnActivated()
{
    RegisterEvent(USER_PAUSE);
}

// Retail: 0x0045f6b0
void CChatTextInputDisplay::OnDeactivating()
{
    UnregisterEvent(USER_PAUSE);
}

// Retail: 0x0045f6c0
bool CChatTextInputDisplay::OnEvent(unsigned msgID)
{
    if (msgID != USER_PAUSE)
        return CRichTextEditWin::OnEvent(msgID);
    ClearText();
    ChatSetInputOpen(false);
    HUDPostCommand(USER_PAUSE, false);
    return true;
}
