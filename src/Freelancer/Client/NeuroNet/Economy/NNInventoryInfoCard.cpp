// The info card of the inventory window.
//
// Retail: freelancer.exe, class NN_Inventory.

#include "NNInventoryInternal.h"

#include "NNCommodityByBase.h"
#include "DealerEquipStats.h"
#include "Common/Fonts/IDsRdl.h"
#include "Network/LoginMgr.h"              // g_Server
#include "NNDealer.h"
#include "Interface/Controls/RichDisplay.h"
#include "Interface/Controls/ShipViewControl.h"
#include "Interface/Win3D.h"
#include "NeuroNet/TextPane.h"
#include "NeuroNet/TextStyles.h"
#include "Interface/Controls/NNStaticControl.h"
#include "Common/DecompExtended.h"

#include "EngBase/EngBase.h"

#include "Common/Archetype.h"
#include "Common/EqObjArchetype.h"
#include "Common/GoodList.h"
#include "Server/Pub.h"
#include "Common/INIReader.h"
#include "Resources/StringIDs.h"

#include <wchar.h>

namespace
{
    constexpr unsigned IDS_ITEM_INFOCARD = 0x388;            // "ITEM INFOCARD"
} // namespace

void CNNInventory::SetInfoCardPanes(CRichTextWin* facts, CRichTextWin* stats, CRichTextWin* values)
{
    m_InfoCardFacts = facts;
    m_InfoCardStats = stats;
    m_InfoCardValues = values;
}

// Retail: 0x0047e9e0
void CNNInventory::ClearInfoCard()
{
    if (m_InfoCardInfo != nullptr && m_DealerMode)
    {
        m_InfoCardInfo->SetScrollOrigin(0, 0);
        m_InfoCardInfo->ClearContent();
    }

    if (Dealer != nullptr && Dealer->m_InfoCardInfo != nullptr)
    {
        Dealer->m_InfoCardInfo->SetScrollOrigin(0, 0);
        Dealer->m_InfoCardInfo->ClearContent();
    }

    if (m_InfoCardFacts != nullptr)
    {
        m_InfoCardFacts->SetScrollOrigin(0, 0);
        m_InfoCardFacts->ClearContent();
        m_InfoCardStats->SetScrollOrigin(0, 0);
        m_InfoCardStats->ClearContent();
        m_InfoCardValues->SetScrollOrigin(0, 0);
        m_InfoCardValues->ClearContent();
    }

    m_ShownInfoArchID = NO_ARCHETYPE_ID;
    if (Dealer != nullptr)
        Dealer->m_ShownInfoArchID = NO_ARCHETYPE_ID;
}

namespace
{
    void AppendBodyIDs(RenderDisplayList& text, unsigned ids)
    {
        text.Append(CStyleNode(TEXT_STYLE_BODY));
        LoadIDsIntoRdl(ids, text);
    }

    // These classes have three panes: text, labels and values.
    bool HasStatTable(Archetype::AClassType classType)
    {
        switch (classType)
        {
        case Archetype::A_CLASS_SHIELD_GENERATOR:
        case Archetype::A_CLASS_THRUSTER:
        case Archetype::A_CLASS_GUN:
        case Archetype::A_CLASS_MINE_DROPPER:
        case Archetype::A_CLASS_COUNTER_MEASURE_DROPPER:
        case Archetype::A_CLASS_REPAIR_KIT:
        case Archetype::A_CLASS_SHIELD_BATTERY:
        case Archetype::A_CLASS_MUNITION:
        case Archetype::A_CLASS_MINE:
        case Archetype::A_CLASS_COUNTER_MEASURE:
            return true;
        default:
            return false;
        }
    }
} // namespace

// The partner fills the shared info card again.
void CNNInventory::ClearPartnerShownInfo()
{
    if (Dealer != nullptr)
    {
        Dealer->m_ShownInfoArchID = NO_ARCHETYPE_ID;
        Dealer->m_ShownInfoIDs = 0;
    }
    if (m_DealerMode)
    {
        CNNInventory* const partner = static_cast<CNNDealer*>(this)->Inventory;
        partner->m_ShownInfoArchID = NO_ARCHETYPE_ID;
        partner->m_ShownInfoIDs = 0;
    }
}

// A window without panes changes the title of its card. Without a ship it has no title.
void CNNInventory::ShowSingleInfoCard(unsigned titleIDs)
{
    if (m_InfoCardFacts != nullptr)
    {
        m_InfoCardFacts->HideAndDeactivate();
        m_InfoCardStats->HideAndDeactivate();
        m_InfoCardValues->HideAndDeactivate();
        m_InfoCardInfo->ShowAndActivate();
    }
    else if (m_InfoCardTitle != nullptr)
    {
        m_InfoCardTitle->SetTextIDs(titleIDs);
    }
}

void CNNInventory::ShowInfoCardPanes()
{
    m_InfoCardFacts->ShowAndActivate();
    m_InfoCardStats->ShowAndActivate();
    m_InfoCardValues->ShowAndActivate();
    if (m_InfoCardInfo != nullptr)
        m_InfoCardInfo->HideAndDeactivate();
}

// With 0 only the partner forgets what it showed.
void CNNInventory::ShowTextInfoCard(unsigned ids)
{
    ClearPartnerShownInfo();
    if (m_ShownInfoIDs == ids)
        return;
    m_ShownInfoIDs = ids;
    if (ids == 0)
        return;

    RenderDisplayList text;
    AppendBodyIDs(text, m_ShownInfoIDs);

    if (m_InfoCardInfo == nullptr)
        return;
    ShowSingleInfoCard(IDS_ITEM_INFOCARD);
    SetPaneContent(m_InfoCardInfo, text);
}

