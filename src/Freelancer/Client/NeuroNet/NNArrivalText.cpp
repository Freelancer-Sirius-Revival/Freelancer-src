// The arrival caption: the name of the base or system, typed out when the player arrives.
//
// Retail: freelancer.exe, class NN_ArrivalText.

#include "NNArrivalText.h"
#include "NNModal.h"

#include "Core/Player.h"
#include "NeuroNet/Economy/BaseMarket.h"
#include "Core/FrameTimer.h"
#include "Space/HUD/HUDComm.h"
#include "Common/Fonts/IDsStrings.h"
#include "Common/MiscUtil.h"
#include "Common/Mouse.h"
#include "GameFlow/LocationController.h"
#include "NeuroNet/Economy/InfocardMap.h"
#include "NeuroNet/Missions/KnowledgeMap.h"
#include "Common/Fonts/FontString.h"
#include "Interface/Controls/NNRolloverControl.h"
#include "Interface/Controls/ToolTipHoverInfo.h"
#include "GameFlow/NavBar.h"
#include "NNMainButton.h"
#include "NNMessaging.h"
#include "NeuroNet/Economy/NNTrade.h"
#include "NeuroNet/Missions/NNStoryStar.h"
#include "Interface/Controls/NNTextControl.h"
#include "Interface/Controls/UIPulse.h"
#include "Space/PlayerBehavior.h"
#include "GameFlow/RoomControl.h"
#include "Space/Letterbox.h"
#include "Interface/Win3D.h"
#include "Interface/WinFactory.h"

#include "Common/FLIDMaker.h"
#include "Common/DecompExtended.h"
#include "Common/Universe.h"
#include "Common/CmnMisc.h"
#include "Resources/StringIDs.h"

#include <stdio.h>
#include <string>
#include <string.h>
#include <wchar.h>
#include <windows.h>

namespace
{
    CWinfactory<CNNArrivalText> s_NNArrivalTextFactory("NN_ArrivalText");

    // The only window, or null.
    CNNArrivalText* s_NNArrivalText = nullptr;

    CNNArrivalText* EnsureNNArrivalText()
    {
        if (s_NNArrivalText == nullptr)
            WinFactoryCreate("NN_ArrivalText", "NN_ArrivalText", nullptr, nullptr);
        return s_NNArrivalText;
    }

    // 0 when the system is unknown.
    int PlayerSystemStridName()
    {
        const Universe::ISystem* const system =
            Universe::GetSystem(GetPlayerStarSystemID());
        if (system == nullptr)
            return 0;
        return system->GetStridName();
    }

    constexpr float ARRIVAL_SECONDS_PER_CHAR = 0.06f;
    constexpr int ARRIVAL_TYPE_MS_PER_CHAR = 60;
    constexpr float ARRIVAL_SHOW_DELAY_SECONDS = 2.0f;
    constexpr float ZONE_SHOW_DELAY_SECONDS = 0.25f;
    constexpr float ARRIVAL_HURRY_DELAY_SECONDS = 1.0f;

    // [ArrivalText] typewriter and show_system_arrival.
    bool s_ArrivalTypewriter = true;
    bool s_ShowSystemArrival = true;

    // [ArrivalText] system_name_ids_offset: added to the string id of the system's name.
    int s_ArrivalSystemNameOffset = 0;

    const DecompExtended::Key ARRIVAL_TEXT_KEYS[] = {
        DecompExtended::Bool("ArrivalText", "typewriter", &s_ArrivalTypewriter, true,
                           DecompExtended::SIDE_CLIENT,
                           "Arrival caption appears letter by letter. false: it appears at once."),
        DecompExtended::Bool("ArrivalText", "show_system_arrival", &s_ShowSystemArrival, true,
                           DecompExtended::SIDE_CLIENT,
                           "System name is shown on entering space. Arrival captions of bases do "
                           "not change."),
        DecompExtended::Int("ArrivalText", "system_name_ids_offset", &s_ArrivalSystemNameOffset, 0,
                          DecompExtended::SIDE_CLIENT, "string ids",
                          "System name in the arrival caption is the string with id strid_name "
                          "plus this value. 1: string after the system name.")
            .Range(-1048575.0, 1048575.0),
    };

    DecompExtended::Registration s_ArrivalTextKeysRegistration(ARRIVAL_TEXT_KEYS);

    // The [Territory] of universe.ini that replaces the format of the caption of the player's system,
    // or null.
    const Universe::Territory* FindArrivalTerritory()
    {
        const StarSystemID playerSystem = GetPlayerStarSystemID();
        for (const Universe::Territory& territory : Universe::GetTerritories())
        {
            if (territory.SystemArrivalStrid == 0)
                continue;
            for (const StarSystemID systemID : territory.Systems)
            {
                if (systemID == playerSystem)
                    return &territory;
            }
        }
        return nullptr;
    }
} // namespace

