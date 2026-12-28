// The trade window of two players in multiplayer.
//
// Retail: freelancer.exe, Client\NeuroNet\NN_Trade.cpp, class NN_Trade.

#include "NNTrade.h"

#include "Interface/Controls/CargoBarControl.h"
#include "NeuroNet/Chat/ChatInit.h"
#include "Core/Player.h"
#include "Space/Objects/GameObj.h"
#include "Common/Graphics/MeshHolder.h"
#include "Space/Objects/ClientObjDB.h"
#include "Core/FrameTimer.h"
#include "Space/HUD/HUD_Status.h"
#include "Space/HUD/HUD_Core.h"
#include "Space/HUD/HUDTarget.h"
#include "Common/Fonts/IDsRdl.h"
#include "Network/LoginMgr.h"
#include "Interface/Controls/NNButtonControl.h"
#include "NNInventory.h"
#include "NeuroNet/NNMessaging.h"
#include "Interface/Controls/NNStaticControl.h"
#include "Interface/Controls/NNTextControl.h"
#include "Space/PlayerBehavior.h"
#include "Space/PlayerSpawn.h"
#include "Interface/Controls/RichDisplay.h"
#include "Interface/Controls/ScrollControl.h"
#include "Interface/Controls/ShipViewControl.h"
#include "Interface/Win3D.h"
#include "Common/Graphics/OpenGL.h"        // the Win3D immediate-mode drawing calls
#include "Interface/Win3DRenderables.h"
#include "Interface/WinFactory.h"

#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "DACOM/DACOM.h"
#include "Render/IRenderPipeline.h"
#include "RendComp/RendComp.h"

#include "Common/Archetype.h"
#include "Common/Object.h"
#include "Common/GoodList.h"
#include "Common/FLIDMaker.h"
#include "Server/Pub.h"
#include "Server/IServer.h"
#include "Resources/StringIDs.h"

#include <stdio.h>
#include <string.h>
#include <wchar.h>

#include <string>

CNNTrade* g_NNTrade = nullptr;

namespace
{
    CWinfactory<CNNTrade> s_NNTradeFactory("NN_Trade");

    constexpr WorldObjectID NO_TARGET_OBJECT_ID = (WorldObjectID)0xffffffff;
    constexpr float CARET_BLINK_SECONDS = 0.5f;
    constexpr double EMPTY_HOLD_VOLUME = 1e-5;
    // Of each list.
    constexpr int TRADE_LIST_ROWS = 5;
    constexpr unsigned TRADE_WINDOW_DRAW_LAYER = 1;
    // SetQuantity needs the digits and the grouped text.
    constexpr int QUANTITY_DIGITS_LENGTH = 32;
    constexpr int DIGITS_PER_GROUP = 3;
    // Used while the hold size of the other ship is unknown.
    constexpr double UNKNOWN_HOLD_FREE_SPACE = 1000.0;
} // namespace

namespace
{

    float s_NNTradeOffsetX = 0.0f;
    float s_NNTradeOffsetY = -0.257f;
    // In seconds.
    float s_NNTradeCaretTimer = 0.0f;
    bool s_NNTradeCaretShown = true;

    char const BACKGROUND_MESH[] = "interface\\multiplayer\\trade\\TRADE_background.cmp";
    char const TITLE_BOX_MESH[] = "Interface\\multiplayer\\trade\\TRADE_tradetitlebox.3db";
    char const TITLE_ARROW_MESH[] = "Interface\\multiplayer\\trade\\TRADE_transactiondirection.3db";
    char const CARGO_FULL_MESH[] = "Interface\\multiplayer\\trade\\TRADE_cargofull.3db";
    char const CARGO_EMPTY_MESH[] = "Interface\\multiplayer\\trade\\TRADE_cargoempty.3db";
    char const QUANTITY_BOX_MESH[] = "Interface\\multiplayer\\trade\\TRADE_quantitybox.3db";
    char const EXECUTE_MESH[] = "interface\\multiplayer\\trade\\TRADE_executetransaction.3db";
    char const CLOSE_MESH[] = "interface\\multiplayer\\trade\\TRADE_closeinterfacex.3db";
    char const QUANTITY_BAR_MESH[] = "interface\\multiplayer\\trade\\TRADE_quantityscrollbar.3db";
    char const RIGHT_ARROW_MESH[] = "interface\\multiplayer\\trade\\TRADE_rightarrow.3db";
    char const LEFT_ARROW_MESH[] = "interface\\multiplayer\\trade\\TRADE_leftarrow.3db";
    char const QUANTITY_HANDLE_MESH[] = "interface\\multiplayer\\trade\\TRADE_quantityscrollhandle.3db";
    char const ACCEPT_TRADE_MESH[] = "interface\\multiplayer\\trade\\TRADE_accepttradebox.3db";
    char const INFO_FRAME_MESH[] = "Interface\\multiplayer\\trade\\TRADE_infoframe.3db";

    wchar_t const QUANTITY_FORMAT[] = L"%d";
    wchar_t const TARGET_NAME_PLACEHOLDER[] = L"Target Name";

    // Stands for an unlimited number of nanobots or shield batteries.
    int const UNLIMITED_CONSUMABLES = 50000000;

    // Retail: 0x004a1ad0
    ColorRGBA8 TradeColour(unsigned char red, unsigned char green, unsigned char blue,
                           unsigned char alpha)
    {
        return {red, green, blue, alpha};
    }

    void SetCargoBarColours(CNNStaticControl* bar)
    {
        bar->SetMeshColour(0xff, 0, 0, 0xc0);
        bar->SetWireColour(0xff, 0, 0, 0xc0);
    }

    // The controls get a unique name and hang on a hardpoint of the mesh of the window.

    CNNStaticControl* CreateMeshAt(CNNTrade* window, char const* name, char const* mesh,
                                   char const* hardpoint)
    {
        Vector const zero = {0.0f, 0.0f, 0.0f};
        return window->CreateStaticControl(
            STATIC_FLAG_NO_Z_ENABLE | STATIC_FLAG_Z_CLEAR | STATIC_FLAG_NO_WIRE_RENDER |
                STATIC_FLAG_NO_CLEAR_RENDER,
            UniqueTradeControlName(name).c_str(), mesh, &zero, hardpoint, &zero, &zero);
    }

    // Draws only the outline of the mesh.
    CNNStaticControl* CreateFrameAt(CNNTrade* window, char const* name, char const* mesh,
                                    char const* hardpoint)
    {
        Vector const zero = {0.0f, 0.0f, 0.0f};
        return window->CreateStaticControl(
            STATIC_FLAG_NO_Z_ENABLE | STATIC_FLAG_Z_CLEAR | STATIC_FLAG_NO_MESH_RENDER |
                STATIC_FLAG_NO_CLEAR_RENDER,
            UniqueTradeControlName(name).c_str(), mesh, &zero, hardpoint, &zero, &zero);
    }

