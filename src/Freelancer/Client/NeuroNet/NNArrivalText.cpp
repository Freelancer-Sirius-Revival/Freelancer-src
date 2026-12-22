// The arrival caption window (CNNArrivalText): the "<BASE>, <SYSTEM>" or "<SYSTEM> <region>" text
// that types itself out on arrival, its factory and the entry points that show, hurry or destroy
// it.
//
// The class is declared in NNArrivalText.h; the NeuroNet system glue is in NNModal.cpp.
//
// Retail: freelancer.exe, class NN_ArrivalText.

#include "NNArrivalText.h"
#include "NNModal.h"

#include "Core/Player.h"
#include "NeuroNet/Economy/BaseMarket.h"
#include "Core/FrameTimer.h"
#include "Space/HUD/HUDComm.h"
#include "Common/Fonts/IDsStrings.h"
#include "Common/Mouse.h"
#include "GameFlow/LocationController.h"
#include "NeuroNet/Economy/InfocardMap.h"
#include "NeuroNet/Missions/KnowledgeMap.h"
#include "Interface/Controls/CargoBarControl.h"
#include "Common/Fonts/FontString.h"
#include "Interface/Controls/NNRolloverControl.h"
#include "Interface/Controls/ToolTipHoverInfo.h"
#include "GameFlow/NavBar.h"
#include "NNMainButton.h"
#include "NNMessaging.h"
#include "NeuroNet/Economy/NNTrade.h"
#include "NeuroNet/Missions/NNStoryStar.h"
#include "Interface/Controls/NNTextControl.h"
#include "Interface/Controls/TextScratch.h"
#include "Interface/Controls/UIPulse.h"
#include "Space/PlayerBehavior.h"
#include "GameFlow/RoomControl.h"
#include "Space/Letterbox.h"
#include "Interface/Win3D.h"
#include "Interface/WinFactory.h"

#include "Common/FLIDMaker.h"
#include "Common/DecompExtended.h"
#include "Common/Universe.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "DALib/DALib.h"
#include "Resources/StringIDs.h"

#include <ctype.h>
#include <map>
#include <stdio.h>
#include <stdlib.h>
#include <string>
#include <string.h>
#include <wchar.h>
#include <windows.h>

CNNArrivalText* g_NNArrivalText = nullptr;

CWinfactory<CNNArrivalText> g_NNArrivalTextFactory("NN_ArrivalText");

// Helpers local to this file.
namespace
{
    // The head every entry point starts with: create the window when g_NNArrivalText is null,
    // then re-read the pointer.
    CNNArrivalText* EnsureNNArrivalText()
    {
        if (g_NNArrivalText == nullptr)
            WinFactoryCreate("NN_ArrivalText", "NN_ArrivalText", nullptr, nullptr);
        return g_NNArrivalText;
    }

    // The strid_name of the player's system, or 0.
    int PlayerSystemStridName()
    {
        Universe::ISystem const* const system =
            Universe::GetSystem(GetPlayerStarSystemID());
        if (system == nullptr)
            return 0;
        return system->GetStridName();
    }

    // The typing time per character ShowBaseArrival reserves.
    constexpr float ARRIVAL_SECONDS_PER_CHAR = 0.06f;
    // The same rate as the typewriter's milliseconds per character.
    constexpr int ARRIVAL_TYPE_MS_PER_CHAR = 60;
    // The delay before a named, system or text caption shows.
    constexpr float ARRIVAL_SHOW_DELAY_SECONDS = 2.0f;
    // NNArrivalTextHurry cuts a pending caption's delay to at most this.
    constexpr float ARRIVAL_HURRY_DELAY_SECONDS = 1.0f;
    // The strid_name of the first stock system (New York). The region table counts the stock
    // systems from it: Liberty, Bretonia, Rheinland and Kusari each end at the index below.
    constexpr unsigned FIRST_STOCK_SYSTEM_NAME_IDS = 0x30001;
    constexpr unsigned LIBERTY_LAST_SYSTEM_INDEX = 4;
    constexpr unsigned BRETONIA_LAST_SYSTEM_INDEX = 10;
    constexpr unsigned RHEINLAND_LAST_SYSTEM_INDEX = 16;
    constexpr unsigned KUSARI_LAST_SYSTEM_INDEX = 23;
    // A territory.ini range item names at most this many systems.
    constexpr int TERRITORY_RANGE_MAX_SYSTEMS = 1000;
    // Each Show* reads its format (ids 0x55c / 0x55d / 0x55e) with a count of 0x80. The buffer
    // holds the 0x80 wchars the count allows.
    constexpr int ARRIVAL_FORMAT_CHARS = 0x80;

