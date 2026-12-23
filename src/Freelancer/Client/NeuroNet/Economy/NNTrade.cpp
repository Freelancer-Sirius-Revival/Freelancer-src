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

CWinfactory<CNNTrade> g_NNTradeFactory("NN_Trade");

namespace
{
    constexpr unsigned NO_TARGET_OBJECT_ID = 0xffffffff;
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
    unsigned const INSUFFICIENT_CARGO_SPACE_VOICE_ID = CreateID("insufficient_cargo_space");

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

    void RefreshTradeListRange(CTradeEquipList* list)
    {
        int range = (int)list->Items.Count() - list->VisibleRows;
        if (range < 0)
            range = 0;
        list->ScrollBar->SetScrollRange(0, range);
        list->Refresh();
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
    void DrawCargoFill(CWinControl* bar, float x)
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

    // The frames of a row are highlighted together. The row moves to the draw layer of its state.
    void HighlightRow(CTradeEquipListLine* line, CNNButtonControl* button, bool hovered)
    {
        unsigned char const litWhilePressed =
            (unsigned char)(button->GetButtonBits() & BUTTON_LIT_WHILE_PRESSED);
        unsigned char flags = line->IconFrame->GetButtonBits();
        line->IconFrame->SetButtonBits(
            (unsigned char)(((flags ^ litWhilePressed) & BUTTON_LIT_WHILE_PRESSED) ^ flags));
        flags = line->InfoFrame->GetButtonBits();
        line->InfoFrame->SetButtonBits(
            (unsigned char)(((flags ^ litWhilePressed) & BUTTON_LIT_WHILE_PRESSED) ^ flags));
        unsigned layer;
        if (hovered)
        {
            line->IconFrame->SetButtonBits((unsigned char)(line->IconFrame->GetButtonBits() | BUTTON_HOVERED));
            line->InfoFrame->SetButtonBits((unsigned char)(line->InfoFrame->GetButtonBits() | BUTTON_HOVERED));
            layer = TRADE_HOVERED_ROW_DRAW_LAYER;
        }
        else
        {
            line->IconFrame->SetButtonBits((unsigned char)(line->IconFrame->GetButtonBits() & ~BUTTON_HOVERED));
            line->InfoFrame->SetButtonBits((unsigned char)(line->InfoFrame->GetButtonBits() & ~BUTTON_HOVERED));
            layer = TRADE_ROW_DRAW_LAYER;
        }
        if ((line->IconFrame->GetButtonBits() & BUTTON_SELECTED) != 0)
            layer = TRADE_SELECTED_ROW_DRAW_LAYER;
        line->IconFrame->DrawLayer = layer;
        line->IconMesh->DrawLayer = layer;
        line->InfoFrame->DrawLayer = layer;
        line->HealthBar->DrawLayer = layer;
        line->ItemCount->DrawLayer = layer;
        if (line->InfoCard != nullptr)
            line->InfoCard->DrawLayer = layer;
    }

    // Null when the ship is gone.
    CClientGameobj* FindTradeObject(unsigned objectID)
    {
        return ClientObjDB_FindObject(objectID, ClientGameobjKind::SHIP);
    }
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
    , m_PlayerCardFrame(nullptr)
    , m_PlayerCardClose(nullptr)
    , m_PlayerCardModel(nullptr)
    , m_PlayerCardTitle(nullptr)
    , m_PlayerCardInfo(nullptr)
    , m_TargetCardFrame(nullptr)
    , m_TargetCardClose(nullptr)
    , m_TargetCardModel(nullptr)
    , m_TargetCardTitle(nullptr)
    , m_TargetCardInfo(nullptr)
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
        NameKey key;
        key.Name = name;
        key.CRC = DACOM_CRC::GetCRC32(name);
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

// Hides the expanded HUD panels until the window closes.
// Retail: 0x004c04f0
bool CNNTrade::Create(CWin3D* newParent, void* data)
{
    if (!CWin3D::Create(newParent, data))
        return false;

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

    Offset = {s_NNTradeOffsetX, s_NNTradeOffsetY, 0.0f};
    Vector const zero = {0.0f, 0.0f, 0.0f};
    SetMesh(BACKGROUND_MESH, 0);
    WinControlHalfExtentsFromMesh(&HalfExtents, &m_MeshHolder);

    FormatTradeWidgetName("TitleFrame");
    m_TitleFrame = CreateStaticControl(
        STATIC_FLAG_NO_Z_ENABLE | STATIC_FLAG_Z_CLEAR | STATIC_FLAG_NO_MESH_RENDER |
        STATIC_FLAG_NO_CLEAR_RENDER,
        g_TradeWidgetName, TITLE_BOX_MESH, &zero, "hp_title_frame", &zero, &zero);
    m_TitleFrame->Hide();

    FormatTradeWidgetName("TitleArrow");
    m_TitleArrow = CreateStaticControl(
        STATIC_FLAG_NO_Z_ENABLE | STATIC_FLAG_Z_CLEAR | STATIC_FLAG_NO_WIRE_RENDER |
        STATIC_FLAG_NO_CLEAR_RENDER,
        g_TradeWidgetName, TITLE_ARROW_MESH, &zero, "hp_title_arrow", &zero, &zero);

    FormatTradeWidgetName("TitleText");
    m_TitleText = CreateTextControl(g_TradeWidgetName, "PageHeader", &zero, "hp_title_text", 0.172f,
                                    0.051f, 2.0f, IDS_TRADE, FONT_ALIGN_CENTER, NO_TOOL_TIP,
                                    TEXT_ANCHOR_CENTER);

    FormatTradeWidgetName("PlayerName");
    m_PlayerName = CreateTextControl(g_TradeWidgetName, "TradePlayerName", &zero, "hp_player_name",
                                     0.415f, 0.039f, 2.0f, NO_TEXT, FONT_ALIGN_CENTER, NO_TOOL_TIP,
                                     TEXT_ANCHOR_CENTER);
    FormatTradeWidgetName("TargetName");
    m_TargetName = CreateTextControl(g_TradeWidgetName, "TradePlayerName", &zero, "hp_target_name",
                                     0.415f, 0.039f, 2.0f, NO_TEXT, FONT_ALIGN_CENTER, NO_TOOL_TIP,
                                     TEXT_ANCHOR_CENTER);
    m_PlayerName->SetText(GetPlayerCharacterName());
    m_TargetName->SetText(TARGET_NAME_PLACEHOLDER);

    FormatTradeWidgetName("PlayerAcceptedText");
    m_PlayerAcceptedText = CreateTextControl(g_TradeWidgetName, "SubHeader", &zero,
                                             "hp_player_accepted", 0.415f, 0.029f, 1.5f, NO_TEXT,
                                             FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
    FormatTradeWidgetName("TargetAcceptedText");
    m_TargetAcceptedText = CreateTextControl(g_TradeWidgetName, "SubHeader", &zero,
                                             "hp_target_accepted", 0.415f, 0.029f, 1.5f, NO_TEXT,
                                             FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
    m_PlayerAcceptedText->SetTextIDs(IDS_TRADE_NOT_ACCEPTED);
    m_PlayerAcceptedText->SetTextColour(TradeColour(0xff, 0, 0, 0xc0));
    m_TargetAcceptedText->SetTextIDs(IDS_TRADE_NOT_ACCEPTED);
    m_TargetAcceptedText->SetTextColour(TradeColour(0xff, 0, 0, 0xc0));

    FormatTradeWidgetName("PlayerCargoBarFull");
    m_PlayerCargoFull = CreateStaticControl(
        STATIC_FLAG_NO_Z_ENABLE | STATIC_FLAG_Z_CLEAR | STATIC_FLAG_NO_WIRE_RENDER |
        STATIC_FLAG_NO_CLEAR_RENDER,
        g_TradeWidgetName, CARGO_FULL_MESH, &zero, "hp_player_cargo_capacity", &zero, &zero);
    m_PlayerCargoFull->HalfExtentsFromMesh();
    SetCargoBarColours(m_PlayerCargoFull);

    FormatTradeWidgetName("PlayerCargoText");
    CreateTextControl(
        g_TradeWidgetName, "SubHeader", &zero, "hp_player_cargo_text",
        m_PlayerCargoFull->HalfExtents.x + m_PlayerCargoFull->HalfExtents.x, 0.051f, 1.25f,
        IDS_TRADE_CARGO, FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);

    FormatTradeWidgetName("PlayerCargoBarFull");
    CreateStaticControl(
        STATIC_FLAG_NO_Z_ENABLE | STATIC_FLAG_Z_CLEAR | STATIC_FLAG_NO_WIRE_RENDER |
        STATIC_FLAG_NO_CLEAR_RENDER,
        g_TradeWidgetName, CARGO_EMPTY_MESH, &zero, "hp_player_cargo_capacity", &zero, &zero);
    m_PlayerCargoFull->Hide();

    FormatTradeWidgetName("TargetCargoBarFull");
    m_TargetCargoFull = CreateStaticControl(
        STATIC_FLAG_NO_Z_ENABLE | STATIC_FLAG_Z_CLEAR | STATIC_FLAG_NO_WIRE_RENDER |
        STATIC_FLAG_NO_CLEAR_RENDER,
        g_TradeWidgetName, CARGO_FULL_MESH, &zero, "hp_target_cargo_capacity", &zero, &zero);
    m_TargetCargoFull->HalfExtentsFromMesh();
    SetCargoBarColours(m_TargetCargoFull);
    m_TargetCargoFull->Hide();

    FormatTradeWidgetName("TargetCargoText");
    CreateTextControl(
        g_TradeWidgetName, "SubHeader", &zero, "hp_traget_cargo_text",
        m_TargetCargoFull->HalfExtents.x + m_TargetCargoFull->HalfExtents.x, 0.051f, 1.25f,
        IDS_TRADE_CARGO, FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);

    FormatTradeWidgetName("TargetCargoBarFull");
    CreateStaticControl(
        STATIC_FLAG_NO_Z_ENABLE | STATIC_FLAG_Z_CLEAR | STATIC_FLAG_NO_WIRE_RENDER |
        STATIC_FLAG_NO_CLEAR_RENDER,
        g_TradeWidgetName, CARGO_EMPTY_MESH, &zero, "hp_target_cargo_capacity", &zero, &zero);

    Transform centre;
    TransformSetIdentity(centre);
    GetHardpointTransform("hp_center_inventory_list", &centre);
    Vector rowAt;
    rowAt.x = centre.translation.x + 0.015f;
    rowAt.y = centre.translation.y - 0.032f;
    rowAt.z = centre.translation.z;
    m_QuantityLine = new CTradeEquipListLine(nullptr);
    m_QuantityLine->Init(this, &rowAt);

    FormatTradeWidgetName("QuantTitTxt");
    m_QuantityTitle = CreateTextControl(g_TradeWidgetName, "ItemName", &zero, "hp_quantity_title",
                                        0.415f, 0.051f, 1.5f, NO_TEXT, FONT_ALIGN_CENTER,
                                        NO_TOOL_TIP, TEXT_ANCHOR_CENTER);

    FormatTradeWidgetName("QuantFrame");
    m_QuantityFrame = CreateStaticControl(
        STATIC_FLAG_NO_Z_ENABLE | STATIC_FLAG_Z_CLEAR | STATIC_FLAG_NO_MESH_RENDER |
        STATIC_FLAG_NO_CLEAR_RENDER,
        g_TradeWidgetName, QUANTITY_BOX_MESH, &zero, "hp_quantity_number_frame", &zero, &zero);
    m_QuantityFrame->HalfExtentsFromMesh();

    Vector const numberAt = {zero.x, zero.y + 0.01f, zero.z};
    FormatTradeWidgetName("QuantText");
    m_QuantityText = CreateTextControl(
        g_TradeWidgetName, "ItemName", &numberAt, "hp_quantity_number_frame",
        m_QuantityFrame->HalfExtents.x + m_QuantityFrame->HalfExtents.x,
        m_QuantityFrame->HalfExtents.y, 1.5f, NO_TEXT, FONT_ALIGN_CENTER, NO_TOOL_TIP,
        TEXT_ANCHOR_CENTER);
    SetQuantity(0);

    FormatTradeWidgetName("QuantAccept");
    m_QuantityAccept = CreateButtonControl(
        BUTTON_FLAG_NO_Z_ENABLE, g_TradeWidgetName, EXECUTE_MESH, EXECUTE_MESH, nullptr, nullptr,
        &zero, "hp_center_add_accept", &zero, NO_TOOL_TIP, NO_TOOL_TIP, NO_COMMAND);
    m_QuantityAccept->HalfExtentsFromMesh();
    FormatTradeWidgetName("QuantReject");
    m_QuantityReject = CreateButtonControl(
        BUTTON_FLAG_NO_Z_ENABLE, g_TradeWidgetName, CLOSE_MESH, CLOSE_MESH, nullptr, nullptr, &zero,
        "hp_center_add_cancel", &zero, NO_TOOL_TIP, NO_TOOL_TIP, NO_COMMAND);
    m_QuantityReject->HalfExtentsFromMesh();

    FormatTradeWidgetName("QuantScrollBar");
    m_QuantityBar = CreateScrollControl(
        g_TradeWidgetName, QUANTITY_BAR_MESH, &zero, "hp_center_quantity_bar", &zero, true,
        RIGHT_ARROW_MESH, &zero, "hp_center_quantity_right", &zero, false, LEFT_ARROW_MESH, &zero,
        "hp_center_quantity_left", &zero, false, QUANTITY_HANDLE_MESH, &zero, &zero,
        "hp_center_quantity_thumb_left", "hp_center_quantity_thumb_right", &zero, false, 0, 100, 1,
        false, false);
    m_QuantityBar->PartHalfExtentsFromMeshes();

    FormatTradeWidgetName("AcceptTradeFrame");
    m_AcceptTradeFrame = CreateButtonControl(
        BUTTON_FLAG_NO_MESH_RENDER | BUTTON_FLAG_NO_Z_ENABLE, g_TradeWidgetName, ACCEPT_TRADE_MESH,
        ACCEPT_TRADE_MESH, nullptr, nullptr, &zero, "hp_center_trade_accept", &zero, NO_TOOL_TIP,
        NO_TOOL_TIP, NO_COMMAND);
    m_AcceptTradeFrame->HalfExtentsFromMesh();
    FormatTradeWidgetName("AcceptTradeText");
    m_AcceptTradeText = CreateTextControl(
        g_TradeWidgetName, "ButtonText", &zero, "hp_center_trade_accept",
        m_AcceptTradeFrame->HalfExtents.x + m_AcceptTradeFrame->HalfExtents.x,
        m_AcceptTradeFrame->HalfExtents.y + m_AcceptTradeFrame->HalfExtents.y, 2.0f,
        IDS_ACCEPT_TRADE, FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);

    Vector const cardFrameAt = {0.002f, -0.007f, 0.0f};
    FormatTradeWidgetName("PICFrame");
    m_PlayerCardFrame = CreateStaticControl(
        STATIC_FLAG_Z_CLEAR | STATIC_FLAG_NO_MESH_RENDER | STATIC_FLAG_NO_CLEAR_RENDER,
        g_TradeWidgetName, INFO_FRAME_MESH, &cardFrameAt, "hp_player_infocard_center", &zero,
        &zero);
    m_PlayerCardFrame->Hide();

    FormatTradeWidgetName("PICClose");
    m_PlayerCardClose = CreateButtonControl(
        BUTTON_FLAG_NO_Z_ENABLE, g_TradeWidgetName, CLOSE_MESH, CLOSE_MESH, nullptr, nullptr, &zero,
        "hp_player_infocard_close", &zero, NO_TOOL_TIP, NO_TOOL_TIP, NO_COMMAND);
    m_PlayerCardClose->HalfExtentsFromMesh();
    m_PlayerCardClose->Hide();

    ColorRGBA8 const noColour = {0, 0, 0, 0};
    Vector const modelViewSize = {0.13f, -0.047f, 0.0f};
    Vector const modelYpr = {0.0f, 270.0f, 0.0f};
    Vector const modelRotSpeed = {0.0f, 0.0f, 30.0f};
    FormatTradeWidgetName("PICModel");
    m_PlayerCardModel = CreateShipViewControl(
        g_TradeWidgetName, &modelRotSpeed, &zero, &modelYpr, &modelViewSize, "hp_player_infocard_model",
        false, false, noColour, noColour);
    m_PlayerCardModel->Hide();

    Vector const playerTitleAt = {0.095f, 0.0125f, 0.0f};
    FormatTradeWidgetName("PICTitle");
    m_PlayerCardTitle = CreateTextControl(
        g_TradeWidgetName, "SubHeader", &playerTitleAt, "hp_player_infocard_itemname", 0.255f,
        0.01f, 1.5f, NO_TEXT, FONT_ALIGN_START, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
    m_PlayerCardTitle->Hide();

    FormatTradeWidgetName("PICInfo");
    m_PlayerCardInfo = static_cast<CRichTextWin*>(
        WinFactoryCreate(g_TradeWidgetName, "RichTextWin", m_PlayerCardFrame, nullptr));
    m_PlayerCardInfo->SetNormSize(0.23f, 0.205f);
    Vector const playerInfoAt = {-0.124f, 0.0325f, 0.0f};
    m_PlayerCardInfo->SetAttachOffset(&playerInfoAt);
    m_PlayerCardInfo->HideAndDeactivate();

    Vector const targetFrameAt = {0.01f, -0.007f, 0.0f};
    FormatTradeWidgetName("TICFrame");
    m_TargetCardFrame = CreateStaticControl(
        STATIC_FLAG_Z_CLEAR | STATIC_FLAG_NO_MESH_RENDER | STATIC_FLAG_NO_CLEAR_RENDER,
        g_TradeWidgetName, INFO_FRAME_MESH, &targetFrameAt, "hp_target_infocard_center", &zero,
        &zero);
    m_TargetCardFrame->Hide();

    Vector const targetCloseAt = {0.01f, 0.0f, 0.0f};
    FormatTradeWidgetName("TICClose");
    m_TargetCardClose = CreateButtonControl(
        BUTTON_FLAG_NO_Z_ENABLE, g_TradeWidgetName, CLOSE_MESH, CLOSE_MESH, nullptr, nullptr,
        &targetCloseAt, "hp_target_infocard_close", &zero, NO_TOOL_TIP, NO_TOOL_TIP, NO_COMMAND);
    m_TargetCardClose->HalfExtentsFromMesh();
    m_TargetCardClose->Hide();

    Vector const targetModelAt = {0.01f, 0.0f, 0.0f};
    FormatTradeWidgetName("TICModel");
    m_TargetCardModel = CreateShipViewControl(
        g_TradeWidgetName, &modelRotSpeed, &targetModelAt, &modelYpr, &modelViewSize,
        "hp_target_infocard_model", false, false, noColour, noColour);
    m_TargetCardModel->Hide();

    Vector const targetTitleAt = {0.105f, 0.0125f, 0.0f};
    FormatTradeWidgetName("TICTitle");
    m_TargetCardTitle = CreateTextControl(
        g_TradeWidgetName, "SubHeader", &targetTitleAt, "hp_target_infocard_itemname", 0.255f,
        0.01f, 1.5f, NO_TEXT, FONT_ALIGN_START, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
    m_TargetCardTitle->Hide();

    FormatTradeWidgetName("TICInfo");
    m_TargetCardInfo = static_cast<CRichTextWin*>(
        WinFactoryCreate(g_TradeWidgetName, "RichTextWin", m_TargetCardFrame, nullptr));
    m_TargetCardInfo->SetNormSize(0.23f, 0.205f);
    Vector const targetInfoAt = {-0.117f, 0.0325f, 0.0f};
    m_TargetCardInfo->SetAttachOffset(&targetInfoAt);
    m_TargetCardInfo->HideAndDeactivate();

    FormatTradeWidgetName("TradeClose");
    m_TradeClose = CreateButtonControl(BUTTON_FLAG_NO_Z_ENABLE, g_TradeWidgetName, CLOSE_MESH,
                                       CLOSE_MESH, nullptr, nullptr, &zero, "hp_tradecancel", &zero,
                                       NO_TOOL_TIP, NO_TOOL_TIP, NO_COMMAND);
    m_TradeClose->HalfExtentsFromMesh();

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

    SetMode(TRADE_PANEL_LISTS_ONLY);
    SetMode(TRADE_PANEL_OFFERS);
    DrawLayer = TRADE_WINDOW_DRAW_LAYER;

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

    ChatPlaceMsgWinForTrade(true);
    return true;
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
bool CNNTrade::KeyEvent(unsigned key, unsigned char* modifiers)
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
    if (unit.ArchID == g_ShieldBatteryArchID)
    {
        most = m_TargetBatteryLimit - m_TargetBatteries - (fromPlayer ? m_BatteriesOffered : 0);
    }
    else if (unit.ArchID == g_NanobotArchID)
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
    NNTradePanel previous = m_Mode;
    if (newMode == TRADE_PANEL_QUANTITY_RECHECK)
    {
        previous = TRADE_PANEL_QUANTITY_RECHECK;
        newMode = TRADE_PANEL_QUANTITY;
    }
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

    int const most = FindQuantityLimit();

    bool const fromPlayer = m_SelectedLine->Owner == m_PlayerList;
    m_QuantityBar->MinRange = 0;
    m_QuantityBar->MaxRange = (m_SelectedItem->Count < most) ? m_SelectedItem->Count : most;
    if (fromPlayer && m_SelectedItem->Count == 1)
        m_QuantityBar->Hide();

    if (previous == TRADE_PANEL_QUANTITY_RECHECK)
    {
        if (m_QuantityBar->GetValue() > most)
            NNVoiceEnqueue(INSUFFICIENT_CARGO_SPACE_VOICE_ID, false);
    }
    else
    {
        m_QuantityTyped = false;
    }

    m_QuantityBar->SetScrollValue(most);
    SetQuantity(most);
    unsigned const title = fromPlayer ? IDS_ADD_TO_OFFER : IDS_ADJUST_OFFER;
    m_QuantityTitle->SetTextIDs(title);

    if (most >= 1)
        return;
    NNVoiceEnqueue(INSUFFICIENT_CARGO_SPACE_VOICE_ID, false);
    CloseQuantityPanel(m_SelectedItem);
}

void CNNTrade::UpdateCargoUsed()
{
    CShip* const ship = HUDShipOfObjRw(FindTradeObject(m_TargetObjectID));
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
    if (item->ArchID != 0 && Archetype::GetEquipment(item->ArchID) == nullptr)
    {
        g_Server->TerminateTrade(GetPlayerConnectionID(), TRADE_END_CANCELLED);
        m_TradeClose->Disable();
        return;
    }

    if (m_TargetList != nullptr)
    {
        EquipDesc copy = *item;
        SetTradeMark(&copy, false);
        m_TargetList->Items.AddEquipmentItem(copy, ArchIsCombinable(copy.ArchID));
        m_TargetList->CargoVolume = m_TargetList->Items.GetCargoSpaceOccupied();
        RefreshTradeListRange(m_TargetList);

        UpdateCargoUsed();
    }

    if (m_Mode == TRADE_PANEL_QUANTITY)
        SetMode(TRADE_PANEL_QUANTITY_RECHECK);
}

// Retail: 0x004c2380
void CNNTrade::RemoveTargetItem(EquipDesc const* item)
{
    if (m_TargetList != nullptr)
    {
        EquipDescList& items = m_TargetList->Items;
        EquipDesc* const before = items.FindEquipmentItem(item->ID);
        items.RemoveEquipmentItem(item->ID, item->Count);
        m_TargetList->CargoVolume = items.GetCargoSpaceOccupied();
        EquipDesc* const after = items.FindEquipmentItem(item->ID);
        RefreshTradeListRange(m_TargetList);
        EquipDesc* const kept = (after != nullptr) ? before : nullptr;

        UpdateCargoUsed();

        // The entry of the info card has changed or is gone, so the card closes. An erased entry
        // must not be written.
        EquipDesc* const selected = m_TargetList->SelectedItem;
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

    if (m_Mode == TRADE_PANEL_QUANTITY)
        SetMode(TRADE_PANEL_QUANTITY_RECHECK);
}

// The id is stored even when the ship is missing.
// Retail: 0x004c2510
void CNNTrade::SetTarget(unsigned objectID)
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

    if (list == m_PlayerList)
    {
        list->SelectMode = show;
        list->Refresh();
        m_PlayerCardFrame->SetVisible(show);
        m_PlayerCardClose->SetVisible(show);
        m_PlayerCardModel->SetVisible(show);
        m_PlayerCardTitle->SetVisible(show);
        if (show)
        {
            if (mesh.Value != nullptr)
                m_PlayerCardModel->LoadMesh(mesh.Value, material.Value, false,
                                          false);
            m_PlayerCardTitle->SetTextIDs(idsName);
            RenderDisplayList card;
            {
                CStyleNode style(TEXT_STYLE_CHAT_SYSTEM);
                RdlAppendNode(card, style.Clone());
            }
            LoadIDsIntoRdl((unsigned)idsInfo, card);
            m_PlayerCardInfo->ClearContent();
            m_PlayerCardInfo->AppendContent(card);
            m_PlayerCardInfo->ShowAndActivate();
            m_PlayerCardInfo->ShowScrollBarV(true);
        }
        else
        {
            m_PlayerCardInfo->HideAndDeactivate();
            m_PlayerCardInfo->ShowScrollBarV(false);
        }
    }
    else if (list == m_TargetList)
    {
        list->SelectMode = show;
        list->Refresh();
        m_TargetCardFrame->SetVisible(show);
        m_TargetCardClose->SetVisible(show);
        m_TargetCardModel->SetVisible(show);
        m_TargetCardTitle->SetVisible(show);
        if (show)
        {
            m_TargetCardModel->LoadMesh(mesh.Value, material.Value, false, false);
            m_TargetCardTitle->SetTextIDs(idsName);
            RenderDisplayList card;
            {
                CStyleNode style(TEXT_STYLE_CHAT_SYSTEM);
                RdlAppendNode(card, style.Clone());
            }
            LoadIDsIntoRdl((unsigned)idsInfo, card);
            m_TargetCardInfo->ClearContent();
            m_TargetCardInfo->AppendContent(card);
            m_TargetCardInfo->ShowAndActivate();
            m_TargetCardInfo->ShowScrollBarV(true);
        }
        else
        {
            m_TargetCardInfo->HideAndDeactivate();
            m_TargetCardInfo->ShowScrollBarV(false);
        }
    }

    if (m_SelectedLine != nullptr && m_SelectedLine->Owner == list)
        SetTradeMark(m_SelectedItem, show);
}

// The value of the bar is what stays in the offer, or what is added to it. Returns the selected
// entry, null when it is gone.
EquipDesc* CNNTrade::MoveCredits()
{
    EquipDesc* const item = m_SelectedItem;
    unsigned const session = GetPlayerConnectionID();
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
    unsigned const session = GetPlayerConnectionID();
    int const value = m_QuantityBar->GetValue();
    if (value >= item->Count)
        return item;

    EquipDesc moved = *item;
    int const back = moved.Count - value;
    if (moved.ArchID == g_ShieldBatteryArchID)
        m_BatteriesOffered = value;
    else if (moved.ArchID == g_NanobotArchID)
        m_NanobotsOffered = value;

    moved.SetCount(back);
    g_Server->DelTradeEquip(session, moved);

    EquipDescList& offer = m_CenterList->Items;
    offer.RemoveEquipmentItem(moved.ID, moved.Count);
    m_CenterList->CargoVolume = offer.GetCargoSpaceOccupied();
    EquipDesc* const after = offer.FindEquipmentItem(moved.ID);
    RefreshTradeListRange(m_CenterList);

    EquipDesc copy(moved);
    SetTradeMark(&copy, false);
    m_PlayerList->Items.AddEquipmentItem(copy, ArchIsCombinable(copy.ArchID));
    m_PlayerList->CargoVolume = m_PlayerList->Items.GetCargoSpaceOccupied();
    RefreshTradeListRange(m_PlayerList);

    UpdateCargoUsed();
    return after;
}

// Returns the entry that is left in the player's list, null when there is none.
EquipDesc* CNNTrade::OfferItem()
{
    EquipDesc* const item = m_SelectedItem;
    unsigned const session = GetPlayerConnectionID();
    int const value = m_QuantityBar->GetValue();
    if (value == 0)
        return item;

    EquipDesc moved = *item;
    moved.SetCount(value);
    g_Server->AddTradeEquip(session, moved);
    if (moved.ArchID == g_ShieldBatteryArchID)
        m_BatteriesOffered += value;
    else if (moved.ArchID == g_NanobotArchID)
        m_NanobotsOffered += value;

    EquipDesc copy(moved);
    SetTradeMark(&copy, false);
    m_CenterList->Items.AddEquipmentItem(copy, ArchIsCombinable(copy.ArchID));
    m_CenterList->CargoVolume = m_CenterList->Items.GetCargoSpaceOccupied();
    RefreshTradeListRange(m_CenterList);

    EquipDescList& cargo = m_PlayerList->Items;
    cargo.RemoveEquipmentItem(moved.ID, moved.Count);
    m_PlayerList->CargoVolume = cargo.GetCargoSpaceOccupied();
    EquipDesc* const after = cargo.FindEquipmentItem(moved.ID);
    RefreshTradeListRange(m_PlayerList);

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

// The server answers the close button with the end of the trade, which sends WIN_MSG_HIDE.
// Retail: 0x004c2d50
intptr_t CNNTrade::SetProperty(int msg, uintptr_t control, uintptr_t scrollValue)
{
    CWinControl* const sender = reinterpret_cast<CWinControl*>(control);

    if (msg == WIN_NOTIFY_HIGHLIGHT || msg == WIN_NOTIFY_UNHIGHLIGHT)
    {
        // The owner data of a button is its row.
        CTradeEquipListLine* const line = static_cast<CTradeEquipListLine*>(sender->GetOwnerData());
        if (line != nullptr && sender != line->InfoCard)
            HighlightRow(line, static_cast<CNNButtonControl*>(sender), msg == WIN_NOTIFY_HIGHLIGHT);
        return 0;
    }

    if (msg == WIN_NOTIFY_SCROLL_VALUE)
    {
        // The owner data of a scroll bar is its list.
        if (sender == m_QuantityBar)
        {
            if (m_Quantity != (int)scrollValue)
                SetQuantity((int)scrollValue);
            return 0;
        }
        CTradeEquipList* const list = static_cast<CTradeEquipList*>(sender->GetOwnerData());
        if (list != nullptr && list->TopIndex != (int)scrollValue)
        {
            list->TopIndex = (int)scrollValue;
            list->Refresh();
        }
        return 0;
    }

    if (msg == WIN_MSG_HIDE)
    {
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
        return 0;
    }

    if (msg != WIN_NOTIFY_CLICK)
        return 0;

    if (sender == m_TradeClose)
    {
        g_Server->TerminateTrade(GetPlayerConnectionID(), TRADE_END_CANCELLED);
        m_TradeClose->Disable();
        return 0;
    }

    if (sender == m_PlayerCardClose || sender == m_TargetCardClose)
    {
        CTradeEquipList* const list = (sender == m_PlayerCardClose) ? m_PlayerList : m_TargetList;
        ShowInfoCard(list, false);
        if (list->SelectedItem != nullptr)
        {
            SetTradeMark(list->SelectedItem, false);
            list->SelectedItem = nullptr;
        }
        list->Refresh();
        return 0;
    }

    if (sender == m_QuantityAccept)
    {
        AcceptQuantity();
        return 0;
    }

    if (sender == m_QuantityReject)
    {
        CloseQuantityPanel(m_SelectedItem);
        return 0;
    }

    if (sender == m_AcceptTradeFrame)
    {
        SetPlayerAccepted(true);
        g_Server->AcceptTrade(GetPlayerConnectionID(), true);
        return 0;
    }

    CTradeEquipListLine* const line = static_cast<CTradeEquipListLine*>(sender->GetOwnerData());
    if (line != nullptr && line->IsInUse())
        ClickRow(line, sender);
    return 0;
}
