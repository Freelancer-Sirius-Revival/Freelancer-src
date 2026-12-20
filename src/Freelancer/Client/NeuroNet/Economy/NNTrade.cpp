// The trade window: Create, the item lists and quantity panel, drawing, key input and the trade
// messages from the server. See NNTrade.h.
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

// Constants local to this file.
namespace
{
    // m_TargetObjectID before SetTarget: no object has this id.
    constexpr unsigned NO_TARGET_OBJECT_ID = 0xffffffff;
    // A ship archetype's nanobot_limit / shield_battery_limit with no limit.
    constexpr int NO_LIMIT = -1;
    // The seconds between two changes of the quantity caret.
    constexpr double CARET_BLINK_SECONDS = 0.5;
    // Cargo volumes up to this count as an empty hold on the cargo bars.
    constexpr double EMPTY_HOLD_VOLUME = 1e-5;
    // The rows of each of the three lists.
    constexpr int TRADE_LIST_ROWS = 5;
    // The window's draw layer, above the other windows.
    constexpr unsigned TRADE_WINDOW_DRAW_LAYER = 1;
    // SetQuantity's buffer: the plain digits in the first half, the grouped text in the second.
    constexpr int QUANTITY_DIGITS_LENGTH = 32;
    constexpr int DIGITS_PER_GROUP = 3;
    // The other hold's free space while the other ship's hold size is unknown.
    constexpr double UNKNOWN_HOLD_FREE_SPACE = 1000.0;
} // namespace

// Helpers local to this file.
namespace
{
    // Read by SetMode.
    unsigned const INSUFFICIENT_CARGO_SPACE_VOICE_ID = CreateID("insufficient_cargo_space");

    // The x of the window's offset; only Create reads it.
    float s_NNTradeOffsetX = 0.0f;
    // The y of the window's offset.
    float s_NNTradeOffsetY = -0.257f;
    // The quantity caret's blink timer.
    float s_NNTradeCaretTimer = 0.0f;
    // The caret is shown.
    unsigned char s_NNTradeCaretShown = 1;

    // The window's meshes.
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

    // What an unlimited (NO_LIMIT) nanobot / battery limit becomes.
    int const UNLIMITED_CONSUMABLES = 50000000;

    uintptr_t PointerArg(void const* pointer)
    {
        return reinterpret_cast<uintptr_t>(pointer);
    }

    // The trade window passes the result to SetTextColour.
    // Retail: 0x004a1ad0
    ColorRGBA8 TradeColour(unsigned char red, unsigned char green, unsigned char blue,
                           unsigned char alpha)
    {
        return {red, green, blue, alpha};
    }

    // The colours Create gives both full cargo bars.
    void SetCargoBarColours(CNNStaticControl* bar)
    {
        bar->SetMeshColour(0xff, 0, 0, 0xc0);
        bar->SetWireColour(0xff, 0, 0, 0xc0);
    }

    // A list entry's Cached is the trade selection mark.
    void SetTradeMark(EquipDesc* item, unsigned char marked)
    {
        item->Cached = marked;
    }

    // The scroll range and Refresh() after a list changed.
    void RefreshTradeListRange(CTradeEquipList* list)
    {
        int range = (int)list->Items.Count() - list->VisibleRows;
        if (range < 0)
            range = 0;
        list->ScrollBar->SetProperty(SCROLL_PROP_SET_RANGE, 0, (uintptr_t)range);
        list->Refresh();
    }

    // Blink a '|' caret at the end of text every half second.
    // Retail: 0x004bff30
    void BlinkQuantityCaret(CNNTextControl* text)
    {
        // The sum is compared before it is rounded to the float.
        double const timer = GetClientFrameTimeCapped() + (double)s_NNTradeCaretTimer;
        s_NNTradeCaretTimer = (float)timer;
        if (timer > CARET_BLINK_SECONDS)
        {
            s_NNTradeCaretShown = (s_NNTradeCaretShown == 0) ? 1 : 0;
            s_NNTradeCaretTimer = 0.0f;
        }

        // Nothing to do when the text is empty or already agrees.
        wchar_t const* const current = text->GetFontString()->GetText();
        int const last = (int)wcslen(current) - 1;
        if (last < 0)
            return;
        unsigned char const hasCaret = (current[last] == L'|') ? 1 : 0;
        if (hasCaret == s_NNTradeCaretShown)
            return;

        // A copy with the '|' appended or its last character cut.
        std::wstring copy(current);
        if (s_NNTradeCaretShown != 0)
            copy.append(L"|");
        else
            copy.resize(copy.size() - 1);
        text->SetText(copy.c_str());
    }

    // Draw's two bars: the dark quad over the part of a cargo bar right of x in the bar's frame,
    // then the bar's own mesh.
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

    // Kept at full precision and rounded to a float at the vertex.
    float CargoFillX(CWinControl const* bar, double ratio)
    {
        double x = (double)bar->HalfExtents.x * ratio;
        x = x + x;
        x = x - (double)bar->HalfExtents.x;
        return (float)x;
    }

    // The other player's object, or null.
    CClientGameobj* FindTradeObject(unsigned objectID)
    {
        return ClientObjDB_FindObject(objectID, 1);
    }
} // namespace

bool NNTradeIsOpen()
{
    return g_NNTrade != nullptr;
}

// ---------------------------------------------------------------------------------------------
// Construction
// ---------------------------------------------------------------------------------------------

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
    , m_QuantityTyped(0)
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
    , m_Mode(0)
    , m_PlayerName(nullptr)
    , m_TargetName(nullptr)
    , m_TitleFrame(nullptr)
    , m_TitleArrow(nullptr)
    , m_TitleText(nullptr)
    , m_PlayerCargoText(nullptr)
    , m_PlayerCargoFull(nullptr)
    , m_PlayerCargoEmpty(nullptr)
    , m_PlayerCargoUsed(0.0)
    , m_PlayerNanobots(0)
    , m_PlayerNanobotLimit(0)
    , m_PlayerBatteries(0)
    , m_PlayerBatteryLimit(0)
    , m_TargetCargoText(nullptr)
    , m_TargetCargoFull(nullptr)
    , m_TargetCargoEmpty(nullptr)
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
    , m_TargetOwnerPlayer(0)
    , m_HUDTargetWasExpanded(0)
    , m_HUDStatusWasExpanded(0)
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
bool CNNTrade::OnEvent(unsigned msgID)
{
    (void)msgID;
    return true;
}