    CNNTextControl* CreateTextAt(CNNTrade* window, char const* name, char const* style,
                                 char const* hardpoint, float width, float height, unsigned ids,
                                 float offsetY = 0.0f)
    {
        Vector const offset = {0.0f, offsetY, 0.0f};
        return window->CreateTextControl(UniqueTradeControlName(name).c_str(), style, &offset,
                                         hardpoint, width, height, ids, FONT_ALIGN_CENTER,
                                         NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
    }

    // The button is as big as its mesh.
    CNNButtonControl* CreateButtonAt(CNNTrade* window, char const* name, char const* mesh,
                                     char const* hardpoint,
                                     ButtonControlFlags flags = BUTTON_FLAG_NO_Z_ENABLE)
    {
        Vector const zero = {0.0f, 0.0f, 0.0f};
        CNNButtonControl* const button = window->CreateButtonControl(
            flags, UniqueTradeControlName(name).c_str(), mesh, mesh, nullptr, nullptr, &zero,
            hardpoint, &zero, NO_TOOL_TIP, NO_TOOL_TIP, NO_COMMAND);
        button->HalfExtentsFromMesh();
        return button;
    }

    // Returns the full bar, which Draw shows and darkens. The empty bar lies over it.
    CNNStaticControl* CreateCargoBar(CNNTrade* window, char const* barName, char const* barHardpoint,
                                     char const* textName, char const* textHardpoint)
    {
        CNNStaticControl* const full = CreateMeshAt(window, barName, CARGO_FULL_MESH, barHardpoint);
        full->HalfExtentsFromMesh();
        SetCargoBarColours(full);
        CreateTextAt(window, textName, "SubHeader", textHardpoint, 2.0f * full->HalfExtents.x,
                     0.051f, IDS_TRADE_CARGO);
        CreateMeshAt(window, barName, CARGO_EMPTY_MESH, barHardpoint);
        full->Hide();
        return full;
    }

    // Retail: 0x004bff30
    void BlinkQuantityCaret(CNNTextControl* text)
    {
        s_NNTradeCaretTimer += (float)GetClientFrameTimeCapped();
        if (s_NNTradeCaretTimer > CARET_BLINK_SECONDS)
        {
            s_NNTradeCaretShown = !s_NNTradeCaretShown;
            s_NNTradeCaretTimer = 0.0f;
        }

        wchar_t const* const current = text->GetFontString()->GetText();
        int const last = (int)wcslen(current) - 1;
        if (last < 0)
            return;
        bool const hasCaret = current[last] == L'|';
        if (hasCaret == s_NNTradeCaretShown)
            return;

        std::wstring copy(current);
        if (s_NNTradeCaretShown)
            copy.append(L"|");
        else
            copy.resize(copy.size() - 1);
        text->SetText(copy.c_str());
    }

    // Darkens the bar right of x, which is in the frame of the bar.
    void DrawCargoFill(CWinControl const* bar, float x)
    {
        IRenderPipeline* const pipe = DALib::g_Pipeline;
        pipe->SetRenderState(D3DRS_ZENABLE, D3DZB_TRUE);
        pipe->SetRenderState(D3DRS_ZFUNC, D3DCMP_ALWAYS);
        pipe->SetRenderState(D3DRS_ZWRITEENABLE, TRUE);
        Transform transform =
            *DALib::g_Engine->GetInstanceTransform(bar->GetMeshHolder().EngineInstance);
        Win3DBindModelview(nullptr, &transform);
        Win3DDisable(WIN3D_TEXTURE2D);
        Win3DEnable(WIN3D_BLEND);
        Win3DSetBlendFunc(WIN3D_BLEND_ONE, 4);
        Win3DColor4Ub(0, 0, 0, 0x0a);
        Win3DBegin(WIN3D_QUADS);
        float const halfX = bar->HalfExtents.x;
        float const halfY = bar->HalfExtents.y;
        Win3DVertex3f(halfX, halfY, 0.0f);
        Win3DVertex3f(halfX, -halfY, 0.0f);
        Win3DVertex3f(x, -halfY, 0.0f);
        Win3DVertex3f(x, halfY, 0.0f);
        Win3DEnd();
        pipe->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
        DALib::g_Renderer->RenderInstance(Win3DGetCamera(), bar->GetMeshHolder().EngineInstance, 1.0f, 0, nullptr,
                               nullptr);
        Win3DDisable(WIN3D_BLEND);
    }

    // ratio is the used part, 0 to 1.
    float CargoFillX(CWinControl const* bar, float ratio)
    {
        return bar->HalfExtents.x * (2.0f * ratio - 1.0f);
    }

    // Null when the ship is gone.
    CClientGameobj* FindTradeObject(WorldObjectID objectID)
    {
        return ClientObjDB_FindObject(objectID, ClientGameobjKind::SHIP);
    }
} // namespace

// The names, hardpoints and places of the parts of an item card.
struct TradeCardLayout
{
    char const* FrameName;
    char const* FrameHP;
    Vector FrameAt;
    char const* CloseName;
    char const* CloseHP;
    Vector CloseAt;
    char const* ModelName;
    char const* ModelHP;
    Vector ModelAt;
    char const* TitleName;
    char const* TitleHP;
    Vector TitleAt;
    char const* InfoName;
    Vector InfoAt;          // from the frame
};

namespace
{
    TradeCardLayout const PLAYER_CARD = {
        "PICFrame", "hp_player_infocard_center",   {0.002f, -0.007f, 0.0f},
        "PICClose", "hp_player_infocard_close",    {0.0f, 0.0f, 0.0f},
        "PICModel", "hp_player_infocard_model",    {0.0f, 0.0f, 0.0f},
        "PICTitle", "hp_player_infocard_itemname", {0.095f, 0.0125f, 0.0f},
        "PICInfo",                                 {-0.124f, 0.0325f, 0.0f}};
    TradeCardLayout const TARGET_CARD = {
        "TICFrame", "hp_target_infocard_center",   {0.01f, -0.007f, 0.0f},
        "TICClose", "hp_target_infocard_close",    {0.01f, 0.0f, 0.0f},
        "TICModel", "hp_target_infocard_model",    {0.01f, 0.0f, 0.0f},
        "TICTitle", "hp_target_infocard_itemname", {0.105f, 0.0125f, 0.0f},
        "TICInfo",                                 {-0.117f, 0.0325f, 0.0f}};
} // namespace

bool NNTradeIsOpen()
{
    return g_NNTrade != nullptr;
}

// Retail: 0x004bfb60
CNNTrade::CNNTrade()
    : m_TargetList(nullptr)
    , m_CenterList(nullptr)
    , m_PlayerList(nullptr)
    , m_QuantityLine(nullptr)
    , m_TradeClose(nullptr)
    , m_QuantityTitle(nullptr)
    , m_QuantityBar(nullptr)
    , m_QuantityFrame(nullptr)
    , m_QuantityAccept(nullptr)
    , m_QuantityReject(nullptr)
    , m_QuantityText(nullptr)
    , m_QuantityTyped(false)
    , m_Quantity(0)
    , m_Mode(TRADE_PANEL_NONE)
    , m_PlayerName(nullptr)
    , m_TargetName(nullptr)
    , m_TitleFrame(nullptr)
    , m_TitleArrow(nullptr)
    , m_TitleText(nullptr)
    , m_PlayerCargoFull(nullptr)
    , m_PlayerCargoUsed(0.0)
    , m_PlayerNanobotLimit(0)
    , m_PlayerBatteryLimit(0)
    , m_TargetCargoFull(nullptr)
    , m_TargetCargoUsed(0.0)
    , m_TargetHoldSize(0.0)
    , m_TargetNanobots(0)
    , m_TargetNanobotLimit(0)
    , m_TargetBatteries(0)
    , m_TargetBatteryLimit(0)
    , m_NanobotsOffered(0)
    , m_BatteriesOffered(0)
    , m_PlayerAcceptedText(nullptr)
    , m_TargetAcceptedText(nullptr)
    , m_AcceptTradeFrame(nullptr)
    , m_AcceptTradeText(nullptr)
    , m_SelectedLine(nullptr)
    , m_SelectedItem(nullptr)
    , m_TargetObjectID(NO_TARGET_OBJECT_ID)
    , m_HUDTargetWasExpanded(false)
    , m_HUDStatusWasExpanded(false)
    , m_PlayerShip(nullptr)
    , m_TargetShip(nullptr)
{
    g_NNTrade = this;
}

// Retail: 0x004bfd40
CNNTrade::~CNNTrade()
{
    if (m_TargetList != nullptr)
    {
        delete m_TargetList;
        m_TargetList = nullptr;
    }
    if (m_CenterList != nullptr)
    {
        delete m_CenterList;
        m_CenterList = nullptr;
    }
    if (m_PlayerList != nullptr)
    {
        delete m_PlayerList;
        m_PlayerList = nullptr;
    }
    g_NNTrade = nullptr;
}

// Retail: 0x0043d8e0
bool CNNTrade::OnEvent(unsigned)
{
    return true;
}

// Adds the offset of the window. A missing hardpoint gives the identity.
// Retail: 0x004bfe00
bool CNNTrade::GetHardpointTransform(char const* name, Transform* outXform)
{
    if (m_MeshHolder.HasInstance())
    {
        const ArchetypeIndex archetype = DALib::g_Engine->GetInstanceArchetype(m_MeshHolder.EngineInstance);
        DALib::g_Engine->ReleaseHandle(archetype);
        NameKey const key = MakeNameKey(name);
        HardpointInfo hardpoint;
        if (DALib::g_Hardpoint->GetHardpoint(archetype, &key, &hardpoint))
        {
            Transform local;
            local.rotation = hardpoint.Orient;
            local.translation = hardpoint.Position;
            *outXform = local;
            outXform->translation.x = Offset.x + outXform->translation.x;
            outXform->translation.y = Offset.y + outXform->translation.y;
            outXform->translation.z = 0.0f;
            return true;
        }
    }

    TransformSetIdentity(*outXform);
    return false;
}

// Retail: 0x004c04f0
bool CNNTrade::Create(CWin3D* newParent, void* data)
{
    if (!CWin3D::Create(newParent, data))
        return false;

    ReadPlayerShip();

    Offset = {s_NNTradeOffsetX, s_NNTradeOffsetY, 0.0f};
    SetMesh(BACKGROUND_MESH, 0);
    WinControlHalfExtentsFromMesh(&HalfExtents, &m_MeshHolder);

    CreateTitle();
    CreatePlayerTexts();
    m_PlayerCargoFull = CreateCargoBar(this, "PlayerCargoBarFull", "hp_player_cargo_capacity",
                                       "PlayerCargoText", "hp_player_cargo_text");
    m_TargetCargoFull = CreateCargoBar(this, "TargetCargoBarFull", "hp_target_cargo_capacity",
                                       "TargetCargoText", "hp_traget_cargo_text");
    CreateQuantityPanel();

    m_AcceptTradeFrame =
        CreateButtonAt(this, "AcceptTradeFrame", ACCEPT_TRADE_MESH, "hp_center_trade_accept",
                       BUTTON_FLAG_NO_MESH_RENDER | BUTTON_FLAG_NO_Z_ENABLE);
    m_AcceptTradeText = CreateTextAt(this, "AcceptTradeText", "ButtonText",
                                     "hp_center_trade_accept",
                                     2.0f * m_AcceptTradeFrame->HalfExtents.x,
                                     2.0f * m_AcceptTradeFrame->HalfExtents.y, IDS_ACCEPT_TRADE);

    CreateItemCard(m_PlayerCard, PLAYER_CARD);
    CreateItemCard(m_TargetCard, TARGET_CARD);
    m_TradeClose = CreateButtonAt(this, "TradeClose", CLOSE_MESH, "hp_tradecancel");
    CreateLists();

    SetMode(TRADE_PANEL_LISTS_ONLY);
    SetMode(TRADE_PANEL_OFFERS);
    DrawLayer = TRADE_WINDOW_DRAW_LAYER;

    CollapseHUDPanels();
    ChatPlaceMsgWinForTrade(true);
    return true;
}

void CNNTrade::ReadPlayerShip()
{
    CShip* const ship = HUDShipOfObjRw(GetPlayerObjRW());
    if (ship != nullptr)
    {
        Archetype::CShipArchetype const* const shipArch = ship->Shiparch();
        m_PlayerNanobotLimit = shipArch->NanobotLimit;
        m_PlayerBatteryLimit = shipArch->ShieldBatteryLimit;
        if (m_PlayerBatteryLimit == Archetype::CARGO_LIMIT_UNLIMITED)
            m_PlayerBatteryLimit = UNLIMITED_CONSUMABLES;
        if (m_PlayerNanobotLimit == Archetype::CARGO_LIMIT_UNLIMITED)
            m_PlayerNanobotLimit = UNLIMITED_CONSUMABLES;
    }
    m_PlayerShip = ship;
    m_PlayerCargoUsed = GetPlayerEquipDescList().GetCargoSpaceOccupied();
}

void CNNTrade::CreateTitle()
{
    m_TitleFrame = CreateFrameAt(this, "TitleFrame", TITLE_BOX_MESH, "hp_title_frame");
    m_TitleFrame->Hide();
    m_TitleArrow = CreateMeshAt(this, "TitleArrow", TITLE_ARROW_MESH, "hp_title_arrow");
    m_TitleText = CreateTextAt(this, "TitleText", "PageHeader", "hp_title_text", 0.172f, 0.051f,
                               IDS_TRADE);
}

// The names of the two players and whether they have accepted the trade.
void CNNTrade::CreatePlayerTexts()
{
    m_PlayerName = CreateTextAt(this, "PlayerName", "TradePlayerName", "hp_player_name", 0.415f,
                                0.039f, NO_TEXT);
    m_TargetName = CreateTextAt(this, "TargetName", "TradePlayerName", "hp_target_name", 0.415f,
                                0.039f, NO_TEXT);
    m_PlayerName->SetText(GetPlayerCharacterName());
    m_TargetName->SetText(TARGET_NAME_PLACEHOLDER);

    m_PlayerAcceptedText = CreateTextAt(this, "PlayerAcceptedText", "SubHeader",
                                        "hp_player_accepted", 0.415f, 0.029f, NO_TEXT);
    m_TargetAcceptedText = CreateTextAt(this, "TargetAcceptedText", "SubHeader",
                                        "hp_target_accepted", 0.415f, 0.029f, NO_TEXT);
    m_PlayerAcceptedText->SetTextIDs(IDS_TRADE_NOT_ACCEPTED);
    m_PlayerAcceptedText->SetTextColour(TradeColour(0xff, 0, 0, 0xc0));
    m_TargetAcceptedText->SetTextIDs(IDS_TRADE_NOT_ACCEPTED);
    m_TargetAcceptedText->SetTextColour(TradeColour(0xff, 0, 0, 0xc0));
}

// Asks how many units of an item are offered.
void CNNTrade::CreateQuantityPanel()
{
    Transform centre;
    TransformSetIdentity(centre);
    GetHardpointTransform("hp_center_inventory_list", &centre);
    Vector rowAt;
    rowAt.x = centre.translation.x + 0.015f;
    rowAt.y = centre.translation.y - 0.032f;
    rowAt.z = centre.translation.z;
    m_QuantityLine = new CTradeEquipListLine(nullptr);
    m_QuantityLine->Init(this, &rowAt);

    m_QuantityTitle = CreateTextAt(this, "QuantTitTxt", "ItemName", "hp_quantity_title", 0.415f,
                                   0.051f, NO_TEXT);
    m_QuantityFrame =
        CreateFrameAt(this, "QuantFrame", QUANTITY_BOX_MESH, "hp_quantity_number_frame");
    m_QuantityFrame->HalfExtentsFromMesh();
    m_QuantityText = CreateTextAt(this, "QuantText", "ItemName", "hp_quantity_number_frame",
                                  2.0f * m_QuantityFrame->HalfExtents.x,
                                  m_QuantityFrame->HalfExtents.y, NO_TEXT, 0.01f);
    SetQuantity(0);

    m_QuantityAccept = CreateButtonAt(this, "QuantAccept", EXECUTE_MESH, "hp_center_add_accept");
    m_QuantityReject = CreateButtonAt(this, "QuantReject", CLOSE_MESH, "hp_center_add_cancel");

    ScrollControlDesc desc;
    desc.Back = {QUANTITY_BAR_MESH, "hp_center_quantity_bar"};
    desc.Back.NoMeshRender = true;
    desc.Next = {RIGHT_ARROW_MESH, "hp_center_quantity_right"};
    desc.Prev = {LEFT_ARROW_MESH, "hp_center_quantity_left"};
    desc.ThumbMesh = QUANTITY_HANDLE_MESH;
    desc.ThumbHardpoint0 = "hp_center_quantity_thumb_left";
    desc.ThumbHardpoint1 = "hp_center_quantity_thumb_right";
    desc.MaxRange = 100;
    m_QuantityBar = CreateScrollControl(UniqueTradeControlName("QuantScrollBar").c_str(), desc);
    m_QuantityBar->PartHalfExtentsFromMeshes();
}

void CNNTrade::CreateLists()
{
    m_TargetList = new CTradeEquipList(this, "hp_target_inventory_list", "hp_target_scroll_bar",
                                     "hp_target_scroll_up", "hp_target_scroll_down",
                                     "hp_target_thumb_top", "hp_target_thumb_bottom",
                                     TRADE_LIST_ROWS, true, false);
    m_PlayerList = new CTradeEquipList(this, "hp_player_inventory_list", "hp_player_scroll_bar",
                                     "hp_player_scroll_up", "hp_player_scroll_down",
                                     "hp_player_scroll_thumb_top", "hp_player_scroll_thumb_bottom",
                                     TRADE_LIST_ROWS, true, true);
    m_PlayerList->Rebuild();
    m_CenterList = new CTradeEquipList(this, "hp_center_inventory_list", "hp_center_scroll_bar",
                                     "hp_center_scroll_up", "hp_center_scroll_down",
                                     "hp_center_thumb_top", "hp_center_thumb_down",
                                     TRADE_LIST_ROWS, false, true);
}

// Until the window closes.
void CNNTrade::CollapseHUDPanels()
{
    CHUD_Status* const status = GetHUDStatus();
    if (status != nullptr)
    {
        m_HUDStatusWasExpanded = status->GetExpanded();
        if (m_HUDStatusWasExpanded)
            status->ToggleExpanded();
    }
    CHUDTargetBase* const target = g_HUDTargetPanel;
    if (target != nullptr)
    {
        m_HUDTargetWasExpanded = target->GetExpanded();
        if (m_HUDTargetWasExpanded)
            target->ToggleExpanded();
    }
}

// The bars show the holds as they are after the trade.
// Retail: 0x004c0120
void CNNTrade::Draw()
{
    Win3DFlushBeforeOverlayDraw();
    BlinkQuantityCaret(m_QuantityText);
    CWinControl::Draw();

    if (m_PlayerCargoFull != nullptr)
    {
        double const hold = GetPlayerShipHoldSize();
        double ratio;
        if (m_PlayerCargoUsed > EMPTY_HOLD_VOLUME)
        {
            ratio = m_PlayerCargoUsed / hold;
            if (ratio > 1.0)
                ratio = 1.0;
        }
        else
        {
            ratio = 0.0;
        }
        m_PlayerCargoFull->SetUseColours(true);
        DrawCargoFill(m_PlayerCargoFull, CargoFillX(m_PlayerCargoFull, (float)ratio));
    }

    if (m_TargetCargoFull == nullptr)
        return;

    double ratio;
    if (m_TargetCargoUsed > EMPTY_HOLD_VOLUME)
    {
        ratio = m_TargetCargoUsed / m_TargetHoldSize;
        if (ratio > 1.0)
            ratio = 1.0;
    }
    else
    {
        ratio = 0.0;
    }
    m_TargetCargoFull->SetUseColours(true);
    DrawCargoFill(m_TargetCargoFull, CargoFillX(m_TargetCargoFull, (float)ratio));
}

// The quantity changes when a key is released.
// Retail: 0x004c2c70
bool CNNTrade::KeyEvent(unsigned key, unsigned char const* modifiers)
{
    bool handled = false;
    if (m_Mode != TRADE_PANEL_QUANTITY)
        return false;
    unsigned char const mods = *modifiers;
    unsigned char const released = (unsigned char)(mods & WIN3D_KEY_RELEASED);
    if (released == 0 && (mods & WIN3D_KEY_PRESSED) == 0)
        return false;

    int const code = (int)key;
    if (code == VK_BACK)
    {
        if (released != 0)
            m_Quantity = m_Quantity / 10;
        handled = true;
    }
    else if (code >= '0' && code <= '9')
    {
        // The first digit replaces the quantity. Any key before it also counts as typed.
        handled = true;
        if (released != 0)
        {
            if (!m_QuantityTyped)
                m_Quantity = 0;
            int const typed = code + m_Quantity * 10 - '0';
            if (typed >= m_QuantityBar->MinRange && typed <= m_QuantityBar->MaxRange)
                m_Quantity = typed;
        }
    }

    m_QuantityTyped = true;
    if (handled)
    {
        m_QuantityBar->SetScrollValue(m_Quantity);
        SetQuantity(m_Quantity);
    }
    return handled;
}

// Retail: 0x004c1a10
void CNNTrade::SetQuantity(int newQuantity)
{
    if (m_QuantityBar != nullptr)
    {
        if (newQuantity > m_QuantityBar->MaxRange)
            newQuantity = m_QuantityBar->MaxRange;
        else if (newQuantity < m_QuantityBar->MinRange)
            newQuantity = m_QuantityBar->MinRange;
    }

    // Writes the digits from the right into the second half, with a comma after every three.
    wchar_t buffer[2 * QUANTITY_DIGITS_LENGTH];
    swprintf(buffer, QUANTITY_DIGITS_LENGTH, QUANTITY_FORMAT, newQuantity);
    int remaining = (int)wcslen(buffer);
    wchar_t* out = &buffer[QUANTITY_DIGITS_LENGTH + remaining + remaining / DIGITS_PER_GROUP];
    *out = L'\0';
    wchar_t const* in = &buffer[remaining - 1];
    int group = 0;
    while (remaining != 0)
    {
        wchar_t const digit = *in;
        --out;
        --remaining;
        ++group;
        --in;
        *out = digit;
        if (group != DIGITS_PER_GROUP)
            continue;

        if (remaining == 0)
            break;
        --out;
        *out = L',';
        group = 0;
    }

    m_QuantityText->SetText(out);
    m_Quantity = newQuantity;
}

// The card is hidden.
void CNNTrade::CreateItemCard(TradeItemCard& card, TradeCardLayout const& layout)
{
    Vector const zero = {0.0f, 0.0f, 0.0f};

    card.Frame = CreateStaticControl(
        STATIC_FLAG_Z_CLEAR | STATIC_FLAG_NO_MESH_RENDER | STATIC_FLAG_NO_CLEAR_RENDER,
        UniqueTradeControlName(layout.FrameName).c_str(), INFO_FRAME_MESH, &layout.FrameAt,
        layout.FrameHP, &zero, &zero);
    card.Frame->Hide();

    card.Close = CreateButtonControl(BUTTON_FLAG_NO_Z_ENABLE,
                                     UniqueTradeControlName(layout.CloseName).c_str(), CLOSE_MESH,
                                     CLOSE_MESH, nullptr, nullptr, &layout.CloseAt, layout.CloseHP,
                                     &zero, NO_TOOL_TIP, NO_TOOL_TIP, NO_COMMAND);
    card.Close->HalfExtentsFromMesh();
    card.Close->Hide();

    ColorRGBA8 const noColour = {0, 0, 0, 0};
    Vector const modelViewSize = {0.13f, -0.047f, 0.0f};
    Vector const modelYpr = {0.0f, 270.0f, 0.0f};
    Vector const modelRotSpeed = {0.0f, 0.0f, 30.0f};
    card.Model = CreateShipViewControl(UniqueTradeControlName(layout.ModelName).c_str(),
                                       &modelRotSpeed, &layout.ModelAt, &modelYpr, &modelViewSize,
                                       layout.ModelHP, false, false, noColour, noColour);
    card.Model->Hide();

    card.Title = CreateTextControl(UniqueTradeControlName(layout.TitleName).c_str(), "SubHeader",
                                   &layout.TitleAt, layout.TitleHP, 0.255f, 0.01f, NO_TEXT,
                                   FONT_ALIGN_START, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
    card.Title->Hide();

    card.Info = static_cast<CRichTextWin*>(
        WinFactoryCreate(UniqueTradeControlName(layout.InfoName).c_str(), "RichTextWin", card.Frame,
                         nullptr));
    card.Info->SetNormSize(0.23f, 0.205f);
    card.Info->SetAttachOffset(&layout.InfoAt);
    card.Info->HideAndDeactivate();
}

void CNNTrade::HideOfferList()
{
    for (CTradeEquipListLine* const line : m_CenterList->Lines)
        line->Hide();
    m_CenterList->ScrollBar->Hide();
    m_AcceptTradeFrame->Hide();
    m_AcceptTradeText->Hide();
}

void CNNTrade::HideQuantityPanel()
{
    m_QuantityLine->Hide();
    m_QuantityTitle->Hide();
    m_QuantityFrame->Hide();
    m_QuantityAccept->Hide();
    m_QuantityReject->Hide();
    m_QuantityText->Hide();
    m_QuantityBar->Hide();
}

// The player can offer what fits into the other ship, and take back all that is offered.
int CNNTrade::FindQuantityLimit()
{
    EquipDesc unit = *m_SelectedItem;
    unit.SetCount(1);
    bool const fromPlayer = m_SelectedLine->Owner == m_PlayerList;
    double const unitVolume = unit.GetCargoSpaceOccupied();
    double free;
    if (m_TargetHoldSize != 0.0)
        free = m_TargetHoldSize - m_TargetCargoUsed;
    else
        free = UNKNOWN_HOLD_FREE_SPACE;

    // Both ships can be missing, for example after an explosion; nothing can be offered then.
    int most;
    if (unit.ArchID == SHIELD_BATTERY_ARCH_ID)
    {
        most = m_TargetBatteryLimit - m_TargetBatteries - (fromPlayer ? m_BatteriesOffered : 0);
    }
    else if (unit.ArchID == NANOBOT_ARCH_ID)
    {
        most = m_TargetNanobotLimit - m_TargetNanobots - (fromPlayer ? m_NanobotsOffered : 0);
    }
    else
    {
        m_PlayerShip = HUDShipOfObjRw(GetPlayerObjRW());
        if (m_PlayerShip == nullptr)
        {
            most = 0;
        }
        else if (m_PlayerShip->GetAmmoCapacityRemaining(unit.ArchID) > -1)
        {
            int held = 0;
            if (fromPlayer)
            {
                EquipDesc const* const offered = m_CenterList->Items.FindMatchingCargo(unit.ArchID, 1, 1.0f);
                if (offered != nullptr)
                    held = offered->Count;
            }
            m_TargetShip = HUDShipOfObjRw(FindTradeObject(m_TargetObjectID));
            if (m_TargetShip != nullptr)
                most = m_TargetShip->GetAmmoCapacityRemaining(unit.ArchID) - held;
            else
                most = 0;
        }
        else if (unitVolume != 0.0)
        {
            most = (int)(free / unitVolume);
        }
        else
        {
            most = m_SelectedItem->Count;
        }
    }
    if (most < 0)
        most = 0;
    if (!fromPlayer)
        most = m_SelectedItem->Count;
    return most;
}

// unmark loses its selection mark. It is null when the entry is gone.
void CNNTrade::CloseQuantityPanel(EquipDesc* unmark)
{
    CTradeEquipList* const owner = m_SelectedLine->Owner;
    if (unmark != nullptr)
        SetTradeMark(unmark, false);
    m_SelectedLine = nullptr;
    m_SelectedItem = nullptr;
    owner->Refresh();
    SetMode(TRADE_PANEL_OFFERS);
}

// Retail: 0x004c1ae0
void CNNTrade::SetMode(NNTradePanel newMode)
{
    m_Mode = newMode;

    if (newMode == TRADE_PANEL_LISTS_ONLY)
    {
        m_TitleFrame->Hide();
        m_TitleArrow->Hide();
        m_TitleText->Hide();
        HideQuantityPanel();
        HideOfferList();
        return;
    }

    if (newMode == TRADE_PANEL_OFFERS)
    {
        m_TitleFrame->Hide();
        m_TitleArrow->Show();
        m_TitleText->Show();
        HideQuantityPanel();
        for (CTradeEquipListLine* const line : m_CenterList->Lines)
            line->Show();
        m_CenterList->ScrollBar->Show();
        m_CenterList->Refresh();
        m_AcceptTradeFrame->Show();
        m_AcceptTradeText->Show();
        return;
    }

    if (newMode != TRADE_PANEL_QUANTITY)
        return;

    HideOfferList();
    m_TitleFrame->Hide();
    m_TitleArrow->Show();
    m_TitleText->Show();
    m_QuantityLine->SetItem(m_SelectedItem);
    m_QuantityLine->Show();
    m_QuantityTitle->Show();
    m_QuantityFrame->Show();
    m_QuantityAccept->Show();
    m_QuantityReject->Show();
    m_QuantityText->Show();
    m_QuantityBar->Show();
    m_QuantityTyped = false;
    ApplyQuantityLimit();
}

void CNNTrade::ApplyQuantityLimit()
{
    int const most = FindQuantityLimit();

    bool const fromPlayer = m_SelectedLine->Owner == m_PlayerList;
    m_QuantityBar->MinRange = 0;
    m_QuantityBar->MaxRange = (m_SelectedItem->Count < most) ? m_SelectedItem->Count : most;
    if (fromPlayer && m_SelectedItem->Count == 1)
        m_QuantityBar->Hide();

    m_QuantityBar->SetScrollValue(most);
    SetQuantity(most);
    unsigned const title = fromPlayer ? IDS_ADD_TO_OFFER : IDS_ADJUST_OFFER;
    m_QuantityTitle->SetTextIDs(title);

    if (most >= 1)
        return;
    NNVoiceEnqueue(NN_VOICE_INSUFFICIENT_CARGO_SPACE_ID, false);
    CloseQuantityPanel(m_SelectedItem);
}

void CNNTrade::RecheckQuantity()
{
    if (m_Mode != TRADE_PANEL_QUANTITY)
        return;
    if (m_QuantityBar->GetValue() > FindQuantityLimit())
        NNVoiceEnqueue(NN_VOICE_INSUFFICIENT_CARGO_SPACE_ID, false);
    ApplyQuantityLimit();
}

void CNNTrade::UpdateCargoUsed()
{
    CShip const* const ship = HUDShipOfObjRw(FindTradeObject(m_TargetObjectID));
    if (ship != nullptr)
    {
        double const targetOffer = m_TargetList->CargoVolume;
        double const playerOffer = m_CenterList->CargoVolume;
        m_TargetCargoUsed = (m_TargetHoldSize - ship->GetCargoHoldRemaining()) - targetOffer +
                          playerOffer;
    }

    double const playerOffer = m_CenterList->CargoVolume;
    double const targetOffer = m_TargetList->CargoVolume;
    m_PlayerCargoUsed = GetPlayerEquipDescList().GetCargoSpaceOccupied() - playerOffer +
                      targetOffer;
}

// Retail: 0x004c2220
void CNNTrade::AddTargetItem(EquipDesc const* item)
{
    // An item that the client does not know cannot be shown. The trade is cancelled, so that the
    // player does not accept it unseen.
    if (item->ArchID != CREDITS_ARCH_ID && Archetype::GetEquipment(item->ArchID) == nullptr)
    {
        g_Server->TerminateTrade(GetPlayerConnectionID(), TRADE_END_CANCELLED);
        m_TradeClose->Disable();
        return;
    }

    if (m_TargetList != nullptr)
    {
        m_TargetList->AddItem(*item);
        UpdateCargoUsed();
    }

    RecheckQuantity();
}

// Retail: 0x004c2380
void CNNTrade::RemoveTargetItem(EquipDesc const* item)
{
    if (m_TargetList != nullptr)
    {
        EquipDesc const* const before = m_TargetList->Items.FindEquipmentItem(item->ID);
        EquipDesc const* const after = m_TargetList->RemoveItem(item->ID, item->Count);
        EquipDesc const* const kept = (after != nullptr) ? before : nullptr;

        UpdateCargoUsed();

        // The entry of the info card has changed or is gone, so the card closes. An erased entry
        // must not be written.
        EquipDesc const* const selected = m_TargetList->SelectedItem;
        if (kept == selected || before == selected)
        {
            ShowInfoCard(m_TargetList, false);
            if (m_TargetList->SelectedItem != nullptr)
            {
                if (after == before)
                    SetTradeMark(m_TargetList->SelectedItem, false);
                m_TargetList->SelectedItem = nullptr;
            }
            m_TargetList->Refresh();
        }
    }

    RecheckQuantity();
}

// The id is stored even when the ship is missing.
// Retail: 0x004c2510
void CNNTrade::SetTarget(WorldObjectID objectID)
{
    CClientGameobj* const object = FindTradeObject(objectID);
    m_TargetObjectID = objectID;
    if (object == nullptr)
        return;

    CShip* const ship = HUDShipOfObjRw(object);
    m_TargetShip = ship;
    if (ship == nullptr)
        return;
    Archetype::CShipArchetype const* const shipArch = ship->Shiparch();
    m_TargetHoldSize = shipArch->HoldSize;
    m_TargetCargoUsed = m_TargetHoldSize - ship->GetCargoHoldRemaining();
    m_TargetName->SetText(ship->GetPilotName());
    m_TargetNanobotLimit = shipArch->NanobotLimit;
    if (m_TargetNanobotLimit == Archetype::CARGO_LIMIT_UNLIMITED)
        m_TargetNanobotLimit = UNLIMITED_CONSUMABLES;
    m_TargetNanobots = shipArch->NanobotLimit - ship->GetRepairKitCapacityRemaining();
    m_TargetBatteryLimit = shipArch->ShieldBatteryLimit;
    if (m_TargetBatteryLimit == Archetype::CARGO_LIMIT_UNLIMITED)
        m_TargetBatteryLimit = UNLIMITED_CONSUMABLES;
    m_TargetBatteries = shipArch->ShieldBatteryLimit - ship->GetShieldBatteryCapacityRemaining();
}

// Retail: 0x004c2620
void CNNTrade::SetTargetAccepted(bool accepted)
{
    if (accepted)
    {
        m_TargetAcceptedText->SetTextIDs(IDS_TRADE_ACCEPTED);
        m_TargetAcceptedText->SetTextColour(TradeColour(0, 0xff, 0, 0xc0));
    }
    else
    {
        m_TargetAcceptedText->SetTextIDs(IDS_TRADE_NOT_ACCEPTED);
        m_TargetAcceptedText->SetTextColour(TradeColour(0xff, 0, 0, 0xc0));
    }
}

// Retail: 0x004c2690
void CNNTrade::SetPlayerAccepted(bool accepted)
{
    if (accepted)
    {
        m_PlayerAcceptedText->SetTextIDs(IDS_TRADE_ACCEPTED);
        m_PlayerAcceptedText->SetTextColour(TradeColour(0, 0xff, 0, 0xc0));
    }
    else
    {
        m_PlayerAcceptedText->SetTextIDs(IDS_TRADE_NOT_ACCEPTED);
        m_PlayerAcceptedText->SetTextColour(TradeColour(0xff, 0, 0, 0xc0));
    }
}

// Retail: 0x004c2700
void CNNTrade::SetTargetMoney(int money)
{
    m_TargetList->SetMoney(money);
}

// Retail: 0x004c2800
void CNNTrade::ShowInfoCard(CTradeEquipList* list, bool show)
{
    CacheString mesh;
    CacheString material;
    mesh.Clear();
    material.Clear();
    int idsName = show ? 1 : 0;
    int idsInfo = 0;
    if (show)
        GetTradeItemVisuals(list->SelectedItem, &mesh, &material, &idsName, &idsInfo, true);

    list->SelectMode = show;
    list->Refresh();

    TradeItemCard const& card = list == m_PlayerList ? m_PlayerCard : m_TargetCard;
    card.Frame->SetVisible(show);
    card.Close->SetVisible(show);
    card.Model->SetVisible(show);
    card.Title->SetVisible(show);
    if (show)
    {
        card.Model->LoadMesh(mesh.Value, material.Value, false, false);
        card.Title->SetTextIDs(idsName);
        RenderDisplayList text;
        text.Append(CStyleNode(TEXT_STYLE_CHAT_SYSTEM));
        LoadIDsIntoRdl((unsigned)idsInfo, text);
        card.Info->ClearContent();
        card.Info->AppendContent(text);
        card.Info->ShowAndActivate();
    }
    else
    {
        card.Info->HideAndDeactivate();
    }
    card.Info->ShowScrollBarV(show);

    if (m_SelectedLine != nullptr && m_SelectedLine->Owner == list)
        SetTradeMark(m_SelectedItem, show);
}

// The value of the bar is what stays in the offer, or what is added to it. Returns the selected
// entry, null when it is gone.
EquipDesc* CNNTrade::MoveCredits()
{
    EquipDesc* const item = m_SelectedItem;
    GameClientID const session = GetPlayerConnectionID();
    int const value = m_QuantityBar->GetValue();

    if (m_SelectedLine->Owner == m_CenterList)
    {
        if (value >= item->Count)
            return item;
        int const back = item->Count - value;
        int const left = m_CenterList->SetMoney(m_CenterList->CreditsTemplate.Count - back);
        m_PlayerList->SetMoney(m_PlayerList->CreditsTemplate.Count + back);
        g_Server->SetTradeMoney(session, (unsigned long)m_CenterList->CreditsTemplate.Count);
        return left == 0 ? nullptr : item;
    }

    if (value == 0)
        return item;
    g_Server->SetTradeMoney(session, (unsigned long)(m_CenterList->CreditsTemplate.Count + value));
    m_CenterList->SetMoney(m_CenterList->CreditsTemplate.Count + value);
    int const left = m_PlayerList->SetMoney(m_PlayerList->CreditsTemplate.Count - value);
    return left == 0 ? nullptr : item;
}

// The value of the bar stays in the offer, the rest goes back. Returns the entry that is left in
// the offer, null when there is none.
EquipDesc* CNNTrade::TakeBackItem()
{
    EquipDesc* const item = m_SelectedItem;
    GameClientID const session = GetPlayerConnectionID();
    int const value = m_QuantityBar->GetValue();
    if (value >= item->Count)
        return item;

    EquipDesc moved = *item;
    int const back = moved.Count - value;
    if (moved.ArchID == SHIELD_BATTERY_ARCH_ID)
        m_BatteriesOffered = value;
    else if (moved.ArchID == NANOBOT_ARCH_ID)
        m_NanobotsOffered = value;

    moved.SetCount(back);
    g_Server->DelTradeEquip(session, moved);

    EquipDesc* const after = m_CenterList->RemoveItem(moved.ID, moved.Count);
    m_PlayerList->AddItem(moved);
    UpdateCargoUsed();
    return after;
}

// Returns the entry that is left in the player's list, null when there is none.
EquipDesc* CNNTrade::OfferItem()
{
    EquipDesc* const item = m_SelectedItem;
    GameClientID const session = GetPlayerConnectionID();
    int const value = m_QuantityBar->GetValue();
    if (value == 0)
        return item;

    EquipDesc moved = *item;
    moved.SetCount(value);
    g_Server->AddTradeEquip(session, moved);
    if (moved.ArchID == SHIELD_BATTERY_ARCH_ID)
        m_BatteriesOffered += value;
    else if (moved.ArchID == NANOBOT_ARCH_ID)
        m_NanobotsOffered += value;

    m_CenterList->AddItem(moved);
    EquipDesc* const after = m_PlayerList->RemoveItem(moved.ID, moved.Count);
    UpdateCargoUsed();
    return after;
}

void CNNTrade::AcceptQuantity()
{
    EquipDesc* unmark;
    if (m_SelectedItem->ArchID == CREDITS_ARCH_ID)
        unmark = MoveCredits();
    else if (m_SelectedLine->Owner == m_CenterList)
        unmark = TakeBackItem();
    else
        unmark = OfferItem();
    CloseQuantityPanel(unmark);
}

void CNNTrade::ClickRow(CTradeEquipListLine* line, CWinControl const* control)
{
    CTradeEquipList* const list = line->Owner;
    if (control != line->InfoCard)
    {
        if (list == nullptr)
            return;
        if (!list->SelectMode)
        {
            if (list == m_TargetList)
                return;

            if (line->Item == m_SelectedItem)
                return;
            if (m_SelectedItem != nullptr)
                SetTradeMark(m_SelectedItem, false);
            m_SelectedLine = line;
            m_SelectedItem = line->Item;
            SetTradeMark(m_SelectedItem, true);
            list->Refresh();
            SetMode(TRADE_PANEL_QUANTITY);
            return;
        }
    }

    // The item is shown on the info card.
    if (list->SelectedItem != nullptr)
    {
        SetTradeMark(list->SelectedItem, false);
        list->SelectedItem = nullptr;
    }
    EquipDesc* const item = line->Item;
    if (item != nullptr)
    {
        list->SelectedItem = item;
        SetTradeMark(item, true);
    }
    ShowInfoCard(list, true);
    list->Refresh();
}

// Retail: 0x004c2d50
intptr_t CNNTrade::OnControlNotify(WinControlNotify event, CWinControl* sender, uintptr_t value)
{
    switch (event)
    {
    case WIN_NOTIFY_HIGHLIGHT:
    case WIN_NOTIFY_UNHIGHLIGHT:
        HighlightRowOf(sender, event == WIN_NOTIFY_HIGHLIGHT);
        break;
    case WIN_NOTIFY_SCROLL_VALUE:
        OnScroll(sender, (int)value);
        break;
    case WIN_NOTIFY_CLICK:
        OnClick(sender);
        break;
    default:
        break;
    }
    return 0;
}

bool CNNTrade::ProcessMessage(unsigned msg, unsigned value, unsigned extra)
{
    if (msg != WIN_MSG_HIDE)
        return CWinControl::ProcessMessage(msg, value, extra);

    if (m_HUDStatusWasExpanded)
    {
        CHUD_Status* const status = GetHUDStatus();
        if (status != nullptr && !status->GetExpanded())
            status->ToggleExpanded();
    }
    if (m_HUDTargetWasExpanded)
    {
        CHUDTargetBase* const target = g_HUDTargetPanel;
        if (target != nullptr && !target->GetExpanded())
            target->ToggleExpanded();
    }
    ChatPlaceMsgWinForTrade(false);
    CWin3D::Reparent(this, nullptr);
    CWin3D::DeleteTree(this);
    return true;
}

void CNNTrade::HighlightRowOf(CWinControl* sender, bool highlighted)
{
    // The owner data of a button is its row.
    CTradeEquipListLine* const line = static_cast<CTradeEquipListLine*>(sender->GetOwnerData());
    if (line == nullptr || sender == line->InfoCard)
        return;
    bool const pressed = static_cast<CNNButtonControl*>(sender)->Pressed;
    line->IconFrame->Pressed = pressed;
    line->InfoFrame->Pressed = pressed;
    line->IconFrame->Hovered = highlighted;
    line->InfoFrame->Hovered = highlighted;
    line->UpdateDrawLayer();
}

void CNNTrade::OnScroll(CWinControl const* sender, int value)
{
    if (sender == m_QuantityBar)
    {
        if (m_Quantity != value)
            SetQuantity(value);
        return;
    }
    // The owner data of the other scroll bars is their list.
    CTradeEquipList* const list = static_cast<CTradeEquipList*>(sender->GetOwnerData());
    if (list != nullptr && list->TopIndex != value)
    {
        list->TopIndex = value;
        list->Refresh();
    }
}

void CNNTrade::OnClick(CWinControl const* sender)
{
    if (sender == m_TradeClose)
    {
        // The server answers with the end of the trade, which sends WIN_MSG_HIDE.
        g_Server->TerminateTrade(GetPlayerConnectionID(), TRADE_END_CANCELLED);
        m_TradeClose->Disable();
    }
    else if (sender == m_PlayerCard.Close)
    {
        CloseItemCard(m_PlayerList);
    }
    else if (sender == m_TargetCard.Close)
    {
        CloseItemCard(m_TargetList);
    }
    else if (sender == m_QuantityAccept)
    {
        AcceptQuantity();
    }
    else if (sender == m_QuantityReject)
    {
        CloseQuantityPanel(m_SelectedItem);
    }
    else if (sender == m_AcceptTradeFrame)
    {
        SetPlayerAccepted(true);
        g_Server->AcceptTrade(GetPlayerConnectionID(), true);
    }
    else
    {
        CTradeEquipListLine* const line = static_cast<CTradeEquipListLine*>(sender->GetOwnerData());
        if (line != nullptr && line->IsInUse())
            ClickRow(line, sender);
    }
}

void CNNTrade::CloseItemCard(CTradeEquipList* list)
{
    ShowInfoCard(list, false);
    if (list->SelectedItem != nullptr)
    {
        SetTradeMark(list->SelectedItem, false);
        list->SelectedItem = nullptr;
    }
    list->Refresh();
}
