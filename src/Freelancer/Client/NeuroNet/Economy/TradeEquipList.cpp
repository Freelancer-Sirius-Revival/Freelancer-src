// The trade window's item rows and lists: creating the rows, scrolling and selecting, and filling
// them from an EquipDescList. Declared in TradeEquipList.h.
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

#include <stdint.h>
#include <stdio.h>
#include <wchar.h>

char g_TradeWidgetName[0x400];
int g_TradeWidgetNameCounter = 0;

// Helpers local to this file.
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

    // The bits of bits under mask merged into old (the ButtonControl flag bytes):
    // ((bits ^ old) & mask) ^ old.
    unsigned char MergeBits(unsigned char old, unsigned char bits, unsigned char mask)
    {
        return (unsigned char)(((bits ^ old) & mask) ^ old);
    }

    uintptr_t PointerArg(void const* pointer)
    {
        return reinterpret_cast<uintptr_t>(pointer);
    }

    int PointerField(void const* pointer)
    {
        return (int)reinterpret_cast<intptr_t>(pointer);
    }

    // Count steps from the first node around the circular list. The
    // head sentinel sits after the last item and before the first. Position size is the head.
    size_t CircularListPosition(size_t size, int steps)
    {
        if (steps <= 0)
            return 0;
        return (size_t)steps % (size + 1);
    }

    // The node at a CircularListPosition result: position forward steps from the first node.
    // Position size is the head sentinel, end() here.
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

// Rows prefer the icon, cards the shop model. A missing archetype and good leave both IDs alone.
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
            Archetype::CliVc6Vector<Archetype::CliMaterialPathPair> const* const paths =
                Archetype::CliObjMaterialPaths(companion);
            if (paths->Begin != nullptr && paths->End - paths->Begin != 0)
                outMaterial->Value = paths->Begin->Path;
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
                Archetype::CliVc6Vector<Archetype::CliMaterialPathPair> const* const paths =
                    Archetype::CliObjMaterialPaths(companion);
                if (paths->Begin != nullptr && paths->End - paths->Begin != 0)
                    outMaterial->Value = paths->Begin->Path;
            }
        }
    }

    *outIDsName = good->IDsName;
    *outIDsInfo = good->IDsInfo;
}

// ---------------------------------------------------------------------------------------------
// CTradeEquipListLine
// ---------------------------------------------------------------------------------------------

CTradeEquipListLine::CTradeEquipListLine(CTradeEquipList* newOwner)
    : Owner(newOwner)
    , Item(nullptr)
{
    // The widget pointers are set by Init; InUse is left unset.
}

// Retail: 0x004be7c0
CTradeEquipListLine::~CTradeEquipListLine()
{
    // The widgets are children of the parent control and are not touched.
}