    // The caption types itself out; the system arrival caption is shown and names the region.
    bool s_ArrivalTypewriter = true;
    bool s_ShowSystemArrival = true;
    bool s_ArrivalShowsRegion = true;

    // Where the system arrival caption takes the region's name from ([ArrivalText]
    // region_source): the table of the original systems, or the string after the system's
    // strid_name.
    enum ArrivalRegionSource
    {
        REGION_SOURCE_TABLE,
        REGION_SOURCE_SYSTEM_NAME_PLUS_ONE,
    };
    int s_ArrivalRegionSource = REGION_SOURCE_TABLE;

    const DecompExtended::EnumName REGION_SOURCE_NAMES[] = {
        {"table", REGION_SOURCE_TABLE},
        {"system_name_plus_one", REGION_SOURCE_SYSTEM_NAME_PLUS_ONE},
    };

    // Added to the system's strid_name for the name the system arrival caption shows
    // ([ArrivalText] system_name_ids_offset).
    int s_ArrivalSystemNameOffset = 0;

    const DecompExtended::Key ARRIVAL_TEXT_KEYS[] = {
        DecompExtended::Bool("ArrivalText", "typewriter", &s_ArrivalTypewriter, true,
                           DecompExtended::SIDE_CLIENT,
                           "Display the arrival caption one letter at a time. "
                           "Disable to show the full caption immediately."),
        DecompExtended::Bool("ArrivalText", "show_system_arrival", &s_ShowSystemArrival, true,
                           DecompExtended::SIDE_CLIENT,
                           "Show the system name on entering space. "
                           "Base arrival captions are independent."),
        DecompExtended::Bool("ArrivalText", "show_region", &s_ArrivalShowsRegion, true,
                           DecompExtended::SIDE_CLIENT,
                           "The system arrival caption of the original systems names the region "
                           "('<system> System, <region> Space'); off, it names the system "
                           "alone."),
        DecompExtended::Enum("ArrivalText", "region_source", &s_ArrivalRegionSource,
                           REGION_SOURCE_TABLE, REGION_SOURCE_NAMES, DecompExtended::SIDE_CLIENT,
                           "Region name of the system arrival caption: table (one of four "
                           "region strings for the original systems by their strid_name, none "
                           "for other systems) or system_name_plus_one (the string after each "
                           "system's strid_name, which every system then needs)."),
        DecompExtended::Int("ArrivalText", "system_name_ids_offset", &s_ArrivalSystemNameOffset, 0,
                          DecompExtended::SIDE_CLIENT, "string ids",
                          "Added to a system's strid_name for the name its arrival caption "
                          "shows; 1 shows the string after it.")
            .Range(-1048575.0, 1048575.0),
    };

    DecompExtended::Registration s_ArrivalTextKeysRegistration(ARRIVAL_TEXT_KEYS);

    // The system arrival captions of universe\territory.ini, a file of the data folder that only
    // mods have: [Systems] format = <caption with one %s for the system name>, then systems =
    // <system nicknames> lines it applies to; [Houses] house_id = <string id of the house's
    // name>, systems = <nicknames>, and format = <caption with %s for the system and %s for
    // the house> for every house of the section. A nickname list item may be a range
    // (Bw01-10 is Bw01 to Bw10). [Settings] caps = false keeps the caption's case;
    // codepage = UTF-8, OEM, MAC or a number reads the formats in that code page (default
    // ANSI). Without the file the captions are the game's own.
    struct TerritoryCaption
    {
        std::wstring Format;
        unsigned HouseIDs;    // 0 for a [Systems] caption
    };

    bool s_TerritoryLoaded = false;
    bool s_TerritoryCaps = true;
    std::map<std::string, TerritoryCaption> s_TerritoryCaptions;

