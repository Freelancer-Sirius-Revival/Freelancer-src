// Client utilities: the FmtStr formatter that expands a mad-lib template against universe, good
// and reputation data, grouped-number text, texture and material library loading, the engine
// instance loader, and a sphere-in-view test.
//
// The formatter is described in MiscUtil.h.
//
// Retail: freelancer.exe, Client\cmn\MiscUtil.cpp.

#include "MiscUtil.h"
#include "Common/DecompExtended.h"
#include "Decomp/MsvcrtCompat.h" // MsvcrtWtoi: retail MSVCRT.DLL wraps mod 2^32, the UCRT saturates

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

// Constants local to this file.
namespace
{
    char const* const FAILED_TO_LOAD_IDS = "%s(%d) : *** WARNING: Failed to load ids: %u";

    // The string ids FmtStr::Sprintf writes for its escapes. A variant table holds one copy of
    // the names per variant digit (the `vN` suffix), STRIDE ids apart.

    // resources.dll's second single-space string: a %s that names it writes nothing.
    const unsigned SKIPPED_SPACE_IDS = 2;

    // %F: the faction names ("Liberty Navy" first) and their variant table.
    const unsigned FACTION_NAME_IDS_FIRST = 0x300ee;
    const unsigned FACTION_NAME_COUNT = 100;
    const unsigned FACTION_VARIANT_IDS_FIRST = 0x503e8;
    const int FACTION_VARIANT_STRIDE = 100;

    // %Z: the zone names ("Badlands" first) and their variant table, which starts with its own
    // "Sector" and has the zone names right after it.
    const unsigned ZONE_NAME_IDS_FIRST = 0x3fc58;
    const unsigned ZONE_NAME_COUNT = 0xc7;
    const unsigned ZONE_VARIANT_IDS_SECTOR = 0x50fa0;
    const unsigned ZONE_VARIANT_IDS_FIRST = 0x50fa1;
    const int ZONE_VARIANT_STRIDE = 200;

    // %Z without a zone: a grid cell id up to GRID_CELL_MAX is written as a digit "0".."7"
    // (IDS_ZERO on) from its low three bits and a letter "A".."H" (IDS_SECTOR_COLUMN_A on) from
    // the next three.
    const unsigned GRID_CELL_MAX = 0x3f;
    const unsigned GRID_CELL_AXIS_BITS = 3;
    const unsigned GRID_CELL_AXIS_MASK = 7;

    // FormatGroupedNumber loads its prefix with this character limit.
    const int GROUPED_NUMBER_PREFIX_LIMIT = 0xff;

    // The group id a library load leaves when it cannot load the file.
    const int TEXTURE_GROUP_NONE = -1;
    const unsigned long MATERIAL_GROUP_NONE = 0xffffffff;

    // %I and %L: the installation ("Weapons Platform" first) and loot ("Escape Pod" first)
    // names, 100 per variant.
    const unsigned INSTALLATION_NAME_IDS_FIRST = 0x507d0;
    const unsigned LOOT_NAME_IDS_FIRST = 0x50bb8;
    const unsigned TYPE_NAME_COUNT = 100;

    const DecompExtended::Key SECTOR_KEYS[] = {
        DecompExtended::Bool("Interface", "sector_letter_first", &g_SectorLetterFirst, true,
                             DecompExtended::SIDE_CLIENT,
                             "Sector names put the column letter before the row number "
                             "('Sector C4'); false writes the number first ('Sector 4C')."),
    };

    DecompExtended::Registration s_SectorKeysRegistration(SECTOR_KEYS);

    // Appends a grid cell's row digit and column letter, in the order sector_letter_first sets.
    void AppendSectorCell(wchar_t** cursor, wchar_t* end, unsigned zoneID)
    {
        unsigned const digitIDs = (zoneID & GRID_CELL_AXIS_MASK) + IDS_ZERO;
        unsigned const letterIDs =
            ((zoneID >> GRID_CELL_AXIS_BITS) & GRID_CELL_AXIS_MASK) + IDS_SECTOR_COLUMN_A;
        MiscUtilAppendIDs(cursor, end, g_SectorLetterFirst ? letterIDs : digitIDs);
        MiscUtilAppendIDs(cursor, end, g_SectorLetterFirst ? digitIDs : letterIDs);
    }
} // namespace

bool g_SectorLetterFirst = true;

// Match the escape letter and its numeric index. The first matching value wins.
// Retail: 0x0041c940
FmtStr::Val const* FmtStr::FindVal(unsigned char index, unsigned short code) const
{
    for (FmtStr::Val const* node = m_Head; node != nullptr; node = node->Next)
    {
        if (node->TypeTag == code && node->Flags == index)
            return node;
    }
    return nullptr;
}

