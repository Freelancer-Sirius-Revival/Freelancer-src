// The character names of all save files, kept in a file between two starts of a server.
//
// Decomp-only.

#include "CharacterNameIndex.h"

#include "Common/CmnMisc.h"
#include "DACOM/DACOM.h"

#include <windows.h>
#include <fstream>
#include <sstream>

// Constants local to this file.
namespace
{
    // The first line of the file. A change of the format needs another one.
    constexpr char INDEX_HEADER[] = "character names 1: time size name save";
    constexpr size_t HEX_DIGITS_PER_CHAR = 4;
} // namespace

CharacterNameIndex::CharacterNameIndex(const std::string& accountsRoot)
    : m_Path(accountsRoot + "\\character_names.txt")
{
    std::ifstream file(m_Path);
    std::string line;
    if (!std::getline(file, line) || line != INDEX_HEADER)
        return;

    while (std::getline(file, line))
    {
        std::istringstream fields(line);
        Entry entry;
        std::string hexName;
        std::string save;
        if (!(fields >> entry.Time >> entry.Size >> hexName) || !std::getline(fields >> std::ws, save))
            continue;
        // A damaged line. Its save is opened again.
        if (hexName.size() % HEX_DIGITS_PER_CHAR != 0 ||
            hexName.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos)
            continue;
        std::vector<wchar_t> name(hexName.size() / HEX_DIGITS_PER_CHAR + 1);
        HexToWide(hexName.c_str(), name.data());
        entry.Name = name.data();
        m_Previous[save] = entry;
    }
}

std::wstring CharacterNameIndex::GetName(const std::string& accountDir, const _finddata_t& save,
                                         const std::function<std::wstring()>& readName)
{
    const std::string key = accountDir.substr(accountDir.find_last_of('\\') + 1) + "\\" + save.name;
    Entry entry = { save.time_write, save.size, L"" };

    const EntryMap::const_iterator known = m_Previous.find(key);
    if (known != m_Previous.end() && known->second.Time == entry.Time && known->second.Size == entry.Size)
    {
        entry.Name = known->second.Name;
        ++m_KnownCount;
    }
    else
    {
        entry.Name = readName();
    }
    if (!entry.Name.empty())
        m_Current[key] = entry;
    return entry.Name;
}

void CharacterNameIndex::Write() const
{
    if (m_KnownCount == m_Current.size() && m_KnownCount == m_Previous.size())
        return;

    // Written beside the old file first, so a stopped server leaves no half index.
    const std::string newPath = m_Path + ".new";
    std::ofstream file(newPath);
    file << INDEX_HEADER << '\n';
    for (const auto& [save, entry] : m_Current)
    {
        std::vector<char> hexName(entry.Name.size() * HEX_DIGITS_PER_CHAR + 1);
        WideToHex(entry.Name.c_str(), hexName.data());
        file << entry.Time << ' ' << entry.Size << ' ' << hexName.data() << ' ' << save << '\n';
    }
    file.close();
    if (!file || !MoveFileExA(newPath.c_str(), m_Path.c_str(), MOVEFILE_REPLACE_EXISTING))
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : the character index %s could not be written; the next start "
                "reads every character again", __FILE__, __LINE__, m_Path.c_str());
    }
}
