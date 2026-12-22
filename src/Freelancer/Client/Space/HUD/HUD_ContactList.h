// CHUD_ContactList / [ContactList]: the contact list the target panel swaps in
// (TARGET_PANEL_CONTACT_LIST) and the formation list (TARGET_PANEL_FORMATION): up to eight rows
// of icon / range / name, a scroll bar and five filter buttons (important, ships, solars, loot,
// all).
//
// Retail: freelancer.exe, Client\Space\HUD_ContactList.cpp.

#pragma once

#include "Interface/EventHandler.h"
#include "HUD.h"
#include "Interface/WinControl.h"

#include <list>
#include <stdint.h>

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

// "Rebuild the contact list on the next Draw()". Raised by BestPathObjectivesChanged(),
// cleared by the constructor and by Draw() when it consumes it.
extern bool g_HUDContactListRefreshRequested;

// HUDContactEntry::Kind, the row's icon and tooltip: named after the icon mesh of each index
// (CONTACT_ICON_PATHS).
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
    CONTACT_GROUP_MEMBER = 0xf,  // another player in the player's group
    CONTACT_NONE = -1,           // CHUD_ContactList::ClassifyContact(): no row kind
};

// CHUD_ContactList::m_FilterMode, one per filter button.
enum ContactFilter : int
{
    CONTACT_FILTER_IMPORTANT = 0,  // "ImportantFilterButton"
    CONTACT_FILTER_SHIPS = 1,      // "ShipsFilterButton"
    CONTACT_FILTER_SOLARS = 2,     // "SolarFilterButton"
    CONTACT_FILTER_LOOT = 3,       // "LootFilterButton"
    CONTACT_FILTER_ALL = 4,        // "AllFilterButton"
};

// One row source of the list.
struct HUDContactEntry
{
    // The watcher takes obj; the "is the player's target listed" latch depends on the kind,
    // see the .cpp.
    HUDContactEntry(ContactKind kind, IObjRW* obj, float distance, unsigned id, int index);
    // A fresh watcher on the other's target plus a field copy.
    HUDContactEntry(HUDContactEntry const& other);
    // The implicit destructor only releases the watcher.

    // The IObjRW the watcher watches, or null: the object the row stands for.
    IObjRW* Object() const;

    ContactKind Kind;            // the icon / tooltip row
    BaseWatcher Watcher;
    float Distance;              // sort key, the range text
    unsigned ID;                 // the watched object's GetID()
    // Waypoint / best-path index (CONTACT_PLAYER_WAYPOINT / CONTACT_BEST_PATH_WAYPOINT).
    int Index;
    bool WatchListed;           // the object is on the client watch list

private:
    HUDContactEntry& operator=(HUDContactEntry const&) = delete;
};

int const CONTACT_LIST_ROWS = 8;
int const CONTACT_LIST_ICON_COUNT = 16;


// retail: HUD_ContactList
class CHUD_ContactList : public CHUDItem, public CWinControl, public CEventHandler
{
public:
    // The reader is not read.
    explicit CHUD_ContactList(INIReader& reader);
    ~CHUD_ContactList() override;

    // Follow the target panel's mode: shown in TARGET_PANEL_CONTACT_LIST and
    // TARGET_PANEL_FORMATION; a mode change swaps the filter buttons for the formation title.
    void Render(CSpaceCamera* camera, float deltaSeconds) override;

    // Build the rows, the filter buttons and the scroll bar; look the icon tiles up.
    bool Create(CWin3D* newParent, void* data) override;
    // CWin3D's child walk unless the mouse pick is blocked.
    void Update() override;
    // Show the window when it should be up, then CWin3D's inactive child walk.
    void UpdateInactive() override;
    // Rebuild at the configured interval or when dirty, then refresh and draw the visible rows.
    void Draw() override;
    // WIN_NOTIFY_CLICK, WIN_NOTIFY_DOUBLE_CLICK and WIN_NOTIFY_SCROLL_VALUE.
    intptr_t SetProperty(int msg, uintptr_t param2, uintptr_t param3) override;

    // USER_NEXT_TARGET / USER_PREV_TARGET: the next / previous contact.
    bool OnEvent(unsigned msgID) override;

