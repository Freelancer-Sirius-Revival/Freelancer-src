// Text with placeholders (FmtStr::Sprintf), numbers with separators and the loading of libraries
// and models.
//
// Retail: freelancer.exe, Client\cmn\MiscUtil.cpp.

#include "MiscUtil.h"
#include "Common/DecompExtended.h"
#include "Decomp/MsvcrtCompat.h"
#include "Decomp/TextBuffer.h"

#include "GameFlow/AnimScriptSet.h"

#include "DALib/DALib.h"
#include "Common/Archetype.h"
#include "Common/Csys.h"
#include "Common/GoodList.h"
#include "Common/CmnMisc.h"
#include "Common/Reputation.h"
#include "Common/Universe.h"
#include "DACOM/DACOM.h"
#include "EngBase/EngBase.h"
#include "Common/Fonts/IDsStrings.h"
#include "Shading/Shading.h"
#include "X86Math/X86Math.h"
#include "Resources/StringIDs.h"

#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

namespace
{
    const char* const FAILED_TO_LOAD_IDS = "%s(%d) : *** WARNING: Failed to load ids: %u";

    // The string ids of the placeholders. Some names exist in several variants (the suffix
    // `v<digit>`), STRIDE ids apart.

    // The names in the resource DLLs that a mod adds to the seven of the game. Their variants
    // follow directly behind the name: variant 1 is the next id.
    const unsigned ADDED_NAME_IDS_FIRST = 0x70000;

    // A space; %s writes nothing for it.
    const unsigned SKIPPED_SPACE_IDS = 2;

    // %F: the names of the factions.
    const unsigned FACTION_NAME_IDS_FIRST = 0x300ee;
    const unsigned FACTION_NAME_COUNT = 100;
    const unsigned FACTION_VARIANT_IDS_FIRST = 0x503e8;
    const int FACTION_VARIANT_STRIDE = 100;

    // %Z: the names of the zones. The table of the variants starts with "Sector".
    const unsigned ZONE_NAME_IDS_FIRST = 0x3fc58;
    const unsigned ZONE_NAME_COUNT = 0xc7;
    const unsigned ZONE_VARIANT_IDS_SECTOR = 0x50fa0;
    const unsigned ZONE_VARIANT_IDS_FIRST = 0x50fa1;
    const int ZONE_VARIANT_STRIDE = 200;

    // %Z for a sector instead of a zone: the low three bits of the id are the row, the next three
    // the column.
    const unsigned GRID_CELL_MAX = 0x3f;
    const unsigned GRID_CELL_AXIS_BITS = 3;
    const unsigned GRID_CELL_AXIS_MASK = 7;

    // Leaves room for "2147,483,647".
    const int GROUPED_NUMBER_PREFIX_LIMIT = GROUPED_NUMBER_SIZE - 12;

    const int TEXTURE_GROUP_NONE = -1;
    const unsigned long MATERIAL_GROUP_NONE = 0xffffffff;

    // %I and %L: the names of installations and of loot.
    const unsigned INSTALLATION_NAME_IDS_FIRST = 0x507d0;
    const unsigned LOOT_NAME_IDS_FIRST = 0x50bb8;
    const unsigned TYPE_NAME_COUNT = 100;

    // [Interface] sector_letter_first.
    bool s_SectorLetterFirst = true;

    const DecompExtended::Key SECTOR_KEYS[] = {
        DecompExtended::Bool("Interface", "sector_letter_first", &s_SectorLetterFirst, true,
                             DecompExtended::SIDE_CLIENT,
                             "Sectors are written with the letter first ('Sector C4'). false: "
                             "number first ('Sector 4C'), as in the original."),
    };

    DecompExtended::Registration s_SectorKeysRegistration(SECTOR_KEYS);

    // A variant below 0 stands for the plain name.
    void AppendZoneName(wchar_t** cursor, const wchar_t* end, unsigned zoneID, int variant)
    {
        const Universe::IZone* zone = Universe::GetZone((SpaceZoneID)zoneID);
        if (zone != nullptr)
        {
            MiscUtilAppendIDs(cursor, end, GetZoneNameIDs((unsigned)zone->GetName(), variant));
            return;
        }

        if (zoneID > GRID_CELL_MAX)
            return;
        const unsigned sectorIDs =
            variant < 0 ? IDS_SECTOR_PREFIX
                        : (unsigned)(variant * ZONE_VARIANT_STRIDE) + ZONE_VARIANT_IDS_SECTOR;
        MiscUtilAppendIDs(cursor, end, sectorIDs);
        MiscUtilAppendIDs(cursor, end, IDS_BLANK);
        for (const unsigned ids : GetSectorNameIDs(zoneID))
            MiscUtilAppendIDs(cursor, end, ids);
    }