    std::string LowerCase(char const* text)
    {
        std::string result(text);
        for (size_t index = 0; index < result.size(); ++index)
            result[index] = (char)tolower((unsigned char)result[index]);
        return result;
    }

    // The value of the current line with its comma-separated parts joined again.
    std::string WholeValue(INIReader& reader)
    {
        std::string result;
        unsigned const count = reader.GetNumParameters();
        for (unsigned index = 0; index < count; ++index)
        {
            if (index != 0)
                result += ", ";
            result += reader.GetValueString(index);
        }
        return result;
    }

    std::wstring WideText(std::string const& text, unsigned codePage)
    {
        wchar_t buffer[0x100] = {};
        MultiByteToWideChar(codePage, 0, text.c_str(), -1, buffer,
                            (int)(sizeof(buffer) / sizeof(buffer[0])) - 1);
        return buffer;
    }

    // Adds caption for every system the list item names (a nickname or a range).
    void AddTerritorySystems(char const* item, TerritoryCaption const& caption)
    {
        std::string const text = LowerCase(item);
        size_t const dash = text.find('-');
        if (dash == std::string::npos)
        {
            s_TerritoryCaptions[text] = caption;
            return;
        }

        // <prefix><first number>-<last number>, the numbers as wide as the first.
        std::string const first = text.substr(0, dash);
        size_t digits = first.size();
        while (digits > 0 && isdigit((unsigned char)first[digits - 1]))
            --digits;
        int const width = (int)(first.size() - digits);
        if (width == 0)
            return;
        int const start = atoi(first.c_str() + digits);
        int const last = atoi(text.c_str() + dash + 1);
        for (int number = start; number <= last && number - start < TERRITORY_RANGE_MAX_SYSTEMS; ++number)
        {
            char name[0x40];
            sprintf(name, "%s%0*d", first.substr(0, digits).c_str(), width, number);
            s_TerritoryCaptions[name] = caption;
        }
    }

    // Read territory.ini once, even if the first lookup finds no file.
    void LoadTerritoryCaptions()
    {
        if (s_TerritoryLoaded)
            return;
        s_TerritoryLoaded = true;

        char path[MAX_PATH];
        GetFileSysPath(path, "universe\\territory.ini", DALib::g_DataFileSystem);
        if (GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES)
            return;
        INIReader reader;
        if (!reader.Open(path, false))
            return;

        unsigned codePage = CP_ACP;
        while (reader.ReadHeader())
        {
            bool const settings = reader.IsHeader("Settings");
            bool const systems = reader.IsHeader("Systems");
            bool const houses = reader.IsHeader("Houses");
            if (!settings && !systems && !houses)
                continue;

            TerritoryCaption current = {std::wstring(), 0};
            // A house's systems wait for the section's format.
            std::map<std::string, unsigned> houseSystems;
            while (reader.ReadValue())
            {
                if (settings && reader.IsValue("caps"))
                {
                    s_TerritoryCaps = reader.GetValueBool(0);
                }
                else if (settings && reader.IsValue("codepage"))
                {
                    std::string const value = LowerCase(reader.GetValueString(0));
                    if (value == "utf-8" || value == "utf8")
                        codePage = CP_UTF8;
                    else if (value == "oem")
                        codePage = CP_OEMCP;
                    else if (value == "mac")
                        codePage = CP_MACCP;
                    else if (isdigit((unsigned char)value.c_str()[0]))
                        codePage = (unsigned)atoi(value.c_str());
                }
                else if (reader.IsValue("format"))
                {
                    current.Format = WideText(WholeValue(reader), codePage);
                }
                else if (houses && reader.IsValue("house_id"))
                {
                    current.HouseIDs = (unsigned)reader.GetValueInt(0);
                }
                else if (reader.IsValue("systems"))
                {
                    unsigned const count = reader.GetNumParameters();
                    for (unsigned index = 0; index < count; ++index)
                    {
                        if (houses)
                            houseSystems[reader.GetValueString(index)] = current.HouseIDs;
                        else if (!current.Format.empty())
                            AddTerritorySystems(reader.GetValueString(index), current);
                    }
                }
            }

            if (!houses || current.Format.empty())
                continue;
            for (std::map<std::string, unsigned>::const_iterator it = houseSystems.begin();
                 it != houseSystems.end(); ++it)
            {
                TerritoryCaption const house = {current.Format, it->second};
                AddTerritorySystems(it->first.c_str(), house);
            }
        }
    }