// Retail: 0x004be7e0
void CTradeEquipListLine::Init(CWinControl* parent, Vector const* position)
{
    // Base is the position moved 0.029 right.
    Vector base;
    base.x = position->x + 0.029f;
    base.y = position->y;
    base.z = position->z;
    Vector zero;
    Vector at;

    if (Owner != nullptr && Owner->HasInfoCard() != 0)
    {
        // The "?" button, created hidden and above everything else.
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
        InfoCard->HitPriority = 1000;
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

    // The item frame, always drawn tinted (SetGlow).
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
    IconFrame->SetGlow(1);
    IconFrame->HalfExtentsFromMesh();

    // The icon at the same place, a StaticControl.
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

    // The health bar straight from the factory (no Init, no null test).
    FormatTradeWidgetName("CargoBar");
    HealthBar = static_cast<CCargoBarControl*>(
        WinFactoryCreate(g_TradeWidgetName, "CargoBarControl", parent, nullptr));
    HealthBar->HalfExtents = {0.0264f, 0.0032f, 0.0f};
    HealthBar->SetHorizontal(1);
    HealthBar->Offset = {base.x - 0.176f, base.y - 0.0272f, base.z};
    HealthBar->SetCapacity(100.0f);
    HealthBar->SetUsed(100.0f);
    HealthBar->SetColor(0x00, 0xc8, 0x00, 0xff);
    HealthBar->SetProperty(WIN_PROP_RENDER_FLAGS, RENDER_ARG_NO_WIRE_RENDER, 0);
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
    // The info card is hidden, not shown.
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
void CTradeEquipListLine::SetHighlight(unsigned char on)
{
    unsigned char const lightWhilePressed = (unsigned char)(on << 2);
    unsigned char const pulseWhenHovered = (unsigned char)(on << 3);
    IconFrame->SetButtonOptionBits(
        MergeBits(IconFrame->GetButtonOptionBits(), lightWhilePressed, BUTTON_LIGHT_WHILE_PRESSED));
    IconFrame->SetButtonOptionBits(
        MergeBits(IconFrame->GetButtonOptionBits(), pulseWhenHovered, BUTTON_PULSE_WHEN_HOVERED));
    InfoFrame->SetButtonOptionBits(
        MergeBits(InfoFrame->GetButtonOptionBits(), lightWhilePressed, BUTTON_LIGHT_WHILE_PRESSED));
    InfoFrame->SetButtonOptionBits(
        MergeBits(InfoFrame->GetButtonOptionBits(), pulseWhenHovered, BUTTON_PULSE_WHEN_HOVERED));
}

// Borrow the list entry and use its Cached byte to select both frames. Archetype zero means credits.
// Retail: 0x004bef00
void CTradeEquipListLine::SetItem(EquipDesc* newItem)
{
    Show();

    if (newItem->ArchID == 0)
    {
        // Credits.
        IconMesh->SetProperty(WIN_PROP_MESH, PointerArg(CREDITS_ICON_MESH), 0);
        ItemName->SetProperty(TEXT_PROP_SET_IDS, IDS_CREDITS_DOLLAR, 0);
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
            IconMesh->SetProperty(WIN_PROP_MESH, PointerArg(mesh.Value), PointerArg(material.Value));
        ItemName->SetProperty(TEXT_PROP_SET_IDS, (uintptr_t)idsName, 0);
        // Truncated to an int percentage.
        HealthBar->SetUsed((float)(
            (int)((double)newItem->Health * 100.0)));
    }

    wchar_t countText[58];
    swprintf(countText, 58, COUNT_FORMAT, newItem->Count);
    ItemCount->SetProperty(TEXT_PROP_SET_TEXT, PointerArg(countText), 0);

    // The entry's Cached is the trade selection: its bit 0 becomes bit 6 of both frames'
    // button bits; any non-zero value lifts the row to draw layer 2, else a hovered item
    // frame (BUTTON_HOVERED) lifts it to 1. The name text keeps its layer.
    Item = newItem;
    unsigned char const selection = newItem->Cached;
    unsigned char const selectedBit = (unsigned char)(selection << 6);
    IconFrame->SetButtonBits(MergeBits(IconFrame->GetButtonBits(), selectedBit, BUTTON_SELECTED));
    InfoFrame->SetButtonBits(MergeBits(InfoFrame->GetButtonBits(), selectedBit, BUTTON_SELECTED));

    unsigned layer;
    if (selection != 0)
        layer = 2;
    else if ((IconFrame->GetButtonBits() & BUTTON_HOVERED) != 0)
        layer = 1;
    else
        layer = 0;
    IconFrame->DrawLayer = layer;
    IconMesh->DrawLayer = layer;
    InfoFrame->DrawLayer = layer;
    HealthBar->DrawLayer = layer;
    ItemCount->DrawLayer = layer;
    if (InfoCard != nullptr)
        InfoCard->DrawLayer = layer;
    InUse = 1;
}

// ---------------------------------------------------------------------------------------------
// CTradeEquipList
// ---------------------------------------------------------------------------------------------

// Retail: 0x004bf120
CTradeEquipList::CTradeEquipList(CWinControl* newParent, char const* rowsHP,
                                 char const* scrollBackHP, char const* scrollUpHP,
                                 char const* scrollDownHP, char const* thumbTopHP,
                                 char const* thumbBottomHP, int newVisibleRows,
                                 unsigned char newInfoCard, unsigned char newHighlight)
    : ScrollBar(nullptr)
    , Parent(newParent)
    , TopIndex(0)
    , VisibleRows(newVisibleRows)
    , SelectedItem(nullptr)
    , InfoCard(newInfoCard)
    , SelectMode(0)
    , Highlight(newHighlight)
    , CargoVolume(0.0)
{
    CreditsTemplate.SetCount(0);

    // The first row at the translation of the parent's rowsHP hardpoint (an identity transform
    // when it has none).
    Transform xform;
    TransformSetIdentity(xform);
    Parent->GetHardpointTransform(rowsHP, &xform);
    Vector rowAt = xform.translation;

    CTradeEquipListLine* line = new CTradeEquipListLine(this);
    line->Init(Parent, &rowAt);
    Lines.insert(Lines.end(), line);

    // The row pitch is the first info frame's full height.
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

    // Four rows is the transfer list's bar, anything else the inventory's.
    char const* const backMesh = (VisibleRows == 4) ? TRANSFER_SCROLL_BAR_MESH : INVENTORY_SCROLL_BAR_MESH;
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

    Refresh(-1);
}

// Retail: 0x004bf540
CTradeEquipList::~CTradeEquipList()
{
    for (size_t index = 0; index < Lines.size(); ++index)
    {
        if (Lines[index] != nullptr)
            delete Lines[index];
    }
    Lines.clear();
}

// Setting credits to zero removes all entries with that ID. Return the new amount.
// Retail: 0x004bf620
int CTradeEquipList::SetMoney(int count)
{
    EquipDesc* credits = Items.TraverseEquipmentType(0, nullptr);
    if (credits != nullptr)
    {
        if (count == 0)
        {
            // Every entry with the credits entry's id goes. The original keeps comparing against
            // the freed node; here its id is read once.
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
        credits = Items.TraverseEquipmentType(0, nullptr);
        if (credits != nullptr)
            credits->SetCount(count);
    }

    CreditsTemplate.SetCount(count);
    Refresh(-1);
    return count;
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

    // Cargo only -- nothing mounted, nothing from a mission.
    for (std::list<EquipDesc>::const_iterator it = playerList.begin();
         it != playerList.end(); ++it)
    {
        EquipDesc const& desc = *it;
        if (desc.Equipped || desc.Mission)
            continue;
        Items.Add(desc);
    }

    Refresh(-1);

    int range = (int)Items.Count() - VisibleRows;
    if (range < 0)
        range = 0;
    ScrollBar->SetProperty(SCROLL_PROP_SET_RANGE, 0, (uintptr_t)range);
}

// A negative index updates the whole page. An open card leaves only icons, frames and health bars.
// Retail: 0x004bf850
void CTradeEquipList::Refresh(int index)
{
    size_t const size = Items.Count();

    if (index < 0)
    {
        std::list<EquipDesc>::iterator node =
            ListNodeAt(Items, CircularListPosition(size, TopIndex));
        size_t row = 0;
        if (row == Lines.size())
            return;
        while (node != Items.end())
        {
            CTradeEquipListLine* const line = Lines[row];
            line->SetItem(&*node);
            if (SelectMode != 0)
            {
                // Only the frame, icon and bar; credits greyed out.
                line->Hide();
                line->IconFrame->Show();
                line->IconMesh->Show();
                line->HealthBar->Show();
                if (line->Item != nullptr && line->Item->ArchID == 0)
                {
                    line->IconFrame->Disable();
                    line->IconMesh->Disable();
                }
                line->SetHighlight(1);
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

        // The rows past the end of the list are blanked and hidden.
        for (; row < Lines.size(); ++row)
        {
            CTradeEquipListLine* const line = Lines[row];
            line->IconMesh->SetProperty(WIN_PROP_MESH, PointerArg(ITEM_VIEW_MESH), 0);
            line->ItemName->SetProperty(TEXT_PROP_SET_IDS, 0, 0);
            line->ItemCount->SetProperty(TEXT_PROP_SET_IDS, 0, 0);
            line->InUse = 0;
            line->Hide();
        }
        return;
    }

    // One item, when its row is on screen. Every caller passes -1, so this path never runs; in
    // the original an index at or past the end reaches the list's head node.
    int const row = index - TopIndex;
    if (row >= VisibleRows || row < 0)
        return;
    std::list<EquipDesc>::iterator const node =
        ListNodeAt(Items, CircularListPosition(size, index));
    // The original throws "invalid vector<T> subscript" for a bad row, as at() does.
    Lines.at((size_t)row)->SetItem(&*node);
    if (SelectMode != 0)
    {
        CTradeEquipListLine* const line = Lines.at((size_t)row);
        line->Hide();
        line->IconFrame->Show();
        line->IconMesh->Show();
        line->HealthBar->Show();
        if (line->Item != nullptr && line->Item->ArchID == 0)
        {
            line->IconFrame->Disable();
            line->IconMesh->Disable();
        }
        line->SetHighlight(1);
        return;
    }
    Lines.at((size_t)row)->SetHighlight(Highlight);
}