    void AppendFactionName(wchar_t** cursor, const wchar_t* end, ReputationGroupID faction,
                           int variant)
    {
        const unsigned name = Reputation::GetName(faction);
        if (name == 0xffffffff)
            return;
        MiscUtilAppendIDs(cursor, end, GetFactionNameIDs(name, variant));
    }

    // A number that does not fit is left out.
    void AppendGroupedNumber(wchar_t** cursor, const wchar_t* end, int value)
    {
        wchar_t number[GROUPED_NUMBER_SIZE];
        FormatGroupedNumber(number, value, 0x1f);
        const size_t length = wcslen(number);
        if (*cursor + length >= end)
            return;
        CopyToBuffer(*cursor, (size_t)(end - *cursor), number);
        *cursor += length;
    }

    // Writes nothing for an unknown code and for an object that does not exist.
    void AppendPlaceholder(wchar_t** cursor, wchar_t* end, wchar_t code, const FmtStr::Val& val,
                           int variant)
    {
        switch (code)
        {
        case L's':
            if (val.Value != SKIPPED_SPACE_IDS)
                MiscUtilAppendIDs(cursor, end, val.Value);
            break;

        case L'd':
            AppendGroupedNumber(cursor, end, (int)val.Value);
            break;

        case L'S':
        {
            const Universe::ISystem* const system = Universe::GetSystem((StarSystemID)val.Value);
            if (system != nullptr)
                MiscUtilAppendIDs(cursor, end, (unsigned)system->GetStridName());
            break;
        }

        case L'B':
        {
            const Universe::IBase* const base = Universe::GetBase((UniverseBaseID)val.Value);
            if (base != nullptr)
                MiscUtilAppendIDs(cursor, end, (unsigned)base->StridName);
            break;
        }

        case L'R':
            MiscUtilAppendRepInstanceName((int)val.Value, cursor, end);
            break;

        case L'F':
            AppendFactionName(cursor, end, (ReputationGroupID)val.Value, variant);
            break;

        case L'G':
        {
            const CGoodInfo* const good = GoodList::FindByID((TradeGoodID)val.Value);
            if (good != nullptr)
                MiscUtilAppendIDs(cursor, end, (unsigned)good->IDsName);
            break;
        }

        case L'N':
            if (val.Marker != nullptr)
                MiscUtilAppendIDs(cursor, end, val.Marker->TextIDs);
            break;

        case L'Z':
            AppendZoneName(cursor, end, val.Value, variant);
            break;

        case L'!':
            if (val.Subtree != nullptr)
                *cursor += val.Subtree->Sprintf(*cursor, (int)(end - *cursor));
            break;

        case L'I':
        case L'L':
        {
            if (val.Value >= TYPE_NAME_COUNT)
                break;
            const unsigned page = variant > 0 ? (unsigned)variant : 0;
            const unsigned base = code == L'I' ? INSTALLATION_NAME_IDS_FIRST : LOOT_NAME_IDS_FIRST;
            MiscUtilAppendIDs(cursor, end, page * TYPE_NAME_COUNT + val.Value + base);
            break;
        }

        default:
            break;
        }
    }

    unsigned char ReadPlaceholderIndex(const wchar_t*& source)
    {
        wchar_t digits[64];
        unsigned digitCount = 0;
        wchar_t next = *source;
        while (next >= L'0' && next <= L'9')
        {
            digits[digitCount] = next;
            ++digitCount;
            if (digitCount >= _countof(digits) - 1)
                break;
            next = source[1];
            ++source;
        }
        digits[digitCount] = L'\0';
        return (unsigned char)MsvcrtWtoi(digits);
    }

