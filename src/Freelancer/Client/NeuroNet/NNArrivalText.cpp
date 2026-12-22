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

namespace
{
    CNNArrivalText* EnsureNNArrivalText()
    {
        if (g_NNArrivalText == nullptr)
            WinFactoryCreate("NN_ArrivalText", "NN_ArrivalText", nullptr, nullptr);
        return g_NNArrivalText;
    }

    // 0 when the system is unknown.
    int PlayerSystemStridName()
    {
        Universe::ISystem const* const system =
            Universe::GetSystem(GetPlayerStarSystemID());
        if (system == nullptr)
            return 0;
        return system->GetStridName();
    }

    constexpr float ARRIVAL_SECONDS_PER_CHAR = 0.06f;
    constexpr int ARRIVAL_TYPE_MS_PER_CHAR = 60;
    constexpr float ARRIVAL_SHOW_DELAY_SECONDS = 2.0f;
    constexpr float ARRIVAL_HURRY_DELAY_SECONDS = 1.0f;
    // The names of the stock systems have consecutive string ids, grouped by house.
    constexpr unsigned FIRST_STOCK_SYSTEM_NAME_IDS = 0x30001;
    constexpr unsigned LIBERTY_LAST_SYSTEM_INDEX = 4;
    constexpr unsigned BRETONIA_LAST_SYSTEM_INDEX = 10;
    constexpr unsigned RHEINLAND_LAST_SYSTEM_INDEX = 16;
    constexpr unsigned KUSARI_LAST_SYSTEM_INDEX = 23;
    constexpr int TERRITORY_RANGE_MAX_SYSTEMS = 1000;
    constexpr int ARRIVAL_FORMAT_CHARS = 0x80;

    // [ArrivalText] typewriter, show_system_arrival and show_region.
    bool s_ArrivalTypewriter = true;
    bool s_ShowSystemArrival = true;
    bool s_ArrivalShowsRegion = true;

    // [ArrivalText] region_source: the table of the stock systems, or the string after the name of
    // the system.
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

    // [ArrivalText] system_name_ids_offset: added to the string id of the system's name.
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

    // universe\territory.ini, a file that only mods have, replaces the captions of systems:
    // [Systems] format = caption with one %s for the system, then systems = nicknames.
    // [Houses] house_id = string id of the name, systems = nicknames, format = caption with %s for
    // the system and %s for the house.
    // [Settings] caps = false keeps the case; codepage = UTF-8, OEM, MAC or a number (default
    // ANSI).
    // A nickname can be a range: Bw01-10 is Bw01 to Bw10.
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
        for (char& letter : result)
            letter = (char)tolower((unsigned char)letter);
        return result;
    }

    // Joins the comma-separated parts of the value again.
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

    // Whether text holds only %s and %%, and at most the two %s for the system and the house.
    bool IsCaptionFormat(std::wstring const& text)
    {
        int values = 0;
        for (size_t index = 0; index < text.size(); ++index)
        {
            if (text[index] != L'%')
                continue;
            ++index;
            if (index < text.size() && text[index] == L'%')
                continue;
            if (index >= text.size() || text[index] != L's' || ++values > 2)
                return false;
        }
        return true;
    }

    // item is a nickname or a range.
    void AddTerritorySystems(char const* item, TerritoryCaption const& caption)
    {
        std::string const text = LowerCase(item);
        size_t const dash = text.find('-');
        if (dash == std::string::npos)
        {
            s_TerritoryCaptions[text] = caption;
            return;
        }

        // The numbers of a range are as wide as the first one.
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
            // The format of a house can follow its systems.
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
                    if (!IsCaptionFormat(current.Format))
                    {
                        g_Fdump(FDUMP_ERROR,
                                "%s(%d) : *** ERROR: %s: format = %s can hold only %%%%, one %%s for "
                                "the system and one %%s for the house; the caption is left out\n",
                                __FILE__, __LINE__, reader.GetFileName(), WholeValue(reader).c_str());
                        current.Format.clear();
                    }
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
            for (auto const& [system, houseIDs] : houseSystems)
            {
                TerritoryCaption const house = {current.Format, houseIDs};
                AddTerritorySystems(system.c_str(), house);
            }
        }
    }

    // nameIDs is the name of the system. Uses g_NNTextScratchA, so out must be another buffer.
    // False when the file has no caption for the system.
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
        wchar_t house[0x80] = L"";
        if (caption.HouseIDs != 0)
            GetIDsStringWWithRawFallback(caption.HouseIDs, house,
                                         (int)(sizeof(house) / sizeof(house[0])));
        _swprintf(out, caption.Format.c_str(), systemName, house);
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
bool CNNArrivalText::Create(CWin3D*, void* data)
{
    Vector const captionPosition = {-0.45f, 0.24f, 0.0f};
    m_Caption = CreateTextControl("ArrivalText", "PageHeader", &captionPosition, nullptr, 0.95f,
                                  0.06f, 1.4f, NO_TEXT, FONT_ALIGN_START, NO_TOOL_TIP,
                                  TEXT_ANCHOR_TOP_LEFT);

    m_Caption->SetColourOverride(g_NNPalettePaleGreen, true);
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
        if (g_MissionObjectiveWindow == nullptr && !HUDCommIsWindowOpen())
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
    m_WaitForLetterbox = false;

    int const baseIDs = GetClientCurrentBaseStridName();
    int const systemIDs = PlayerSystemStridName();
    if (baseIDs == 0 || systemIDs == 0)
        return;

    // Each name gets half of the buffer.
    wchar_t format[ARRIVAL_FORMAT_CHARS];
    GetIDsStringWWithRawFallback(IDS_BASE_AND_SYSTEM_FORMAT, format, ARRIVAL_FORMAT_CHARS);
    int const half = g_NNTextScratchCapacity / 2;
    wchar_t* const secondHalf = g_NNTextScratchA + half;
    GetIDsStringWWithRawFallback((unsigned)baseIDs, g_NNTextScratchA, half);
    GetIDsStringWWithRawFallback((unsigned)systemIDs, secondHalf, half);
    _swprintf(g_NNTextScratchB, format, g_NNTextScratchA, secondHalf);
    CharUpperW(g_NNTextScratchB);

    m_Caption->SetText(g_NNTextScratchB);
    int const length = (int)wcslen(g_NNTextScratchB);

    // Typing and holding the caption end with arrivalTime.
    if (!(arrivalTime > 0.0f))
        return;
    Delay = arrivalTime - ((float)length * ARRIVAL_SECONDS_PER_CHAR + m_HoldTime);
    if (Delay < 0.0f)
        Delay = 0.0f;
}

