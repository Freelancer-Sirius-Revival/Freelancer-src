// NavBar: the base-side hotspot bar. The room-switch buttons along the bottom, the service tabs
// above them (news, missions, repair, dealers, launch), the maneuver frame and tab meshes.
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

// One button of the bar: a room button or a service tab.
struct NavBarButton
{
    // Everything 0 except RoomSwitch, which is set; Position is left unwritten.
    NavBarButton();

    bool Disabled;
    // A room button ("ButtonControlN"), else a service tab ("RoomControlN").
    bool RoomSwitch;
    std::string Name;                // hotspot name, the m_INIValues key
    char const* IDsName;             // the IDS_HOTSPOT_* name looked up in HOTSPOT_IDS
    CWinControl* Control;             // the RoomControlN / ButtonControlN child
    RoomButtonInfo const* Hotspot;   // the RoomData hotspot, null for the launch tab
    bool Open;                      // its service window is open (slid out)
    Vector Position;               // the laid-out offset (LayoutTabs)
    unsigned Type;                   // a location id (room buttons) or hotspot behaviour
};

class CNavBar : public CWinControl, public CButtonMover, public CButtonScaler  // retail: NavBar
{
public:
    CNavBar();
    ~CNavBar() override;

    // --- CWin3D / CWinControl overrides ---
    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void Draw() override;
    // The [NavBar] section of m_INIValues written to file.
    void SaveINI(FILE* file) override;
    // Only WIN_NOTIFY_CLICK (a button clicked, control = the control).
    intptr_t SetProperty(int msg, uintptr_t control, uintptr_t param3) override;

    // --- new virtual functions ---
    // Rebuild the buttons for the room just entered.
    virtual void OnLocationEntered();
    // Empty.
    virtual void Slot46(unsigned param1);

    // --- CButtonMover / CButtonScaler ---
    void OnMoveFinished() override;
    void OnScaleFinished() override;

    // Per button enabled state and room highlight, then LayoutRoomButtons and LayoutTabs(true).
    void Refresh();
    // Lay the service tabs out above the selected room button.
    void LayoutTabs(bool animate);
    // Lay the room buttons out and pick the maneuver frame mesh.
    void LayoutRoomButtons();
    // The repair tab enabled only while the ship needs repair and force (force disabled) is
    // clear.
    void RefreshRepairTab(bool force);
    // SetProperty(WIN_PROP_CLOSE_FROM_OUTSIDE) on NN_Repair, NN_ShipTrader, NN_News,
    // NN_MissionVendor.
    static void NotifyServiceWindows();
    // m_INIValues[name] = value (a buffer of at least 0x80 bytes, larger for a longer value).
    bool SetINIValue(char const* name, char const* value);
    // Rebuild the button list from the current room's hotspots.
    void Rebuild();
    // Push a button onto the list, bound to the next free
    // RoomControl / ButtonControl child; null when no such child exists.
    NavBarButton* AddButton(unsigned type, bool param2, bool roomSwitch,
                             char const* name, char const* idsName);
    // Fade out to button's room, or (second call) enter it.
    void SelectRoomButton(NavBarButton* button);
    // The desk camera of Current's room, then fade back in.
    void CameraToDesk();
    // Slide a service tab out (queued while animating).
    void OpenService(NavBarButton* button);
    // Shrink the service background (queued while animating).
    void CloseService(NavBarButton* button);
    // The background scale of a service type.
    static float ServiceScale(unsigned type);
    // The service type's background at scale (MakeScaledBackground).
    void MakeServiceBackground(unsigned type, float scale);
    // A button's action.
    void OnButtonClicked(NavBarButton* button);
    // The state transition script from -> to, or to's camera move.
    void ActivateButton(NavBarButton* from, NavBarButton* to);
    // Swap which of the desk / dealer tabs is shown.
    void ToggleDealerTabs(bool showDesk);
    // Play name as a Gf script sequence (ScriptDone at its stop).
    void StartScript(char const* name, bool fade, bool letterbox);
    // The stop callback of StartScript and of the camera tracks.
    static void __cdecl ScriptDone(void* bar, void* param2, bool param3);
    // A room character was clicked; true when the bar took the click.
    bool CharacterClicked(CCharacterObject* character, CharacterRole role);
    // Replace the "ScaledBackground" child and scale its instance.
    void MakeScaledBackground(float scale, char const* mesh, Vector const* position);

    // --- static entry points that find the "NavBar" window ---
    // The "NavBar" window, created when missing, told the room was entered
    // (OnLocationEntered).
    static void Ensure();
    // Every "RoomControl1..9" / "ButtonControl1..9" window deleted (no Destroy).
    static void DeleteRoomControls();
    // The "NavBar" window's background, the room controls and the bar itself
    // destroyed.
    static void DestroyBar();
    // The bar hands over to the ship dealer (NNInventoryOpenShipDealer).
    static void OpenDealer(int index);
    // The first button of type activated (unless a repair redirect runs).
    static void OpenButton(unsigned type);
    // The open service tab closed (NotifyServiceWindows first when notify).
    static void CloseBarService(bool notify);
    // A NavBar and one of the four service windows exist.
    static bool HasServiceWindow();
    // The NavBar's mover or scaler runs (no AsWinControl test).
    static bool IsBarAnimating();
    // RefreshRepairTab(force) on the bar.
    static void RefreshBarRepairTab(bool force);
    // CharacterClicked on the bar; false without one.
    static bool BarCharacterClicked(CCharacterObject* character, CharacterRole role);
    // ToggleDealerTabs(false) on the bar.
    static void ShowDealerTab();
    // Decomp-only: the bar's launch button pressed (a plugin's Launch). False without a bar, a
    // launch button, or while the bar slides.
    static bool LaunchFromBar();

    bool IsAnimating() const { return CButtonMover::IsActive() || CButtonScaler::IsActive(); }

    bool GetRepairRedirect() const { return m_RepairRedirect; }
    void SetReturnToDesk(bool value) { m_ReturnToDesk = value; }

private:
    bool IsFading() const { return m_FadingOut || m_FadingIn; }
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
    std::map<std::string, char*> m_INIValues; // values: buffers of at least 0x80 bytes
    char const* m_DefaultMesh;                // set by Create, not by the ctor
    std::list<std::string> m_RoomControlNames;
    std::list<std::string> m_ButtonControlNames;
public:
    NavBarButton* Current;
private:
    bool m_FadingOut;
    float m_FadeTimer;
    bool m_FadingIn;
    bool m_VirtualRoomPending;
    unsigned m_VirtualRoomLocation;
    bool m_ScriptRunning;
    float m_LayoutDelay;
    bool m_RepairRedirect;
    bool m_ReturnToDesk;
    CWinControl* m_ManeuverFrame;
    CWinControl* m_ManeuverTab;
    CCharacterObject* m_PendingCharacter;
    bool m_CharacterPending;
    CWinControl* m_ScaledBackground;
    NavBarButton* m_ClosingButton;
    NavBarButton* m_QueuedClose;
    NavBarButton* m_QueuedOpen;

    CNavBar(CNavBar const&) = delete;
    CNavBar& operator=(CNavBar const&) = delete;
};