std::wstring FormatTwoNames(unsigned formatIDs, unsigned firstIDs, unsigned secondIDs)
{
    return FormatText(GetIDsText(formatIDs).c_str(), GetIDsText(firstIDs).c_str(),
                      GetIDsText(secondIDs).c_str());
}

CNNArrivalText::CNNArrivalText()
{
    s_NNArrivalText = this;
}

// Retail: 0x0045abb0
CNNArrivalText::~CNNArrivalText()
{
    s_NNArrivalText = nullptr;
}

// Retail: 0x0045abd0
bool CNNArrivalText::Create(CWin3D*, void* data)
{
    const Vector captionPosition = {-0.45f, 0.24f, 0.0f};
    m_Caption = CreateTextControl("ArrivalText", "PageHeader", &captionPosition, nullptr, 0.95f,
                                  0.06f, NO_TEXT, FONT_ALIGN_START, NO_TOOL_TIP,
                                  TEXT_ANCHOR_TOP_LEFT);

    m_Caption->HideAndDeactivate();

    SetOffset(0.0f, 0.0f, -1.0f);
    SetPosition(&Placement.translation);

    m_HoldTime = 2.0f;
    Delay = 4.0f;

    return CWin3D::Create(GetParent(), data);
}

void CNNArrivalText::DestroySelf()
{
    CWin3D::DeleteTree(this);
}

// Retail: 0x0045acc0
void CNNArrivalText::Update()
{
    if (NNMainButtonHasActivePanel())
    {
        DestroySelf();
        return;
    }

    if (m_WaitForLetterbox)
    {
        if (IsLetterboxVisible())
        {
            m_Caption->HideAndDeactivate();
            return;
        }
        if (Delay <= 0.0f)
            m_Caption->ShowAndActivate();
    }

    // The mission banner and the comm window end a caption that is shown.
    const bool wasVisible = m_Caption->HasFlag(WIN3D_VISIBLE);
    if (Delay <= 0.0f && wasVisible)
    {
        if (StoryStarIsBannerOpen() || HUDCommIsWindowOpen())
        {
            DestroySelf();
            return;
        }
    }

    CWin3D::Update();

    if (!m_Caption->HasFlag(WIN3D_VISIBLE))
    {
        if (!StoryStarIsBannerOpen() && !HUDCommIsWindowOpen())
        {
            Delay -= (float)GetClientFrameTimeCapped();
            if (Delay < 0.0f)
                m_Caption->ShowAndActivate();
        }
    }
    else if (!m_Caption->IsTypewriter())
    {
        m_HoldTime -= (float)GetClientFrameTimeCapped();
        if (m_HoldTime < 0.0f)
        {
            DestroySelf();
            return;
        }
    }

    if (s_ArrivalTypewriter && !wasVisible && m_Caption->HasFlag(WIN3D_VISIBLE))
        m_Caption->SetTypewriter(true, ARRIVAL_TYPE_MS_PER_CHAR);
}

// Retail: 0x0045ae90
void CNNArrivalText::ShowBaseArrival(float arrivalTime)
{
    if (!IsPlayerDocked())
        return;
    StartCaption(false);

    const int baseIDs = GetClientCurrentBaseStridName();
    const int systemIDs = PlayerSystemStridName();
    if (baseIDs == 0 || systemIDs == 0)
        return;

    std::wstring caption =
        FormatTwoNames(IDS_BASE_AND_SYSTEM_FORMAT, (unsigned)baseIDs, (unsigned)systemIDs);

    m_Caption->SetText(caption.c_str());
    const int length = (int)caption.size();

    // Typing and holding the caption end with arrivalTime.
    if (arrivalTime <= 0.0f)
        return;
    Delay = arrivalTime - ((float)length * ARRIVAL_SECONDS_PER_CHAR + m_HoldTime);
    if (Delay < 0.0f)
        Delay = 0.0f;
}

// Retail: 0x0045aff0
void CNNArrivalText::ShowSystemArrival(bool resetDelay)
{
    StartCaption(true);

    const int systemIDs = PlayerSystemStridName();
    if (systemIDs == 0)
        return;

    const unsigned nameIDs = (unsigned)(systemIDs + s_ArrivalSystemNameOffset);
    std::wstring caption;
    const Universe::Territory* const territory = FindArrivalTerritory();
    if (territory != nullptr)
        caption = FormatTwoNames((unsigned)territory->SystemArrivalStrid, nameIDs,
                                 (unsigned)territory->TerritoryStrid);
    else
        caption = FormatText(GetIDsText(IDS_SYSTEM_SENTENCE_FORMAT).c_str(),
                             GetIDsText(nameIDs).c_str());
    m_Caption->SetText(caption.c_str());

    if (resetDelay)
        Delay = ARRIVAL_SHOW_DELAY_SECONDS;
}

