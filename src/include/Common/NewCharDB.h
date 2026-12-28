// NewChar::CDatabase, the choices for a new multiplayer character.
//
// Retail: Common.dll, NewChar::Database.

#pragma once

#include "Exports.h"
#include "IDTypes.h"

#include <map>
#include <set>
#include <string>
#include <vector>

class INIReader;

// The server fills a new character from these records. The client shows the factions.
//
// A [Pilot] section.
struct NewCharPilot
{
    unsigned NicknameID = 0;
    std::string Body;
    std::vector<std::string> BodyAnims; // every value of the line
    std::string Comm;
    std::vector<std::string> CommAnims; // every value of the line
    std::string Voice;
    std::string Thumb;
};

// A [Package] section.
struct NewCharPackage
{
    unsigned NicknameID = 0;
    int StridName = 0;
    int StridDesc = 0;
    std::string Ship;
    std::string Loadout;
    int Money = 0;
};

// The home base from a "base" line of a [Faction].
struct NewCharExtra
{
    UniverseBaseID ID = NO_BASE_ID;  // the id of the base
    std::string Value;               // the nickname of the base
};

// A [Faction] section. The sets have the ids of its "base", "package" and "pilot" lines.
struct NewCharFaction
{
    unsigned NicknameID = 0;
    std::string RepGroup;
    std::set<UniverseBaseID> Bases;
    std::set<unsigned> Packages;
    std::set<unsigned> Pilots;
};

namespace NewChar
{
    // The interface for the other modules.
    class IDatabase
    {
    public:
        virtual NewCharFaction const* FindFaction(unsigned nicknameID) const = 0;
        virtual NewCharPackage const* FindPackage(unsigned nicknameID) const = 0;
        virtual NewCharPilot const* FindPilot(unsigned nicknameID) const = 0;
        virtual NewCharExtra const* FindExtra(UniverseBaseID id) const = 0;
        virtual bool ForEachFaction(bool(__cdecl* callback)(unsigned, NewCharFaction const*, void*),
                                    void* context) const = 0;
        virtual void Shutdown() = 0;
        // The inserts return false for an id that exists already. The first record stays.
        virtual bool InsertFaction(NewCharFaction const& faction) = 0;
        virtual bool InsertPackage(NewCharPackage const& package) = 0;
        virtual bool InsertPilot(NewCharPilot const& pilot) = 0;
        virtual bool InsertExtra(NewCharExtra const& extra) = 0;
        virtual bool RemoveFaction(unsigned nicknameID) = 0;
        virtual bool RemovePackage(unsigned nicknameID) = 0;
        virtual bool RemovePilot(unsigned nicknameID) = 0;
        virtual bool RemoveExtra(UniverseBaseID id) = 0;
        virtual bool Load(char const* path) = 0;
    };

    // Not exported. The other modules use g_TheDB.
    class CDatabase : public IDatabase  // retail: Database
    {
    public:
        CDatabase();
        ~CDatabase();

        CDatabase(CDatabase const&) = delete;
        CDatabase& operator=(CDatabase const&) = delete;

        bool Load(char const* path) override;
        void Shutdown() override;

        NewCharFaction const* FindFaction(unsigned nicknameID) const override;
        NewCharPackage const* FindPackage(unsigned nicknameID) const override;
        NewCharPilot const* FindPilot(unsigned nicknameID) const override;

        // In the order of the ids, until callback returns false. The result is then false.
        bool ForEachFaction(bool(__cdecl* callback)(unsigned, NewCharFaction const*, void*), void* context) const override;

        bool RemoveFaction(unsigned nicknameID) override;
        bool RemovePackage(unsigned nicknameID) override;
        bool RemovePilot(unsigned nicknameID) override;

        bool InsertExtra(NewCharExtra const& extra) override;
        bool RemoveExtra(UniverseBaseID id) override;
        NewCharExtra const* FindExtra(UniverseBaseID id) const override;

        bool InsertFaction(NewCharFaction const& faction) override;
        bool InsertPackage(NewCharPackage const& package) override;
        bool InsertPilot(NewCharPilot const& pilot) override;

    private:
        std::map<unsigned, NewCharPilot> m_Pilots;
        std::map<unsigned, NewCharPackage> m_Packages;
        std::map<unsigned, NewCharFaction> m_Factions;
        std::map<UniverseBaseID, NewCharExtra> m_Extras;
    };

    COMMON_API extern IDatabase* g_TheDB;  // retail: TheDB
}