// The caption without a region always resets the delay.
// Retail: 0x0045aff0
void CNNArrivalText::ShowSystemArrival(bool resetDelay)
{
    m_WaitForLetterbox = true;

    int const systemIDs = PlayerSystemStridName();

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

    if (FormatTerritoryCaption((unsigned)(systemIDs + s_ArrivalSystemNameOffset),
                               g_NNTextScratchB))
    {
        m_Caption->SetText(g_NNTextScratchB);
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
        m_Caption->SetText(g_NNTextScratchB);
    }
    else
    {
        GetIDsStringWWithRawFallback(IDS_SYSTEM_SENTENCE_FORMAT, format, ARRIVAL_FORMAT_CHARS);
        GetIDsStringWWithRawFallback((unsigned)(systemIDs + s_ArrivalSystemNameOffset),
                                     g_NNTextScratchA, g_NNTextScratchCapacity / 2);
        _swprintf(g_NNTextScratchB, format, g_NNTextScratchA);
        CharUpperW(g_NNTextScratchB);
        m_Caption->SetText(g_NNTextScratchB);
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
    m_Caption->SetText(g_NNTextScratchB);
    Delay = ARRIVAL_SHOW_DELAY_SECONDS;
}

// Retail: 0x0045b2c0
bool CNNArrivalText::IsCaptionVisible() const
{
    return m_Caption->HasFlag(WIN3D_VISIBLE);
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
    CNNArrivalText* const self = g_NNArrivalText;
    if (self == nullptr)
        return;
    self->DestroySelf();
}

// Retail: 0x0045b3c0
void NNArrivalTextHurry()
{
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
    self->GetCaption()->SetTextIDs(stringID);
}

void NNArrivalTextShowText(wchar_t const* text)
{
    CNNArrivalText* const self = EnsureNNArrivalText();
    if (self == nullptr)
        return;
    self->Delay = ARRIVAL_SHOW_DELAY_SECONDS;
    self->SetWaitForLetterbox(false);
    self->GetCaption()->SetText(text);
}

// Retail: 0x0045b490
void NNArrivalTextShowSystemNow()
{
    CNNArrivalText* const self = EnsureNNArrivalText();
    if (self == nullptr)
        return;
    self->ShowSystemArrival(true);
}
