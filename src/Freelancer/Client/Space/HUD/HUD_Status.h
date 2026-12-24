// [Status]: the status panel.
//
// Retail: freelancer.exe, Client\Space\HUD_Status.cpp.

#pragma once

#include "Interface/Controls/ButtonMover.h"
#include "Interface/EventHandler.h"
#include "HUD.h"
#include "HUDTarget.h"
#include "WeaponGroups.h"
#include "Interface/WinControl.h"

#include <string>
#include <vector>

class CEqObj;
class INIReader;

class CHUD_Status;
class CNNTextControl;

// Null when hud.ini has no [Status]. Most callers do not test it.
CHUD_Status* GetHUDStatus();

bool HUDStatusIsTurretView();
bool HUDStatusIsRearView();

// The steering keys turn the camera in the turret view, not the ship ([TurretView]
// steering_keys_turn_camera).
extern bool g_TurretViewKeysTurnCamera;

// Weapon list, nanobots and batteries, captions of the flight modes, and the commands for all of
// them.

struct HUDStatusCaption : HUDWideText
{
    HUDStatusCaption();
    ~HUDStatusCaption();

private:
    HUDStatusCaption(HUDStatusCaption const&) = delete;
    HUDStatusCaption& operator=(HUDStatusCaption const&) = delete;
};

// A row of the weapon list.
struct HUDStatusWeapon
{
    unsigned short SubID;
    int AmmoCount;
    int IDsName;
    bool Active;
    std::string Hardpoint;  // name of the hardpoint
    int SortKey;            // from FindHardpointRow
};

struct HUDStatusHPRow
{
    std::string Hardpoint;
    int Row;
};

int const HUD_WEAPON_ROWS = 10;

// A control of the small panel. It moves down to the lower border before the panel grows, and
// back up after the panel has shrunk.
struct PanelRowControl
{
    CWinControl* Control;
    Vector Closed;
    Vector Open;

    Vector Lowered() const;
};

class CHUD_Status : public CHUDTargetBase, public CButtonScaler
{
public:
    explicit CHUD_Status(INIReader& reader);
    ~CHUD_Status() override;

    void SetTarget(IObjRW* newTarget) override;
    // Starts the animation that opens or closes the panel.
    void ToggleExpanded() override;
    void HideExpandedControls(bool hide) override;

    bool MouseEvent(Win3DMouseEvent const* event) override;
    intptr_t OnControlNotify(WinControlNotify event, CWinControl* sender, uintptr_t value) override;

    // Next step of the animation.
    void OnMoveFinished() override;
    void OnScaleFinished() override;

    void ToggleLauncher(unsigned short subID);

    bool Create(CWin3D* newParent, void* data) override;
    void Draw() override;
    void PostDraw() override;

    void RefreshWeaponRows();

    void Update() override;

    // Turret view, rear view, mouse flight.
    void UpdateSpecialModeCaptions();

    void UpdateRepairBatteryCounts();

    // Loot that fits into the hold lies in range, and the ship is not in cruise or in a trade
    // lane.
    bool IsLootInReach();

    void ShowWeaponRows();

    // False without a server or a ship, or while the interface has the mouse.
    bool OnEvent(unsigned msgID) override;

    enum SeekerKind
    {
        SEEKER_MISSILE = 0,
        SEEKER_TORPEDO = 1,
        SEEKER_CRUISE_DISRUPTOR = 2
    };
    // Fires all launchers of this kind at the aim point.
    void FireSeekerGuns(SeekerKind kind);

    // Fires at the aim point.
    void FireWeaponGroup(int group);

    void TractorInAllLoot();

    // Sorted by hardpoint type, then by hardpoint name.
    void RebuildWeaponList();

    // Row of the table of hardpoint types, 0 when nothing fits.
    int FindHardpointRow(char const* hardpoint);


private:
    bool m_PendingWeaponGroupInit;
    // 0 to 5, or -1 when the active weapons are no stored group.
    int m_ActiveWeaponGroup;
    CWinControl* m_WeaponText[HUD_WEAPON_ROWS];
    CNNTextControl* m_WeaponNumberText[HUD_WEAPON_ROWS];
    CNNTextControl* m_AmmoText[HUD_WEAPON_ROWS];
    CWinControl* m_CloseButton;
    float m_RefreshTimer;
    std::vector<HUDStatusWeapon> m_Weapons;
    CWinControl* m_MinimizedFrame;
    // The open panel shows the weapons.
    bool m_ShowWeaponList;
    bool m_LastShowWeaponList;
    CWinControl* m_RepairButton;
    CWinControl* m_RepairCountText;
    CWinControl* m_UseBatteryButton;
    CWinControl* m_BatteryCountText;
public:
    // Changed by the space state (SpaceApp.cpp).
    bool TurretView;
    // Changed by the space state while the key is held.
    bool RearView;
private:
    CWinControl* m_SpecialModeText;
    CWinControl* m_SpecialModeTextCancel;
    CUIScroll* m_WeaponListScroll;
    int m_WeaponTopRow;              // first visible row
    bool m_PendingExpandedSync;
    bool m_DockingOrTradeLaneCaption;
    HUDStatusCaption m_Caption;
    CWinControl* m_LootButton;
    // The buttons for nanobots and batteries, and their counts.
    std::vector<PanelRowControl> m_RowControls;
    std::vector<HUDStatusHPRow> m_HPRowCache;

    // Shared by all rows.
    FontString m_GroupDigits[WEAPON_GROUP_COUNT];
    unsigned m_RowGroups[HUD_WEAPON_ROWS] = {};
    int m_GroupOrder[WEAPON_GROUP_COUNT] = {0, 1, 2, 3, 4, 5};

    void OnClick(CWinControl const* sender);
    void UpdateDockingCaption();
    void UpdateWeaponListVisibility();
    void SelectFirstWeaponGroup();
    void RefreshCountsAndRows();
    void UpdateCancelCaption();
    void RememberWeaponGroup(int group);

    // The commands of OnEvent. index counts from the start of m_Weapons, also past its end.
    void OpenView(bool weaponList);
    void SelectWeaponGroup(int group);
    void AssignWeaponGroup(int group);
    void ToggleWeapon(unsigned index);
    void FireWeapon(unsigned index);
    void TurnShipOrCamera(unsigned direction);

    int DisplayedWeaponGroup(unsigned groups) const;

    CHUD_Status(CHUD_Status const&) = delete;
    CHUD_Status& operator=(CHUD_Status const&) = delete;
};