    // Select row index of the list.
    void SelectEntry(int index);
    // Rebuild m_Contacts.
    void RebuildContacts();
    // The row kind of an object, CONTACT_NONE for none. `this` is not read.
    ContactKind ClassifyContact(CSimple const* object);
    // Push a ship row for ship / its client object gameobj.
    void AddShipEntry(CShip const* ship, CClientGameobj* gameobj);

private:
    ButtonMontageTile* m_Tiles[CONTACT_LIST_ICON_COUNT];     // per-kind icon tile
    ButtonMontageTile* m_ChatTile;      // "interface\HUD\HUD_chat.3db"
    CNNButtonControl* m_Icons[CONTACT_LIST_ROWS];         // "ContactListIcon%d"
    CNNTextControl* m_RangeTexts[CONTACT_LIST_ROWS];      // "ContactListRangeText%d"
    CNNTextControl* m_NameTexts[CONTACT_LIST_ROWS];       // "ContactListNameText%d"
    CUIScroll* m_Scroll;                  // "ContactListScroll"
    std::list<HUDContactEntry> m_Contacts;
    unsigned m_ScrollPos;                // ctor 0; first visible row
    float m_RebuildTimer;                // starts at the rebuild interval
    CWinControl* m_ImportantButton;       // "ImportantFilterButton"
    CWinControl* m_ShipsButton;           // "ShipsFilterButton"
    CWinControl* m_SolarButton;           // "SolarFilterButton"
    CWinControl* m_LootButton;            // "LootFilterButton"
    CWinControl* m_AllButton;             // "AllFilterButton"
    ContactFilter m_FilterMode;
    bool m_Dirty;                       // rebuild on the next Draw()
    CEquip* m_Scanner;                   // the player ship's scanner (EQUIP_TYPE_SCANNER)
    int m_LastPanelMode;                 // the target panel's last mode
    CWinControl* m_FormationTitle;        // "FormationTitle"
    IFont* m_HUDSmallFont;               // "HudSmall"
    IFont* m_PlayerNameFont;             // "PlayerName"
    // A row's own label (the client object's FontString), swapped into the name text around
    // the draw; zeroed at the top of every Draw().
    FontString* m_RowLabels[CONTACT_LIST_ROWS];
    float m_NameRefreshTimer;            // refresh trade lane names on the next layout after 30 s

private:
    // RebuildContacts()' phases.
    void AddFormationContacts(CShip const* playerShip);
    void AddLeaderAndFollowers(CShip const* playerShip);
    void AddGroupMembers(CShip const* playerShip);
    void AddShipByID(unsigned shipID);
    void AddShipContacts(IObjRW* player, Vector const& playerPos, float rangeSq, unsigned excludeID);
    void AddLootContacts(Vector const& playerPos, bool limited, float rangeLimit, unsigned excludeID);
    void AddSolarContacts(Vector const& playerPos, bool limited, float rangeLimit, unsigned excludeID);
    void AddLargeSolars(Vector const& playerPos, bool limited, float rangeLimit, unsigned excludeID);
    void AddNearbySolars(Vector const& playerPos, bool limited, float rangeLimit, unsigned excludeID);
    void AddSolarByType(CSimple const* simple, CClientGameobj* gameobj, double distSq, bool depotsShown);
    void AddWaypointContacts();
    void AddWatchListContacts(unsigned excludeID);
    void AddUnlistedTarget(CShip const* playerShip);
    // Draw()'s timed rebuild.
    bool RebuildWhenDue();
    // Draw()'s rows.
    bool RefreshRow(int row, HUDContactEntry& entry, IObjRW* player, unsigned playerTargetID);
    bool LayOutRow(int row, HUDContactEntry& entry, IObjRW* player, unsigned playerTargetID,
                   bool refreshNames);
    void SetRowIcon(int row, ContactKind kind, IObjRW* obj);
    void PulseRowUnderCursor(int row, Vector const& ray, ColorRGBA8& colour);
    void SetRowColour(int row, ColorRGBA8 const& colour);
    void SetRowRange(int row, HUDContactEntry const& entry);
    bool SetRowName(int row, HUDContactEntry const& entry, IObjRW* obj, IObjRW* player, bool refreshNames,
                    wchar_t* name);

    // Every row with a label lends it to its name text; called again, the texts get their own back.
    void SwapRowLabels();

    CHUD_ContactList(CHUD_ContactList const&) = delete;
    CHUD_ContactList& operator=(CHUD_ContactList const&) = delete;
};