// Return a heap copy of the resource text, including an empty string on a miss.
// Retail: 0x0041c770
wchar_t const* MiscUtilLoadIDsCopy(wchar_t** out, unsigned ids)
{
    wchar_t text[0x400];
    if (GetIDsStringWWithRawFallback(ids, text, (int)_countof(text)) == 0)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Failed to find string resource %d\n", __FILE__, __LINE__, ids);
    }
    return MallocWstrcpy(out, text);
}

// Retail: 0x0041c7e0
int MiscUtilLoadTextureLibrary(char const* file)
{
    // The file system is not checked for null. A missing or damaged file leaves no file
    // system, and LoadTextureGroup then does not write the group: it stays -1, the group id
    // LoadTextureGroup itself gives a library it cannot open.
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
    // The result is dropped.
    DALib::g_TextureLib->GarbageCollect(group);
}

// Verify the group and resolve its textures before releasing the file system, even on failure.
// Retail: 0x0041c850
int MiscUtilLoadMaterialLibrary(char const* file)
{
    // group is -1 before the load. A null implementation lets Common pick the file system. None
    // of the results is checked.
    IFileSystem* fileSystem = nullptr;
    unsigned long group = MATERIAL_GROUP_NONE;
    DAEngineCreateFilesystem(file, &fileSystem, nullptr);
    DALib::g_MaterialLib->LoadFromFileSystem(fileSystem, &group);
    // The third argument carries 1.0f as its bit pattern.
    DALib::g_MaterialLib->ApplyVerifyGroup((int)group, nullptr, 1.0f);
    DALib::g_MaterialLib->ResolveTexturesGroup((int)group, 0.0f);
    DAEngineReleaseFilesystem(&fileSystem);
    return (int)group;
}

// Retail: 0x0041d5b0
void MiscUtilAppendIDs(wchar_t** cursor, wchar_t* end, unsigned ids)
{
    int const copied = (int)(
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

// Start grouping at millions. A negative value leaves only the optional prefix.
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
        wcscat(out, L"0");
        return;
    }

    int divisor = 1000000;
    bool started = false;
    do
    {
        if (value >= divisor || started)
        {
            int const group = value / divisor;
            wchar_t text[64];
            // "%03d" once a group has been written, "%d" before.
            swprintf(text, _countof(text), started ? L"%03d" : L"%d", group);
            wcscat(out, text);
            if (divisor > 1)
                wcscat(out, L",");
            value -= group * divisor;
            started = true;
        }
        divisor /= 1000;
    } while (divisor > 0);
}

// Cache an absent display name by expanding the pilot name. A name that does not fit before end
// is cut and leaves the cursor at end, as MiscUtilAppendIDs does.
// Retail: 0x0041d440
void MiscUtilAppendRepInstanceName(int repID, wchar_t** cursor, wchar_t* end)
{
    if (*cursor >= end)
        return;

    FmtStr name;
    FmtStr pilotName;
    wchar_t rebuilt[0x18];
    // It starts null, so a miss in GetName goes into the rebuild branch.
    wchar_t const* displayName = nullptr;

    Reputation::Vibe::GetName(repID, name, pilotName, displayName);
    if (displayName == nullptr || displayName[0] == L'\0')
    {
        pilotName.Sprintf(rebuilt, (int)_countof(rebuilt));
        Reputation::Vibe::SetName(repID, name, pilotName, rebuilt);
        displayName = rebuilt;
    }

    size_t const length = wcslen(displayName);
    size_t const room = (size_t)(end - *cursor);
    if (length < room)
    {
        wcscpy(*cursor, displayName);
        *cursor += length;
        return;
    }
    // The name is cut to room - 1 characters and terminated; Sprintf then reports the text as
    // too long.
    wmemcpy(*cursor, displayName, room - 1);
    (*cursor)[room - 1] = L'\0';
    *cursor = end;
}