    // The territory.ini caption of the player's system, whose name is the string nameIDs, into
    // out (g_NNTextScratchB, with g_NNTextScratchA for the name); false when the file gives
    // none.
    bool FormatTerritoryCaption(unsigned nameIDs, wchar_t* out)
    {
        LoadTerritoryCaptions();
        if (s_TerritoryCaptions.empty())
            return false;
        Universe::ISystem const* const system = Universe::GetSystem(GetPlayerStarSystemID());
        if (system == nullptr || system->GetNickname() == nullptr)
            return false;
        std::map<std::string, TerritoryCaption>::const_iterator const found =
            s_TerritoryCaptions.find(LowerCase(system->GetNickname()));
        if (found == s_TerritoryCaptions.end())
            return false;

        wchar_t* const systemName = g_NNTextScratchA;
        GetIDsStringWWithRawFallback(nameIDs, systemName, g_NNTextScratchCapacity / 2);
        TerritoryCaption const& caption = found->second;
        if (caption.HouseIDs != 0)
        {
            wchar_t house[0x80];
            GetIDsStringWWithRawFallback(caption.HouseIDs, house,
                                         (int)(sizeof(house) / sizeof(house[0])));
            _swprintf(out, caption.Format.c_str(), systemName, house);
        }
        else
        {
            _swprintf(out, caption.Format.c_str(), systemName);
        }
        if (s_TerritoryCaps)
            CharUpperW(out);
        return true;
    }
} // namespace

CNNArrivalText::CNNArrivalText()
{
    g_NNArrivalText = this;
    m_WaitForLetterbox = false;
}

// Retail: 0x0045abb0
CNNArrivalText::~CNNArrivalText()
{
    g_NNArrivalText = nullptr;
}

// Retail: 0x0045abd0
bool CNNArrivalText::Create(CWin3D* newParent, void* data)
{
    (void)newParent;

    Vector const captionPosition = {-0.45f, 0.24f, 0.0f};
    m_Caption = CreateTextControl("ArrivalText", "PageHeader", &captionPosition, nullptr, 0.95f,
                                  0.06f, 1.4f, NO_TEXT, FONT_ALIGN_START, NO_TOOL_TIP,
                                  TEXT_ANCHOR_TOP_LEFT);

    // The colour override.
    m_Caption->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&g_NNPalettePaleGreen), 1);
    m_Caption->HideAndDeactivate();

    SetOffset(0.0f, 0.0f, -1.0f);
    SetPosition(&Placement.translation);

    m_HoldTime = 2.0f;
    Delay = 4.0f;

    // CWin3D::Create with the window's current parent, not newParent.
    return CWin3D::Create(GetParent(), data);
}

void CNNArrivalText::DestroySelf()
{
    CWin3D::DeleteTree(this);
}

// A main panel cancels the caption. System arrivals wait for the letterbox to clear.
// Retail: 0x0045acc0
void CNNArrivalText::Update()
{
    if (NNMainButtonHasActivePanel())
    {
        DestroySelf();
        return;
    }

    // Waiting for the letterbox: while it is up the caption stays hidden and nothing else runs;
    // once it is down a delay at or below zero (NaN does not) shows it.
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

    // The visible bit is sampled here. A caption showing with its delay spent goes away as soon
    // as the mission-objective banner or the comm HUD's window is up.
    bool const wasVisible = m_Caption->HasFlag(WIN3D_VISIBLE);
    if (Delay <= 0.0f && wasVisible)
    {
        if (g_MissionObjectiveWindow != nullptr || HUDCommIsWindowOpen())
        {
            DestroySelf();
            return;
        }
    }

    CWin3D::Update();

    if (!m_Caption->HasFlag(WIN3D_VISIBLE))
    {
        // Hidden: unless one of those windows is up, the delay runs down (in double, stored as
        // float) and a negative delay shows the caption.
        if (g_MissionObjectiveWindow == nullptr && !HUDCommIsWindowOpen())
        {
            Delay = (float)((double)Delay - GetClientFrameTimeCapped());
            if (Delay < 0.0f)
                m_Caption->ShowAndActivate();
        }
    }
    else if (!m_Caption->IsTypewriter())
    {
        // Showing and fully typed: the hold time runs down the same way.
        m_HoldTime = (float)((double)m_HoldTime - GetClientFrameTimeCapped());
        if (m_HoldTime < 0.0f)
        {
            DestroySelf();
            return;
        }
    }

    // A caption that became visible this frame starts typing (60 ms per character).
    if (s_ArrivalTypewriter && !wasVisible && m_Caption->HasFlag(WIN3D_VISIBLE))
        m_Caption->SetProperty(TEXT_PROP_TYPEWRITER, 1, ARRIVAL_TYPE_MS_PER_CHAR);
}

