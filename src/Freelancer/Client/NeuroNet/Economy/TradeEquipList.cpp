// The item lists of the trade window.
//
// Retail: freelancer.exe, classes CTradeEquipListLine and CTradeEquipList (NN_Trade).

#include "TradeEquipList.h"
#include "Resources/StringIDs.h"
#include "Common/EquipmentArchetype.h"
#include "Common/GoodList.h"

#include "Interface/Controls/CargoBarControl.h"
#include "Core/Player.h"
#include "Interface/Controls/ScrollControl.h"
#include "Common/CliArch.h"
#include "Interface/Controls/NNButtonControl.h"
#include "Interface/Controls/NNStaticControl.h"
#include "Interface/Controls/NNTextControl.h"
#include "Interface/WinFactory.h"
#include "InventoryShipModel.h"

#include <stdint.h>
#include <stdio.h>
#include <wchar.h>

char g_TradeWidgetName[0x400];
int g_TradeWidgetNameCounter = 0;

namespace
{
    constexpr int INFO_CARD_HIT_PRIORITY = 1000;
    constexpr unsigned TRADE_ROW_DRAW_LAYER = 0;
    constexpr unsigned TRADE_HOVERED_ROW_DRAW_LAYER = 1;
    constexpr unsigned TRADE_SELECTED_ROW_DRAW_LAYER = 2;
    // A list with this number of rows has another scroll bar.
    constexpr int TRANSFER_LIST_ROWS = 4;
} // namespace

namespace
{
    wchar_t const* const COUNT_FORMAT = L"%d";

    char const* const CREDITS_ICON_MESH = "equipment\\models\\commodities\\nn_icons\\COMMOD_credits.3db";
    char const* const ITEM_VIEW_MESH = "interface\\multiplayer\\trade\\TRADE_item_view.3db";
    char const* const ITEM_INFO_MESH = "interface\\multiplayer\\trade\\TRADE_plyr_item_info.3db";
    char const* const QUESTION_MESH = "interface\\multiplayer\\trade\\TRADE_question.3db";
    char const* const DOWN_ARROW_MESH = "interface\\multiplayer\\trade\\TRADE_down_arrow.3db";
    char const* const UP_ARROW_MESH = "interface\\multiplayer\\trade\\TRADE_up_arrow.3db";
    char const* const SCROLL_HANDLE_MESH = "interface\\multiplayer\\trade\\TRADE_scrollhandle.3db";
    char const* const INVENTORY_SCROLL_BAR_MESH =
        "interface\\multiplayer\\trade\\TRADE_inventoryscrollbar.3db";
    char const* const TRANSFER_SCROLL_BAR_MESH =
        "interface\\multiplayer\\trade\\TRADE_transscrollbar.3db";

    unsigned char WithBits(unsigned char old, unsigned char bits, bool on)
    {
        return (unsigned char)(on ? old | bits : old & ~bits);
    }

    int PointerField(void const* pointer)
    {
        return (int)reinterpret_cast<intptr_t>(pointer);
    }

    // The list is treated as a ring with one empty place after the last entry.
    size_t CircularListPosition(size_t size, int steps)
    {
        if (steps <= 0)
            return 0;
        return (size_t)steps % (size + 1);
    }

    std::list<EquipDesc>::iterator ListNodeAt(EquipDescList& list, size_t position)
    {
        std::list<EquipDesc>::iterator it = list.begin();
        for (size_t step = 0; step < position; ++step)
            ++it;
        return it;
    }
} // namespace

void FormatTradeWidgetName(char const* base)
{
    sprintf(g_TradeWidgetName, "%s-%06d", base, g_TradeWidgetNameCounter);
    ++g_TradeWidgetNameCounter;
}

