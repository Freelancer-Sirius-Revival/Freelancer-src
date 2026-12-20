// The chat input line and its background: target selection and cycling, drawing, key handling and
// sending the typed text. Declared in ChatTextInputDisplay.h.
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

CWinfactory<CChatTextInputDisplay> g_ChatTextInputDisplayFactory("ChatTextInputDisplay");

// Helpers local to this file.
namespace
{
    // The target frame colours.
    ColorRGBA8 const COLOR_UNIVERSE = {0xff, 0xff, 0xff, 0xff};
    ColorRGBA8 const COLOR_SYSTEM = {0x87, 0xc3, 0xe0, 0xff};
    ColorRGBA8 const COLOR_LOCAL = {0x3b, 0xbf, 0x1d, 0xff};
    ColorRGBA8 const COLOR_PLAYER = {0x3b, 0xbf, 0x1d, 0xff};
    ColorRGBA8 const COLOR_GROUP = {0xff, 0x7e, 0xfd, 0xff};
    ColorRGBA8 const COLOR_CONSOLE = {0x3b, 0xbf, 0x1d, 0xff};

    wchar_t const TARGET_SPACE[] = L" ";
    wchar_t const TARGET_UNKNOWN[] = L" ????";
    wchar_t const TARGET_ARROW[] = L"->";

    // The send buffer m_Writer fills before SubmitChat.
    char s_ChatSendBuffer[0x400];

    // True without a group control or with an empty group.
    bool ChatGroupIsEmpty()
    {
        CNNGroupControl* const group = g_ChatGroupControl;
        return group == nullptr || group->GetGroupMembers().empty();
    }

    // Whether Ctrl+Up and Ctrl+Down recall sent lines ([Chat] input_history_keys).
    bool s_InputHistoryKeys = true;

    const DecompExtended::Key CHAT_INPUT_KEYS[] = {
        DecompExtended::Bool("Chat", "input_history_keys", &s_InputHistoryKeys, true,
                           DecompExtended::SIDE_CLIENT,
                           "In the chat input line Ctrl+Up and Ctrl+Down step back and forth "
                           "through the lines sent in this session (of two characters or more) "
                           "that start with the text left of the cursor; false lets them switch "
                           "the chat target as Up and Down do."),
    };

    DecompExtended::Registration s_ChatInputKeysRegistration(CHAT_INPUT_KEYS);

    // The lines sent in this session, oldest first, at most CHAT_INPUT_HISTORY_MAX, and the
    // entry the last recall showed (the size of the list for none).
    constexpr size_t CHAT_INPUT_HISTORY_MAX = 64;
    std::vector<std::wstring> s_InputHistory;
    size_t s_InputHistoryPos = 0;

    // Keeps a sent line for input_history_keys.
    void RememberSentLine(wchar_t const* text)
    {
        if (wcslen(text) < 2)
            return;
        if (s_InputHistory.size() >= CHAT_INPUT_HISTORY_MAX)
            s_InputHistory.erase(s_InputHistory.begin());
        s_InputHistory.push_back(text);
        s_InputHistoryPos = s_InputHistory.size();
    }

    // The next older (back) or newer entry from s_InputHistoryPos that starts with prefix;
    // false when there is none.
    bool FindHistoryLine(std::wstring const& prefix, bool back, size_t* found)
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

// ---------------------------------------------------------------------------------------------
// ChatBackground

ChatBackground::ChatBackground()
    : Loaded(0)
    , LibraryHandle(-1)
    , TextureID(nullptr)
    , TileWidth(0.0f)
    , TileHeight(0.0f)
{
}

// Retail: 0x0045e3e0
ChatBackground::~ChatBackground()
{
    if (Loaded != 0)
    {
        DALib::g_TextureLib->ReleaseTextureRecord(TextureID);
        MiscUtilReleaseTextureLibrary(LibraryHandle);
        Loaded = 0;
    }
}

// Types and helpers local to this file.
namespace
{
    // ChatBackground::Draw's texture-stage tables, {type, value} pairs up to a zero type:
    // stage 0 modulates texture and diffuse for colour and alpha, stage 1 disables both.
    struct ChatBgStageState
    {
        int Type;
        int Value;
    };
    ChatBgStageState const CHAT_BG_STAGE0[] = {{D3DTSS_COLOROP, D3DTOP_MODULATE}, {D3DTSS_COLORARG1, D3DTA_TEXTURE},
                                                 {D3DTSS_COLORARG2, D3DTA_DIFFUSE}, {D3DTSS_ALPHAOP, D3DTOP_MODULATE},
                                                 {D3DTSS_ALPHAARG1, D3DTA_TEXTURE}, {D3DTSS_ALPHAARG2, D3DTA_DIFFUSE},
                                                 {0, 0}};
    ChatBgStageState const CHAT_BG_STAGE1[] = {{D3DTSS_COLOROP, D3DTOP_DISABLE}, {D3DTSS_COLORARG1, D3DTA_TEXTURE},
                                                 {D3DTSS_COLORARG2, D3DTA_CURRENT}, {D3DTSS_ALPHAOP, D3DTOP_DISABLE},
                                                 {D3DTSS_ALPHAARG1, D3DTA_TEXTURE}, {D3DTSS_ALPHAARG2, D3DTA_CURRENT},
                                                 {0, 0}};