// Resolve placeholders by type and index. Missing values consume the placeholder without adding
// text, and nested strings share the remaining output space.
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
    wchar_t number[32];
    wchar_t digits[64];
    wchar_t templateText[0x1000];
    GetIDsStringWWithRawFallback(m_MadLibID, templateText, (int)_countof(templateText)); // result unused

    wchar_t* cursor = dest;
    wchar_t const* source = templateText;
    for (;;)
    {
        if (cursor >= end)
        {
            g_Fdump(FDUMP_WARNING,
                  "%s(%d) : *** WARNING: FmtStr::sprintf(): mad_lib %u (%S) was too long, please shorten",
                  __FILE__, __LINE__, m_MadLibID, dest);
            break;
        }

        wchar_t const code = *source;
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

        // "%<code><index digits>[v<digit>]".
        percent = false;
        unsigned digitCount = 0;
        wchar_t next = *source;
        if (next >= L'0')
        {
            for (;;)
            {
                if (next > L'9')
                    break;
                digits[digitCount] = next;
                ++digitCount;
                // The 63rd digit is stored but source is not stepped past it.
                if (digitCount >= _countof(digits) - 1)
                    break;
                next = source[1];
                ++source;
                if (next < L'0')
                    break;
            }
        }
        digits[digitCount] = L'\0';
        unsigned char const index = (unsigned char)MsvcrtWtoi(digits);

        int variant = -1;
        if (*source == L'v')
        {
            // The low byte of the next character, compared signed.
            signed char const variantChar = (signed char)source[1];
            if (variantChar >= '0' && variantChar <= '9')
            {
                source += 2;
                variant = variantChar - '0';
            }
        }

        switch (code)
        {
        case L's':
        {
            FmtStr::Val const* val = FindVal(index, code);
            if (val == nullptr)
                break;
            unsigned const ids = val->Value;
            if (ids == SKIPPED_SPACE_IDS)
                break;
            MiscUtilAppendIDs(&cursor, end, ids);
            break;
        }

        case L'd':
        {
            FmtStr::Val const* val = FindVal(index, code);
            if (val == nullptr)
                break;
            FormatGroupedNumber(number, (int)val->Value, 0x1f);
            size_t const length = wcslen(number);
            if (cursor + length < end)
            {
                wcscat(cursor, number);
                cursor += length;
            }
            break;
        }

        case L'S':
        {
            FmtStr::Val const* val = FindVal(index, code);
            if (val == nullptr)
                break;
            Universe::ISystem const* system =
                Universe::GetSystem(val->Value);
            if (system == nullptr)
                break;
            MiscUtilAppendIDs(&cursor, end, (unsigned)system->GetStridName());
            break;
        }

        case L'B':
        {
            FmtStr::Val const* val = FindVal(index, code);
            if (val == nullptr)
                break;
            Universe::IBase const* base =
                Universe::GetBase(val->Value);
            if (base == nullptr)
                break;
            // Universe::IBase is a plain record, so StridName is read directly.
            MiscUtilAppendIDs(&cursor, end, (unsigned)base->StridName);
            break;
        }

        case L'R':
        {
            FmtStr::Val const* val = FindVal(index, code);
            if (val == nullptr)
                break;
            MiscUtilAppendRepInstanceName((int)val->Value,
                                          &cursor, end);
            break;
        }

        case L'F':
        {
            FmtStr::Val const* val = FindVal(index, code);
            if (val == nullptr)
                break;
            unsigned const name =
                Reputation::GetName(val->Value);
            if (name == 0xffffffff)
                break;
            if (variant < 0)
            {
                MiscUtilAppendIDs(&cursor, end, name);
                break;
            }
            // The faction's variant name table.
            unsigned const offset = name - FACTION_NAME_IDS_FIRST;
            if (offset >= FACTION_NAME_COUNT)
                break;
            MiscUtilAppendIDs(&cursor, end,
                              (unsigned)(variant * FACTION_VARIANT_STRIDE) + offset +
                                  FACTION_VARIANT_IDS_FIRST);
            break;
        }

        case L'G':
        {
            FmtStr::Val const* val = FindVal(index, code);
            if (val == nullptr)
                break;
            CGoodInfo const* good =
                GoodList::FindByID(val->Value);
            if (good == nullptr)
                break;
            MiscUtilAppendIDs(&cursor, end, (unsigned)good->IDsName);
            break;
        }

        case L'N':
        {
            FmtStr::Val const* val = FindVal(index, code);
            if (val == nullptr)
                break;
            FmtStr::NavMarker const* marker = val->Marker;
            if (marker == nullptr)
                break;
            MiscUtilAppendIDs(&cursor, end, marker->TextIDs);
            break;
        }

        case L'Z':
        {
            FmtStr::Val const* val = FindVal(index, code);
            if (val == nullptr)
                break;
            unsigned const zoneID = val->Value;
            Universe::IZone const* zone = Universe::GetZone(zoneID);
            if (variant < 0)
            {
                if (zone != nullptr)
                {
                    MiscUtilAppendIDs(&cursor, end, (unsigned)zone->GetName());
                    break;
                }
                // No zone -- a grid cell id: IDS_SECTOR_PREFIX, IDS_BLANK, digit and letter.
                if (zoneID > GRID_CELL_MAX)
                    break;
                MiscUtilAppendIDs(&cursor, end, IDS_SECTOR_PREFIX);
                MiscUtilAppendIDs(&cursor, end, IDS_BLANK);
                AppendSectorCell(&cursor, end, zoneID);
                break;
            }
            if (zone != nullptr)
            {
                unsigned const offset = (unsigned)zone->GetName() - ZONE_NAME_IDS_FIRST;
                if (offset >= ZONE_NAME_COUNT)
                    break;
                MiscUtilAppendIDs(&cursor, end,
                                  (unsigned)(variant * ZONE_VARIANT_STRIDE) + offset +
                                      ZONE_VARIANT_IDS_FIRST);
                break;
            }
            if (zoneID > GRID_CELL_MAX)
                break;
            MiscUtilAppendIDs(&cursor, end,
                              (unsigned)(variant * ZONE_VARIANT_STRIDE) + ZONE_VARIANT_IDS_SECTOR);
            MiscUtilAppendIDs(&cursor, end, IDS_BLANK);
            AppendSectorCell(&cursor, end, zoneID);
            break;
        }

        case L'!':
        {
            FmtStr::Val const* val = FindVal(index, code);
            if (val == nullptr || val->Subtree == nullptr)
                break;
            int const written = val->Subtree->Sprintf(cursor, (int)(end - cursor));
            cursor += written;
            break;
        }

        case L'I':
        case L'L':
        {
            FmtStr::Val const* val = FindVal(index, code);
            if (val == nullptr)
                break;
            unsigned const id = val->Value;
            if (id >= TYPE_NAME_COUNT)
                break;
            unsigned const page = variant > 0 ? (unsigned)variant : 0;
            unsigned const base = code == L'I' ? INSTALLATION_NAME_IDS_FIRST : LOOT_NAME_IDS_FIRST;
            MiscUtilAppendIDs(&cursor, end, page * TYPE_NAME_COUNT + id + base);
            break;
        }

        default: // the escape is consumed, nothing is written
            break;
        }
    }

    if (cursor >= end)
        cursor = end - 1;
    *cursor = L'\0';
    return (int)(cursor - dest);
}