    // -1 without a variant.
    int ReadPlaceholderVariant(const wchar_t*& source)
    {
        if (*source != L'v')
            return -1;
        const signed char variantChar = (signed char)source[1];
        if (variantChar < '0' || variantChar > '9')
            return -1;
        source += 2;
        return variantChar - '0';
    }
} // namespace

std::array<unsigned, 2> GetSectorNameIDs(unsigned sector)
{
    const unsigned digitIDs = (sector & GRID_CELL_AXIS_MASK) + IDS_ZERO;
    const unsigned letterIDs =
        ((sector >> GRID_CELL_AXIS_BITS) & GRID_CELL_AXIS_MASK) + IDS_SECTOR_COLUMN_A;
    if (s_SectorLetterFirst)
        return {letterIDs, digitIDs};
    return {digitIDs, letterIDs};
}

unsigned GetFactionNameIDs(unsigned name, int variant)
{
    if (variant < 0)
        return name;
    if (name >= ADDED_NAME_IDS_FIRST)
        return name + (unsigned)variant;
    const unsigned offset = name - FACTION_NAME_IDS_FIRST;
    if (offset >= FACTION_NAME_COUNT)
        return name;
    return (unsigned)(variant * FACTION_VARIANT_STRIDE) + offset + FACTION_VARIANT_IDS_FIRST;
}

unsigned GetZoneNameIDs(unsigned name, int variant)
{
    if (variant < 0)
        return name;
    if (name >= ADDED_NAME_IDS_FIRST)
        return name + (unsigned)variant;
    const unsigned offset = name - ZONE_NAME_IDS_FIRST;
    if (offset >= ZONE_NAME_COUNT)
        return name;
    return (unsigned)(variant * ZONE_VARIANT_STRIDE) + offset + ZONE_VARIANT_IDS_FIRST;
}

// Retail: 0x0041c940
const FmtStr::Val* FmtStr::FindVal(unsigned char index, unsigned short code) const
{
    for (const FmtStr::Val* node = m_Head; node != nullptr; node = node->Next)
    {
        if (node->TypeTag == code && node->Flags == index)
            return node;
    }
    return nullptr;
}

// Retail: 0x0041c7e0
int MiscUtilLoadTextureLibrary(const char* file)
{
    // For a file that cannot be loaded, group stays -1.
    IFileSystem* fileSystem = nullptr;
    DAEngineCreateFilesystem(file, &fileSystem, "UTF");
    int group = TEXTURE_GROUP_NONE;
    DALib::g_TextureLib->LoadTextureGroup(fileSystem, &group);
    DAEngineReleaseFilesystem(&fileSystem);
    return group;
}

// Retail: 0x0041c830
void MiscUtilReleaseTextureLibrary(int group)
{
    DALib::g_TextureLib->ReleaseGroup(group);
}

// Retail: 0x0041c850
int MiscUtilLoadMaterialLibrary(const char* file)
{
    IFileSystem* fileSystem = nullptr;
    unsigned long group = MATERIAL_GROUP_NONE;
    DAEngineCreateFilesystem(file, &fileSystem, nullptr);
    DALib::g_MaterialLib->LoadFromFileSystem(fileSystem, &group);
    DALib::g_MaterialLib->ApplyVerifyGroup((int)group, nullptr, 1.0f);
    DALib::g_MaterialLib->ResolveTexturesGroup((int)group, 0.0f);
    DAEngineReleaseFilesystem(&fileSystem);
    return (int)group;
}

// Retail: 0x0041d5b0
void MiscUtilAppendIDs(wchar_t** cursor, const wchar_t* end, unsigned ids)
{
    const int copied = (int)(
        GetIDsStringWWithRawFallback(ids, *cursor, (int)(end - *cursor)));
    if (copied == 0)
        g_Fdump(FDUMP_WARNING, FAILED_TO_LOAD_IDS, __FILE__, __LINE__, ids);
    *cursor += copied;
    if (end == *cursor)
    {
        *cursor -= 1;
        **cursor = L'\0';
        *cursor += 1;
    }
}

