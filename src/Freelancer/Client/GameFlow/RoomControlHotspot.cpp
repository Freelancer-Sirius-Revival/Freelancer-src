// The buttons of a room and CRoomRuntime::BuildButtons.
//
// Retail: freelancer.exe, Client\Gf\RoomControlHotspot.cpp.

#include "RoomControlHotspot.h"

#include "Common/Graphics/FadeToBlack.h"
#include "ObjectShip.h"
#include "Common/Mouse.h"
#include "LocationController.h"
#include "NavBar.h"
#include "NeuroNet/Missions/NNMissionVendor.h"
#include "Interface/Win3D.h"
#include "Interface/WinFactory.h"
#include "RoomControl.h"

#include "Common/FLIDMaker.h"
#include "DACOM/DACOM.h"

// Retail: 0x0044d2c0
CRoomButton::CRoomButton()
    : m_Location(NO_ROOM_ID)
    , m_Behavior(0)
{
}

// Retail: 0x0044d300
CRoomButton::~CRoomButton()
{
}

// Retail: 0x00401e90
void CRoomButton::Activate()
{
}

// Retail: 0x0053e4a0
void CRoomButton::Update(float /*Delta*/)
{
}

// Retail: 0x0044d310
void CRoomButton::Set(BaseRoomID location, int behavior)
{
    m_Location = location;
    m_Behavior = behavior;
}

// Retail: 0x0044ced0
void CRoomRuntime::BuildButtons()
{
    const RoomData* const room = this->m_Room;
    for (const RoomButtonInfo* const info : room->Hotspots)
    {
        const int behavior = info->Behavior;

        std::unique_ptr<CRoomButton> button;
        switch (behavior)
        {
        case HOTSPOT_EXIT_DOOR:
            button = std::make_unique<CExitDoorButton>();
            break;
        case HOTSPOT_NEWS_VENDOR:
            button = std::make_unique<CNewsVendorButton>();
            break;
        case HOTSPOT_MISSION_VENDOR:
            button = std::make_unique<CMissionVendorButton>();
            break;
        case HOTSPOT_LAUNCH:
            button = std::make_unique<CLaunchButton>();
            break;
        case HOTSPOT_START_DEALER:
        case HOTSPOT_FRONT_DESK:
            button = std::make_unique<CRoomButton>();
            break;
        case HOTSPOT_START_SHIP_DEALER:
        case HOTSPOT_START_EQUIP_DEALER:
        case HOTSPOT_MOVE_RIGHT:
        case HOTSPOT_MOVE_LEFT:
        case HOTSPOT_VIRTUAL_ROOM:
        case HOTSPOT_REPAIR:
            // Handled by CNavBar.
            continue;
        case NO_HOTSPOT_BEHAVIOR:
            // Logged when the room was read.
            continue;
        default:
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Unknown button behavior type [%d]\n",
                  __FILE__, __LINE__, behavior);
            continue;
        }
        BaseRoomID location = NO_ROOM_ID;
        if (!info->RoomSwitch.empty())
            location = MakeLocationID(m_BaseID, info->RoomSwitch.c_str());
        button->Set(location, behavior);
        m_Controllers.push_back(std::move(button));
    }
}

CExitDoorButton::CExitDoorButton()
    : m_State(EXIT_DOOR_STATE_IDLE)
    , m_Mode(EXIT_DOOR_MODE_LOCATION)
{
}

// Retail: 0x0044d1a0
CExitDoorButton::~CExitDoorButton()
{
}

// The sound of the next room starts during the fade.
// Retail: 0x0044d330
void CExitDoorButton::Activate()
{
    if (m_State != EXIT_DOOR_STATE_IDLE)
        return;
    m_State = EXIT_DOOR_STATE_FADING;
    m_Elapsed = 0.0f;
    SetFadeTarget(FADE_LEVEL_COVERED, 1.0f / GetFadeDuration());
    SetClientMouseCursorDrawFlag(false);
    ApplyClientLocationAudio(GetLocation());
}

// Retail: 0x0044d380
void CExitDoorButton::Update(float delta)
{
    if (m_State == EXIT_DOOR_STATE_IDLE)
        return;
    if (m_State == EXIT_DOOR_STATE_FADING)
    {
        const double sum = (double)delta + m_Elapsed;
        m_Elapsed = (float)sum;
        if (sum < GetFadeDuration())
            return;
        m_State = EXIT_DOOR_STATE_FADED;
        SetClientMouseCursorDrawFlag(true);
        SetFadeImmediate(FADE_LEVEL_COVERED);
        return;
    }
    if (m_State != EXIT_DOOR_STATE_FADED)
        return;
    if (m_Mode == EXIT_DOOR_MODE_LOCATION)
    {
        QueueClientLocationChange(GetLocation(), 0.0f, false);
        m_State = EXIT_DOOR_STATE_IDLE;
        return;
    }
    if (m_Mode == EXIT_DOOR_MODE_LAUNCH)
    {
        GFObjectShip()->PlayLaunchScript();
    }
    m_State = EXIT_DOOR_STATE_IDLE;
}

CLaunchButton::CLaunchButton()
{
    m_Mode = EXIT_DOOR_MODE_LAUNCH;
}

// Retail: 0x0044d410
CNewsVendorButton::CNewsVendorButton()
{
}

// Retail: 0x0044d450
CNewsVendorButton::~CNewsVendorButton()
{
    CWin3D* const window = Win3DFindByName("NN_News");
    if (window != nullptr)
    {
        CNavBar::CloseBarService(false);
        CWin3D::DeleteTree(window);
    }
}

// Retail: 0x0044d4e0
void CNewsVendorButton::Activate()
{
    CWin3D* const window = Win3DFindByName("NN_News");
    if (window != nullptr)
    {
        CNavBar::CloseBarService(false);
        CWin3D::DeleteTree(window);
    }
    WinFactoryCreate("NN_News", "NN_News", nullptr, nullptr);
}

// Retail: 0x0044d540
CMissionVendorButton::CMissionVendorButton()
{
}

// Retail: 0x0044d580
CMissionVendorButton::~CMissionVendorButton()
{
    CWin3D* const window = Win3DFindByName("NN_MissionVendor");
    if (window != nullptr)
        static_cast<CNNMissionVendor*>(window)->CloseWindow();
}

// Retail: 0x0044d5e0
void CMissionVendorButton::Activate()
{
    WinFactoryCreate("NN_MissionVendor", "NN_MissionVendor", nullptr, nullptr);
    SetClientMouseCursorDrawFlag(true);
}
