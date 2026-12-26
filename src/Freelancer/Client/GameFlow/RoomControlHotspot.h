// The buttons of a room: exits, launch, news and missions.
//
// Retail: freelancer.exe, Client\Gf\RoomControlHotspot.cpp.

#pragma once

#include "Common/IDTypes.h"

// CRoomRuntime::BuildButtons creates one for each hotspot of the room's ini file; the `behavior`
// value chooses the class. CNavBar activates them through CRoomRuntime::NotifyControllers. The
// dealer, front desk and other behaviours are handled by CNavBar alone.

class CRoomButton
{
public:
    CRoomButton();
    virtual ~CRoomButton();
    virtual void Activate();
    virtual void Update(float delta);

    void Set(BaseRoomID location, int behavior);

    BaseRoomID GetLocation() const { return m_Location; }
    int GetBehavior() const { return m_Behavior; }

private:
    // Id of the room that the hotspot leads to, or 0.
    BaseRoomID m_Location;
    // HOTSPOT_* value.
    int m_Behavior;

    CRoomButton(const CRoomButton&) = delete;
    CRoomButton& operator=(const CRoomButton&) = delete;
};

enum ExitDoorState : int
{
    EXIT_DOOR_STATE_IDLE = 0,
    EXIT_DOOR_STATE_FADING = 1,
    EXIT_DOOR_STATE_FADED = 2,
};

// What happens when the fade is over.
enum ExitDoorMode : int
{
    EXIT_DOOR_MODE_LOCATION = 0, // enters another room
    EXIT_DOOR_MODE_LAUNCH = 1,   // launches the ship
};

// Fades to black, then enters another room or launches the ship.
class CExitDoorButton : public CRoomButton
{
public:
    CExitDoorButton();
    ~CExitDoorButton() override;
    void Activate() override;
    void Update(float delta) override;

private:
    ExitDoorState m_State;

protected:
    ExitDoorMode m_Mode;

private:
    float m_Elapsed = 0.0f; // seconds, set by Activate
};

class CLaunchButton : public CExitDoorButton
{
public:
    CLaunchButton();
};

// Opens the news window. The destructor closes it.
class CNewsVendorButton : public CRoomButton
{
public:
    CNewsVendorButton();
    ~CNewsVendorButton() override;
    void Activate() override;
};

// Opens the mission window. The destructor closes it.
class CMissionVendorButton : public CRoomButton
{
public:
    CMissionVendorButton();
    ~CMissionVendorButton() override;
    void Activate() override;
};