// Apply the window offset in the panel plane. A missing hardpoint returns the identity transform.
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
        if ((unsigned char)DALib::g_Hardpoint->GetHardpoint(archetype, &key, &hardpoint) != 0)
        {
            // This window's Offset is added, then the z translation is overwritten with 0.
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

    // Identity, no translation, no offset.
    TransformSetIdentity(*outXform);
    return false;
}

// Build the offer and cargo lists and remember which HUD panels to restore on close.
// Retail: 0x004c04f0
bool CNNTrade::Create(CWin3D* newParent, void* data)
{
    if (!CWin3D::Create(newParent, data))
        return false;

    // What the player carries of nanobots and shield batteries.
    EquipDesc* const nanobots = FindPlayerNonMissionEquip(g_NanobotArchID);
    EquipDesc* const batteries = FindPlayerNonMissionEquip(g_ShieldBatteryArchID);
    if (nanobots != nullptr)
        m_PlayerNanobots = nanobots->Count;
    if (batteries != nullptr)
        m_PlayerBatteries = batteries->Count;

    // The player's ship and its limits.
    CShip* const ship = HUDShipOfObjRw(GetPlayerObjRW());
    if (ship != nullptr)
    {
        Archetype::CShipArchetype const* const shipArch = ship->Shiparch();
        m_PlayerNanobotLimit = shipArch->NanobotLimit;
        m_PlayerBatteryLimit = shipArch->ShieldBatteryLimit;
        if (m_PlayerBatteryLimit == NO_LIMIT)
            m_PlayerBatteryLimit = UNLIMITED_CONSUMABLES;
        if (m_PlayerNanobotLimit == NO_LIMIT)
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
    m_PlayerName->SetProperty(TEXT_PROP_SET_TEXT, PointerArg(GetPlayerCharacterName()), 0);
    m_TargetName->SetProperty(TEXT_PROP_SET_TEXT, PointerArg(TARGET_NAME_PLACEHOLDER), 0);

    // The two "accepted" texts start as red "not accepted".
    FormatTradeWidgetName("PlayerAcceptedText");
    m_PlayerAcceptedText = CreateTextControl(g_TradeWidgetName, "SubHeader", &zero,
                                             "hp_player_accepted", 0.415f, 0.029f, 1.5f, NO_TEXT,
                                             FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
    FormatTradeWidgetName("TargetAcceptedText");
    m_TargetAcceptedText = CreateTextControl(g_TradeWidgetName, "SubHeader", &zero,
                                             "hp_target_accepted", 0.415f, 0.029f, 1.5f, NO_TEXT,
                                             FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
    m_PlayerAcceptedText->SetProperty(TEXT_PROP_SET_IDS, IDS_TRADE_NOT_ACCEPTED, 0);
    m_PlayerAcceptedText->SetTextColour(TradeColour(0xff, 0, 0, 0xc0));
    m_TargetAcceptedText->SetProperty(TEXT_PROP_SET_IDS, IDS_TRADE_NOT_ACCEPTED, 0);
    m_TargetAcceptedText->SetTextColour(TradeColour(0xff, 0, 0, 0xc0));

    // The player's full cargo bar, its half extents from the mesh.
    FormatTradeWidgetName("PlayerCargoBarFull");
    m_PlayerCargoFull = CreateStaticControl(
        STATIC_FLAG_NO_Z_ENABLE | STATIC_FLAG_Z_CLEAR | STATIC_FLAG_NO_WIRE_RENDER |
        STATIC_FLAG_NO_CLEAR_RENDER,
        g_TradeWidgetName, CARGO_FULL_MESH, &zero, "hp_player_cargo_capacity", &zero, &zero);
    m_PlayerCargoFull->HalfExtentsFromMesh();
    SetCargoBarColours(m_PlayerCargoFull);

    // Its caption, as wide as the bar.
    FormatTradeWidgetName("PlayerCargoText");
    m_PlayerCargoText = CreateTextControl(
        g_TradeWidgetName, "SubHeader", &zero, "hp_player_cargo_text",
        m_PlayerCargoFull->HalfExtents.x + m_PlayerCargoFull->HalfExtents.x, 0.051f, 1.25f,
        IDS_TRADE_CARGO, FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);

    // The empty bar under the same name and hardpoint; the full one is hidden.
    FormatTradeWidgetName("PlayerCargoBarFull");
    m_PlayerCargoEmpty = CreateStaticControl(
        STATIC_FLAG_NO_Z_ENABLE | STATIC_FLAG_Z_CLEAR | STATIC_FLAG_NO_WIRE_RENDER |
        STATIC_FLAG_NO_CLEAR_RENDER,
        g_TradeWidgetName, CARGO_EMPTY_MESH, &zero, "hp_player_cargo_capacity", &zero, &zero);
    m_PlayerCargoFull->Hide();

    // The other player's full bar with the same colours, hidden.
    FormatTradeWidgetName("TargetCargoBarFull");
    m_TargetCargoFull = CreateStaticControl(
        STATIC_FLAG_NO_Z_ENABLE | STATIC_FLAG_Z_CLEAR | STATIC_FLAG_NO_WIRE_RENDER |
        STATIC_FLAG_NO_CLEAR_RENDER,
        g_TradeWidgetName, CARGO_FULL_MESH, &zero, "hp_target_cargo_capacity", &zero, &zero);
    m_TargetCargoFull->HalfExtentsFromMesh();
    SetCargoBarColours(m_TargetCargoFull);
    m_TargetCargoFull->Hide();

    // Its caption (the hardpoint name is spelt "traget").
    FormatTradeWidgetName("TargetCargoText");
    m_TargetCargoText = CreateTextControl(
        g_TradeWidgetName, "SubHeader", &zero, "hp_traget_cargo_text",
        m_TargetCargoFull->HalfExtents.x + m_TargetCargoFull->HalfExtents.x, 0.051f, 1.25f,
        IDS_TRADE_CARGO, FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);

    FormatTradeWidgetName("TargetCargoBarFull");
    m_TargetCargoEmpty = CreateStaticControl(
        STATIC_FLAG_NO_Z_ENABLE | STATIC_FLAG_Z_CLEAR | STATIC_FLAG_NO_WIRE_RENDER |
        STATIC_FLAG_NO_CLEAR_RENDER,
        g_TradeWidgetName, CARGO_EMPTY_MESH, &zero, "hp_target_cargo_capacity", &zero, &zero);

    // The quantity panel's item row, 0.015 right and 0.032 down of the centre list's hardpoint.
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

    // The number, 0.01 up, as wide as the box and as high as its half height.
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

    // The quantity bar [0, 100], page 1.
    FormatTradeWidgetName("QuantScrollBar");
    m_QuantityBar = CreateScrollControl(
        g_TradeWidgetName, QUANTITY_BAR_MESH, &zero, "hp_center_quantity_bar", &zero, true,
        RIGHT_ARROW_MESH, &zero, "hp_center_quantity_right", &zero, false, LEFT_ARROW_MESH, &zero,
        "hp_center_quantity_left", &zero, false, QUANTITY_HANDLE_MESH, &zero, &zero,
        "hp_center_quantity_thumb_left", "hp_center_quantity_thumb_right", &zero, false, 0, 100, 1,
        false, false);
    m_QuantityBar->PartHalfExtentsFromMeshes();

    // The "accept trade" box and its caption filling it.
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

    // The player's info card, hidden: frame, close button, a turning ship view (view flag 0x80
    // cleared), the item's name and a RichTextWin for the info text.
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
    m_PlayerCardModel->ClearViewFlags(0x80);

    Vector const playerTitleAt = {0.095f, 0.0125f, 0.0f};
    FormatTradeWidgetName("PICTitle");
    m_PlayerCardTitle = CreateTextControl(
        g_TradeWidgetName, "SubHeader", &playerTitleAt, "hp_player_infocard_itemname", 0.255f,
        0.01f, 1.5f, NO_TEXT, FONT_ALIGN_START, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
    m_PlayerCardTitle->Hide();
    m_PlayerCardTitle->SetProperty(TEXT_PROP_UNKNOWN_22, 0, 1);

    FormatTradeWidgetName("PICInfo");
    m_PlayerCardInfo = static_cast<CRichTextWin*>(
        WinFactoryCreate(g_TradeWidgetName, "RichTextWin", m_PlayerCardFrame, nullptr));
    m_PlayerCardInfo->SetNormSize(0.23f, 0.205f);
    Vector const playerInfoAt = {-0.124f, 0.0325f, 0.0f};
    m_PlayerCardInfo->SetAttachOffset(&playerInfoAt);
    m_PlayerCardInfo->HideAndDeactivate();

    // The other player's info card, the same, a little further right.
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
    m_TargetCardModel->ClearViewFlags(0x80);

    Vector const targetTitleAt = {0.105f, 0.0125f, 0.0f};
    FormatTradeWidgetName("TICTitle");
    m_TargetCardTitle = CreateTextControl(
        g_TradeWidgetName, "SubHeader", &targetTitleAt, "hp_target_infocard_itemname", 0.255f,
        0.01f, 1.5f, NO_TEXT, FONT_ALIGN_START, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
    m_TargetCardTitle->Hide();
    m_TargetCardTitle->SetProperty(TEXT_PROP_UNKNOWN_22, 0, 1);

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

    // The three lists; the player's is filled at once.
    m_TargetList = new CTradeEquipList(this, "hp_target_inventory_list", "hp_target_scroll_bar",
                                     "hp_target_scroll_up", "hp_target_scroll_down",
                                     "hp_target_thumb_top", "hp_target_thumb_bottom",
                                     TRADE_LIST_ROWS, 1, 0);
    m_PlayerList = new CTradeEquipList(this, "hp_player_inventory_list", "hp_player_scroll_bar",
                                     "hp_player_scroll_up", "hp_player_scroll_down",
                                     "hp_player_scroll_thumb_top", "hp_player_scroll_thumb_bottom",
                                     TRADE_LIST_ROWS, 1, 1);
    m_PlayerList->Rebuild();
    m_CenterList = new CTradeEquipList(this, "hp_center_inventory_list", "hp_center_scroll_bar",
                                     "hp_center_scroll_up", "hp_center_scroll_down",
                                     "hp_center_thumb_top", "hp_center_thumb_down",
                                     TRADE_LIST_ROWS, 0, 1);

    // Closed, then browsing; drawn above the other windows.
    SetMode(TRADE_PANEL_LISTS_ONLY);
    SetMode(TRADE_PANEL_OFFERS);
    DrawLayer = TRADE_WINDOW_DRAW_LAYER;

    // The status and target panels are collapsed while trading; what they were is kept for the
    // close (WIN_MSG_HIDE).
    CHUD_Status* const status = GetHUDStatus();
    if (status != nullptr)
    {
        m_HUDStatusWasExpanded = status->GetExpanded();
        if (m_HUDStatusWasExpanded != 0)
            status->ToggleExpanded();
    }
    CHUDTargetBase* const target = g_HUDTargetPanel;
    if (target != nullptr)
    {
        m_HUDTargetWasExpanded = target->GetExpanded();
        if (m_HUDTargetWasExpanded != 0)
            target->ToggleExpanded();
    }

    ChatPlaceMsgWinForTrade(1);
    return true;
}

// ---------------------------------------------------------------------------------------------
// Per frame
// ---------------------------------------------------------------------------------------------

// Overlay both cargo bars using the projected load in each hold after the exchange.
// Retail: 0x004c0120
void CNNTrade::Draw()
{
    Win3DFlushBeforeOverlayDraw();
    BlinkQuantityCaret(m_QuantityText);
    CWinControl::Draw();

    // The player's bar, shaded right of the used share of the hold.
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
        m_PlayerCargoFull->SetUseColours(1);
        // The quad and the mesh are both the (hidden) full bar's.
        DrawCargoFill(m_PlayerCargoFull, CargoFillX(m_PlayerCargoFull, ratio));
    }

    // The other player's bar.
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
    m_TargetCargoFull->SetUseColours(1);
    DrawCargoFill(m_TargetCargoFull, CargoFillX(m_TargetCargoFull, ratio));
}

// Only key releases change the quantity, but even an unhandled key can set m_QuantityTyped.
// Retail: 0x004c2c70
bool CNNTrade::KeyEvent(unsigned key, unsigned char* modifiers)
{
    // Only the quantity panel takes keys, and only with WIN3D_KEY_RELEASED (a key-up event) or
    // WIN3D_KEY_PRESSED. The value changes on the release event only.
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
        // Backspace drops the last digit.
        if (released != 0)
            m_Quantity = m_Quantity / 10;
        handled = true;
    }
    else if (code >= '0' && code <= '9')
    {
        // Replace the quantity only if no earlier key event set m_QuantityTyped.
        handled = true;
        if (released != 0)
        {
            if (m_QuantityTyped == 0)
                m_Quantity = 0;
            int const typed = code + m_Quantity * 10 - '0';
            if (typed >= m_QuantityBar->MinRange && typed <= m_QuantityBar->MaxRange)
                m_Quantity = typed;
        }
    }

    m_QuantityTyped = 1;
    if (handled)
    {
        m_QuantityBar->SetProperty(SCROLL_PROP_SET_VALUE, (uintptr_t)m_Quantity, 0);
        SetQuantity(m_Quantity);
    }
    return handled;
}

// ---------------------------------------------------------------------------------------------
// Quantity panel and modes
// ---------------------------------------------------------------------------------------------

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

    // "%d" into the first half of the buffer, then copied backwards into the second half with a
    // ',' after every DIGITS_PER_GROUP digits from the right.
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

    m_QuantityText->SetProperty(TEXT_PROP_SET_TEXT, PointerArg(out), 0);
    m_Quantity = newQuantity;
}

// The quantity panel replaces the local offer. A changed remote offer can force it closed.
// Retail: 0x004c1ae0
void CNNTrade::SetMode(int newMode)
{
    int previous = m_Mode;
    if (newMode == TRADE_PANEL_QUANTITY_RECHECK)
    {
        previous = TRADE_PANEL_QUANTITY_RECHECK;
        newMode = TRADE_PANEL_QUANTITY;
    }
    m_Mode = newMode;

    if (newMode == TRADE_PANEL_LISTS_ONLY)
    {
        // Everything but the lists hidden.
        m_TitleFrame->Hide();
        m_TitleArrow->Hide();
        m_TitleText->Hide();
        m_QuantityLine->Hide();
        m_QuantityTitle->Hide();
        m_QuantityFrame->Hide();
        m_QuantityAccept->Hide();
        m_QuantityReject->Hide();
        m_QuantityText->Hide();
        m_QuantityBar->Hide();
        for (size_t index = 0; index < m_CenterList->Lines.size(); ++index)
            m_CenterList->Lines[index]->Hide();
        m_CenterList->ScrollBar->Hide();
        m_AcceptTradeFrame->Hide();
        m_AcceptTradeText->Hide();
        return;
    }

    if (newMode == TRADE_PANEL_OFFERS)
    {
        // The arrow, the title, the offer list and "accept trade".
        m_TitleFrame->Hide();
        m_TitleArrow->Show();
        m_TitleText->Show();
        m_QuantityLine->Hide();
        m_QuantityTitle->Hide();
        m_QuantityFrame->Hide();
        m_QuantityAccept->Hide();
        m_QuantityReject->Hide();
        m_QuantityText->Hide();
        m_QuantityBar->Hide();
        for (size_t index = 0; index < m_CenterList->Lines.size(); ++index)
            m_CenterList->Lines[index]->Show();
        m_CenterList->ScrollBar->Show();
        m_CenterList->Refresh();
        m_AcceptTradeFrame->Show();
        m_AcceptTradeText->Show();
        return;
    }

    if (newMode != TRADE_PANEL_QUANTITY)
        return;

    // The quantity panel replaces the offer list.
    for (size_t index = 0; index < m_CenterList->Lines.size(); ++index)
        m_CenterList->Lines[index]->Hide();
    m_CenterList->ScrollBar->Hide();
    m_AcceptTradeFrame->Hide();
    m_AcceptTradeText->Hide();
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

    // The other hold's free space is UNKNOWN_HOLD_FREE_SPACE when the other ship's hold size is
    // unknown.
    EquipDesc unit = *m_SelectedItem;
    unit.SetCount(1);
    bool const fromPlayer = m_SelectedLine->Owner == m_PlayerList;
    double const unitVolume = unit.GetCargoSpaceOccupied();
    double free;
    if (m_TargetHoldSize != 0.0)
        free = m_TargetHoldSize - m_TargetCargoUsed;
    else
        free = UNKNOWN_HOLD_FREE_SPACE;

    // The other ship limits additions. Adjusting an existing offer cannot increase it. Both
    // ships are looked up again, and the most is 0 when one of them is missing: the player's
    // ship is null while docked, SetTarget can find no ship, and either object can be deleted
    // while the window is open.
    int held = 0;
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
            // Ammo: the other ship's room less what is already offered.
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
            held = 0;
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
    if (most < held)
        most = 0;
    if (!fromPlayer)
        most = m_SelectedItem->Count;

    // A single unit of the player's has no bar.
    m_QuantityBar->MinRange = held;
    m_QuantityBar->MaxRange = (m_SelectedItem->Count < most) ? m_SelectedItem->Count : most;
    if (fromPlayer && m_SelectedItem->Count == 1)
        m_QuantityBar->Hide();

    // Re-entered (TRADE_PANEL_QUANTITY_RECHECK) with a value that no longer fits: the voice line; a fresh panel forgets
    // the typed digits.
    if (previous == TRADE_PANEL_QUANTITY_RECHECK)
    {
        if (m_QuantityBar->GetValue() > most)
            NNVoiceEnqueue(INSUFFICIENT_CARGO_SPACE_VOICE_ID, 0);
    }
    else
    {
        m_QuantityTyped = 0;
    }

    // Start at the most; the title says which way it goes.
    m_QuantityBar->SetProperty(SCROLL_PROP_SET_VALUE, (uintptr_t)most, 0);
    SetQuantity(most);
    unsigned const title =
        m_SelectedLine->Owner == m_PlayerList ? IDS_ADD_TO_OFFER : IDS_ADJUST_OFFER;
    m_QuantityTitle->SetProperty(TEXT_PROP_SET_IDS, title, 0);

    // Nothing fits: the voice line and back to browsing.
    if (most >= 1)
        return;
    NNVoiceEnqueue(INSUFFICIENT_CARGO_SPACE_VOICE_ID, 0);
    CTradeEquipList* const owner = m_SelectedLine->Owner;
    SetTradeMark(m_SelectedItem, 0);
    m_SelectedLine = nullptr;
    m_SelectedItem = nullptr;
    owner->Refresh();
    SetMode(TRADE_PANEL_OFFERS);
}

// ---------------------------------------------------------------------------------------------
// The other player's side (IClient calls)
// ---------------------------------------------------------------------------------------------

// Merge the incoming offer, recompute both cargo bars and recheck any open quantity panel.
// Retail: 0x004c2220
void CNNTrade::AddTargetItem(EquipDesc const* item)
{
    // An item whose equipment archetype the client lacks is left out of the window, since the
    // sum of the list's cargo volume reads that archetype. The trade ends as the close button
    // ends it, so that the trade cannot be accepted with an item the window does not show.
    if (item->ArchID != 0 && Archetype::GetEquipment(item->ArchID) == nullptr)
    {
        g_Server->TerminateTrade(GetPlayerConnectionID(), TRADE_END_CANCELLED);
        m_TradeClose->Disable();
        return;
    }

    if (m_TargetList != nullptr)
    {
        // A copy without the selection mark, merged when combinable.
        EquipDesc copy = *item;
        SetTradeMark(&copy, 0);
        m_TargetList->Items.AddEquipmentItem(copy, ArchIsCombinable(copy.ArchID));
        m_TargetList->CargoVolume = m_TargetList->Items.GetCargoSpaceOccupied();
        RefreshTradeListRange(m_TargetList);

        // The other hold as it will be after the trade.
        CClientGameobj* const object = FindTradeObject(m_TargetObjectID);
        if (object != nullptr)
        {
            CShip* const ship = HUDShipOfObjRw(object); // not null-tested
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

    // An open quantity panel re-checks its limits.
    if (m_Mode == TRADE_PANEL_QUANTITY)
        SetMode(TRADE_PANEL_QUANTITY_RECHECK);
}

// An offer change can erase the list node used by the info card and change both cargo limits.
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

        // The two holds (see AddTargetItem).
        CClientGameobj* const object = FindTradeObject(m_TargetObjectID);
        if (object != nullptr)
        {
            CShip* const ship = HUDShipOfObjRw(object);
            double const targetOffer = m_TargetList->CargoVolume;
            double const playerOffer = m_CenterList->CargoVolume;
            m_TargetCargoUsed = (m_TargetHoldSize - ship->GetCargoHoldRemaining()) - targetOffer +
                              playerOffer;
        }
        double const playerOffer = m_CenterList->CargoVolume;
        double const targetOffer = m_TargetList->CargoVolume;
        m_PlayerCargoUsed = GetPlayerEquipDescList().GetCargoSpaceOccupied() - playerOffer +
                          targetOffer;

        // The entry shown on the other player's card changed: close the card and drop the
        // selection. (A removed entry leaves kept null, which matches a list with nothing
        // selected.) The card also closes when its entry was erased (before is the selected
        // entry, after is not), and the mark is cleared only on an entry that is still in the
        // list, so no freed node is written. In the stock game the card is never open: the rows'
        // "?" buttons are created hidden and never shown, so the selection stays null.
        EquipDesc* const selected = m_TargetList->SelectedItem;
        if (kept == selected || before == selected)
        {
            ShowInfoCard(m_TargetList, 0);
            if (m_TargetList->SelectedItem != nullptr)
            {
                if (after == before)
                    SetTradeMark(m_TargetList->SelectedItem, 0);
                m_TargetList->SelectedItem = nullptr;
            }
            m_TargetList->Refresh();
        }
    }

    if (m_Mode == TRADE_PANEL_QUANTITY)
        SetMode(TRADE_PANEL_QUANTITY_RECHECK);
}

// Remember the object ID even when the ship is unavailable. Its capacity limits offers.
// Retail: 0x004c2510
void CNNTrade::SetTarget(unsigned objectID)
{
    CClientGameobj* const object = FindTradeObject(objectID);
    m_TargetObjectID = objectID;
    if (object == nullptr)
        return;

    CShip* const ship = HUDShipOfObjRw(object); // not null-tested
    m_TargetShip = ship;
    Archetype::CShipArchetype const* const shipArch = ship->Shiparch();
    m_TargetHoldSize = shipArch->HoldSize;
    m_TargetCargoUsed = m_TargetHoldSize - ship->GetCargoHoldRemaining();
    m_TargetName->SetProperty(TEXT_PROP_SET_TEXT, PointerArg(ship->GetPilotName()), 0);
    m_TargetOwnerPlayer = ship->GetOwnerPlayer();
    m_TargetNanobotLimit = shipArch->NanobotLimit;
    if (m_TargetNanobotLimit == NO_LIMIT)
        m_TargetNanobotLimit = UNLIMITED_CONSUMABLES;
    m_TargetNanobots = shipArch->NanobotLimit - ship->GetRepairKitCapacityRemaining();
    m_TargetBatteryLimit = shipArch->ShieldBatteryLimit;
    if (m_TargetBatteryLimit == NO_LIMIT)
        m_TargetBatteryLimit = UNLIMITED_CONSUMABLES;
    m_TargetBatteries = shipArch->ShieldBatteryLimit - ship->GetShieldBatteryCapacityRemaining();
}

// Retail: 0x004c2620
void CNNTrade::SetTargetAccepted(unsigned char accepted)
{
    // Green for accepted, red otherwise. Both use alpha 0xc0.
    if (accepted == 1)
    {
        m_TargetAcceptedText->SetProperty(TEXT_PROP_SET_IDS, IDS_TRADE_ACCEPTED, 0);
        m_TargetAcceptedText->SetTextColour(TradeColour(0, 0xff, 0, 0xc0));
    }
    else
    {
        m_TargetAcceptedText->SetProperty(TEXT_PROP_SET_IDS, IDS_TRADE_NOT_ACCEPTED, 0);
        m_TargetAcceptedText->SetTextColour(TradeColour(0xff, 0, 0, 0xc0));
    }
}

// Retail: 0x004c2690
void CNNTrade::SetPlayerAccepted(unsigned char accepted)
{
    // SetTargetAccepted's body on m_PlayerAcceptedText.
    if (accepted == 1)
    {
        m_PlayerAcceptedText->SetProperty(TEXT_PROP_SET_IDS, IDS_TRADE_ACCEPTED, 0);
        m_PlayerAcceptedText->SetTextColour(TradeColour(0, 0xff, 0, 0xc0));
    }
    else
    {
        m_PlayerAcceptedText->SetProperty(TEXT_PROP_SET_IDS, IDS_TRADE_NOT_ACCEPTED, 0);
        m_PlayerAcceptedText->SetTextColour(TradeColour(0xff, 0, 0, 0xc0));
    }
}

// Retail: 0x004c2700
void CNNTrade::SetTargetMoney(int money)
{
    m_TargetList->SetMoney(money);
}

// Switch the list into icon selection while its card is visible. The offer list has no card.
// Retail: 0x004c2800
void CNNTrade::ShowInfoCard(CTradeEquipList* list, unsigned char show)
{
    CacheString mesh;
    CacheString material;
    mesh.Clear();
    material.Clear();
    // The name id starts as show and the info id as 0; GetTradeItemVisuals leaves both untouched
    // only for an entry with no archetype at all.
    int idsName = (int)show;
    int idsInfo = 0;
    if (show != 0)
        GetTradeItemVisuals(list->SelectedItem, &mesh, &material, &idsName, &idsInfo, true);

    if (list == m_PlayerList)
    {
        list->SelectMode = show;
        list->Refresh();
        uintptr_t const hide = (show == 0) ? 1 : 0;
        m_PlayerCardFrame->SetProperty(WIN_PROP_HIDE, hide, 0);
        m_PlayerCardClose->SetProperty(WIN_PROP_HIDE, hide, 0);
        m_PlayerCardModel->SetProperty(WIN_PROP_HIDE, hide, 0);
        m_PlayerCardTitle->SetProperty(WIN_PROP_HIDE, hide, 0);
        if (show != 0)
        {
            if (mesh.Value != nullptr)
                m_PlayerCardModel->LoadMesh(mesh.Value, material.Value, false,
                                          false);
            m_PlayerCardTitle->SetProperty(TEXT_PROP_SET_IDS, (uintptr_t)idsName, 0);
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
        // The same for the other player's card, except that the ship view is loaded without
        // testing the mesh.
        list->SelectMode = show;
        list->Refresh();
        uintptr_t const hide = (show == 0) ? 1 : 0;
        m_TargetCardFrame->SetProperty(WIN_PROP_HIDE, hide, 0);
        m_TargetCardClose->SetProperty(WIN_PROP_HIDE, hide, 0);
        m_TargetCardModel->SetProperty(WIN_PROP_HIDE, hide, 0);
        m_TargetCardTitle->SetProperty(WIN_PROP_HIDE, hide, 0);
        if (show != 0)
        {
            m_TargetCardModel->LoadMesh(mesh.Value, material.Value, false, false);
            m_TargetCardTitle->SetProperty(TEXT_PROP_SET_IDS, (uintptr_t)idsName, 0);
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

    // The quantity panel's item follows the card of its list.
    if (m_SelectedLine != nullptr && m_SelectedLine->Owner == list)
        SetTradeMark(m_SelectedItem, show);
}

// ---------------------------------------------------------------------------------------------
// Messages
// ---------------------------------------------------------------------------------------------

// The close button requests cancellation. WIN_MSG_HIDE restores the HUD and destroys the window.
// Retail: 0x004c2d50
intptr_t CNNTrade::SetProperty(int msg, uintptr_t param2, uintptr_t param3)
{
    CWinControl* const control = reinterpret_cast<CWinControl*>(param2);

    if (msg == WIN_NOTIFY_HIGHLIGHT || msg == WIN_NOTIFY_UNHIGHLIGHT)
    {
        // Mouse over / out: a row's frames follow the hovered button's BUTTON_LIT_WHILE_PRESSED
        // bit, get BUTTON_HOVERED set or cleared and the row is lifted: to the selected row's layer
        // when selected (BUTTON_SELECTED), else the hovered row's while hovered. Only
        // ButtonControls send these; the rows' buttons carry the row as owner data.
        CTradeEquipListLine* const line = static_cast<CTradeEquipListLine*>(control->GetOwnerData());
        if (line == nullptr)
            return 0;
        if (control == line->InfoCard)
            return 0;
        unsigned char const litWhilePressed =
            (unsigned char)(static_cast<CNNButtonControl*>(control)->GetButtonBits() & BUTTON_LIT_WHILE_PRESSED);
        unsigned char flags = line->IconFrame->GetButtonBits();
        line->IconFrame->SetButtonBits(
            (unsigned char)(((flags ^ litWhilePressed) & BUTTON_LIT_WHILE_PRESSED) ^ flags));
        flags = line->InfoFrame->GetButtonBits();
        line->InfoFrame->SetButtonBits(
            (unsigned char)(((flags ^ litWhilePressed) & BUTTON_LIT_WHILE_PRESSED) ^ flags));
        unsigned layer;
        if (msg == WIN_NOTIFY_HIGHLIGHT)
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
        return 0;
    }

    if (msg == WIN_NOTIFY_SCROLL_VALUE)
    {
        // The quantity bar moved, or a list's bar (its owner data is the list) scrolled.
        if (control == m_QuantityBar)
        {
            if (m_Quantity != (int)param3)
                SetQuantity((int)param3);
            return 0;
        }
        CTradeEquipList* const list = static_cast<CTradeEquipList*>(control->GetOwnerData());
        if (list != nullptr && list->TopIndex != (int)param3)
        {
            list->TopIndex = (int)param3;
            list->Refresh();
        }
        return 0;
    }

    if (msg == WIN_MSG_HIDE)
    {
        // Close: the HUD panels the window collapsed come back, then the window takes itself
        // apart.
        if (m_HUDStatusWasExpanded != 0)
        {
            CHUD_Status* const status = GetHUDStatus();
            if (status != nullptr && status->GetExpanded() == 0)
                status->ToggleExpanded();
        }
        if (m_HUDTargetWasExpanded != 0)
        {
            CHUDTargetBase* const target = g_HUDTargetPanel;
            if (target != nullptr && target->GetExpanded() == 0)
                target->ToggleExpanded();
        }
        ChatPlaceMsgWinForTrade(0);
        CWin3D::Reparent(this, nullptr);
        CWin3D::DeleteTree(this);
        return 0;
    }

    if (msg != WIN_NOTIFY_CLICK)
        return 0;

    // --- A click ---
    if (control == m_TradeClose)
    {
        // IServer::TerminateTrade, then the button is disabled.
        g_Server->TerminateTrade(GetPlayerConnectionID(), TRADE_END_CANCELLED);
        m_TradeClose->Disable();
        return 0;
    }

    if (control == m_PlayerCardClose || control == m_TargetCardClose)
    {
        CTradeEquipList* const list = (control == m_PlayerCardClose) ? m_PlayerList : m_TargetList;
        ShowInfoCard(list, 0);
        if (list->SelectedItem != nullptr)
        {
            SetTradeMark(list->SelectedItem, 0);
            list->SelectedItem = nullptr;
        }
        list->Refresh();
        return 0;
    }

    if (control == m_QuantityAccept)
    {
        // Move the chosen quantity. From the offer (m_CenterList) the value is what stays
        // offered; from the player's cargo (m_PlayerList) it is what is added to the offer.
        EquipDesc* unmark = m_SelectedItem; // cleared when its entry is gone
        EquipDesc* const item = m_SelectedItem;
        unsigned const session = GetPlayerConnectionID();

        if (item->ArchID == CREDITS_ARCH_ID)
        {
            // Credits.
            if (m_SelectedLine->Owner == m_CenterList)
            {
                int const value = m_QuantityBar->GetValue();
                if (value < item->Count)
                {
                    int const back = item->Count - value;
                    if (m_CenterList->SetMoney(m_CenterList->CreditsTemplate.Count - back) == 0)
                        unmark = nullptr;
                    m_PlayerList->SetMoney(m_PlayerList->CreditsTemplate.Count + back);
                    g_Server->SetTradeMoney(
                        session, (unsigned long)m_CenterList->CreditsTemplate.Count);
                }
            }
            else if (m_QuantityBar->GetValue() != 0)
            {
                g_Server->SetTradeMoney(session, (unsigned long)(
                                                     m_CenterList->CreditsTemplate.Count +
                                                     m_QuantityBar->GetValue()));
                m_CenterList->SetMoney(m_CenterList->CreditsTemplate.Count + m_QuantityBar->GetValue());
                if (m_PlayerList->SetMoney(m_PlayerList->CreditsTemplate.Count - m_QuantityBar->GetValue()) == 0)
                    unmark = nullptr;
            }
        }
        else if (m_SelectedLine->Owner == m_CenterList)
        {
            // Back from the offer to the player.
            int const value = m_QuantityBar->GetValue();
            if (value < item->Count)
            {
                EquipDesc moved = *item;
                int const back = moved.Count - value;
                if (moved.ArchID == g_ShieldBatteryArchID)
                    m_BatteriesOffered = value;
                else if (moved.ArchID == g_NanobotArchID)
                    m_NanobotsOffered = value;
                if (back > 0)
                {
                    moved.SetCount(back);
                    g_Server->DelTradeEquip(session, moved);

                    EquipDescList& offer = m_CenterList->Items;
                    offer.RemoveEquipmentItem(moved.ID, moved.Count);
                    m_CenterList->CargoVolume = offer.GetCargoSpaceOccupied();
                    EquipDesc* const after = offer.FindEquipmentItem(moved.ID);
                    RefreshTradeListRange(m_CenterList);
                    // The mark is cleared on the first entry with the id that is left after the
                    // remove, since the remove can free the entry found before it when a second
                    // entry has the same id.
                    unmark = after;

                    EquipDesc copy(moved);
                    SetTradeMark(&copy, 0);
                    m_PlayerList->Items.AddEquipmentItem(copy, ArchIsCombinable(copy.ArchID));
                    m_PlayerList->CargoVolume = m_PlayerList->Items.GetCargoSpaceOccupied();
                    RefreshTradeListRange(m_PlayerList);

                    CClientGameobj* const object = FindTradeObject(m_TargetObjectID);
                    if (object != nullptr)
                    {
                        CShip* const ship = HUDShipOfObjRw(object);
                        double const targetOffer = m_TargetList->CargoVolume;
                        double const playerOffer = m_CenterList->CargoVolume;
                        m_TargetCargoUsed = (m_TargetHoldSize - ship->GetCargoHoldRemaining()) -
                                          targetOffer + playerOffer;
                    }
                    double const playerOffer = m_CenterList->CargoVolume;
                    double const targetOffer = m_TargetList->CargoVolume;
                    m_PlayerCargoUsed = GetPlayerEquipDescList().GetCargoSpaceOccupied() -
                                      playerOffer + targetOffer;
                }
            }
        }
        else
        {
            // From the player's cargo into the offer.
            if (m_QuantityBar->GetValue() != 0)
            {
                EquipDesc moved = *item;
                moved.SetCount(m_QuantityBar->GetValue());
                g_Server->AddTradeEquip(session, moved);
                if (moved.ArchID == g_ShieldBatteryArchID)
                    m_BatteriesOffered += m_QuantityBar->GetValue();
                else if (moved.ArchID == g_NanobotArchID)
                    m_NanobotsOffered += m_QuantityBar->GetValue();

                EquipDesc copy(moved);
                SetTradeMark(&copy, 0);
                m_CenterList->Items.AddEquipmentItem(copy, ArchIsCombinable(copy.ArchID));
                m_CenterList->CargoVolume = m_CenterList->Items.GetCargoSpaceOccupied();
                RefreshTradeListRange(m_CenterList);

                EquipDescList& cargo = m_PlayerList->Items;
                cargo.RemoveEquipmentItem(moved.ID, moved.Count);
                m_PlayerList->CargoVolume = cargo.GetCargoSpaceOccupied();
                EquipDesc* const after = cargo.FindEquipmentItem(moved.ID);
                RefreshTradeListRange(m_PlayerList);
                // As above: the entry left after the remove.
                unmark = after;

                CClientGameobj* const object = FindTradeObject(m_TargetObjectID);
                if (object != nullptr)
                {
                    CShip* const ship = HUDShipOfObjRw(object);
                    double const targetOffer = m_TargetList->CargoVolume;
                    double const playerOffer = m_CenterList->CargoVolume;
                    m_TargetCargoUsed = (m_TargetHoldSize - ship->GetCargoHoldRemaining()) -
                                      targetOffer + playerOffer;
                }
                double const playerOffer = m_CenterList->CargoVolume;
                double const targetOffer = m_TargetList->CargoVolume;
                m_PlayerCargoUsed = GetPlayerEquipDescList().GetCargoSpaceOccupied() -
                                  playerOffer + targetOffer;
            }
        }

        // The panel closes.
        CTradeEquipList* const owner = m_SelectedLine->Owner;
        if (unmark != nullptr)
            SetTradeMark(unmark, 0);
        m_SelectedLine = nullptr;
        m_SelectedItem = nullptr;
        owner->Refresh();
        SetMode(TRADE_PANEL_OFFERS);
        return 0;
    }

    if (control == m_QuantityReject)
    {
        CTradeEquipList* const owner = m_SelectedLine->Owner;
        SetTradeMark(m_SelectedItem, 0);
        m_SelectedLine = nullptr;
        m_SelectedItem = nullptr;
        owner->Refresh();
        SetMode(TRADE_PANEL_OFFERS);
        return 0;
    }

    if (control == m_AcceptTradeFrame)
    {
        // The player accepts: green text, IServer::AcceptTrade.
        m_PlayerAcceptedText->SetProperty(TEXT_PROP_SET_IDS, IDS_TRADE_ACCEPTED, 0);
        m_PlayerAcceptedText->SetTextColour(TradeColour(0, 0xff, 0, 0xc0));
        g_Server->AcceptTrade(GetPlayerConnectionID(), true);
        return 0;
    }

    // A row's button.
    CTradeEquipListLine* const line = static_cast<CTradeEquipListLine*>(control->GetOwnerData());
    if (line == nullptr || line->IsInUse() == 0)
        return 0;
    CTradeEquipList* const list = line->Owner;
    if (control != line->InfoCard)
    {
        if (list == nullptr)
            return 0;
        if (list->SelectMode == 0)
        {
            if (list == m_TargetList)
                return 0;

            // Open the quantity panel on the row's item.
            if (line->Item == m_SelectedItem)
                return 0;
            if (m_SelectedItem != nullptr)
                SetTradeMark(m_SelectedItem, 0);
            m_SelectedLine = line;
            m_SelectedItem = line->Item;
            SetTradeMark(m_SelectedItem, 1);
            list->Refresh();
            SetMode(TRADE_PANEL_QUANTITY);
            return 0;
        }
    }

    // The "?" button, or any button of a list in select mode: the row's item goes onto the
    // list's info card.
    if (list->SelectedItem != nullptr)
    {
        SetTradeMark(list->SelectedItem, 0);
        list->SelectedItem = nullptr;
    }
    EquipDesc* const item = line->Item;
    if (item != nullptr)
    {
        list->SelectedItem = item;
        SetTradeMark(item, 1);
    }
    ShowInfoCard(list, 1);
    list->Refresh();
    return 0;
}
