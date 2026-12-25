// The information window, and the lists of a base's goods, which the nav map also shows.
//
// Retail: freelancer.exe, class NN_Help.

#include "NNHelp.h"

#include "NeuroNet/NNArrivalText.h"
#include "NeuroNet/TextStyles.h"
#include "NeuroNet/Missions/BestPath.h"
#include "Core/Player.h"
#include "NeuroNet/Economy/BaseMarket.h"
#include "Space/Objects/GameObj.h"
#include "Common/Loot.h"
#include "Space/Objects/ClientObjDB.h"
#include "Space/HUD/HUD_Core.h"
#include "Space/HUD/HUDTarget.h"
#include "Space/HUD/HUD_Waypoint.h"
#include "Common/Fonts/IDsRdl.h"
#include "Common/Fonts/IDsStrings.h"
#include "NeuroNet/Economy/InfocardMap.h"
#include "GameFlow/LocationController.h"
#include "Common/MiscUtil.h"
#include "Space/Environment/MissionCreatedSolars.h"
#include "NNModal.h"
#include "NeuroNet/NavMap/NNNavMap.h"
#include "Interface/Controls/NNButtonControl.h"
#include "Interface/Controls/NNTextControl.h"
#include "Space/PlayerBehavior.h"
#include "Interface/Controls/RichDisplay.h"
#include "Space/Environment/StarSys.h"
#include "Interface/Win3D.h"
#include "Interface/WinFactory.h"

#include "Common/Archetype.h"
#include "Common/Object.h"
#include "Common/GoodList.h"
#include "Common/IObjInspectImpl.h"
#include "Common/FLIDMaker.h"
#include "Common/Reputation.h"
#include "Common/Universe.h"
#include "Common/DecompExtended.h"
#include "Resources/StringIDs.h"
#include "Server/Pub.h"
#include "Space/PlayerSpawn.h"
#include "Common/Solar.h"

#include <algorithm>
#include <list>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>
#include <wchar.h>
#include <windows.h>

namespace
{
    CWinfactory<CNNHelp> s_NNHelpFactory("NN_Help");

    const char INFO_WINDOW_MESH[] = "Interface\\NeuroNet\\Inventory\\CHAR_infowindow.cmp";
    const char CLOSE_BUTTON_MESH[] = "Interface\\NeuroNet\\Inventory\\x.3db";

    const wchar_t LINE_BREAK[] = L"\n";
    const wchar_t DOUBLE_LINE_BREAK[] = L"\n\n";
    const wchar_t EMPTY_PARAGRAPH[] = L"<RDL><TEXT><PARA/></TEXT></RDL>";
    const wchar_t ITEM_TAIL[] = L"\n     ";
    const wchar_t PRICE_LEAD[] = L" ";

    // [Waypoint] player_waypoint_label_ids.
    int s_PlayerWaypointLabelIDs = IDS_PLAYER_WAYPOINT;
    // [InfoCard] base_commodities, base_equipment and base_ships.
    bool s_InfoCardBaseCommodities = true;
    bool s_InfoCardBaseEquipment = true;
    bool s_InfoCardBaseShips = true;

    const DecompExtended::Key INFO_CARD_KEYS[] = {
        DecompExtended::Int("Waypoint", "player_waypoint_label_ids", &s_PlayerWaypointLabelIDs,
                          IDS_PLAYER_WAYPOINT, DecompExtended::SIDE_CLIENT, "string id",
                          "String ID of the text before the number of a player waypoint in its "
                          "information text.")
            .Range(0.0, 1048575.0),
        DecompExtended::Bool("InfoCard", "base_commodities", &s_InfoCardBaseCommodities, true,
                           DecompExtended::SIDE_CLIENT,
                           "Infocards in the information window and on the nav map list the "
                           "commodities that a visited base sells and buys."),
        DecompExtended::Bool("InfoCard", "base_equipment", &s_InfoCardBaseEquipment, true,
                           DecompExtended::SIDE_CLIENT,
                           "Infocards in the information window and on the nav map list the "
                           "equipment that a visited base sells."),
        DecompExtended::Bool("InfoCard", "base_ships", &s_InfoCardBaseShips, true,
                           DecompExtended::SIDE_CLIENT,
                           "Infocards in the information window and on the nav map list the "
                           "ships that a visited base sells."),
    };