// Reserve time for typing and holding the caption before the arrival sequence ends.
// Retail: 0x0045ae90
void CNNArrivalText::ShowBaseArrival(float arrivalTime)
{
    if (!IsPlayerDocked())
        return;
    m_WaitForLetterbox = false;

    int const baseIDs = GetClientCurrentBaseStridName();
    int const systemIDs = PlayerSystemStridName();
    if (baseIDs == 0 || systemIDs == 0)
        return;

    // Base and system names go into the two halves of scratch A.
    wchar_t format[ARRIVAL_FORMAT_CHARS];
    GetIDsStringWWithRawFallback(IDS_BASE_AND_SYSTEM_FORMAT, format, ARRIVAL_FORMAT_CHARS);
    int const half = g_NNTextScratchCapacity / 2;
    wchar_t* const secondHalf = g_NNTextScratchA + half;
    GetIDsStringWWithRawFallback((unsigned)baseIDs, g_NNTextScratchA, half);
    GetIDsStringWWithRawFallback((unsigned)systemIDs, secondHalf, half);
    _swprintf(g_NNTextScratchB, format, g_NNTextScratchA, secondHalf);
    CharUpperW(g_NNTextScratchB);

    m_Caption->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(g_NNTextScratchB), 0);
    int const length = (int)wcslen(g_NNTextScratchB);

    // Only a positive arrivalTime (NaN not) sets the delay so typing plus the hold ends with it;
    // a negative result is clamped to 0.
    if (!(arrivalTime > 0.0f))
        return;
    Delay = arrivalTime - ((float)length * ARRIVAL_SECONDS_PER_CHAR + m_HoldTime);
    if (Delay < 0.0f)
        Delay = 0.0f;
}

