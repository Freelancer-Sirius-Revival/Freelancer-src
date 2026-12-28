// [ContactList]: the contact list and the formation list of the target panel. Eight rows with
// icon, range and name, a scroll bar and five filter buttons.
//
// Retail: freelancer.exe, Client\Space\HUD_ContactList.cpp.

#pragma once

#include "Interface/EventHandler.h"
#include "HUD.h"
#include "Interface/WinControl.h"

#include <list>
#include <stdint.h>
#include <string>

class CEquip;
struct CShip;
struct CSimple;
class CClientGameobj;
class INIReader;
class IFont;
class CNNButtonControl;
class CNNTextControl;
class CUIScroll;
struct ButtonMontageTile;
struct FontString;
struct IObjRW;

// The list is built again in the next frame.
void HUDContactListRequestRefresh();

// Selects the icon and the tooltip.
enum ContactKind : int
{
    CONTACT_SHIP = 0,
    CONTACT_PLANET = 1,
    CONTACT_STATION = 2,
    CONTACT_BEST_PATH_WAYPOINT = 3,
    CONTACT_PLAYER_WAYPOINT = 4,
    CONTACT_BATTLESHIP = 5,
    CONTACT_JUMP_GATE = 6,
    CONTACT_TRADE_LANE = 7,
    CONTACT_FREIGHTER = 8,
    CONTACT_TRANSPORT = 9,
    CONTACT_NOMAD = 0xa,
    CONTACT_LOOT = 0xb,
    CONTACT_WEAPON_PLATFORM = 0xc,
    CONTACT_LOOTABLE_DEPOT = 0xd,
    CONTACT_OTHER_PLAYER = 0xe,
    CONTACT_GROUP_MEMBER = 0xf,
    CONTACT_NONE = -1,
};

enum ContactFilter : int
{
    CONTACT_FILTER_IMPORTANT = 0,
    CONTACT_FILTER_SHIPS = 1,
    CONTACT_FILTER_SOLARS = 2,
    CONTACT_FILTER_LOOT = 3,
    CONTACT_FILTER_ALL = 4,
};

struct HUDContactEntry
{
    // obj is null for a waypoint. index is then the index of the waypoint.
    HUDContactEntry(ContactKind kind, IObjRW const* obj, int index = 0);
    HUDContactEntry(HUDContactEntry const& other);

    IObjRW* Object() const;

    ContactKind Kind;
    BaseWatcher Watcher;
    float Distance;
    WorldObjectID ID;
    // Index of the waypoint.
    int Index;
    bool WatchListed;           // The object is on the watch list of the client.

private:
    HUDContactEntry& operator=(HUDContactEntry const&) = delete;
};

// Whether the row of the entry shows the target of the player.
bool IsEntryTarget(HUDContactEntry const* entry, WorldObjectID targetID, bool byObject);

int const CONTACT_LIST_ROWS = 8;
int const CONTACT_LIST_ICON_COUNT = 16;


class CHUD_ContactList : public CHUDItem, public CWinControl, public CEventHandler
{
public:
    explicit CHUD_ContactList(INIReader& reader);
    ~CHUD_ContactList() override;

    void Render(CSpaceCamera* camera, float deltaSeconds) override;

    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void UpdateInactive() override;
    void Draw() override;
    intptr_t OnControlNotify(WinControlNotify event, CWinControl* sender, uintptr_t value) override;

    // Next and previous target.
    bool OnEvent(unsigned msgID) override;

    void SelectEntry(int index);
    void RebuildContacts();
    // CONTACT_NONE when the object has no row.
    ContactKind ClassifyContact(CSimple const* object);
    void AddShipEntry(CShip const* ship, CClientGameobj const* gameobj);

private:
    ButtonMontageTile* m_Tiles[CONTACT_LIST_ICON_COUNT];
    ButtonMontageTile* m_ChatTile;
    CNNButtonControl* m_Icons[CONTACT_LIST_ROWS];
    CNNTextControl* m_RangeTexts[CONTACT_LIST_ROWS];
    CNNTextControl* m_NameTexts[CONTACT_LIST_ROWS];
    CUIScroll* m_Scroll;
    std::list<HUDContactEntry> m_Contacts;
    unsigned m_ScrollPos;                // first visible row
    float m_RebuildTimer;                // seconds
    CWinControl* m_ImportantButton;
    CWinControl* m_ShipsButton;
    CWinControl* m_SolarButton;
    CWinControl* m_LootButton;
    CWinControl* m_AllButton;
    ContactFilter m_FilterMode;
    bool m_Dirty;                       // build the list again in the next frame
    CEquip* m_Scanner;                   // null without a scanner
    int m_LastPanelMode;                 // mode of the target panel in the last frame
    CWinControl* m_FormationTitle;
    IFont* m_HUDSmallFont;
    IFont* m_PlayerNameFont;
    // Labels of the objects, valid only during Draw. Null for a row that uses its own text.
    FontString* m_RowLabels[CONTACT_LIST_ROWS];
    float m_NameRefreshTimer;            // Seconds since the names of the trade lane rings were renewed.

private:
    static constexpr int NO_ROW = -1;

    // NO_ROW when control is no icon or text of a row.
    int FindRow(CWinControl const* control) const;
    void OnClick(CWinControl const* sender);
    // On a row also opens the view of the target. Returns false for another control.
    bool OnDoubleClick(CWinControl const* sender);
    void SetFilter(ContactFilter filter);
    void AddFormationContacts(CShip const* playerShip);
    void AddLeaderAndFollowers(CShip const* playerShip);
    void AddFormationMembers(CShip const* playerShip);
    void AddShipByID(WorldObjectID shipID);
    void AddShipContacts(IObjRW const* player, Vector const& playerPos, float rangeSq, WorldObjectID excludeID);
    void AddLootContacts(Vector const& playerPos, bool limited, float rangeLimit, WorldObjectID excludeID);
    void AddSolarContacts(Vector const& playerPos, bool limited, float rangeLimit, WorldObjectID excludeID);
    void AddLargeSolars(Vector const& playerPos, bool limited, float rangeLimit, WorldObjectID excludeID);
    void AddNearbySolars(Vector const& playerPos, bool limited, float rangeLimit, WorldObjectID excludeID);
    void AddSolarByType(CSimple const* simple, CClientGameobj* gameobj, double distSq, bool depotsShown);
    void AddWaypointContacts();
    void AddWatchListContacts(WorldObjectID excludeID);
    void AddUnlistedTarget(CShip const* playerShip);
    bool RebuildWhenDue();
    void ColourRow(int row, ColorRGBA8 colour, bool target);
    bool RefreshRow(int row, HUDContactEntry const& entry, IObjRW const* player, WorldObjectID playerTargetID);
    bool LayOutRow(int row, HUDContactEntry const& entry, IObjRW const* player, WorldObjectID playerTargetID,
                   bool refreshNames);
    void SetRowIcon(int row, ContactKind kind, IObjRW const* obj);
    void PulseRowUnderCursor(int row, Vector const& ray, ColorRGBA8& colour);
    void SetRowColour(int row, ColorRGBA8 const& colour);
    void SetRowRange(int row, HUDContactEntry const& entry);
    // outName stays empty when an object keeps its label.
    bool SetRowName(int row, HUDContactEntry const& entry, IObjRW* obj, IObjRW const* player, bool refreshNames,
                    std::wstring& outName);

    // Exchanges the labels of the rows with the strings of the name texts. A second call puts
    // them back.
    void SwapRowLabels();

    CHUD_ContactList(CHUD_ContactList const&) = delete;
    CHUD_ContactList& operator=(CHUD_ContactList const&) = delete;
};