    DecompExtended::Registration s_InfoCardKeysRegistration(INFO_CARD_KEYS);

    // The target from the opening of the window.
    WorldObjectID s_NNHelpPendingTargetID = NO_OBJECT_ID;
    bool s_NNHelpPendingTarget = false;

    // The group fc_uk_grp is shown as "None", not as a blank (CB-139).
    unsigned FactionNameIDs(unsigned group)
    {
        if (group == IDS_SHORT_NAME_BLANK)
            return IDS_NONE;
        return group;
    }

    void AppendText(RenderDisplayList& card, const std::wstring& text)
    {
        AppendTextMaybeXMLRdl(text.c_str(), (unsigned)text.size(), card, false);
    }

    // The title and the indent of the first item.
    void AppendSectionTitle(RenderDisplayList& card, unsigned titleIDs)
    {
        card.Append(CStyleNode(TEXT_STYLE_CARD_TITLE));
        AppendText(card, LINE_BREAK);
        LoadIDsIntoRdl(titleIDs, card);
        card.Append(CStyleNode(TEXT_STYLE_BODY));
        AppendText(card, ITEM_TAIL);
    }

    void AppendPricedItem(RenderDisplayList& card, unsigned nameIDs, float price)
    {
        LoadIDsIntoRdl(nameIDs, card);
        AppendText(card, PRICE_LEAD + GroupedNumberText((int)price, -1) + ITEM_TAIL);
    }

    // out is empty when there is no string.
    void IDsIntoOrEmpty(unsigned ids, wchar_t* out, int chars)
    {
        if (GetIDsStringWWithRawFallback(ids, out, chars) == 0)
            out[0] = L'\0';
    }

    // Without a percent sign.
    std::wstring PercentLine(int value)
    {
        return std::to_wstring(value) + LINE_BREAK;
    }

    // A waypoint always counts as known.
    unsigned char InfoVisitFlags(const CSimple* simple)
    {
        unsigned char visit = HUDObjectVisitFlags(simple);
        if ((simple->GetType() & OBJ_WAYPOINT) != 0)
            visit = (unsigned char)(visit | VISIT_SHOWN);
        return visit;
    }

    std::wstring PlayerWaypointNumberLine(int waypointIndex)
    {
        const PlayerWaypointRecord* const record = GetPlayerWaypoint(waypointIndex);
        const int number = record != nullptr ? record->AutoID : waypointIndex + 1;
        return L" " + std::to_wstring(number) + LINE_BREAK;
    }

    // The first numbered stop of the route, so that the waypoint of a random mission shows its
    // objective too.
    BestPathWaypoint* MissionWaypointStop(int waypointIndex)
    {
        for (int index = 0; BestPathWaypoint* const stop = BestPathGetWaypoint(index); ++index)
        {
            if ((stop->ObjectiveState & OBJECTIVE_STATE_MASK) == OBJECTIVE_STATE_NUMBERED)
                return stop;
        }
        return BestPathGetWaypoint(waypointIndex);
    }