// Retail: 0x0045b1c0
void CNNArrivalText::ShowNamedArrival(unsigned nameIDs)
{
    StartCaption(false);

    const int systemIDs = PlayerSystemStridName();
    if (nameIDs == 0 || systemIDs == 0)
        return;

    std::wstring caption = FormatTwoNames(IDS_BASE_AND_SYSTEM_FORMAT, nameIDs, (unsigned)systemIDs);
    m_Caption->SetText(caption.c_str());
    Delay = ARRIVAL_SHOW_DELAY_SECONDS;
}

void CNNArrivalText::ShowZoneArrival(const std::vector<int>& nameIDs, const ColorRGBA8& colour)
{
    StartCaption(false, colour);

    const int systemIDs = PlayerSystemStridName();
    if (systemIDs == 0)
        return;

    std::wstring text;
    for (const int zoneIDs : nameIDs)
    {
        if (!text.empty())
            text += L'\n';
        text += FormatTwoNames(IDS_BASE_AND_SYSTEM_FORMAT, (unsigned)zoneIDs, (unsigned)systemIDs);
    }
    m_Caption->GetFontString()->EnableMultiLine();
    m_Caption->SetText(text.c_str());
    Delay = ZONE_SHOW_DELAY_SECONDS;
}

void CNNArrivalText::StartCaption(bool waitForLetterbox, const ColorRGBA8& colour)
{
    m_WaitForLetterbox = waitForLetterbox;
    m_Caption->SetColourOverride(colour, true);
}

// Retail: 0x0045b2c0
bool CNNArrivalText::IsCaptionVisible() const
{
    return m_Caption->HasFlag(WIN3D_VISIBLE);
}

bool NNArrivalTextIsCaptionVisible()
{
    return s_NNArrivalText != nullptr && s_NNArrivalText->IsCaptionVisible();
}

// Retail: 0x0045b310
void NNArrivalTextShow()
{
    if (!s_ShowSystemArrival)
        return;
    CNNArrivalText* const self = EnsureNNArrivalText();
    if (self == nullptr)
        return;
    self->ShowSystemArrival(false);
}

// Retail: 0x0045b2d0
void NNArrivalTextShowBase(float arrivalTime)
{
    CNNArrivalText* const self = EnsureNNArrivalText();
    if (self == nullptr)
        return;
    self->ShowBaseArrival(arrivalTime);
}

// Retail: 0x0045b340
void NNArrivalTextShowNamed(unsigned nameIDs)
{
    CNNArrivalText* const self = EnsureNNArrivalText();
    if (self == nullptr)
        return;
    self->ShowNamedArrival(nameIDs);
}

// Retail: 0x0045b380
void NNArrivalTextDestroy()
{
    CNNArrivalText* const self = s_NNArrivalText;
    if (self == nullptr)
        return;
    self->DestroySelf();
}

// Retail: 0x0045b3c0
void NNArrivalTextHurry()
{
    CNNArrivalText* const self = s_NNArrivalText;
    if (self == nullptr)
        return;
    if (self->Delay > 0.0f)
    {
        if (self->Delay > ARRIVAL_HURRY_DELAY_SECONDS)
            self->Delay = ARRIVAL_HURRY_DELAY_SECONDS;
        return;
    }
    self->DestroySelf();
}

// Retail: 0x0045b430
void NNArrivalTextShowRaw(float delay, uintptr_t stringID)
{
    CNNArrivalText* const self = EnsureNNArrivalText();
    if (self == nullptr)
        return;
    self->Delay = delay;
    self->StartCaption(false);
    self->GetCaption()->SetTextIDs(stringID);
}

bool NNArrivalTextIsActive()
{
    return s_NNArrivalText != nullptr;
}

void NNArrivalTextShowZones(const std::vector<int>& nameIDs, const ColorRGBA8& colour)
{
    CNNArrivalText* const self = EnsureNNArrivalText();
    if (self == nullptr)
        return;
    self->ShowZoneArrival(nameIDs, colour);
}

// Retail: 0x0045b490
void NNArrivalTextShowSystemNow()
{
    CNNArrivalText* const self = EnsureNNArrivalText();
    if (self == nullptr)
        return;
    self->ShowSystemArrival(true);
}