// A territory caption takes precedence. The system-only fallback always resets the delay.
// Retail: 0x0045aff0
void CNNArrivalText::ShowSystemArrival(bool resetDelay)
{
    m_WaitForLetterbox = true;

    int const systemIDs = PlayerSystemStridName();

    // The region caption by the strid_name's place in 0x30001..0x30018; none when the caption
    // leaves the region out.
    unsigned const index = (unsigned)systemIDs - FIRST_STOCK_SYSTEM_NAME_IDS;
    unsigned regionIDs = 0;
    if (!s_ArrivalShowsRegion)
        regionIDs = 0;
    else if (s_ArrivalRegionSource == REGION_SOURCE_SYSTEM_NAME_PLUS_ONE)
        regionIDs = (unsigned)systemIDs + 1;
    else if (index <= LIBERTY_LAST_SYSTEM_INDEX)
        regionIDs = IDS_LIBERTY;
    else if (index <= BRETONIA_LAST_SYSTEM_INDEX)
        regionIDs = IDS_BRETONIA;
    else if (index <= RHEINLAND_LAST_SYSTEM_INDEX)
        regionIDs = IDS_RHEINLAND;
    else if (index <= KUSARI_LAST_SYSTEM_INDEX)
        regionIDs = IDS_KUSARI;

    if (systemIDs == 0)
        return;

    // A caption of universe\territory.ini, where the data has the file.
    if (FormatTerritoryCaption((unsigned)(systemIDs + s_ArrivalSystemNameOffset),
                               g_NNTextScratchB))
    {
        m_Caption->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(g_NNTextScratchB), 0);
        if (resetDelay)
            Delay = ARRIVAL_SHOW_DELAY_SECONDS;
        return;
    }

    wchar_t format[ARRIVAL_FORMAT_CHARS];
    if (regionIDs != 0)
    {
        GetIDsStringWWithRawFallback(IDS_SYSTEM_AND_SPACE_FORMAT, format, ARRIVAL_FORMAT_CHARS);
        int const half = g_NNTextScratchCapacity / 2;
        wchar_t* const secondHalf = g_NNTextScratchA + half;
        GetIDsStringWWithRawFallback((unsigned)(systemIDs + s_ArrivalSystemNameOffset),
                                     g_NNTextScratchA, half);
        GetIDsStringWWithRawFallback(regionIDs, secondHalf, half);
        _swprintf(g_NNTextScratchB, format, g_NNTextScratchA, secondHalf);
        CharUpperW(g_NNTextScratchB);
        m_Caption->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(g_NNTextScratchB), 0);
    }
    else
    {
        GetIDsStringWWithRawFallback(IDS_SYSTEM_SENTENCE_FORMAT, format, ARRIVAL_FORMAT_CHARS);
        GetIDsStringWWithRawFallback((unsigned)(systemIDs + s_ArrivalSystemNameOffset),
                                     g_NNTextScratchA, g_NNTextScratchCapacity / 2);
        _swprintf(g_NNTextScratchB, format, g_NNTextScratchA);
        CharUpperW(g_NNTextScratchB);
        m_Caption->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(g_NNTextScratchB), 0);
        Delay = ARRIVAL_SHOW_DELAY_SECONDS;
    }

    if (resetDelay)
        Delay = ARRIVAL_SHOW_DELAY_SECONDS;
}

// Retail: 0x0045b1c0
void CNNArrivalText::ShowNamedArrival(unsigned nameIDs)
{
    m_WaitForLetterbox = false;

    int const systemIDs = PlayerSystemStridName();
    if (nameIDs == 0 || systemIDs == 0)
        return;

    wchar_t format[ARRIVAL_FORMAT_CHARS];
    GetIDsStringWWithRawFallback(IDS_BASE_AND_SYSTEM_FORMAT, format, ARRIVAL_FORMAT_CHARS);
    int const half = g_NNTextScratchCapacity / 2;
    wchar_t* const secondHalf = g_NNTextScratchA + half;
    GetIDsStringWWithRawFallback(nameIDs, g_NNTextScratchA, half);
    GetIDsStringWWithRawFallback((unsigned)systemIDs, secondHalf, half);
    _swprintf(g_NNTextScratchB, format, g_NNTextScratchA, secondHalf);
    CharUpperW(g_NNTextScratchB);
    m_Caption->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(g_NNTextScratchB), 0);
    Delay = ARRIVAL_SHOW_DELAY_SECONDS;
}

// Retail: 0x0045b2c0
bool CNNArrivalText::IsCaptionVisible() const
{
    return m_Caption->HasFlag(WIN3D_VISIBLE);
}

// Request the system caption without forcing a new delay.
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
    CNNArrivalText* const self = g_NNArrivalText;
    if (self == nullptr)
        return;
    self->DestroySelf();
}

// Retail: 0x0045b3c0
void NNArrivalTextHurry()
{
    // A NaN delay also takes the teardown.
    CNNArrivalText* const self = g_NNArrivalText;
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
    self->SetWaitForLetterbox(false);
    self->GetCaption()->SetProperty(TEXT_PROP_SET_IDS, stringID, 0);
}

void NNArrivalTextShowText(wchar_t const* text)
{
    CNNArrivalText* const self = EnsureNNArrivalText();
    if (self == nullptr)
        return;
    self->Delay = ARRIVAL_SHOW_DELAY_SECONDS;
    self->SetWaitForLetterbox(false);
    self->GetCaption()->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(text), 0);
}

// Space initialization requests a two-second delay even when the window already exists.
// Retail: 0x0045b490
void NNArrivalTextShowSystemNow()
{
    CNNArrivalText* const self = EnsureNNArrivalText();
    if (self == nullptr)
        return;
    self->ShowSystemArrival(true);
}