    // An object of a mission uses the ids_info of MissionCreatedSolars.ini, found by base, then by
    // nickname. A solar without an info card uses that of its archetype, or else the name of the
    // archetype (CB-143).
    unsigned ObjectInfocard(const CEqObj* eqObj)
    {
        const int vibe = (int)eqObj->GetVibe();
        unsigned infocard = 0;
        if (IsObjectClass(eqObj, CObject::CLASS_SOLAR))
        {
            const CSolar* const solar = static_cast<const CSolar*>(eqObj);
            int missionInfo = 0;
            Vector position;
            if (solar->IsDynamic())
            {
                if (solar->IsBase() && FindMissionCreatedSolar(solar->GetBase(), &position, &missionInfo))
                    return (unsigned)missionInfo;
                if (FindMissionCreatedNonDockableSolar(solar->GetNickname().ID, &missionInfo))
                    return (unsigned)missionInfo;
            }
            else
            {
                Reputation::Vibe::GetInfocard(vibe, infocard);
                if (infocard != 0)
                    return infocard;
            }
            const Archetype::CSolarArchetype* const arch = solar->Solararch();
            if (arch == nullptr)
                return 0;
            return (unsigned)(arch->IDsInfo != 0 ? arch->IDsInfo : arch->IDsName);
        }
        Reputation::Vibe::GetInfocard(vibe, infocard);
        return infocard;
    }

    struct NNHelpNameSortRecord
    {
        const ClientMarketGood* Entry;
        wchar_t Name[64];
    };

    void AppendShipsForSale(RenderDisplayList& card, const ClientMarket& market)
    {
        AppendSectionTitle(card, IDS_SHIPS_FOR_SALE);
        std::list<const ClientMarketGood*> goods;
        ClientMarketCollectCategory(&market, &goods, GOOD_CATEGORY_SHIP);
        int listed = 0;
        for (const ClientMarketGood* const entry : goods)
        {
            // A package without a hull good or ship archetype is left out.
            const CGoodInfo* const package = GoodList::FindByID(entry->Info.GoodID);
            const CGoodInfo* const hull = GoodList::FindByID(package->HullGoodID);
            const Archetype::CShipArchetype* const ship =
                hull != nullptr ? Archetype::GetShip(hull->ShipArchID) : nullptr;
            if (ship == nullptr)
            {
                g_Fdump(FDUMP_WARNING,
                      "%s(%d) : *** WARNING: ship package %u has no hull good or ship archetype; "
                      "it is left out of the base's ship list\n",
                      __FILE__, __LINE__, (unsigned)entry->Info.GoodID);
                continue;
            }
            LoadIDsIntoRdl((unsigned)ship->IDsName, card);
            AppendText(card, ITEM_TAIL);
            ++listed;
        }
        if (listed == 0)
            LoadIDsIntoRdl(IDS_NONE_DASHED, card);
    }

    // Commodities in stock that cost at most their good_buy price.
    void AppendCommoditiesSelling(RenderDisplayList& card, const ClientMarket& market)
    {
        AppendSectionTitle(card, IDS_COMMODITIES_SELLING);
        std::list<const ClientMarketGood*> commodities;
        ClientMarketCollectCategory(&market, &commodities, GOOD_CATEGORY_COMMODITY);
        NNHelpSortGoodsByName(&commodities);
        int listed = 0;
        for (const ClientMarketGood* const entry : commodities)
        {
            if (entry->Stock <= 0)
                continue;
            const GameArchetypeID arch = Good2Arch(entry->Info.GoodID);
            const Archetype::CEquipmentArchetype* const equip = Archetype::GetEquipment(arch);
            const CGoodInfo* const info = GoodList::FindByArchetype(arch);
            const float price = ClientMarketGetPrice(&market, info->ID);
            if (price > info->GoodBuyPrice)
                continue;
            AppendPricedItem(card, (unsigned)equip->IDsName, price);
            ++listed;
        }
        if (listed == 0)
            LoadIDsIntoRdl(IDS_NONE_DASHED, card);
    }