// value must not be negative. The first group can have more than three digits.
// Retail: 0x004779a0
void FormatGroupedNumber(wchar_t* out, int value, int prefixIDs)
{
    if (prefixIDs < 0)
        GetIDsStringWWithRawFallback(IDS_DOLLAR_SIGN, out, GROUPED_NUMBER_PREFIX_LIMIT);
    else if (prefixIDs != 0)
        GetIDsStringWWithRawFallback((unsigned)prefixIDs, out, GROUPED_NUMBER_PREFIX_LIMIT);
    else
        out[0] = L'\0';

    if (value == 0)
    {
        AppendToBuffer(out, GROUPED_NUMBER_SIZE, L"0");
        return;
    }

    int divisor = 1000000;
    bool started = false;
    do
    {
        if (value >= divisor || started)
        {
            const int group = value / divisor;
            wchar_t text[64];
            swprintf(text, _countof(text), started ? L"%03d" : L"%d", group);
            AppendToBuffer(out, GROUPED_NUMBER_SIZE, text);
            if (divisor > 1)
                AppendToBuffer(out, GROUPED_NUMBER_SIZE, L",");
            value -= group * divisor;
            started = true;
        }
        divisor /= 1000;
    } while (divisor > 0);
}

std::wstring GroupedNumberText(int value, int prefixIDs)
{
    wchar_t text[GROUPED_NUMBER_SIZE];
    FormatGroupedNumber(text, value, prefixIDs);
    return text;
}

std::wstring FormatText(const wchar_t* format, ...)
{
    wchar_t text[0x1000];
    va_list args;
    va_start(args, format);
    vswprintf(text, _countof(text), format, args);
    va_end(args);
    return text;
}

// Cuts a name that does not fit.
// Retail: 0x0041d440
void MiscUtilAppendRepInstanceName(int repID, wchar_t** cursor, wchar_t* end)
{
    if (*cursor >= end)
        return;

    FmtStr name;
    FmtStr pilotName;
    wchar_t rebuilt[0x18];
    const wchar_t* displayName = nullptr;

    Reputation::Vibe::GetName(repID, name, pilotName, displayName);
    if (displayName == nullptr || displayName[0] == L'\0')
    {
        pilotName.Sprintf(rebuilt, (int)_countof(rebuilt));
        Reputation::Vibe::SetName(repID, name, pilotName, rebuilt);
        displayName = rebuilt;
    }

    const size_t length = wcslen(displayName);
    const size_t room = (size_t)(end - *cursor);
    CopyToBuffer(*cursor, room, displayName);
    *cursor = length < room ? *cursor + length : end;
}

// A placeholder whose value is missing writes nothing.
// Retail: 0x0041c970
int FmtStr::Sprintf(wchar_t* dest, int destChars) const
{
    wchar_t* const end = dest + destChars;
    if (end == dest)
        return 0;
    *dest = L'\0';
    if (m_MadLibID == 0)
        return 0;

    bool percent = false;
    wchar_t templateText[0x1000];
    GetIDsStringWWithRawFallback(m_MadLibID, templateText, (int)_countof(templateText));

    wchar_t* cursor = dest;
    const wchar_t* source = templateText;
    for (;;)
    {
        if (cursor >= end)
        {
            g_Fdump(FDUMP_WARNING,
                  "%s(%d) : *** WARNING: FmtStr::sprintf(): mad_lib %u (%S) was too long, please shorten",
                  __FILE__, __LINE__, m_MadLibID, dest);
            break;
        }

        const wchar_t code = *source;
        if (code == L'\0')
            break;
        ++source;

        if (code == L'%')
        {
            percent = true;
            continue;
        }

        if (!percent)
        {
            *cursor = code;
            ++cursor;
            if (cursor == end)
                break;
            *cursor = L'\0';
            continue;
        }

        // "%<code><index>[v<digit>]"
        percent = false;
        const unsigned char index = ReadPlaceholderIndex(source);
        const int variant = ReadPlaceholderVariant(source);

        const FmtStr::Val* const val = FindVal(index, code);
        if (val == nullptr)
            continue;

        AppendPlaceholder(&cursor, end, code, *val, variant);
    }

    if (cursor >= end)
        cursor = end - 1;
    *cursor = L'\0';
    return (int)(cursor - dest);
}

std::wstring FmtStrText(const FmtStr& fmt)
{
    wchar_t text[0x1000];
    fmt.Sprintf(text, (int)_countof(text));
    return text;
}