// Without a good and an archetype the ids stay unchanged.
// Retail: 0x004be6c0
void GetTradeItemVisuals(EquipDesc const* item, CacheString* outMesh, CacheString* outMaterial,
                         int* outIDsName, int* outIDsInfo, bool shopArchetype)
{
    CGoodInfo const* const good = GoodList::FindByArchetype(item->ArchID);
    outMesh->Clear();
    outMaterial->Clear();

    if (good == nullptr)
    {
        Archetype::CEquipmentArchetype* const arch = Archetype::GetEquipment(item->ArchID);
        if (arch == nullptr)
            return;
        outMesh->Value = arch->DAArchetype.Value;
        outMaterial->Clear();
        Archetype::ICliObj* const companion = arch->Companion;
        if (companion != nullptr)
        {
            std::vector<Archetype::CliMaterialPathPair> const* const paths =
                Archetype::CliObjMaterialPaths(companion);
            if (!paths->empty())
                outMaterial->Value = paths->front().Path;
        }
        *outIDsName = arch->IDsName;
        *outIDsInfo = arch->IDsInfo;
        return;
    }

    if (good->ItemIcon.Value != nullptr && !shopArchetype)
    {
        outMesh->Value = good->ItemIcon.Value;
    }
    else
    {
        outMesh->Value = good->ShopArchetype.Value;
        outMaterial->Clear();
        Archetype::CEquipmentArchetype* const arch = Archetype::GetEquipment(item->ArchID);
        if (good->MaterialLibrary.Value != nullptr)
        {
            outMaterial->Value = good->MaterialLibrary.Value;
        }
        else if (arch != nullptr)
        {
            Archetype::ICliObj* const companion = arch->Companion;
            if (companion != nullptr)
            {
                std::vector<Archetype::CliMaterialPathPair> const* const paths =
                    Archetype::CliObjMaterialPaths(companion);
                if (!paths->empty())
                    outMaterial->Value = paths->front().Path;
            }
        }
    }

    *outIDsName = good->IDsName;
    *outIDsInfo = good->IDsInfo;
}

CTradeEquipListLine::CTradeEquipListLine(CTradeEquipList* newOwner)
    : Owner(newOwner)
    , Item(nullptr)
{
}

// Retail: 0x004be7c0
CTradeEquipListLine::~CTradeEquipListLine()
{
}

// Retail: 0x004be7e0
void CTradeEquipListLine::Init(CWinControl* parent, Vector const* position)
{
    Vector base;
    base.x = position->x + 0.029f;
    base.y = position->y;
    base.z = position->z;
    Vector zero;
    Vector at;

    if (Owner != nullptr && Owner->HasInfoCard())
    {
        at.x = base.x + 0.119f;
        at.y = base.y + 0.021f;
        at.z = position->z;
        zero = {0.0f, 0.0f, 0.0f};
        FormatTradeWidgetName("InfoCard");
        InfoCard = parent->CreateButtonControl(
            BUTTON_FLAG_NO_Z_ENABLE, g_TradeWidgetName, QUESTION_MESH, QUESTION_MESH, nullptr,
            nullptr, &at, nullptr, &zero, NO_TOOL_TIP, NO_TOOL_TIP, NO_COMMAND);
        InfoCard->SetOwnerData(this);
        InfoCard->HalfExtentsFromMesh();
        InfoCard->HitPriority = INFO_CARD_HIT_PRIORITY;
        InfoCard->Hide();
    }
    else
    {
        InfoCard = nullptr;
    }

    zero = {0.0f, 0.0f, 0.0f};
    FormatTradeWidgetName("InfoFrame");
    InfoFrame = parent->CreateButtonControl(BUTTON_FLAG_NO_MESH_RENDER | BUTTON_FLAG_NO_Z_ENABLE,
                                            g_TradeWidgetName, ITEM_INFO_MESH, ITEM_INFO_MESH,
                                            nullptr, nullptr, &base, nullptr, &zero, NO_TOOL_TIP,
                                            NO_TOOL_TIP, NO_COMMAND);
    InfoFrame->SetOwnerData(this);
    InfoFrame->HalfExtentsFromMesh();

    at.x = base.x - 0.175f;
    at.y = base.y;
    at.z = base.z;
    zero = {0.0f, 0.0f, 0.0f};
    FormatTradeWidgetName("IconFrame");
    IconFrame = parent->CreateButtonControl(BUTTON_FLAG_NO_MESH_RENDER | BUTTON_FLAG_NO_Z_ENABLE,
                                            g_TradeWidgetName, ITEM_VIEW_MESH, ITEM_VIEW_MESH,
                                            nullptr, nullptr, &at, nullptr, &zero, NO_TOOL_TIP,
                                            NO_TOOL_TIP, NO_COMMAND);
    IconFrame->SetOwnerData(this);
    IconFrame->SetGlow(true);
    IconFrame->HalfExtentsFromMesh();

    Vector iconAt;
    iconAt.x = base.x - 0.175f;
    iconAt.y = base.y;
    iconAt.z = base.z;
    zero = {0.0f, 0.0f, 0.0f};
    at = {0.0f, 0.0f, 0.0f};
    FormatTradeWidgetName("IconMesh");
    IconMesh = parent->CreateStaticControl(
        STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_RENDER_TO_WINDOW | STATIC_FLAG_NO_CLEAR_RENDER,
        g_TradeWidgetName, ITEM_VIEW_MESH, &iconAt, nullptr, &at, &zero, 100);
    IconMesh->SetUserData(PointerField(IconMesh));
    IconMesh->SetOwnerData(this);
    IconMesh->HalfExtentsFromMesh();
    InfoFrame->SetUserData(PointerField(IconMesh));

    iconAt.x = base.x - 0.01f;
    iconAt.y = base.y;
    iconAt.z = base.z;
    FormatTradeWidgetName("ItemName");
    ItemName = parent->CreateTextControl(g_TradeWidgetName, "ItemName", &iconAt, nullptr, 0.23f,
                                         0.066f, 1.5f, NO_TEXT, FONT_ALIGN_START, NO_TOOL_TIP,
                                         TEXT_ANCHOR_CENTER);

    iconAt.x = base.x + 0.03f;
    iconAt.y = base.y - 0.01f;
    iconAt.z = base.z;
    FormatTradeWidgetName("ItemCount");
    ItemCount = parent->CreateTextControl(g_TradeWidgetName, "ItemName", &iconAt, nullptr, 0.19f,
                                          0.025f, 1.5f, NO_TEXT, FONT_ALIGN_END, NO_TOOL_TIP,
                                          TEXT_ANCHOR_CENTER);

    FormatTradeWidgetName("CargoBar");
    HealthBar = static_cast<CCargoBarControl*>(
        WinFactoryCreate(g_TradeWidgetName, "CargoBarControl", parent, nullptr));
    HealthBar->HalfExtents = {0.0264f, 0.0032f, 0.0f};
    HealthBar->SetHorizontal(true);
    HealthBar->Offset = {base.x - 0.176f, base.y - 0.0272f, base.z};
    HealthBar->SetCapacity((float)FULL_HEALTH_PERCENT);
    HealthBar->SetUsed((float)FULL_HEALTH_PERCENT);
    HealthBar->SetColor(0x00, 0xc8, 0x00, 0xff);
    HealthBar->SetRenderFlags(STATIC_FLAG_NO_WIRE_RENDER);
}

