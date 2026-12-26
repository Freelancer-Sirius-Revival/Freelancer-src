// The character names of all save files, kept in a file between two starts of a server.
//
// Decomp-only.

#pragma once

#include <ctime>
#include <functional>
#include <io.h>
#include <map>
#include <string>
#include <vector>

// A server needs the names of all characters at its start. The index holds them with the size and the
// time of the saves, so only a save that is new or has changed is opened.
class CharacterNameIndex
{
public:
    // Reads the index in the folder of the accounts. Without the file the index is empty.
    explicit CharacterNameIndex(const std::string& accountsRoot);

    // The name of the character in the save. readName is called when the index does not have it.
    std::wstring GetName(const std::string& accountDir, const _finddata_t& save,
                         const std::function<std::wstring()>& readName);

    // Writes the index when it has changed. Saves that GetName was not asked for are left out.
    void Write() const;

    // The names that came from the index.
    size_t GetKnownCount() const { return m_KnownCount; }

private:
    struct Entry
    {
        __time64_t Time = 0;
        unsigned long Size = 0;
        std::wstring Name;
    };
    // By "<account folder>\\<save>".
    using EntryMap = std::map<std::string, Entry>;

    std::string m_Path;
    EntryMap m_Previous;
    EntryMap m_Current;
    size_t m_KnownCount = 0;
};