// Retail: 0x0041c540
InstanceIndex MiscUtilLoadEngineInstance(const char* file, AnimScriptSet* scripts,
                                         const std::vector<Archetype::CliMaterialPathPair>* materialPaths,
                                         std::vector<Archetype::CliMaterialEntry*>* entries,
                                         long* outHandle)
{
    InstanceIndex instance = INVALID_INSTANCE_INDEX;
    NameKey key = MakeNameKey(file);
    const ArchetypeIndex found = DALib::g_Engine->FindArchetype(&key);

    if (found != INVALID_ARCHETYPE_INDEX)
    {
        if (outHandle != nullptr)
            *outHandle = reinterpret_cast<long>(found);
        const InstanceIndex created = DALib::g_Engine->CreateInstance(found, nullptr);
        DALib::g_Engine->ReleaseHandle(found);
        if (scripts == nullptr)
            return created;

        IFileSystem* filesys = nullptr;
        DAEngineCreateFilesystem(file, &filesys, nullptr);
        // Null when the file was removed or damaged after the engine loaded its model.
        if (filesys == nullptr)
            return created;
        scripts->Load(reinterpret_cast<unsigned long>(DALib::g_Anim->OpenScript(filesys)));
        DAEngineReleaseFilesystem(&filesys);
        return created;
    }

    IFileSystem* filesys = nullptr;
    DAEngineCreateFilesystem(file, &filesys, nullptr);
    if (filesys == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: file (%s) does not exist.", __FILE__, __LINE__,
              file);
        return instance;
    }

    Archetype::CliMaterialEntry* fileEntry =
        Archetype::ResolveMaterialEntryFromFs(filesys, file, true, DEFAULT_TEXTURE_SIZE_LIMIT);
    Archetype::CliMaterialEntry* extraEntries[5];
    const int extraCount = Archetype::ResolveMaterialEntryList(
        materialPaths, extraEntries, (int)_countof(extraEntries));

    long handle = 0;
    if (!Archetype::LoadMesh(filesys, &handle, nullptr))
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: couldnt load archetype (%s) .", __FILE__, __LINE__, file);
        DAEngineReleaseFilesystem(&filesys);
        Archetype::ReleaseMaterialEntrySlot(&fileEntry);
        for (int index = 0; index < extraCount; ++index)
            Archetype::ReleaseMaterialEntrySlot(&extraEntries[index]);
        return instance;
    }

    if (outHandle != nullptr)
        *outHandle = handle;
    instance = DALib::g_Engine->CreateInstance(handle, nullptr);
    DALib::g_Engine->ReleaseHandle(handle);

    if (scripts != nullptr)
        scripts->Load(reinterpret_cast<unsigned long>(DALib::g_Anim->OpenScript(filesys)));
    DAEngineReleaseFilesystem(&filesys);

    if (entries != nullptr)
    {
        entries->push_back(fileEntry);
        for (int index = 0; index < extraCount; ++index)
            entries->push_back(extraEntries[index]);
        return instance;
    }
    Archetype::ReleaseMaterialEntrySlot(&fileEntry);
    for (int index = 0; index < extraCount; ++index)
        Archetype::ReleaseMaterialEntrySlot(&extraEntries[index]);
    return instance;
}

InstanceIndex MiscUtilLoadArchetypeInstance(const Archetype::CRootArchetype& arch, AnimScriptSet* scripts,
                                            std::vector<Archetype::CliMaterialEntry*>* entries,
                                            long* outHandle)
{
    const InstanceIndex instance = MiscUtilLoadEngineInstance(
        arch.DAArchetype.Value, scripts, Archetype::CliObjMaterialPaths(arch.Companion), entries,
        outHandle);
    if (instance == INVALID_INSTANCE_INDEX)
        Archetype::ReportMissingModel(arch);
    return instance;
}

float MiscUtilGetModelSphere(InstanceIndex instance, Vector& outCenter)
{
    float radius = 0.0f;
    DALib::g_Engine->GetInstanceExtent(instance, INSTANCE_EXTENT_SUBTREE, &radius, &outCenter);
    return radius;
}

// Retail: 0x0041c8d0
bool MiscUtilSphereInView(ICamera* camera, const Vector* center, float radius)
{
    const Transform* const view = camera->GetViewTransform();
    Vector local = TransformPoint(*view, *center);
    return camera->ClassifySphere(&local, radius) >= SPHERE_STRADDLING;
}