    // Goods that the base buys for at least their good_sell price. The original also lists goods with
    // a price of 0.
    void AppendCommoditiesBuying(RenderDisplayList& card, const ClientMarket& market)
    {
        AppendSectionTitle(card, IDS_COMMODITIES_BUYING);
        const std::list<CGoodInfo*>* const allGoods = GoodListGet()->GetList();
        std::list<CGoodInfo*> candidates(allGoods->begin(), allGoods->end());
        int listed = 0;
        for (const CGoodInfo* const good : candidates)
        {
            if (good->ArchID == NO_ARCHETYPE_ID)
                continue;
            const Archetype::CEquipmentArchetype* const equip = Archetype::GetEquipment(good->ArchID);
            const CGoodInfo* const info = GoodList::FindByArchetype(good->ArchID);
            if (info->Price == 0.0f)
                continue;
            const float price = ClientMarketGetPrice(&market, info->ID);
            if (price < info->GoodSellPrice)
                continue;
            AppendPricedItem(card, (unsigned)equip->IDsName, price);
            ++listed;
        }
        if (listed == 0)
            LoadIDsIntoRdl(IDS_NONE_DASHED, card);
    }

    // Without ammunition.
    void AppendEquipmentForSale(RenderDisplayList& card, const ClientMarket& market)
    {
        AppendSectionTitle(card, IDS_EQUIPMENT_FOR_SALE);
        std::list<const ClientMarketGood*> goods;
        ClientMarketCollectCategory(&market, &goods, GOOD_CATEGORY_EQUIPMENT);
        NNHelpSortGoodsByName(&goods);
        int listed = 0;
        for (const ClientMarketGood* const entry : goods)
        {
            if (entry->Stock <= 0)
                continue;
            const Archetype::CEquipmentArchetype* const equip =
                Archetype::GetEquipment(Good2Arch(entry->Info.GoodID));
            if (equip->GetHPType() == HP_TYPE_MUNITION)
                continue;
            LoadIDsIntoRdl((unsigned)equip->IDsName, card);
            AppendText(card, ITEM_TAIL);
            ++listed;
        }
        if (listed == 0)
            LoadIDsIntoRdl(IDS_NONE_DASHED, card);
    }

    void RememberPlayerTarget()
    {
        CClientGameobj* const player = static_cast<CClientGameobj*>(GetPlayerObjRW());
        if (player == nullptr)
            return;
        const CBase* const playerBase = static_cast<IObjInspectImpl*>(player);
        if (playerBase == nullptr)
            return;
        CObject* const playerObject = playerBase->Cobject();
        if (playerObject == nullptr || !IsObjectClass(playerObject, CObject::CLASS_SHIP))
            return;
        const IObjRW* const target = static_cast<CShip*>(playerObject)->GetTarget();
        if (target == nullptr)
            return;
        s_NNHelpPendingTargetID = target->GetID();
        s_NNHelpPendingTarget = true;
    }

    // Uses the object in space that is the base or docks with it, else a base of a mission. False
    // without an ids_info; outVisitFlags can be set even then.
    bool FindBaseInfocard(const Universe::ISystem* system, UniverseBaseID baseID,
                          unsigned char& outVisitFlags, int& outIDsInfo)
    {
        Universe::SystemObject object;
        const unsigned count = (unsigned)system->GetObjectCount();

        auto takeMatch = [&outVisitFlags, &outIDsInfo](const Universe::SystemObject& match)
        {
            outVisitFlags = match.Visit;
            outIDsInfo = match.IDsInfo;
            const unsigned char mapFlags = GetPlayerVisitFlags(CreateID(match.Nickname.Data));
            outVisitFlags = (unsigned char)(outVisitFlags | mapFlags);
            return outIDsInfo != 0;
        };

        for (unsigned index = 0; index < count; ++index)
        {
            if (system->GetSystemObject(index, &object) && object.BaseID == baseID)
            {
                if (takeMatch(object))
                    return true;
                break;
            }
        }
        for (unsigned index = 0; index < count; ++index)
        {
            if (system->GetSystemObject(index, &object) && object.DockWith == baseID)
            {
                if (takeMatch(object))
                    return true;
                break;
            }
        }
        Vector position;
        return FindMissionCreatedSolar(baseID, &position, &outIDsInfo) && outIDsInfo != 0;
    }

