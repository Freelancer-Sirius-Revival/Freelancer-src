// The choices for a new multiplayer character.
//
// Retail: Common.dll, Common\NewCharDB.cpp.

#include "Common/NewCharDB.h"
#include "Common/FLIDMaker.h"

#include "Common/INIReader.h"
#include "DACOM/FdumpSeverity.h"

extern "C"
{
    __declspec(dllimport) extern void(__cdecl* g_Fdump)(int flags, const char* fmt, ...);
}

// Helpers local to this file.
namespace
{
    NewChar::CDatabase s_NewCharDatabase;

    // Reads the values up to the first empty one.
    void ReadAnimNames(INIReader& reader, std::vector<std::string>& outAnims)
    {
        outAnims.clear();
        unsigned paramIndex = 0;
        while (!reader.IsValueEmpty(paramIndex))
        {
            std::string const anim(reader.GetValueString(paramIndex));
            paramIndex += 1;
            outAnims.push_back(anim);
        }
    }

    // The bases of the faction also go to the extras of database.
    void ReadFaction(INIReader& reader, NewChar::CDatabase& database, NewCharFaction& faction)
    {
        while (reader.ReadValue())
        {
            if (reader.IsValue("nickname"))
            {
                faction.NicknameID = CreateID(reader.GetValueString());
            }
            else if (reader.IsValue("rep_group"))
            {
                faction.RepGroup.assign(reader.GetValueString());
            }
            else if (reader.IsValue("base"))
            {
                // The server looks up the home base of a new character by its id.
                NewCharExtra extra;
                extra.ID = (UniverseBaseID)CreateID(reader.GetValueString());
                extra.Value.assign(reader.GetValueString());
                database.InsertExtra(extra);
                faction.Bases.insert(extra.ID);
            }
            else if (reader.IsValue("package"))
            {
                faction.Packages.insert(CreateID(reader.GetValueString()));
            }
            else if (reader.IsValue("pilot"))
            {
                faction.Pilots.insert(CreateID(reader.GetValueString()));
            }
        }
    }

    void ReadPackage(INIReader& reader, NewCharPackage& package)
    {
        while (reader.ReadValue())
        {
            if (reader.IsValue("nickname"))
            {
                package.NicknameID = CreateID(reader.GetValueString());
            }
            else if (reader.IsValue("strid_name"))
            {
                package.StridName = (int)reader.GetValueFloat(0);
            }
            else if (reader.IsValue("strid_desc"))
            {
                package.StridDesc = (int)reader.GetValueFloat(0);
            }
            else if (reader.IsValue("ship"))
            {
                package.Ship.assign(reader.GetValueString());
            }
            else if (reader.IsValue("loadout"))
            {
                package.Loadout.assign(reader.GetValueString());
            }
            else if (reader.IsValue("money"))
            {
                package.Money = (int)reader.GetValueFloat(0);
            }
        }
    }

    void ReadPilot(INIReader& reader, NewCharPilot& pilot)
    {
        while (reader.ReadValue())
        {
            if (reader.IsValue("nickname"))
            {
                pilot.NicknameID = CreateID(reader.GetValueString());
            }
            else if (reader.IsValue("body"))
            {
                pilot.Body.assign(reader.GetValueString());
            }
            else if (reader.IsValue("body.anim"))
            {
                ReadAnimNames(reader, pilot.BodyAnims);
            }
            else if (reader.IsValue("comm"))
            {
                pilot.Comm.assign(reader.GetValueString());
            }
            else if (reader.IsValue("comm.anim"))
            {
                ReadAnimNames(reader, pilot.CommAnims);
            }
            else if (reader.IsValue("voice"))
            {
                pilot.Voice.assign(reader.GetValueString());
            }
            else if (reader.IsValue("thumb"))
            {
                pilot.Thumb.assign(reader.GetValueString());
            }
        }
    }
} // namespace

NewChar::IDatabase* NewChar::g_TheDB = &s_NewCharDatabase;

// Retail: 0x06313890
NewChar::CDatabase::CDatabase()
{
}

// Retail: 0x06313c80
NewChar::CDatabase::~CDatabase()
{
    Shutdown();
}