// Reuse a loaded archetype without touching the material list. For a new mesh,
// transfer material references to entries on success or release them if entries is null.
// Retail: 0x0041c540
InstanceIndex MiscUtilLoadEngineInstance(char const* file, IFileSystem* /*Data*/, AnimScriptSet* scripts,
                                 void* /*param4*/,
                                 Archetype::CliVc6Vector<Archetype::CliMaterialPathPair> const*
                                     materialPaths,
                                 std::vector<Archetype::CliMaterialEntry*>* entries,
                                 long* outHandle)
{
    InstanceIndex instance = INVALID_INSTANCE_INDEX;
    NameKey key;
    key.Name = file;
    key.CRC = DACOM_CRC::GetCRC32(file);
    const ArchetypeIndex found = DALib::g_Engine->FindArchetype(&key);

    if (found != INVALID_ARCHETYPE_INDEX)
    {
        // Already loaded.
        if (outHandle != nullptr)
            *outHandle = reinterpret_cast<long>(found);
        const InstanceIndex created = DALib::g_Engine->CreateInstance(found, nullptr);
        DALib::g_Engine->ReleaseHandle(found);
        if (scripts == nullptr)
            return created;

        // The scripts through a fresh file system.
        IFileSystem* filesys = nullptr;
        DAEngineCreateFilesystem(file, &filesys, nullptr);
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

    // The file's own material entry, then at most 5 listed extra files.
    Archetype::CliMaterialEntry* fileEntry =
        Archetype::ResolveMaterialEntryFromFs(filesys, file, true, DEFAULT_TEXTURE_SIZE_LIMIT);
    Archetype::CliMaterialEntry* extraEntries[5];
    int const extraCount = Archetype::ResolveMaterialEntryList(
        materialPaths, extraEntries, (int)_countof(extraEntries));

    // A failed archetype load leaves the file system and the entries as
    // they are.
    long handle = 0;
    if (!Archetype::LoadMesh(filesys, &handle, nullptr))
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: couldnt load archetype (%s) .", __FILE__, __LINE__, file);
        return instance;
    }

    if (outHandle != nullptr)
        *outHandle = handle;
    instance = DALib::g_Engine->CreateInstance(handle, nullptr);
    DALib::g_Engine->ReleaseHandle(handle);

    if (scripts != nullptr)
        scripts->Load(reinterpret_cast<unsigned long>(DALib::g_Anim->OpenScript(filesys)));
    DAEngineReleaseFilesystem(&filesys);

    // The entries are appended to entries, the file's own first, or each released.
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

// Variables local to this file.
namespace
{
    // This file's 3DMathEngine, acquired by MiscUtilSphereInView on first use.
    CI3DMathEngine* s_MiscUtilMath = nullptr;
} // namespace

// Classify in camera space. A sphere crossing the edge of the view counts as visible.
// Retail: 0x0041c8d0
bool MiscUtilSphereInView(ICamera* camera, Vector const* center, float radius)
{
    Transform const* const view = camera->GetViewTransform();
    Vector inView;
    MathEngineCached(s_MiscUtilMath)->TransformXform(inView, *view, *center);
    Vector local = inView;
    return camera->ClassifySphere(&local, radius) >= SPHERE_STRADDLING;
}