    void AppendBaseInfocard(RenderDisplayList& card, UniverseBaseID baseID, unsigned char visitFlags,
                            int idsInfo)
    {
        AppendText(card, DOUBLE_LINE_BREAK);
        LoadIDsIntoRdl((unsigned)idsInfo, card);
        const InfocardMapEntry* const entry = InfocardMapFind((unsigned)idsInfo);
        if (entry == nullptr)
            return;

        // A list needs its visit flag and its value in InfocardMap.ini.
        const bool commodities =
            (visitFlags & VISIT_COMMODITIES) != 0 && entry->ShowCommodities;
        const bool equipment = (visitFlags & VISIT_EQUIPMENT) != 0 && entry->ShowEquipment;
        const bool ships = (visitFlags & VISIT_SHIPS) != 0 && entry->ShowShips;
        NNHelpAppendBaseGoods(&card, baseID, commodities, equipment, ships);

        if ((visitFlags & VISIT_EXTRA_INFO) != 0 && entry->ExtraIDs != 0)
        {
            AppendText(card, EMPTY_PARAGRAPH);
            LoadIDsIntoRdl((unsigned)entry->ExtraIDs, card);
        }
    }

    // The system, the sector and the zone of the player.
    void AppendPlayerLocation(RenderDisplayList& card, const Universe::ISystem* system,
                              int systemName)
    {
        const IObjRW* const player = GetPlayerObjRW();
        if (player == nullptr)
            return;

        AppendText(card, GetIDsText((unsigned)systemName) + GetIDsText(IDS_SYSTEM_COMMA) +
                             NavMapSectorName(system, player->GetPosition()));

        const Universe::IZone* const zone = NavMapZoneAt(
            system, &player->GetPosition(), true, false, false);
        if (zone == nullptr)
            return;

        AppendText(card, DOUBLE_LINE_BREAK);
        LoadIDsIntoRdl((unsigned)zone->GetName(), card);
        AppendText(card, EMPTY_PARAGRAPH);
        LoadIDsIntoRdl((unsigned)zone->GetIDsInfo(), card);
    }

    std::wstring AttitudeLine(const IObjRW* player, const IObjRW* object)
    {
        const AttitudeClass attitude = GetAttitudeClass(player, object);
        unsigned attitudeIDs = 0;
        if (IsPlayerGroupMember(player, object))
            attitudeIDs = IDS_GROUP_MEMBER;
        else if (attitude == ATTITUDE_HOSTILE)
            attitudeIDs = IDS_ATTITUDE_HOSTILE;
        else if (attitude == ATTITUDE_NEUTRAL)
            attitudeIDs = IDS_ATTITUDE_NEUTRAL;
        else if (attitude == ATTITUDE_FRIENDLY)
            attitudeIDs = IDS_ATTITUDE_FRIENDLY;
        std::wstring line = GetIDsText(IDS_ATTITUDE);
        if (attitudeIDs != 0)
            line += GetIDsText(attitudeIDs);
        return line + LINE_BREAK;
    }

    std::wstring HullAndShieldLines(const CSimple* simple)
    {
        const float maxHitPts = simple->GetMaxHitPts();
        const int hull = (int)((double)simple->GetHitPts() / maxHitPts * 100.0);
        const std::wstring hullLine = GetIDsText(IDS_HEALTH) + PercentLine(hull);

        if (!IsObjectClass(simple, CObject::CLASS_EQ_OBJ))
            return hullLine;
        float shieldMax = 0.0f;
        float shieldCur = 0.0f;
        HUDSampleShieldHitPoints(const_cast<CEqObj*>(static_cast<const CEqObj*>(simple)),
                                 &shieldMax, &shieldCur, nullptr);
        if (shieldMax <= 0.0f)
            return hullLine;
        const int shield = (int)((double)shieldCur / shieldMax * 100.0);
        return hullLine + GetIDsText(IDS_SHIELD) + PercentLine(shield);
    }