// Retail: 0x004bed40
void CTradeEquipListLine::Hide()
{
    IconFrame->Hide();
    IconMesh->Hide();
    InfoFrame->Hide();
    HealthBar->Hide();
    ItemName->Hide();
    ItemCount->Hide();
    if (InfoCard != nullptr)
        InfoCard->Hide();
}

// Retail: 0x004bedc0
void CTradeEquipListLine::Show()
{
    IconFrame->Show();
    IconFrame->Enable();
    IconMesh->Show();
    IconMesh->Enable();
    InfoFrame->Show();
    HealthBar->Show();
    ItemName->Show();
    ItemCount->Show();
    if (InfoCard != nullptr)
        InfoCard->Hide();
}

// Retail: 0x004bee70
void CTradeEquipListLine::SetHighlight(bool on)
{
    unsigned char const bits = BUTTON_LIGHT_WHILE_PRESSED | BUTTON_PULSE_WHEN_HOVERED;
    IconFrame->SetButtonOptionBits(WithBits(IconFrame->GetButtonOptionBits(), bits, on));
    InfoFrame->SetButtonOptionBits(WithBits(InfoFrame->GetButtonOptionBits(), bits, on));
}

void CTradeEquipListLine::SetFrameBits(unsigned char bits, bool on)
{
    IconFrame->SetButtonBits(WithBits(IconFrame->GetButtonBits(), bits, on));
    InfoFrame->SetButtonBits(WithBits(InfoFrame->GetButtonBits(), bits, on));
}

void CTradeEquipListLine::UpdateDrawLayer()
{
    unsigned layer = TRADE_ROW_DRAW_LAYER;
    if ((IconFrame->GetButtonBits() & BUTTON_SELECTED) != 0)
        layer = TRADE_SELECTED_ROW_DRAW_LAYER;
    else if ((IconFrame->GetButtonBits() & BUTTON_HOVERED) != 0)
        layer = TRADE_HOVERED_ROW_DRAW_LAYER;
    IconFrame->DrawLayer = layer;
    IconMesh->DrawLayer = layer;
    InfoFrame->DrawLayer = layer;
    HealthBar->DrawLayer = layer;
    ItemCount->DrawLayer = layer;
    if (InfoCard != nullptr)
        InfoCard->DrawLayer = layer;
}