void CNNInventory::ShowShipPanes(const Archetype::CShipArchetype& shipArch)
{
    RenderDisplayList facts;
    AppendBodyIDs(facts, (unsigned)shipArch.IDsInfo1);
    ShowInfoCardPanes();
    SetPaneContent(m_InfoCardFacts, facts);

    RenderDisplayList stats;
    AppendBodyIDs(stats, (unsigned)shipArch.IDsInfo2);
    SetPaneContent(m_InfoCardStats, stats);

    RenderDisplayList values;
    AppendBodyIDs(values, (unsigned)shipArch.IDsInfo3);
    SetPaneContent(m_InfoCardValues, values);
}

void CNNInventory::ShowEquipmentPanes(GameArchetypeID archID, const RenderDisplayList& info)
{
    ShowInfoCardPanes();
    SetPaneContent(m_InfoCardFacts, info);

    RenderDisplayList labels;
    labels.Append(CStyleNode(TEXT_STYLE_CARD_TITLE));
    LoadIDsIntoRdl(IDS_INVENTORY_STATS, labels);
    AppendTextMaybeXMLRdl(L"\n", (unsigned)wcslen(L"\n"), labels, false);
    labels.Append(CStyleNode(TEXT_STYLE_BODY));
    BuildDealerEquipmentStatText(labels, archID, true, false);
    SetPaneContent(m_InfoCardStats, labels);

    RenderDisplayList values;
    values.Append(CStyleNode(TEXT_STYLE_BODY));
    AppendTextMaybeXMLRdl(L"\n", (unsigned)wcslen(L"\n"), values, false);
    BuildDealerEquipmentStatText(values, archID, false, true);
    SetPaneContent(m_InfoCardValues, values);
}

// The inventory and the dealer share the card, so each forgets what the other has replaced.
// Retail: 0x0047ba90
void CNNInventory::ShowInfoCard(GameArchetypeID archID, unsigned ids)
{
    if (m_QuantityControl[JETTISON_TITLE] != nullptr && m_QuantityControl[JETTISON_TITLE]->HasFlag(WIN3D_VISIBLE))
        return;

    if (m_InfoCardInfo == nullptr && Dealer != nullptr)
        m_InfoCardInfo = Dealer->m_InfoCardInfo;

    if (archID == NO_ARCHETYPE_ID)
    {
        m_ShownInfoArchID = NO_ARCHETYPE_ID;
        ShowTextInfoCard(ids);
        return;
    }

    if (m_ShownInfoArchID == archID)
        return;
    m_ShownInfoArchID = archID;
    m_ShownInfoIDs = 0;
    ClearPartnerShownInfo();

    int idsName = 0;
    int idsFirst = 0;
    int idsSecond = 0;
    bool tradeText = false;

    if (m_ShowShipInfoCard)
    {
        const Archetype::CShipArchetype* const shipArch = Archetype::GetShip(archID);
        if (shipArch != nullptr)
        {
            idsFirst = shipArch->IDsInfo1;
            idsName = shipArch->IDsName;
            idsSecond = shipArch->IDsInfo;

            if ((m_DealerMode || Dealer != nullptr) && m_InfoCardFacts != nullptr)
            {
                ShowShipPanes(*shipArch);
                return;
            }
        }
    }
    else
    {
        const Archetype::CEquipmentArchetype* const equip = Archetype::GetEquipment(archID);
        const CGoodInfo* const good = GoodList::FindByArchetype(archID);
        if (good != nullptr)
        {
            // HP_TYPE_COMMODITY stands for an item without a hardpoint. Both out-values are
            // ignored.
            const Archetype::CEquipmentArchetype* outWeapon = nullptr;
            const Archetype::CEquipmentArchetype* outShield = nullptr;
            tradeText = ShipViewEquipmentHPClass(archID, &outWeapon, &outShield) == HP_TYPE_COMMODITY;
            idsName = good->IDsName;
            idsFirst = good->IDsInfo;
        }
        else if (equip != nullptr)
        {
            idsName = equip->IDsName;
            idsFirst = equip->IDsInfo;
        }
    }

    if (m_InfoCardInfo == nullptr)
        return;

    RenderDisplayList card;
    card.Append(CStyleNode(TEXT_STYLE_BODY));
    if (idsFirst != 0)
        LoadIDsIntoRdl((unsigned)idsFirst, card);
    if (idsSecond != 0)
        LoadIDsIntoRdl((unsigned)idsSecond, card);

    if (!m_ShowShipInfoCard && m_InfoCardFacts != nullptr)
    {
        const Archetype::CEquipmentArchetype* const equip = Archetype::GetEquipment(archID);
        if (equip != nullptr && HasStatTable(equip->GetClassType()))
        {
            ShowEquipmentPanes(archID, card);
            return;
        }
    }

    ShowSingleInfoCard(m_ShowShipInfoCard ? IDS_SHIP_INFOCARD : IDS_ITEM_INFOCARD);

    if (tradeText && (m_DealerMode || Dealer != nullptr))
    {
        AppendCommodityTradeReport(&card, archID);
    }
    else if (!m_ShowShipInfoCard)
    {
        BuildDealerEquipmentStatText(card, archID, true, true);
    }

    SetPaneContent(m_InfoCardInfo, card);
}