// Of two entries with the same nickname the first one stays. False only if the file cannot be
// opened.
// Retail: 0x063149d0
bool NewChar::CDatabase::Load(char const* path)
{
    INIReader reader;
    if (!reader.Open(path, false))
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: failed to open configuration file (%s)\n",
              __FILE__, __LINE__, path);
        return false;
    }
    reader.WarnUnknownNames();

    // A [Package] without one of these keys has the value of the package before it.
    int packageStridName = 0;
    int packageStridDesc = 0;
    int packageMoney = 0;

    while (reader.ReadHeader())
    {
        if (reader.IsHeader("Faction"))
        {
            NewCharFaction faction;
            ReadFaction(reader, *this, faction);
            InsertFaction(faction);
        }
        else if (reader.IsHeader("Package"))
        {
            NewCharPackage package;
            package.StridName = packageStridName;
            package.StridDesc = packageStridDesc;
            package.Money = packageMoney;
            ReadPackage(reader, package);
            packageStridName = package.StridName;
            packageStridDesc = package.StridDesc;
            packageMoney = package.Money;
            InsertPackage(package);
        }
        else if (reader.IsHeader("Pilot"))
        {
            NewCharPilot pilot;
            ReadPilot(reader, pilot);
            InsertPilot(pilot);
        }
    }

    return true;
}

// Retail: 0x06313fd0
void NewChar::CDatabase::Shutdown()
{
    m_Factions.clear();
    m_Packages.clear();
    m_Pilots.clear();
    m_Extras.clear();
}

// Retail: 0x06313eb0
NewCharPilot const* NewChar::CDatabase::FindPilot(unsigned nicknameID) const
{
    std::map<unsigned, NewCharPilot>::const_iterator it = m_Pilots.find(nicknameID);
    if (it == m_Pilots.end())
        return nullptr;
    return &it->second;
}

// Retail: 0x06313e60
NewCharPackage const* NewChar::CDatabase::FindPackage(unsigned nicknameID) const
{
    std::map<unsigned, NewCharPackage>::const_iterator it = m_Packages.find(nicknameID);
    if (it == m_Packages.end())
        return nullptr;
    return &it->second;
}

// Retail: 0x06313e10
NewCharFaction const* NewChar::CDatabase::FindFaction(unsigned nicknameID) const
{
    std::map<unsigned, NewCharFaction>::const_iterator it = m_Factions.find(nicknameID);
    if (it == m_Factions.end())
        return nullptr;
    return &it->second;
}

// Retail: 0x06313f50
bool NewChar::CDatabase::ForEachFaction(bool(__cdecl* callback)(unsigned, NewCharFaction const*, void*), void* context) const
{
    for (auto const& [factionID, faction] : m_Factions)
    {
        if (!callback(factionID, &faction, context))
            return false;
    }
    return true;
}

// Retail: 0x06314910
bool NewChar::CDatabase::RemovePilot(unsigned nicknameID)
{
    return m_Pilots.erase(nicknameID) != 0;
}

// Retail: 0x063148b0
bool NewChar::CDatabase::RemovePackage(unsigned nicknameID)
{
    return m_Packages.erase(nicknameID) != 0;
}

// Retail: 0x06314850
bool NewChar::CDatabase::RemoveFaction(unsigned nicknameID)
{
    return m_Factions.erase(nicknameID) != 0;
}

// Retail: 0x063146c0
bool NewChar::CDatabase::InsertExtra(NewCharExtra const& extra)
{
    if (m_Extras.find(extra.ID) != m_Extras.end())
        return false;
    NewCharExtra& record = m_Extras[extra.ID];
    record.ID = extra.ID;
    record.Value = extra.Value;
    return true;
}

// Retail: 0x06314100
bool NewChar::CDatabase::InsertFaction(NewCharFaction const& faction)
{
    if (m_Factions.find(faction.NicknameID) != m_Factions.end())
        return false;
    m_Factions[faction.NicknameID] = faction;
    return true;
}

// Retail: 0x06314280
bool NewChar::CDatabase::InsertPackage(NewCharPackage const& package)
{
    if (m_Packages.find(package.NicknameID) != m_Packages.end())
        return false;
    m_Packages[package.NicknameID] = package;
    return true;
}

// Retail: 0x063144c0
bool NewChar::CDatabase::InsertPilot(NewCharPilot const& pilot)
{
    if (m_Pilots.find(pilot.NicknameID) != m_Pilots.end())
        return false;
    m_Pilots[pilot.NicknameID] = pilot;
    return true;
}

// Retail: 0x06314970
bool NewChar::CDatabase::RemoveExtra(UniverseBaseID id)
{
    return m_Extras.erase(id) != 0;
}

// Retail: 0x06313f00
NewCharExtra const* NewChar::CDatabase::FindExtra(UniverseBaseID id) const
{
    std::map<UniverseBaseID, NewCharExtra>::const_iterator it = m_Extras.find(id);
    if (it == m_Extras.end())
        return nullptr;
    return &it->second;
}