// Retail: 0x004bef00
void CTradeEquipListLine::SetItem(EquipDesc* newItem)
{
    Show();

    if (newItem->ArchID == CREDITS_ARCH_ID)
    {
        IconMesh->SetMesh(CREDITS_ICON_MESH, nullptr);
        ItemName->SetTextIDs(IDS_CREDITS_DOLLAR);
        if (InfoCard != nullptr)
            InfoCard->Hide();
        HealthBar->SetUsed(0.0f);
    }
    else
    {
        CacheString mesh;
        CacheString material;
        mesh.Clear();
        material.Clear();
        int idsName = 0;
        int idsInfo;
        GetTradeItemVisuals(newItem, &mesh, &material, &idsName, &idsInfo, false);
        if (mesh.Value != nullptr)
            IconMesh->SetMesh(mesh.Value, material.Value);
        ItemName->SetTextIDs(idsName);
        // In whole percent.
        HealthBar->SetUsed((float)(int)(newItem->Health * 100.0));
    }

    wchar_t countText[58];
    swprintf(countText, _countof(countText), COUNT_FORMAT, newItem->Count);
    ItemCount->SetText(countText);

    Item = newItem;
    SetFrameBits(BUTTON_SELECTED, HasTradeMark(newItem));
    UpdateDrawLayer();
    InUse = true;
}

// Retail: 0x004bf120
CTradeEquipList::CTradeEquipList(CWinControl* newParent, char const* rowsHP,
                                 char const* scrollBackHP, char const* scrollUpHP,
                                 char const* scrollDownHP, char const* thumbTopHP,
                                 char const* thumbBottomHP, int newVisibleRows,
                                 bool newInfoCard, bool newHighlight)
    : ScrollBar(nullptr)
    , Parent(newParent)
    , TopIndex(0)
    , VisibleRows(newVisibleRows)
    , SelectedItem(nullptr)
    , InfoCard(newInfoCard)
    , SelectMode(false)
    , Highlight(newHighlight)
    , CargoVolume(0.0)
{
    CreditsTemplate.SetCount(0);

    Transform xform;
    TransformSetIdentity(xform);
    Parent->GetHardpointTransform(rowsHP, &xform);
    Vector rowAt = xform.translation;

    CTradeEquipListLine* line = new CTradeEquipListLine(this);
    line->Init(Parent, &rowAt);
    Lines.insert(Lines.end(), line);

    float rowHeight;
    if (line->InfoFrame != nullptr)
        rowHeight = line->InfoFrame->HalfExtents.y + line->InfoFrame->HalfExtents.y;
    else
        rowHeight = 0.0f;

    if (VisibleRows > 1)
    {
        for (int row = VisibleRows - 1; row != 0; --row)
        {
            rowAt.y = rowAt.y - rowHeight;
            line = new CTradeEquipListLine(this);
            line->Init(Parent, &rowAt);
            Lines.insert(Lines.end(), line);
        }
    }

    char const* const backMesh = (VisibleRows == TRANSFER_LIST_ROWS) ? TRANSFER_SCROLL_BAR_MESH : INVENTORY_SCROLL_BAR_MESH;
    Vector thumbMouse = {0.01f, 0.018f, 0.0f};
    Vector thumbOffset1 = {0.0f, 0.0f, 0.0f};
    Vector thumbOffset0 = {0.0f, 0.0f, 0.0f};
    Vector prevMouse = {0.012f, 0.009f, 0.0f};
    Vector prevOffset = {0.0f, 0.0f, 0.0f};
    Vector nextMouse = {0.012f, 0.009f, 0.0f};
    Vector nextOffset = {0.0f, 0.0f, 0.0f};
    Vector backMouse = {0.01f, 0.14f, 0.0f};
    Vector backOffset = {0.0f, 0.0f, 0.0f};
    FormatTradeWidgetName("ScrollBar");
    ScrollBar = Parent->CreateScrollControl(
        g_TradeWidgetName, backMesh, &backOffset, scrollBackHP, &backMouse, true, DOWN_ARROW_MESH,
        &nextOffset, scrollDownHP, &nextMouse, false, UP_ARROW_MESH, &prevOffset, scrollUpHP,
        &prevMouse, false, SCROLL_HANDLE_MESH, &thumbOffset0, &thumbOffset1, thumbTopHP,
        thumbBottomHP, &thumbMouse, false, 0, 0, VisibleRows, false, false);
    ScrollBar->SetOwnerData(this);

    Refresh();
}