    // The quad's vertex colour, copied byte by byte into the batch.
    unsigned char const CHAT_BG_COLOR[4] = {0x00, 0x00, 0x80, 0xb0};

    // The vertex batch ChatBackground::Draw builds on its stack.
    struct ChatBgBatch
    {
        ChatBgBatch() { Batch.InitChatBackground(); }
        // Retail: 0x0046e9c0
        ~ChatBgBatch() { Batch.Destroy(); }

        EffectVertexBatch Batch;

    private:
        ChatBgBatch(ChatBgBatch const&) = delete;
        ChatBgBatch& operator=(ChatBgBatch const&) = delete;
    };
} // namespace

void EffectVertexBatch::InitChatBackground()
{
    m_Type = 1;
    m_Vertices = nullptr;
    m_VertCount = 0;
    m_Fvf = D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1;
    m_Indices = nullptr;
    m_IndexCount = 0;
    m_Pipeline = DALib::g_Pipeline;
    if (m_Pipeline != nullptr)
        m_Pipeline->AddRef();
    m_Growth = 0x80;
    m_VertCapacity = 0;
    m_IndexCapacity = 0;
    m_CloseLoop = 0;
    m_StripMode = 0;
    m_StripCounter = 0;
    m_V = 0.0f;
    m_U = 0.0f;
    m_ColorR = CHAT_BG_COLOR[0];
    m_ColorG = CHAT_BG_COLOR[1];
    m_ColorB = CHAT_BG_COLOR[2];
    m_ColorA = CHAT_BG_COLOR[3];
}

// Retail: 0x0045e470
bool ChatBackground::Draw(Transform const* placement, float width, float height)
{
    // Only an equal compare with 0.0f leaves; a NaN tile size goes on.
    if (TileWidth == 0.0f)
        return false;
    if (TileHeight == 0.0f)
        return false;
    if (Loaded == 0)
        return false;

    DALib::g_Pipeline->SetRenderState(D3DRS_ZENABLE, 0);
    DALib::g_Pipeline->SetRenderState(D3DRS_ZWRITEENABLE, 0);
    DALib::g_Pipeline->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
    DALib::g_Pipeline->SetRenderState(D3DRS_LIGHTING, 0);
    DALib::g_Pipeline->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
    DALib::g_Pipeline->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    DALib::g_Pipeline->SetRenderState(D3DRS_ALPHABLENDENABLE, 1);

    // The two stage tables; the first type is the constant 1, each next type from the table
    // until a zero one.
    {
        IRenderPipeline* const pipe = DALib::g_Pipeline;
        ChatBgStageState const* entry = CHAT_BG_STAGE0;
        int type = D3DTSS_COLOROP;
        for (;;)
        {
            pipe->SetTextureStageState(0, type, entry->Value);
            type = entry[1].Type;
            ++entry;
            if (type == 0)
                break;
        }
    }
    {
        IRenderPipeline* const pipe = DALib::g_Pipeline;
        ChatBgStageState const* entry = CHAT_BG_STAGE1;
        int type = D3DTSS_COLOROP;
        for (;;)
        {
            pipe->SetTextureStageState(1, type, entry->Value);
            type = entry[1].Type;
            ++entry;
            if (type == 0)
                break;
        }
    }
    // Stage 0 ADDRESSU / ADDRESSV = WRAP.
    DALib::g_Pipeline->SetTextureStageState(0, D3DTSS_ADDRESSU, D3DTADDRESS_WRAP);
    DALib::g_Pipeline->SetTextureStageState(0, D3DTSS_ADDRESSV, D3DTADDRESS_WRAP);

    unsigned long frame[TEXTURE_FRAME_WORDS];
    if (DALib::g_TextureLib->GetTextureFrame(TextureID, 0, frame) == 0)
        DALib::g_Pipeline->SetTextureStageTexture(0, reinterpret_cast<void*>(frame[TEXTURE_FRAME_HANDLE]));

    DALib::g_Pipeline->SetModelview(placement);

    ChatBgBatch local;
    EffectVertexBatch* const batch = &local.Batch;
    batch->Reset();

    // A triangle list in quad mode -- the batch turns the fourth vertex into two triangles. UV
    // repeats the tile over the box from (0, 0) to (width, -height).
    float const v1 = height / TileHeight;
    batch->SetType(D3DPT_TRIANGLELIST);
    batch->SetCloseLoop(0);
    batch->SetStripMode(1);
    batch->SetU(0.0f);
    batch->SetV(v1);
    batch->Append(0.0f, 0.0f, 0.0f);

    batch->SetU(width / TileWidth);
    batch->SetV(v1);
    batch->Append(width, 0.0f, 0.0f);

    batch->SetV(0.0f);
    batch->SetU(width / TileWidth);
    float const bottom = -height;
    batch->Append(width, bottom, 0.0f);

    batch->SetU(0.0f);
    batch->SetV(0.0f);
    batch->Append(0.0f, bottom, 0.0f);

    // A closed batch repeats its first vertex at the end.
    batch->DrawPrimitive();
    return true;
}

// ---------------------------------------------------------------------------------------------
// ChatTextInputDisplay

CChatTextInputDisplay::CChatTextInputDisplay()
    // Create sets the two flags and, with a table, m_Table (see Update).
    : m_Table(nullptr)
    , m_TableGeneration(0)
    , m_DrawBackground(0)
    , m_CloseAfterSend(0)
    , m_Target(0)
{
}

// Retail: 0x0046c640
CChatTextInputDisplay::~CChatTextInputDisplay()
{
}

// Retail: 0x0045eee0
bool CChatTextInputDisplay::Create(CWin3D* newParent, void* /*Data*/)
{
    bool const result = CRichTextWin::Create(newParent, nullptr);

    m_DrawFrame = 1;
    m_DrawBackground = 1;
    m_CloseAfterSend = 0;
    m_Background.TileWidth = 0.08f;
    m_Background.TileHeight = 0.0533f;
    m_Background.Name.assign("ChatBackground");

    m_NormWidth = g_ChatInputWidth;
    m_NormHeight = g_ChatInputHeight;

    // The five target prefixes -- the IDS text with its last paragraph stripped, or
    // CJustifyNode(1) + the English debug text.
    LoadIDsTextIntoRdl(IDS_CHAT_SYSTEM, m_PrefixSystem, L"DEBUG - system");
    LoadIDsTextIntoRdl(IDS_CHAT_LOCAL, m_PrefixLocal, L"DEBUG - local");
    LoadIDsTextIntoRdl(IDS_CHAT_GROUP, m_PrefixGroup, L"DEBUG - group");
    LoadIDsTextIntoRdl(IDS_CHAT_CONSOLE, m_PrefixConsole, L"DEBUG - console");
    LoadIDsTextIntoRdl(IDS_CHAT_UNIVERSE, m_PrefixUniverse, L"DEBUG - universe");

    if (g_ChatChannelTable != nullptr)
        m_Table = g_ChatChannelTable;
    SetFixedStyle(true);
    SetTarget(CHAT_ID_SYSTEM);
    RebuildDisplay();

    float const halfW = m_NormWidth * 0.5f;
    float const halfH = m_NormHeight * 0.5f;
    HalfExtents = {halfW, halfH, 0.0f};
    m_HitOffset = {halfW, halfH, 0.0f};
    DrawLayer = 7;
    DrawSubLayer = 7;
    return result;
}

// Change the input line's prefix, text style and frame without changing the saved target.
// Retail: 0x0045eaf0
void CChatTextInputDisplay::SetTarget(ChatID const& id)
{
    // A player target uses its name from the channel table ("????" text when
    // there is no table).
    wchar_t const* text = TARGET_SPACE;
    unsigned short style = 0;
    RenderDisplayList const* name = nullptr;
    ColorRGBA8 const* color = nullptr;
    if (id.ID == CHAT_ID_SYSTEM.ID)
    {
        style = TEXT_STYLE_CHAT_SYSTEM;
        name = &m_PrefixSystem;
        color = &COLOR_SYSTEM;
    }
    else if (id.ID == CHAT_ID_LOCAL.ID)
    {
        style = TEXT_STYLE_CHAT_LOCAL;
        name = &m_PrefixLocal;
        color = &COLOR_LOCAL;
    }
    else if (id.ID == CHAT_ID_GROUP.ID)
    {
        style = TEXT_STYLE_CHAT_GROUP;
        name = &m_PrefixGroup;
        color = &COLOR_GROUP;
    }
    else if (id.ID == CHAT_ID_UNIVERSE.ID)
    {
        style = TEXT_STYLE_CHAT_UNIVERSE;
        name = &m_PrefixUniverse;
        color = &COLOR_UNIVERSE;
    }
    else if (id.ID == CHAT_ID_NONE.ID)
    {
        style = TEXT_STYLE_CHAT_CONSOLE;
        name = &m_PrefixConsole;
        color = &COLOR_CONSOLE;
    }
    else
    {
        style = TEXT_STYLE_CHAT_PLAYER;
        if (m_Table != nullptr)
            name = m_Table->FindName(id);
        else
            text = TARGET_UNKNOWN;
        color = &COLOR_PLAYER;
    }

    SetFrameColor(*color);
    m_Target = id;

    RdlClear(m_Prefix);
    {
        CStyleNode const node(style);
        RdlAppendClone(m_Prefix, node);
    }
    {
        CTextNode const node(text, -1);
        RdlAppendClone(m_Prefix, node);
    }

    if (name != nullptr)
        RdlAppendCopy(m_Prefix, *name);

    {
        CTextNode const node(TARGET_ARROW, -1);
        RdlAppendClone(m_Prefix, node);
    }

    RdlClear(m_FixedStyle);
    {
        CStyleNode const node(style);
        RdlAppendClone(m_FixedStyle, node);
    }
}

// Cycle through the name table in descending ID order, skipping the local player.
// Retail: 0x0045e800
void CChatTextInputDisplay::NextTarget()
{
    ChatID const own(GetPlayerConnectionID() & 0xffff);
    ChatID result(0);

    if (m_Target.ID == CHAT_ID_SYSTEM.ID)
    {
        // From the first entry, the first player that is not us; the system channel when there
        // is none.
        result = CHAT_ID_SYSTEM;
        for (ChatChannelTable::NameMap::iterator it = m_Table->Names.begin();
             it != m_Table->Names.end(); ++it)
        {
            unsigned const key = it->first;
            if (((key >> 16) & 0xff) != 0)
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
        // From the current target onwards, the next entry that is not us (a channel counts);
        // past the last one, the group channel. An unknown target leaves {0, 0, 0}.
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

    // The group channel only with a non-empty group.
    if (result.ID == CHAT_ID_GROUP.ID && ChatGroupIsEmpty())
        result = CHAT_ID_SYSTEM;
    SetTarget(result);
}

// From the system channel, try the group first and then walk the name table backwards.
// Retail: 0x0045e940
void CChatTextInputDisplay::PrevTarget()
{
    ChatID const own(GetPlayerConnectionID() & 0xffff);
    ChatID result(0);

    if (m_Target.ID == CHAT_ID_SYSTEM.ID && !ChatGroupIsEmpty())
    {
        result = CHAT_ID_GROUP;
    }
    else if (m_Target.ID == CHAT_ID_GROUP.ID || m_Target.ID == CHAT_ID_SYSTEM.ID)
    {
        // From the last entry backwards; a channel stops the walk, the first player that is
        // not us wins; the system channel otherwise.
        result = CHAT_ID_SYSTEM;
        ChatChannelTable::NameMap::iterator it = m_Table->Names.end();
        while (it != m_Table->Names.begin())
        {
            --it;
            unsigned const key = it->first;
            if (((key >> 16) & 0xff) != 0)
                break;
            if (key != own.ID)
            {
                result = ChatID(key);
                break;
            }
        }
    }
    else
    {
        // From the current target backwards, the same rules. Stepping back from the first
        // entry lands on the head (end) and stops.
        result = CHAT_ID_SYSTEM;
        ChatChannelTable::NameMap::iterator it = m_Table->Names.find(m_Target.ID);
        if (it != m_Table->Names.end())
        {
            while (it != m_Table->Names.begin())
            {
                --it;
                unsigned const key = it->first;
                if (((key >> 16) & 0xff) != 0)
                    break;
                if (key != own.ID)
                {
                    result = ChatID(key);
                    break;
                }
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
    // When the channel table changed since the last look and the current target
    // is no longer in it, fall back to the system channel -- on the "CTID" line as well as on
    // this one (they are the same object in practice) -- and rebuild.
    ChatChannelTable* const current = m_Table;
    if (current != nullptr && m_TableGeneration != current->Generation)
    {
        if (current->Names.find(m_Target.ID) == current->Names.end())
        {
            ChatID const fallback = CHAT_ID_SYSTEM;
            g_ChatInputTarget = fallback;
            CWin3D* const found = Win3DFindByName("CTID");
            if (found != nullptr)
            {
                CChatTextInputDisplay* const input = static_cast<CChatTextInputDisplay*>(found);
                input->SetTarget(fallback);
                input->RebuildDisplay();
            }
            RebuildDisplay();
        }
        m_TableGeneration = m_Table->Generation;
    }
    CRichTextEditWin::Update();
}

// Load the tiled background on demand and draw the edit control even if the lookup fails.
// Retail: 0x0045f4f0
void CChatTextInputDisplay::Draw()
{
    Win3DFlushBeforeOverlayDraw();
    if (m_DrawBackground != 0)
    {
        if (m_Background.Loaded == 0)
        {
            // MiscUtilLoadTextureLibrary loads the library; the texture is looked up by the CRC of the
            // background's name.
            std::string path = g_ChatImageRoot;
            path.append("chat.txm");
            m_Background.LibraryHandle = MiscUtilLoadTextureLibrary(path.c_str());
            NameKey query;
            query.Name = m_Background.Name.c_str();
            query.CRC = DACOM_CRC::GetCRC32(query.Name);
            if (DALib::g_TextureLib->FindTextureByCRC(&query, &m_Background.TextureID) == 0)
                m_Background.Loaded = 1;
        }
        // Drawn whether or not the load succeeded.
        m_Background.Draw(&Placement, m_NormWidth, m_NormHeight);
    }
    CRichTextEditWin::Draw();
}

// Enter remembers the line before encoding it and clears it even when the send fails.
// Retail: 0x0045f700
bool CChatTextInputDisplay::OnKeyDown(HUDCmdRecord const* record)
{
    // Key-downs of an active line only.
    if (record->KeyDown != 0 && HasFlag(WIN3D_ACTIVE))
    {
        switch (record->Key)
        {
        case VK_RETURN:
        {
            // A non-empty line is serialised and submitted; the line is cleared either way, and
            // a line opened for one message closes.
            if (GetText(nullptr, 0) > 0)
            {
                if (s_InputHistoryKeys)
                {
                    wchar_t sent[0x200];
                    GetText(sent, (int)(sizeof(sent) / sizeof(sent[0])));
                    RememberSentLine(sent);
                }
                // Decomp-only: a plugin may take the line or send it to another target
                // (ClientPlugins.h).
                ChatID target = m_Target;
                bool send = true;
                if (ClientPluginsHaveHook(DECOMP_CLIENT_CHAT_SUBMIT, DECOMP_HOOK_BEFORE))
                {
                    wchar_t line[0x200];
                    GetText(line, (int)(sizeof(line) / sizeof(line[0])));
                    DecompChatSubmitArgs args = {sizeof(args), line, target.ID};
                    send = !ClientPluginsRun(DECOMP_CLIENT_CHAT_SUBMIT, DECOMP_HOOK_BEFORE, &args);
                    target = ChatID(args.Target);
                }
                unsigned outSize = 0;
                if (send &&
                    m_Writer.WriteBuffer(m_TextDisplay, s_ChatSendBuffer, sizeof(s_ChatSendBuffer), outSize))
                {
                    IChatServer* const chatServer = g_ChatServer;
                    if (chatServer != nullptr)
                    {
                        chatServer->SubmitChat(ChatID(GetPlayerConnectionID() & 0xffff), outSize,
                                               s_ChatSendBuffer, target, -1);
                    }
                }
            }
            ClearText();
            if (m_CloseAfterSend != 0)
            {
                ChatSetInputOpen(false);
                m_CloseAfterSend = 0;
            }
            return true;
        }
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
    GetText(text, (int)(sizeof(text) / sizeof(text[0])));
    int caret = m_Caret;
    if (caret < 0)
        caret = 0;
    if (caret > (int)wcslen(text))
        caret = (int)wcslen(text);
    std::wstring const prefix(text, (size_t)caret);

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
    // USER_PAUSE clears and closes the line and posts USER_PAUSE on.
    if (msgID != USER_PAUSE)
        return CRichTextEditWin::OnEvent(msgID);
    ClearText();
    ChatSetInputOpen(false);
    HUDPostCommand(USER_PAUSE, 0);
    return true;
}
