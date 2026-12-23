// The bar at the top of a base: a button for each room, below them the tabs of the current room
// (dealers, news, missions, repair, launch).
//
// Retail: freelancer.exe, Client\GF\NavBar.cpp.

#pragma once

#include "Interface/Controls/ButtonMover.h"
#include "Interface/WinControl.h"

#include <list>
#include <map>
#include <stdio.h>
#include <string>

struct RoomButtonInfo;
struct CCharacterObject;
enum CharacterRole : int;

// A room button or a tab of the bar.
struct NavBarButton
{
    // Position is not set.
    NavBarButton();

    bool Disabled;
    // A room button (control ButtonControlN), otherwise a tab (RoomControlN).
    bool RoomSwitch;
    std::string Name;                // key in m_INIValues
    char const* IDsName;             // IDS_HOTSPOT_* name of the tooltip
    CWinControl* Control;
    RoomButtonInfo const* Hotspot;   // null for the launch tab
    bool Open;                      // its window is open
    Vector Position;               // set by LayoutTabs
    unsigned Type;                   // room id or HOTSPOT_* behaviour
};

class CNavBar : public CWinControl, public CButtonMover, public CButtonScaler  // retail: NavBar
{
public:
    CNavBar();
    ~CNavBar() override;

    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void Draw() override;
    // Writes the [NavBar] section.
    void SaveINI(FILE* file) override;
    // Handles WIN_NOTIFY_CLICK of a button; control is the button's control.
    intptr_t SetProperty(int msg, uintptr_t control, uintptr_t extra) override;

    // Creates the buttons of the room that was entered.
    virtual void OnLocationEntered();

    void OnMoveFinished() override;
    void OnScaleFinished() override;

    // Updates the state of every button and the layout.
    void Refresh();
    // Places the tabs below the button of the current room.
    void LayoutTabs(bool animate);
    // Places the room buttons.
    void LayoutRoomButtons();
    // The repair tab is enabled while the ship needs repair, unless force is set.
    void RefreshRepairTab(bool force);
    // Tells the windows of repair, ships, news and missions to close.
    static void NotifyServiceWindows();
    bool SetINIValue(char const* name, char const* value);
    // Creates the buttons again from the hotspots of the room.
    void Rebuild();
    // Null when all controls of its kind are in use.
    NavBarButton* AddButton(unsigned type, bool roomSwitch, char const* name, char const* idsName);
    // The first call starts the fade to black; the second one enters the room.
    void SelectRoomButton(NavBarButton* button);
    // Moves the camera to the desk of the selected room and fades in.
    void CameraToDesk();
    // Slides the tab to the window it opens. Waits for a running animation.
    void OpenService(NavBarButton* button);
    // Shrinks the background of the window. Waits for a running animation.
    void CloseService(NavBarButton* button);
    // Scale of the background of a window.
    static float ServiceScale(unsigned type);
    void MakeServiceBackground(unsigned type, float scale);
    void OnButtonClicked(NavBarButton* button);
    // Plays the script that leads from one hotspot to the other, or moves the camera.
    void ActivateButton(NavBarButton* from, NavBarButton* to);
    // A click. A hotspot with state_read first plays its transition from the current button.
    void PressButton(NavBarButton* button);
    // Shows either the desk tab or the dealer tab.
    void ToggleDealerTabs(bool showDesk);
    // name is a script file. ScriptDone runs when it stops.
    void StartScript(char const* name, bool fade, bool letterbox);
    // Called when a script or a camera movement stops.
    static void __cdecl ScriptDone(void* bar, bool aborted);
    // Returns true when the bar handles the click.
    bool CharacterClicked(CCharacterObject* character, CharacterRole role);
    // Replaces the background of the window that opens.
    void MakeScaledBackground(float scale, char const* mesh, Vector const* position);

    // Creates the bar when there is none and tells it that a room was entered.
    static void Ensure();
    static void DeleteRoomControls();
    static void DestroyBar();
    // Opens the ship dealer.
    static void OpenDealer(int index);
    // Clicks the first button of this type, unless the bar is on its way to the repair window.
    static void OpenButton(unsigned type);
    // Closes the open tab. With notify the windows are told first.
    static void CloseBarService(bool notify);
    // True while a window of repair, ships, news or missions is open.
    static bool HasServiceWindow();
    static bool IsBarAnimating();
    static void RefreshBarRepairTab(bool force);
    // False without a bar.
    static bool BarCharacterClicked(CCharacterObject* character, CharacterRole role);
    static void ShowDealerTab();
    // Decomp-only: clicks the launch tab for a plugin. False when that is not possible now.
    static bool LaunchFromBar();

    bool IsAnimating() const { return CButtonMover::IsActive() || CButtonScaler::IsActive(); }

    bool GetRepairRedirect() const { return m_RepairRedirect; }
    void SetReturnToDesk(bool value) { m_ReturnToDesk = value; }

private:
    // The change to another view of the room: out, then in.
    enum FadeStep
    {
        FADE_NONE,
        FADE_OUT,
        FADE_IN
    };

    bool IsFading() const { return m_FadeStep != FADE_NONE; }
    bool CanUseBar() const;
    void UpdateButtonVisibility(bool barUp);
    void UpdateRoomTransition();
    void TryReturnToDesk();
    void OpenRepairAtEquipmentDealer(NavBarButton* repair);
    void TryOpenRepair();
    int CountEnabledTabs() const;
    NavBarButton* FindTab(unsigned type);
    NavBarButton* FindOpenTab();
    void CloseOpenService();
    void StartServiceClose(NavBarButton* button);
    void DeleteScaledBackground();
    bool IsHotspotShown(RoomButtonInfo const* hotspot) const;
    void HideUnusedControls(std::list<std::string>& names);

    std::string m_VirtualRoom;
public:
    std::list<NavBarButton> Buttons;
private:
    std::map<std::string, std::string> m_INIValues;
    char const* m_DefaultMesh;                // set by Create
    std::list<std::string> m_RoomControlNames;
    std::list<std::string> m_ButtonControlNames;
public:
    NavBarButton* Current;
private:
    FadeStep m_FadeStep;
    float m_FadeTimer;
    bool m_VirtualRoomPending;
    unsigned m_VirtualRoomLocation;
    bool m_ScriptRunning;
    float m_LayoutDelay;
    bool m_RepairRedirect;
    bool m_ReturnToDesk;
    CWinControl* m_ManeuverFrame;
    CWinControl* m_ManeuverTab;
    CCharacterObject* m_PendingCharacter; // clicked again when the room is shown
    CWinControl* m_ScaledBackground;
    NavBarButton* m_ClosingButton;
    NavBarButton* m_QueuedClose;
    NavBarButton* m_QueuedOpen;

    CNavBar(CNavBar const&) = delete;
    CNavBar& operator=(CNavBar const&) = delete;
};
