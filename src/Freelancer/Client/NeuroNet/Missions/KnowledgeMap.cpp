// Loads and searches KnowledgeMap.ini.
//
// Retail: freelancer.exe.

#include "KnowledgeMap.h"

#include "Core/Player.h"
#include "Core/Globals.h"

#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Common/Reputation.h"
#include "Common/CmnMisc.h"
#include "Common/FixedString.h"
#include "Common/Universe.h"

#include <stdint.h>

namespace
{
    // Null before KnowledgeMapCreate and after KnowledgeMapDestroy.
    KnowledgeMap* s_KnowledgeMap = nullptr;

    const KnowledgeMapEntry* KnowledgeFind(const KnowledgeMap* map, unsigned key)
    {
        const std::map<unsigned, KnowledgeMapEntry>::const_iterator it = map->Entries.find(key);
        if (it == map->Entries.end())
        {
            return nullptr;
        }
        return &it->second;
    }

    void KnowledgeMarkLine(unsigned id, unsigned char flags)
    {
        const unsigned char known = GetPlayerVisitFlags(id);
        SetPlayerVisitFlags(id, (unsigned char)(known | flags), true);
    }

    // The string id of a name in a text, 0 for another token.
    unsigned NameIDsOfToken(const FmtStr::Val& val)
    {
        switch (val.TypeTag)
        {
        case FmtStr::TAG_STRING:
            return val.Value;
        case FmtStr::TAG_SYSTEM:
        {
            const Universe::ISystem* const system = Universe::GetSystem((StarSystemID)val.Value);
            return system != nullptr ? (unsigned)system->GetStridName() : 0;
        }
        case FmtStr::TAG_BASE:
        {
            const Universe::IBase* const base = Universe::GetBase((UniverseBaseID)val.Value);
            return base != nullptr ? (unsigned)base->StridName : 0;
        }
        case FmtStr::TAG_REP_GROUP:
            return Reputation::GetName((ReputationGroupID)val.Value);
        default:
            return 0;
        }
    }
} // namespace

// Retail: 0x00459470
void KnowledgeMap::Load()
{
    char path[0x100];
    GetFileSysPath(path, "interface\\KnowledgeMap.ini", nullptr);
    INIReader reader;
    if (!reader.Open(path, false) || !reader.ReadHeader())
    {
        return;
    }
    reader.WarnUnknownNames();
    do
    {
        if (!reader.IsHeader("KnowledgeMapTable") || !reader.ReadValue())
        {
            continue;
        }
        do
        {
            if (!reader.IsValue("map"))
            {
                continue;
            }
            const unsigned key = (unsigned)(int)reader.GetValueFloat(0);
            unsigned id = CreateID(reader.GetValueString(1));
            const unsigned char flags =
                (unsigned char)(int)reader.GetValueFloat(2);
            if ((flags & VISIT_FACTION) != 0)
            {
                // With VISIT_FACTION the second value names a faction.
                FixedString<16> name;
                name = reader.GetValueString(1);
                id = (unsigned)Reputation::GetID(name);
            }

            const std::map<unsigned, KnowledgeMapEntry>::iterator it = Entries.find(key);
            if (it == Entries.end())
            {
                KnowledgeMapEntry entry;
                entry.ID = id;
                entry.Flags = flags;
                Entries.insert(std::pair<const unsigned, KnowledgeMapEntry>(key, entry));
            }
            else
            {
                KnowledgeMapLink link;
                link.ID = id;
                link.Flags = flags;
                it->second.More.push_front(link);
            }
        } while (reader.ReadValue());
    } while (reader.ReadHeader());
}

// Retail: 0x00459210
void KnowledgeMap::MarkKnown(unsigned key)
{
    const KnowledgeMapEntry* const entry = KnowledgeFind(this, key);
    if (entry == nullptr)
    {
        return;
    }
    KnowledgeMarkLine(entry->ID, entry->Flags);
    for (const KnowledgeMapLink& link : entry->More)
    {
        KnowledgeMarkLine(link.ID, link.Flags);
    }
}

// A string token becomes known even when it is not the result.
// Retail: 0x004592b0
bool KnowledgeMap::Resolve(const FmtStr* text, unsigned* outID, unsigned char* outFlags)
{
    const KnowledgeMapEntry* entry = KnowledgeFind(this, text->GetMadLibID());
    if (entry == nullptr)
    {
        for (const FmtStr::Val* val = text->GetHead(); val != nullptr; val = val->Next)
        {
            const unsigned key = NameIDsOfToken(*val);
            if (key == 0)
                continue;
            if (val->TypeTag == FmtStr::TAG_STRING)
                MarkKnown(key);
            entry = KnowledgeFind(this, key);
            if (entry != nullptr)
            {
                break;
            }
        }
        if (entry == nullptr)
        {
            return false;
        }
    }
    *outID = entry->ID;
    *outFlags = entry->Flags;
    return true;
}

// Retail: 0x00459830
void KnowledgeMapCreate()
{
    if (s_KnowledgeMap != nullptr)
    {
        return;
    }
    KnowledgeMap* const map = new KnowledgeMap();
    map->Load();
    s_KnowledgeMap = map;
}

// Retail: 0x00459900
void KnowledgeMapDestroy()
{
    KnowledgeMap* const map = s_KnowledgeMap;
    if (map == nullptr)
    {
        return;
    }
    delete map;
    s_KnowledgeMap = nullptr;
}

// Retail: 0x00459930
void KnowledgeMapReveal(unsigned key)
{
    if (s_KnowledgeMap != nullptr)
    {
        s_KnowledgeMap->MarkKnown(key);
    }
}

// Retail: 0x00459950
void KnowledgeMapRevealFmtStr(const FmtStr* text)
{
    if (s_KnowledgeMap == nullptr)
    {
        return;
    }
    s_KnowledgeMap->MarkKnown(text->GetMadLibID());

    for (const FmtStr::Val* val = text->GetHead(); val != nullptr; val = val->Next)
    {
        switch (val->TypeTag)
        {
        case FmtStr::TAG_ZONE_ID:
        {
            const Universe::IZone* const zone = Universe::GetZone((SpaceZoneID)val->Value);
            if (zone != nullptr)
            {
                s_KnowledgeMap->MarkKnown((unsigned)zone->GetName());
            }
            break;
        }
        case FmtStr::TAG_FMT_STR:
            KnowledgeMapRevealFmtStr(val->Subtree);
            break;
        default:
        {
            const unsigned key = NameIDsOfToken(*val);
            if (key != 0)
                s_KnowledgeMap->MarkKnown(key);
            break;
        }
        }
    }
}

// Retail: 0x00459ad0
bool KnowledgeMapLookupFmtStr(const FmtStr* text, unsigned* outID, unsigned char* outFlags)
{
    if (s_KnowledgeMap == nullptr)
    {
        return false;
    }
    return s_KnowledgeMap->Resolve(text, outID, outFlags);
}
