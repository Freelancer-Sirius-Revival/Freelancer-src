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

    char const INFO_WINDOW_MESH[] = "Interface\\NeuroNet\\Inventory\\CHAR_infowindow.cmp";
    char const CLOSE_BUTTON_MESH[] = "Interface\\NeuroNet\\Inventory\\x.3db";

    wchar_t const LINE_BREAK[] = L"\n";
    wchar_t const DOUBLE_LINE_BREAK[] = L"\n\n";
    wchar_t const EMPTY_PARAGRAPH[] = L"<RDL><TEXT><PARA/></TEXT></RDL>";
    wchar_t const ITEM_TAIL[] = L"\n     ";
    wchar_t const PRICE_LEAD[] = L" ";

    // [Waypoint] player_waypoint_label_ids.
    int s_PlayerWaypointLabelIDs = IDS_PLAYER_WAYPOINT;
    // [InfoCard] base_commodities, base_equipment and base_ships.
    bool s_InfoCardBaseCommodities = true;
    bool s_InfoCardBaseEquipment = true;
    bool s_InfoCardBaseShips = true;

    const DecompExtended::Key INFO_CARD_KEYS[] = {
        DecompExtended::Int("Waypoint", "player_waypoint_label_ids", &s_PlayerWaypointLabelIDs,
                          IDS_PLAYER_WAYPOINT, DecompExtended::SIDE_CLIENT, "string id",
                          "Label of a player waypoint's information text, followed by the "
                          "waypoint's number.")
            .Range(0.0, 1048575.0),
        DecompExtended::Bool("InfoCard", "base_commodities", &s_InfoCardBaseCommodities, true,
                           DecompExtended::SIDE_CLIENT,
                           "The information window and the nav map's infocard list the "
                           "commodities a visited base sells and buys."),
        DecompExtended::Bool("InfoCard", "base_equipment", &s_InfoCardBaseEquipment, true,
                           DecompExtended::SIDE_CLIENT,
                           "The information window and the nav map's infocard list the "
                           "equipment a visited base sells."),
        DecompExtended::Bool("InfoCard", "base_ships", &s_InfoCardBaseShips, true,
                           DecompExtended::SIDE_CLIENT,
                           "The information window and the nav map's infocard list the ships "
                           "a visited base sells."),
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

    void AppendText(RenderDisplayList& card, std::wstring const& text)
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
    unsigned char InfoVisitFlags(CSimple const* simple)
    {
        unsigned char visit = HUDObjectVisitFlags(simple);
        if ((simple->GetType() & OBJ_WAYPOINT) != 0)
            visit = (unsigned char)(visit | VISIT_SHOWN);
        return visit;
    }

    std::wstring PlayerWaypointNumberLine(int waypointIndex)
    {
        PlayerWaypointRecord const* const record = GetPlayerWaypoint(waypointIndex);
        int const number = record != nullptr ? record->AutoID : waypointIndex + 1;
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
    unsigned ObjectInfocard(CEqObj const* eqObj)
    {
        int const vibe = (int)eqObj->GetVibe();
        unsigned infocard = 0;
        if (IsObjectClass(eqObj, CObject::CLASS_SOLAR))
        {
            CSolar const* const solar = static_cast<CSolar const*>(eqObj);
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
            Archetype::CSolarArchetype const* const arch = solar->Solararch();
            if (arch == nullptr)
                return 0;
            return (unsigned)(arch->IDsInfo != 0 ? arch->IDsInfo : arch->IDsName);
        }
        Reputation::Vibe::GetInfocard(vibe, infocard);
        return infocard;
    }

    struct NNHelpNameSortRecord
    {
        ClientMarketGood const* Entry;
        wchar_t Name[64];
    };

    void AppendShipsForSale(RenderDisplayList& card, ClientMarket const& market)
    {
        AppendSectionTitle(card, IDS_SHIPS_FOR_SALE);
        std::list<ClientMarketGood const*> goods;
        ClientMarketCollectCategory(&market, &goods, GOOD_CATEGORY_SHIP);
        int listed = 0;
        for (ClientMarketGood const* const entry : goods)
        {
            // A package without a hull good or ship archetype is left out.
            CGoodInfo const* const package = GoodList::FindByID(entry->Info.GoodID);
            CGoodInfo const* const hull = GoodList::FindByID(package->HullGoodID);
            Archetype::CShipArchetype const* const ship =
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
    void AppendCommoditiesSelling(RenderDisplayList& card, ClientMarket const& market)
    {
        AppendSectionTitle(card, IDS_COMMODITIES_SELLING);
        std::list<ClientMarketGood const*> commodities;
        ClientMarketCollectCategory(&market, &commodities, GOOD_CATEGORY_COMMODITY);
        NNHelpSortGoodsByName(&commodities);
        int listed = 0;
        for (ClientMarketGood const* const entry : commodities)
        {
            if (entry->Stock <= 0)
                continue;
            GameArchetypeID const arch = Good2Arch(entry->Info.GoodID);
            Archetype::CEquipmentArchetype const* const equip = Archetype::GetEquipment(arch);
            CGoodInfo const* const info = GoodList::FindByArchetype(arch);
            float const price = ClientMarketGetPrice(&market, info->ID);
            if (price > info->GoodBuyPrice)
                continue;
            AppendPricedItem(card, (unsigned)equip->IDsName, price);
            ++listed;
        }
        if (listed == 0)
            LoadIDsIntoRdl(IDS_NONE_DASHED, card);
    }

    // Goods that the base buys for at least their good_sell price.
    void AppendCommoditiesBuying(RenderDisplayList& card, ClientMarket const& market)
    {
        AppendSectionTitle(card, IDS_COMMODITIES_BUYING);
        std::list<CGoodInfo*> const* const allGoods = GoodListGet()->GetList();
        std::list<CGoodInfo*> candidates(allGoods->begin(), allGoods->end());
        int listed = 0;
        for (CGoodInfo const* const good : candidates)
        {
            if (good->ArchID == NO_ARCHETYPE_ID)
                continue;
            Archetype::CEquipmentArchetype const* const equip = Archetype::GetEquipment(good->ArchID);
            CGoodInfo const* const info = GoodList::FindByArchetype(good->ArchID);
            float const price = ClientMarketGetPrice(&market, info->ID);
            if (price < info->GoodSellPrice)
                continue;
            AppendPricedItem(card, (unsigned)equip->IDsName, price);
            ++listed;
        }
        if (listed == 0)
            LoadIDsIntoRdl(IDS_NONE_DASHED, card);
    }

    // Without ammunition.
    void AppendEquipmentForSale(RenderDisplayList& card, ClientMarket const& market)
    {
        AppendSectionTitle(card, IDS_EQUIPMENT_FOR_SALE);
        std::list<ClientMarketGood const*> goods;
        ClientMarketCollectCategory(&market, &goods, GOOD_CATEGORY_EQUIPMENT);
        NNHelpSortGoodsByName(&goods);
        int listed = 0;
        for (ClientMarketGood const* const entry : goods)
        {
            if (entry->Stock <= 0)
                continue;
            Archetype::CEquipmentArchetype const* const equip =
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
        CBase const* const playerBase = static_cast<IObjInspectImpl*>(player);
        if (playerBase == nullptr)
            return;
        CObject* const playerObject = playerBase->Cobject();
        if (playerObject == nullptr || !IsObjectClass(playerObject, CObject::CLASS_SHIP))
            return;
        IObjRW const* const target = static_cast<CShip*>(playerObject)->GetTarget();
        if (target == nullptr)
            return;
        s_NNHelpPendingTargetID = target->GetID();
        s_NNHelpPendingTarget = true;
    }

    // Uses the object in space that is the base or docks with it, else a base of a mission. False
    // without an ids_info; outVisitFlags can be set even then.
    bool FindBaseInfocard(Universe::ISystem const* system, UniverseBaseID baseID,
                          unsigned char& outVisitFlags, int& outIDsInfo)
    {
        Universe::SystemObject object;
        unsigned const count = (unsigned)system->GetObjectCount();

        auto takeMatch = [&outVisitFlags, &outIDsInfo](Universe::SystemObject const& match)
        {
            outVisitFlags = match.Visit;
            outIDsInfo = match.IDsInfo;
            unsigned char const mapFlags = GetPlayerVisitFlags(CreateID(match.Nickname.Data));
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
        InfocardMapEntry const* entry = nullptr;
        if (!InfocardMapFind((unsigned)idsInfo, &entry))
            return;

        // A list needs its visit flag and its value in InfocardMap.ini.
        bool const commodities =
            (visitFlags & VISIT_COMMODITIES) != 0 && entry->ShowCommodities;
        bool const equipment = (visitFlags & VISIT_EQUIPMENT) != 0 && entry->ShowEquipment;
        bool const ships = (visitFlags & VISIT_SHIPS) != 0 && entry->ShowShips;
        NNHelpAppendBaseGoods(&card, baseID, commodities, equipment, ships);

        if ((visitFlags & VISIT_EXTRA_INFO) != 0 && entry->ExtraIDs != 0)
        {
            AppendText(card, EMPTY_PARAGRAPH);
            LoadIDsIntoRdl((unsigned)entry->ExtraIDs, card);
        }
    }

    // The system, the sector and the zone of the player.
    void AppendPlayerLocation(RenderDisplayList& card, Universe::ISystem const* system,
                              int systemName)
    {
        IObjRW const* const player = GetPlayerObjRW();
        if (player == nullptr)
            return;

        wchar_t sector[0x100];
        NavMapSectorName(&player->GetPosition(), sector);
        AppendText(card, GetIDsText((unsigned)systemName) + GetIDsText(IDS_SYSTEM_COMMA) + sector);

        Universe::IZone const* const zone = NavMapZoneAt(
            system, &player->GetPosition(), true, false, false);
        if (zone == nullptr)
            return;

        AppendText(card, DOUBLE_LINE_BREAK);
        LoadIDsIntoRdl((unsigned)zone->GetName(), card);
        AppendText(card, EMPTY_PARAGRAPH);
        LoadIDsIntoRdl((unsigned)zone->GetIDsInfo(), card);
    }

    std::wstring AttitudeLine(IObjRW const* player, IObjRW const* object)
    {
        AttitudeClass const attitude = GetAttitudeClass(player, object);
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

    std::wstring HullAndShieldLines(CSimple const* simple)
    {
        float const maxHitPts = simple->GetMaxHitPts();
        int const hull = (int)((double)simple->GetHitPts() / maxHitPts * 100.0);
        std::wstring const hullLine = GetIDsText(IDS_HEALTH) + PercentLine(hull);

        if (!IsObjectClass(simple, CObject::CLASS_EQ_OBJ))
            return hullLine;
        float shieldMax = 0.0f;
        float shieldCur = 0.0f;
        HUDSampleShieldHitPoints(const_cast<CEqObj*>(static_cast<CEqObj const*>(simple)),
                                 &shieldMax, &shieldCur, nullptr);
        if (shieldMax <= 0.0f)
            return hullLine;
        int const shield = (int)((double)shieldCur / shieldMax * 100.0);
        return hullLine + GetIDsText(IDS_SHIELD) + PercentLine(shield);
    }

    // Appends to text. Returns the info card of the ship's faction, 0 without one.
    unsigned AddFactionLine(CShip const* ship, std::wstring& text)
    {
        unsigned const group = FactionNameIDs(ship->GetGroupName());
        if (group == 0)
            return 0;
        wchar_t groupName[0x80];
        IDsIntoOrEmpty(group, groupName, (int)(sizeof(groupName) / sizeof(groupName[0])));
        text += GetIDsText(IDS_FACTION) + groupName + LINE_BREAK;

        int const vibe = (int)ship->GetVibe();
        ReputationGroupID affiliation = NO_AFFILIATION;
        Reputation::Vibe::GetAffiliation(vibe, affiliation, false);
        unsigned const affiliationCard = Reputation::GetInfoCard(affiliation);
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
        BestPathWaypoint const* const waypoint = MissionWaypointStop(waypointIndex);
        if (waypoint == nullptr)
            return std::wstring();
        return FmtStrText(waypoint->Marker) + LINE_BREAK;
    }

    // The lists of goods need a base and an entry in InfocardMap.ini.
    void AppendObjectInfocard(RenderDisplayList& card, CEqObj const* eqObj, unsigned char visit)
    {
        unsigned const infocard = ObjectInfocard(eqObj);
        if (infocard == 0)
            return;
        LoadIDsIntoRdl(infocard, card);
        AppendText(card, LINE_BREAK);
        UniverseBaseID const dockBase = eqObj->GetBase();
        InfocardMapEntry const* entry = nullptr;
        if (!InfocardMapFind(infocard, &entry) || dockBase == NO_BASE_ID)
            return;

        // Only the visit flags choose the lists here.
        bool const commodities = (visit & VISIT_COMMODITIES) != 0;
        bool const equipment = (visit & VISIT_EQUIPMENT) != 0;
        bool const ships = (visit & VISIT_SHIPS) != 0;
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
void NNHelpSortGoodsByName(std::list<ClientMarketGood const*>* goods)
{
    std::vector<NNHelpNameSortRecord> records;
    records.reserve(goods->size());
    for (ClientMarketGood const* const entry : *goods)
    {
        NNHelpNameSortRecord record;
        record.Entry = entry;
        record.Name[0] = L'\0';
        Archetype::CEquipmentArchetype const* const equip =
            Archetype::GetEquipment(Good2Arch(entry->Info.GoodID));
        if (equip != nullptr)
            GetIDsStringWWithRawFallback((unsigned)equip->IDsName, record.Name, (int)_countof(record.Name));
        records.push_back(record);
    }

    std::stable_sort(records.begin(), records.end(),
                     [](NNHelpNameSortRecord const& a, NNHelpNameSortRecord const& b)
                     { return _wcsicmp(a.Name, b.Name) < 0; });

    goods->clear();
    for (NNHelpNameSortRecord const& record : records)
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
    BaseData const* const base = BaseDataListGet()->GetBaseData(baseID);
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
        Vector const position = {0.397f, 0.238f, 0.0f};
        Vector const half = {0.018f, 0.018f, 0.0f};
        m_CloseButton = CreateButtonControl(BUTTON_FLAGS_NONE, "PlayerInfoCloseButton",
                                            CLOSE_BUTTON_MESH, nullptr, "ui_select_item", nullptr,
                                            &position, nullptr, &half, IDS_TIP_CLOSE, NO_TOOL_TIP,
                                            NO_COMMAND);
    }
    {
        Vector const position = {-0.418f, 0.256f, 0.0f};
        m_Title = CreateTextControl("PlayerInfoTitle", "PageHeader", &position, nullptr, 0.836f,
                                    0.03f, IDS_CURRENT_INFORMATION, FONT_ALIGN_CENTER, NO_TOOL_TIP,
                                    TEXT_ANCHOR_TOP_LEFT);
    }
    {
        Vector const position = {-0.409f, 0.208f, 0.0f};
        m_Text = CreateRichTextWin("PlayerInfoText", 0.795f, 0.455f, &position,
                                   RICH_TEXT_AUTO_SCROLLBAR);
    }

    if (s_NNHelpPendingTarget)
    {
        CClientGameobj const* const found = ClientObjDB_FindObject(s_NNHelpPendingTargetID, ANY_GAMEOBJ_KIND);
        if (found != nullptr)
            ShowObjectInfo(found);
        s_NNHelpPendingTargetID = NO_OBJECT_ID;
        s_NNHelpPendingTarget = false;
    }
    else
    {
        int systemName = 0;
        Universe::ISystem const* const system = Universe::GetSystem(GetPlayerStarSystemID());
        if (system != nullptr)
            systemName = system->GetStridName();

        RenderDisplayList card;
        card.Append(CStyleNode(TEXT_STYLE_BODY));

        if (IsPlayerDocked())
        {
            int const baseName = GetClientCurrentBaseStridName();
            if (baseName != 0 && systemName != 0)
            {
                AppendText(card, FormatTwoNames(IDS_BASE_AND_SYSTEM_FORMAT, (unsigned)baseName,
                                                (unsigned)systemName));

                UniverseBaseID const baseID = GetPlayerBaseID();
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
        NNMainButtonOnModalOpen();
    return 0;
}

// The visit flags decide how much is shown.
// Retail: 0x004754a0
void CNNHelp::ShowObjectInfo(IObjRW const* object)
{
    if (object == nullptr)
        return;
    CObject const* const target = object->Cobject();
    if (target == nullptr)
        return;
    if (!IsObjectClass(target, CObject::CLASS_SIMPLE))
        return;
    CSimple const* const simple = static_cast<CSimple const*>(target);

    unsigned const typeBits = simple->GetType();
    unsigned infoIDs = 0;
    RenderDisplayList card;
    card.Append(CStyleNode(TEXT_STYLE_BODY));

    unsigned char const visit = InfoVisitFlags(simple);
    wchar_t name[0x80];

    if ((visit & VISIT_SHOWN) == 0)
    {
        IDsIntoOrEmpty(HUDObjectTypeIDs(simple), name, (int)(sizeof(name) / sizeof(name[0])));
        CharUpperW(name);
        m_Title->SetText(name);
        AppendText(card, GetIDsText(IDS_UNKNOWN_NO_FURTHER_DATA_AVAILABLE));
    }
    else
    {
        IDsIntoOrEmpty(HUDWaypointNameIDs(target, GetObjectIDsName(target)), name,
                       (int)(sizeof(name) / sizeof(name[0])));
        CharUpperW(name);
        m_Title->SetText(name);

        std::wstring text;
        IObjRW const* const player = GetPlayerObjRW();
        HUDWideText pilot = {nullptr, 0};
        GetShipPilotNameWhole(target, &pilot);
        if (pilot.Text != nullptr && pilot.Text[0] != L'\0')
        {
            text += GetIDsText(IDS_PILOT) + pilot.Text + LINE_BREAK;
        }

        if (player != nullptr && (typeBits & (OBJ_SHIP_MASK | OBJ_STATION)) != 0)
            text += AttitudeLine(player, object);

        if ((typeBits & OBJ_SHIP_MASK) != 0)
        {
            text += HullAndShieldLines(simple);
            if (IsObjectClass(target, CObject::CLASS_SHIP))
                infoIDs = AddFactionLine(static_cast<CShip const*>(target), text);
        }

        if ((typeBits & OBJ_WAYPOINT) != 0)
            text += WaypointLine();

        // For loot the text so far becomes the title.
        if ((typeBits & OBJ_LOOT) != 0)
        {
            m_Title->SetText(text.c_str());
            CObject const* const loot = object->Cobject();
            if (loot != nullptr && IsObjectClass(loot, CObject::CLASS_LOOT))
            {
                Archetype::CEquipmentArchetype const* const contents =
                    static_cast<CLoot const*>(loot)->ContentsArch();
                if (contents != nullptr)
                {
                    CGoodInfo const* const good = GoodList::FindByArchetype(contents->GetID());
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

        CObject const* const owner = object->Cobject();
        if (owner != nullptr && IsObjectClass(owner, CObject::CLASS_EQ_OBJ))
            AppendObjectInfocard(card, static_cast<CEqObj const*>(owner), visit);

        if (pilot.Text != nullptr)
            free(pilot.Text);
    }

    m_Text->ClearContent();
    m_Text->AppendContent(card);
    m_Text->ScrollToTop();
}