    // Appends to text. Returns the info card of the ship's faction, 0 without one.
    unsigned AddFactionLine(const CShip* ship, std::wstring& text)
    {
        const unsigned group = FactionNameIDs(ship->GetGroupName());
        if (group == 0)
            return 0;
        wchar_t groupName[0x80];
        IDsIntoOrEmpty(group, groupName, (int)_countof(groupName));
        text += GetIDsText(IDS_FACTION) + groupName + LINE_BREAK;

        const int vibe = (int)ship->GetVibe();
        ReputationGroupID affiliation = NO_AFFILIATION;
        Reputation::Vibe::GetAffiliation(vibe, affiliation, false);
        const unsigned affiliationCard = Reputation::GetInfoCard(affiliation);
        if (affiliationCard != 0)
            text += LINE_BREAK;
        return affiliationCard;
    }

    // A waypoint of the player shows its number, one of the route its marker.
    std::wstring WaypointLine()
    {
        bool userWaypoint = false;
        int waypointIndex = 0;
        if (!CHUD_Waypoint::GetInstance()->GetWaypointEntry(&userWaypoint, &waypointIndex))
            return std::wstring();
        if (userWaypoint)
        {
            return GetIDsText((unsigned)s_PlayerWaypointLabelIDs) +
                   PlayerWaypointNumberLine(waypointIndex);
        }
        const BestPathWaypoint* const waypoint = MissionWaypointStop(waypointIndex);
        if (waypoint == nullptr)
            return std::wstring();
        return FmtStrText(waypoint->Marker) + LINE_BREAK;
    }

    // The lists of goods need a base and an entry in InfocardMap.ini.
    void AppendObjectInfocard(RenderDisplayList& card, const CEqObj* eqObj, unsigned char visit)
    {
        const unsigned infocard = ObjectInfocard(eqObj);
        if (infocard == 0)
            return;
        LoadIDsIntoRdl(infocard, card);
        AppendText(card, LINE_BREAK);
        const UniverseBaseID dockBase = eqObj->GetBase();
        const InfocardMapEntry* const entry = InfocardMapFind(infocard);
        if (entry == nullptr || dockBase == NO_BASE_ID)
            return;

        // Only the visit flags choose the lists here.
        const bool commodities = (visit & VISIT_COMMODITIES) != 0;
        const bool equipment = (visit & VISIT_EQUIPMENT) != 0;
        const bool ships = (visit & VISIT_SHIPS) != 0;
        NNHelpAppendBaseGoods(&card, dockBase, commodities, equipment, ships);
        AppendText(card, LINE_BREAK);
        if ((visit & VISIT_EXTRA_INFO) != 0 && entry->ExtraIDs != 0)
        {
            LoadIDsIntoRdl((unsigned)entry->ExtraIDs, card);
            AppendText(card, LINE_BREAK);
        }
    }
} // namespace

// Equal names keep their order.
// Retail: 0x00475dd0
void NNHelpSortGoodsByName(std::list<const ClientMarketGood*>* goods)
{
    std::vector<NNHelpNameSortRecord> records;
    records.reserve(goods->size());
    for (const ClientMarketGood* const entry : *goods)
    {
        NNHelpNameSortRecord record;
        record.Entry = entry;
        record.Name[0] = L'\0';
        const Archetype::CEquipmentArchetype* const equip =
            Archetype::GetEquipment(Good2Arch(entry->Info.GoodID));
        if (equip != nullptr)
            GetIDsStringWWithRawFallback((unsigned)equip->IDsName, record.Name, (int)_countof(record.Name));
        records.push_back(record);
    }

    std::stable_sort(records.begin(), records.end(),
                     [](const NNHelpNameSortRecord& a, const NNHelpNameSortRecord& b)
                     { return _wcsicmp(a.Name, b.Name) < 0; });

    goods->clear();
    for (const NNHelpNameSortRecord& record : records)
        goods->push_back(record.Entry);
}