// Retail: 0x004bf540
CTradeEquipList::~CTradeEquipList()
{
    for (CTradeEquipListLine* const line : Lines)
        delete line;
    Lines.clear();
}

// Retail: 0x004bf620
int CTradeEquipList::SetMoney(int count)
{
    EquipDesc* credits = Items.TraverseEquipmentType(CREDITS_ARCH_ID, nullptr);
    if (credits != nullptr)
    {
        if (count == 0)
        {
            // The id is read before its entry is erased.
            unsigned short const creditsID = credits->ID;
            std::list<EquipDesc>::iterator it = Items.begin();
            while (it != Items.end())
            {
                if (it->ID == creditsID)
                    it = Items.Erase(it);
                else
                    ++it;
            }
        }
        else
        {
            credits->SetCount(count);
        }
    }
    else if (count != 0)
    {
        Items.Add(CreditsTemplate);
        credits = Items.TraverseEquipmentType(CREDITS_ARCH_ID, nullptr);
        if (credits != nullptr)
            credits->SetCount(count);
    }

    CreditsTemplate.SetCount(count);
    Refresh();
    return count;
}

void CTradeEquipList::UpdateScrollRange()
{
    int range = (int)Items.Count() - VisibleRows;
    if (range < 0)
        range = 0;
    ScrollBar->SetScrollRange(0, range);
}

void CTradeEquipList::AddItem(EquipDesc const& item)
{
    EquipDesc copy(item);
    SetTradeMark(&copy, false);
    Items.AddEquipmentItem(copy, ArchIsCombinable(copy.ArchID));
    CargoVolume = Items.GetCargoSpaceOccupied();
    UpdateScrollRange();
    Refresh();
}

EquipDesc* CTradeEquipList::RemoveItem(unsigned short id, int count)
{
    Items.RemoveEquipmentItem(id, count);
    CargoVolume = Items.GetCargoSpaceOccupied();
    UpdateScrollRange();
    Refresh();
    return Items.FindEquipmentItem(id);
}

// Retail: 0x004bf720
void CTradeEquipList::Rebuild()
{
    EquipDescList& playerList = GetPlayerEquipDescList();
    Items.Clear();

    if (GetPlayerCredits() != 0)
    {
        CreditsTemplate.SetCount((int)GetPlayerCredits());
        Items.Add(CreditsTemplate);
    }

    // Only cargo that is not mounted and not part of a mission.
    for (EquipDesc const& desc : playerList)
    {
        if (desc.Equipped || desc.Mission)
            continue;
        Items.Add(desc);
    }

    Refresh();
    UpdateScrollRange();
}

// Retail: 0x004bf850
void CTradeEquipList::Refresh()
{
    size_t const size = Items.Count();

    std::list<EquipDesc>::iterator node =
        ListNodeAt(Items, CircularListPosition(size, TopIndex));
    size_t row = 0;
    if (row == Lines.size())
        return;
    while (node != Items.end())
    {
        CTradeEquipListLine* const line = Lines[row];
        line->SetItem(&*node);
        if (SelectMode)
        {
            // Credits have no info card.
            line->Hide();
            line->IconFrame->Show();
            line->IconMesh->Show();
            line->HealthBar->Show();
            if (line->Item != nullptr && line->Item->ArchID == CREDITS_ARCH_ID)
            {
                line->IconFrame->Disable();
                line->IconMesh->Disable();
            }
            line->SetHighlight(true);
        }
        else
        {
            line->SetHighlight(Highlight);
        }
        ++node;
        ++row;
        if (row == Lines.size())
            break;
    }

    for (; row < Lines.size(); ++row)
    {
        CTradeEquipListLine* const line = Lines[row];
        line->IconMesh->SetMesh(ITEM_VIEW_MESH, nullptr);
        line->ItemName->SetTextIDs(NO_TEXT);
        line->ItemCount->SetTextIDs(NO_TEXT);
        line->InUse = false;
        line->Hide();
    }
}