// All lists use one market, because its prices vary at random.
// Retail: 0x00476080
void NNHelpAppendBaseGoods(RenderDisplayList* card, UniverseBaseID baseID, bool commodities,
                           bool equipment, bool ships)
{
    commodities = commodities && s_InfoCardBaseCommodities;
    equipment = equipment && s_InfoCardBaseEquipment;
    ships = ships && s_InfoCardBaseShips;
    if (!commodities && !equipment && !ships)
        return;

    // A base without a file in universe.ini has no data.
    const BaseData* const base = BaseDataListGet()->GetBaseData(baseID);
    if (base == nullptr)
        return;

    card->Append(CStyleNode(TEXT_STYLE_BODY));

    ClientMarket market;
    ClientMarketFill(&market, base->PriceVariance, base);

    if (ships)
        AppendShipsForSale(*card, market);
    if (commodities)
    {
        AppendCommoditiesSelling(*card, market);
        AppendCommoditiesBuying(*card, market);
    }
    if (equipment)
        AppendEquipmentForSale(*card, market);
}

// Without a target the window describes the place of the player.
// Retail: 0x00474b90
bool CNNHelp::Create(CWin3D* newParent, void* data)
{
    if (!s_NNHelpPendingTarget && !IsPlayerDocked())
        RememberPlayerTarget();

    SetMesh(INFO_WINDOW_MESH, 0);
    WinControlHalfExtentsFromMesh(&HalfExtents, &m_MeshHolder);

    {
        const Vector position = {0.397f, 0.238f, 0.0f};
        const Vector half = {0.018f, 0.018f, 0.0f};
        m_CloseButton = CreateButtonControl(BUTTON_FLAGS_NONE, "PlayerInfoCloseButton",
                                            CLOSE_BUTTON_MESH, nullptr, "ui_select_item", nullptr,
                                            &position, nullptr, &half, IDS_TIP_CLOSE, NO_TOOL_TIP,
                                            NO_COMMAND);
    }
    {
        const Vector position = {-0.418f, 0.256f, 0.0f};
        m_Title = CreateTextControl("PlayerInfoTitle", "PageHeader", &position, nullptr, 0.836f,
                                    0.03f, IDS_CURRENT_INFORMATION, FONT_ALIGN_CENTER, NO_TOOL_TIP,
                                    TEXT_ANCHOR_TOP_LEFT);
    }
    {
        const Vector position = {-0.409f, 0.208f, 0.0f};
        m_Text = CreateRichTextWin("PlayerInfoText", 0.795f, 0.455f, &position,
                                   RICH_TEXT_AUTO_SCROLLBAR);
    }

    if (s_NNHelpPendingTarget)
    {
        const CClientGameobj* const found = ClientObjDB_FindObject(s_NNHelpPendingTargetID, ANY_GAMEOBJ_KIND);
        if (found != nullptr)
            ShowObjectInfo(found);
        s_NNHelpPendingTargetID = NO_OBJECT_ID;
        s_NNHelpPendingTarget = false;
    }
    else
    {
        int systemName = 0;
        const Universe::ISystem* const system = Universe::GetSystem(GetPlayerStarSystemID());
        if (system != nullptr)
            systemName = system->GetStridName();

        RenderDisplayList card;
        card.Append(CStyleNode(TEXT_STYLE_BODY));

        if (IsPlayerDocked())
        {
            const int baseName = GetClientCurrentBaseStridName();
            if (baseName != 0 && systemName != 0)
            {
                AppendText(card, FormatTwoNames(IDS_BASE_AND_SYSTEM_FORMAT, (unsigned)baseName,
                                                (unsigned)systemName));

                const UniverseBaseID baseID = GetPlayerBaseID();
                unsigned char visitFlags = 0;
                int idsInfo = 0;
                if (FindBaseInfocard(system, baseID, visitFlags, idsInfo))
                    AppendBaseInfocard(card, baseID, visitFlags, idsInfo);
            }
        }
        else
        {
            AppendPlayerLocation(card, system, systemName);
        }

        m_Text->ClearContent();
        m_Text->AppendContent(card);
    }

    SetOffset(0.0f, 0.0f, 0.0f);
    SetPosition(&Placement.translation);
    return CWin3D::Create(newParent, data);
}

// Retail: 0x00475430
bool CNNHelp::ProcessMessage(unsigned msg, unsigned value, unsigned extra)
{
    if (msg != WIN_MSG_HIDE)
        return CWinControl::ProcessMessage(msg, value, extra);

    CWin3D::Reparent(this, nullptr);
    CWin3D::DeleteTree(this);
    return true;
}

// Retail: 0x00475400
intptr_t CNNHelp::OnControlNotify(WinControlNotify event, CWinControl* sender,
                                  uintptr_t /*value*/)
{
    if (event == WIN_NOTIFY_CLICK && sender == m_CloseButton)
        NNMainButtonClosePanel();
    return 0;
}

// The visit flags decide how much is shown.
// Retail: 0x004754a0
void CNNHelp::ShowObjectInfo(const IObjRW* object)
{
    if (object == nullptr)
        return;
    const CObject* const target = object->Cobject();
    if (target == nullptr)
        return;
    if (!IsObjectClass(target, CObject::CLASS_SIMPLE))
        return;
    const CSimple* const simple = static_cast<const CSimple*>(target);

    const unsigned typeBits = simple->GetType();
    unsigned infoIDs = 0;
    RenderDisplayList card;
    card.Append(CStyleNode(TEXT_STYLE_BODY));

    const unsigned char visit = InfoVisitFlags(simple);
    wchar_t name[0x80];

    if ((visit & VISIT_SHOWN) == 0)
    {
        IDsIntoOrEmpty(HUDObjectTypeIDs(simple), name, (int)_countof(name));
        CharUpperW(name);
        m_Title->SetText(name);
        AppendText(card, GetIDsText(IDS_UNKNOWN_NO_FURTHER_DATA_AVAILABLE));
    }
    else
    {
        IDsIntoOrEmpty(HUDWaypointNameIDs(target, GetObjectIDsName(target)), name,
                       (int)_countof(name));
        CharUpperW(name);
        m_Title->SetText(name);

        std::wstring text;
        const IObjRW* const player = GetPlayerObjRW();
        const std::wstring pilot = GetShipPilotNameWhole(target);
        if (!pilot.empty())
            text += GetIDsText(IDS_PILOT) + pilot + LINE_BREAK;

        if (player != nullptr && (typeBits & (OBJ_SHIP_MASK | OBJ_STATION)) != 0)
            text += AttitudeLine(player, object);

        if ((typeBits & OBJ_SHIP_MASK) != 0)
        {
            text += HullAndShieldLines(simple);
            if (IsObjectClass(target, CObject::CLASS_SHIP))
                infoIDs = AddFactionLine(static_cast<const CShip*>(target), text);
        }

        if ((typeBits & OBJ_WAYPOINT) != 0)
            text += WaypointLine();

        // For loot the text so far becomes the title.
        if ((typeBits & OBJ_LOOT) != 0)
        {
            m_Title->SetText(text.c_str());
            const CObject* const loot = object->Cobject();
            if (loot != nullptr && IsObjectClass(loot, CObject::CLASS_LOOT))
            {
                const Archetype::CEquipmentArchetype* const contents =
                    static_cast<const CLoot*>(loot)->ContentsArch();
                if (contents != nullptr)
                {
                    const CGoodInfo* const good = GoodList::FindByArchetype(contents->GetID());
                    if (good != nullptr)
                        infoIDs = (unsigned)good->IDsInfo;
                    else
                        infoIDs = (unsigned)contents->IDsInfo;
                }
            }
        }

        if (!text.empty())
            AppendText(card, text);
        if (infoIDs != 0)
            LoadIDsIntoRdl(infoIDs, card);

        const CObject* const owner = object->Cobject();
        if (owner != nullptr && IsObjectClass(owner, CObject::CLASS_EQ_OBJ))
            AppendObjectInfocard(card, static_cast<const CEqObj*>(owner), visit);

    }

    m_Text->ClearContent();
    m_Text->AppendContent(card);
    m_Text->ScrollToTop();
}
