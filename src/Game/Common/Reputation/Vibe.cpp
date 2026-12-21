// Reputation::Vibe: the per-object store of affiliation, rank, name, infocard and group feelings.
//
// A vibe is keyed by group (object nickname) id. While the universe loads, vibes go into a static
// store that is sorted afterwards; later ones go into a dynamic map. Also the attitude between
// groups (AttitudeTowards, AdjustAttitude, the feelings getters and setters) and the
// client-id and affiliation change maps. Declared in Reputation.h.
//
// Retail: Common.dll, Common\Reputation.cpp.

#include "Common/Reputation.h"
#include "ReputationInternal.h"

#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/DecompExtended.h"
#include "DACOM/DACOM.h"
#include "Decomp/Vc6Sort.h"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>

using CmnReputation::EnsureStoryFactionIDs;
using CmnReputation::Group;
using CmnReputation::FindGroupConst;
using CmnReputation::g_StoryFactionIDs;
using CmnReputation::MAX_FEELING;
using CmnReputation::MIN_FEELING;

// Constants local to this file.
namespace
{
    // The capacity the static store reserves when the universe load starts.
    constexpr std::size_t STATIC_VIBE_RESERVE = 0x1000;

    // The longest display name a vibe keeps, without the terminator.
    constexpr std::size_t DISPLAY_NAME_MAX_LENGTH =
        sizeof(Reputation::Vibe::VibeValue::DisplayName) / sizeof(wchar_t) - 1;
} // namespace

// Types and helpers local to this file.
namespace
{
    // Reputation::Vibe keeps its records in two stores (see the note on Reputation::Vibe in
    // Reputation.h).
    //
    // The static store: filled while the universe loads (BeginStaticLoad .. EndStaticLoad),
    // survives FreeDynamic, emptied by FreeStatic.
    struct VibeSlot
    {
        int Key;
        Reputation::Vibe::VibeValue Value;

        // The assignment the sort of the static store uses: the key, then CopyFieldsFrom, which
        // prepends the source's deltas to this slot's list without freeing it.
        VibeSlot& operator=(VibeSlot const& other)
        {
            Key = other.Key;
            Value.CopyFieldsFrom(other.Value);
            return *this;
        }
    };
    std::vector<VibeSlot> s_StaticVibes;
    // Set by BeginStaticLoad, cleared by EndStaticLoad. While set, Alloc appends
    // to the static store and FindStaticVibe scans it linearly; afterwards it is sorted and
    // binary-searched.
    bool s_StaticVibeLoading = false;
    // FindStaticVibe's one-entry cache (the last slot it returned, or null).
    VibeSlot* s_StaticVibeHit = nullptr;

    // The dynamic store (signed key compare). Alloc inserts here once the universe has loaded;
    // FreeDynamic empties it.
    typedef std::map<int, Reputation::Vibe::VibeValue> DynamicVibeMap;
    DynamicVibeMap s_DynamicVibes;
    // The last node a lookup landed on, end() when it missed.
    DynamicVibeMap::iterator s_DynamicVibeHit = s_DynamicVibes.end();

    // Client id -> previous affiliation. Written by SetAffiliation and the auto-affiliation
    // pass; cleared by the consumers of GetChangedAffiliationClientMap.
    std::map<unsigned int, unsigned int> s_ChangedAffiliationClientMap;

    // The feeling thresholds of the auto-affiliation pass.
    float const AFFILIATION_KEEP_FEELING = 0.65f;
    float s_AffiliationJoinFeeling = 0.9f;

    const DecompExtended::Key AFFILIATION_KEYS[] = {
        DecompExtended::Float("Reputation", "affiliation_join_feeling", &s_AffiliationJoinFeeling,
                            0.9f, DecompExtended::SIDE_BOTH, "feeling (-1 to 1)",
                            "Feeling towards a faction (not a story faction) above which it "
                            "becomes the player's affiliation, once the player's feeling towards "
                            "the current one is 0.65 or less. Keep it above 0.65.")
            .Range(-1.0, 1.0),
    };

    DecompExtended::Registration s_AffiliationKeysRegistration(AFFILIATION_KEYS);

    // Static-store keys are compared by subtraction (in the sort and in the bsearch
    // comparator). The 32-bit difference wraps for keys more than
    // 2^31 apart (nickname hashes, so such pairs exist), which makes the order non-transitive:
    // the sort result, and which keys bsearch then finds, depend on the exact algorithms, so
    // the sort is the VC6 one (Vc6Sort) and the lookup MSVCRT's bsearch.
    int StaticVibeKeyDiff(int a, int b)
    {
        return (int)((unsigned)a - (unsigned)b);
    }

    // The comparison of the static-store sort.
    struct StaticVibeSlotBefore
    {
        bool operator()(VibeSlot const& a, VibeSlot const& b) const
        {
            return StaticVibeKeyDiff(a.Key, b.Key) < 0;
        }
    };

    // Handed to MSVCRT bsearch: the search key against a slot's key.
    // Retail: 0x063782e0
    int __cdecl StaticVibeKeyCompare(void const* keyPtr, void const* slotPtr)
    {
        return StaticVibeKeyDiff(*static_cast<int const*>(keyPtr), static_cast<VibeSlot const*>(slotPtr)->Key);
    }

    // The static-store lookup. A miss also becomes the (null) cache.
    // Retail: 0x06320290
    Reputation::Vibe::VibeValue* FindStaticVibe(int key)
    {
        if (s_StaticVibeHit != nullptr && s_StaticVibeHit->Key == key)
            return &s_StaticVibeHit->Value;

        VibeSlot* found = nullptr;
        if (s_StaticVibeLoading)
        {
            std::size_t index = 0;
            for (; index < s_StaticVibes.size(); ++index)
            {
                if (s_StaticVibes[index].Key == key)
                {
                    found = &s_StaticVibes[index];
                    break;
                }
            }
        }
        else
        {
            int searchKey = key;
            found = static_cast<VibeSlot*>(bsearch(&searchKey, s_StaticVibes.data(),
                                                   s_StaticVibes.size(), sizeof(VibeSlot),
                                                   StaticVibeKeyCompare));
        }

        s_StaticVibeHit = found;
        if (found == nullptr)
            return nullptr;
        return &found->Value;
    }

    // The dynamic-store lookup of every accessor. end() is cached too.
    Reputation::Vibe::VibeValue* FindDynamicVibe(int key)
    {
        if (s_DynamicVibeHit == s_DynamicVibes.end() || s_DynamicVibeHit->first != key)
            s_DynamicVibeHit = s_DynamicVibes.find(key);
        if (s_DynamicVibeHit == s_DynamicVibes.end())
            return nullptr;
        return &s_DynamicVibeHit->second;
    }

    // Every accessor except SetClientID / GetClientID: the dynamic store first, then the
    // static one.
    Reputation::Vibe::VibeValue* FindVibe(int key)
    {
        Reputation::Vibe::VibeValue* value = FindDynamicVibe(key);
        if (value != nullptr)
            return value;
        return FindStaticVibe(key);
    }

    // The delta-list purge of FreeDynamic and Free: every AttitudeDelta whose GroupID equals key
    // is unlinked and freed.
    void PurgeVibeDeltas(Reputation::Vibe::VibeValue& value, int key)
    {
        Reputation::Vibe::AttitudeDelta** link = &value.Deltas;
        while (*link != nullptr)
        {
            Reputation::Vibe::AttitudeDelta* node = *link;
            if (node->GroupID == (unsigned)key)
            {
                *link = node->Next;
                delete node;
            }
            else
            {
                link = &node->Next;
            }
        }
    }
} // namespace

// The player-only auto-affiliation pass that ends Vibe::Set and Vibe::SetGroupFeelingsTowards.
// A player who still likes the current affiliation more than 0.65 keeps it; otherwise the new
// one is the group with the highest feeling strictly above s_AffiliationJoinFeeling (0.9) that
// is not a story faction, or none. The changed-affiliation map is written only outside
// SinglePlayer.
// Retail: 0x0631fdd0
void Reputation::Vibe::VibeValue::UpdatePlayerAffiliation()
{
    if (ClientID == 0)
        return;

    float bestFeeling = s_AffiliationJoinFeeling;
    unsigned newAffiliation = NO_AFFILIATION;
    std::vector<Reputation::Relation>::const_iterator it = GroupFeelings.begin();
    for (; it != GroupFeelings.end(); ++it)
    {
        if (it->GroupID == Affiliation && it->Feeling > AFFILIATION_KEEP_FEELING)
            return;
        if (!(it->Feeling > bestFeeling))
            continue;

        EnsureStoryFactionIDs();
        bool storyFaction = false;
        std::size_t index = 0;
        for (; index < g_StoryFactionIDs.size(); ++index)
        {
            if (g_StoryFactionIDs[index] == it->GroupID)
            {
                storyFaction = true;
                break;
            }
        }
        if (storyFaction)
            continue;

        newAffiliation = it->GroupID;
        bestFeeling = it->Feeling;
    }

    unsigned const oldAffiliation = Affiliation;
    if (newAffiliation == oldAffiliation)
        return;
    Affiliation = newAffiliation;
    if (SinglePlayer())
    {
        AffiliationGroup = nullptr;
        return;
    }
    s_ChangedAffiliationClientMap[ClientID] = oldAffiliation;
    AffiliationGroup = nullptr;
}

// Return the previous affiliation by client ID, or null if there are no pending changes.
// Retail: 0x0631e8d0
std::map<unsigned int, unsigned int>* __cdecl Reputation::GetChangedAffiliationClientMap()
{
    if (s_ChangedAffiliationClientMap.size() != 0)
        return &s_ChangedAffiliationClientMap;
    return nullptr;
}

// Retail: 0x0631f9a0
Reputation::Vibe::VibeValue::VibeValue()
    : Affiliation(NO_AFFILIATION)
    , AttitudeTowardsPlayer(0.0f)
    , ClientID(0)
    , AffiliationGroup(nullptr)
    , Infocard(0)
    , Rank(0)
    , Deltas(nullptr)
{
    // The default record Alloc builds.
    DisplayName[0] = L'\0';
}

// Prepend copies of the source deltas in reverse order, keeping the destination's old list.
// Retail: 0x0631fad0
void Reputation::Vibe::VibeValue::CopyFieldsFrom(VibeValue const& other)
{
    Affiliation = other.Affiliation;
    AffiliationGroup = other.AffiliationGroup;
    ClientID = other.ClientID;

    for (AttitudeDelta const* src = other.Deltas; src != nullptr; src = src->Next)
    {
        AttitudeDelta* node = new AttitudeDelta();
        node->GroupID = src->GroupID;
        node->Delta = src->Delta;
        node->Next = Deltas;
        Deltas = node;
    }

    Rank = other.Rank;
    if (&GroupFeelings != &other.GroupFeelings)
        GroupFeelings = other.GroupFeelings;
    Name = other.Name;
    PilotName = other.PilotName;
    AttitudeTowardsPlayer = other.AttitudeTowardsPlayer;
    Infocard = other.Infocard;
    wcsncpy(DisplayName, other.DisplayName, DISPLAY_NAME_MAX_LENGTH);
    DisplayName[DISPLAY_NAME_MAX_LENGTH] = L'\0';
}

Reputation::Vibe::VibeValue::VibeValue(VibeValue const& other)
    : Affiliation(NO_AFFILIATION)
    , AttitudeTowardsPlayer(other.AttitudeTowardsPlayer)
    , ClientID(0)
    , AffiliationGroup(nullptr)
    , Infocard(0)
    , Rank(0)
    , Deltas(nullptr)
{
    DisplayName[0] = L'\0';
    CopyFieldsFrom(other);
}

// Retail: 0x063221f0
Reputation::Vibe::VibeValue::~VibeValue()
{
    for (AttitudeDelta* node = Deltas; node != nullptr;)
    {
        AttitudeDelta* next = node->Next;
        delete node;
        node = next;
    }
}

// Retail: 0x06320f80
unsigned __cdecl Reputation::Vibe::Count()
{
    return (unsigned)(s_StaticVibes.size() + s_DynamicVibes.size());
}

// Retail: 0x063206c0
bool __cdecl Reputation::Vibe::Verify(int groupID)
{
    return FindVibe(groupID) != nullptr;
}

// Route allocations to the static store and use linear lookup until EndStaticLoad.
// Retail: 0x06320430
void __cdecl Reputation::Vibe::BeginStaticLoad()
{
    // Called by the universe load right after its INI opens. The static cache is not touched:
    // the load has just cleared it through FreeStatic.
    s_StaticVibeLoading = true;
    if (s_StaticVibes.capacity() < STATIC_VIBE_RESERVE)
        s_StaticVibes.reserve(STATIC_VIBE_RESERVE);
}

// Sort the loaded records for binary search and resume dynamic allocation.
// Retail: 0x06320530
void __cdecl Reputation::Vibe::EndStaticLoad()
{
    // The cache is kept: it still points at a slot, and FindStaticVibe's key check
    // handles whatever key now sits there.
    s_StaticVibeLoading = false;
    Vc6Sort::Sort(s_StaticVibes.data(), s_StaticVibes.data() + s_StaticVibes.size(), StaticVibeSlotBefore());
}

// Retail: 0x06320550
void __cdecl Reputation::Vibe::FreeStatic()
{
    // Called from the universe object's destructor, Universe::Startup, the universe load and
    // Universe::Shutdown. Capacity is kept.
    s_StaticVibes.clear();
    s_StaticVibeHit = nullptr;
}

// Reset the record in the active store, retaining any attitude deltas. A dynamic entry
// shadows a static one with the same key.
// Retail: 0x06320720
VibeResult __cdecl Reputation::Vibe::Alloc(int const& groupID)
{
    // A dynamic insert leaves the lookup cache alone.
    if (groupID == NO_VIBE_ID)
        return VIBE_RESULT_INVALID_ID;

    if (s_StaticVibeLoading)
    {
        VibeValue const defaultObject;
        VibeValue* found = FindStaticVibe(groupID);
        if (found != nullptr)
        {
            found->CopyFieldsFrom(defaultObject);
        }
        else
        {
            VibeSlot slot;
            slot.Key = groupID;
            slot.Value.CopyFieldsFrom(defaultObject);
            s_StaticVibes.push_back(slot);
            s_StaticVibeHit = &s_StaticVibes.back();
        }
        return VIBE_RESULT_OK;
    }

    DynamicVibeMap::iterator it;
    {
        VibeValue const defaultObject;
        it = s_DynamicVibes.insert(std::pair<int const, VibeValue>(groupID, defaultObject)).first;
    }
    VibeValue const reset;
    it->second.CopyFieldsFrom(reset);
    return VIBE_RESULT_OK;
}

// Always return success, even if Alloc rejects the key.
// Retail: 0x06320a70
VibeResult __cdecl Reputation::Vibe::EnsureExists(int const& groupID)
{
    if (FindVibe(groupID) == nullptr)
        Alloc(groupID);
    return VIBE_RESULT_OK;
}

// Remove a dynamic entry and purge deltas targeting it from both stores.
// Retail: 0x06320ae0
VibeResult __cdecl Reputation::Vibe::Free(int const& groupID)
{
    // Only the dynamic store is freed from: a key that only has a static slot
    // gives -2. The cache is reset whatever the result.
    std::size_t const erased = s_DynamicVibes.erase(groupID);
    s_DynamicVibeHit = s_DynamicVibes.end();
    if (erased == 0)
        return VIBE_RESULT_NOT_FOUND;

    DynamicVibeMap::iterator it = s_DynamicVibes.begin();
    for (; it != s_DynamicVibes.end(); ++it)
        PurgeVibeDeltas(it->second, groupID);

    std::size_t index = 0;
    for (; index < s_StaticVibes.size(); ++index)
        PurgeVibeDeltas(s_StaticVibes[index].Value, groupID);
    return VIBE_RESULT_OK;
}

// Keep static records but remove their deltas towards dynamic keys.
// Retail: 0x06320590
void __cdecl Reputation::Vibe::FreeDynamic()
{
    DynamicVibeMap::iterator it = s_DynamicVibes.begin();
    for (; it != s_DynamicVibes.end(); ++it)
    {
        std::size_t index = 0;
        for (; index < s_StaticVibes.size(); ++index)
            PurgeVibeDeltas(s_StaticVibes[index].Value, it->first);
    }
    s_DynamicVibes.clear();
    s_DynamicVibeHit = s_DynamicVibes.end();
}

// Retail: 0x06321720
VibeResult __cdecl Reputation::Vibe::GetAffiliation(int const& groupID, unsigned& out, bool excludeIfPlayerOwned)
{
    out = NO_AFFILIATION;
    VibeValue const* v = FindVibe(groupID);
    if (v == nullptr)
        return VIBE_RESULT_NOT_FOUND;
    if (excludeIfPlayerOwned && v->ClientID != 0)
        out = NO_AFFILIATION;
    else
        out = v->Affiliation;
    return VIBE_RESULT_OK;
}

// A multiplayer notification records the old affiliation and invalidates the cached group.
// Retail: 0x063213b0
VibeResult __cdecl Reputation::Vibe::SetAffiliation(int const& groupID, unsigned affiliation, bool notify)
{
    VibeValue* v = FindVibe(groupID);
    if (v == nullptr)
        return VIBE_RESULT_NOT_FOUND;
    Group const* group = FindGroupConst(affiliation);
    if (group == nullptr)
        return VIBE_RESULT_TARGET_NOT_FOUND;
    unsigned const oldAffiliation = v->Affiliation;
    if (oldAffiliation == affiliation)
        return VIBE_RESULT_OK;
    v->Affiliation = affiliation;
    if (SinglePlayer() || !notify)
    {
        v->AffiliationGroup = group;
        return VIBE_RESULT_OK;
    }
    s_ChangedAffiliationClientMap[v->ClientID] = oldAffiliation;
    v->AffiliationGroup = nullptr;
    return VIBE_RESULT_OK;
}

// Retail: 0x06320f10
unsigned __cdecl Reputation::Vibe::GetClientID(int groupID)
{
    // The dynamic store ONLY -- no static-store fallback.
    VibeValue const* v = FindDynamicVibe(groupID);
    if (v == nullptr)
        return 0;
    return v->ClientID;
}

// Retail: 0x06320ea0
VibeResult __cdecl Reputation::Vibe::SetClientID(int groupID, unsigned clientID)
{
    // The dynamic store ONLY, like GetClientID.
    VibeValue* v = FindDynamicVibe(groupID);
    if (v == nullptr)
        return VIBE_RESULT_NOT_FOUND;
    v->ClientID = clientID;
    return VIBE_RESULT_OK;
}

// Retail: 0x063212b0
VibeResult __cdecl Reputation::Vibe::GetInfocard(int const& groupID, unsigned& out)
{
    out = 0;
    VibeValue const* v = FindVibe(groupID);
    if (v == nullptr)
        return VIBE_RESULT_NOT_FOUND;
    out = v->Infocard;
    return VIBE_RESULT_OK;
}

// Retail: 0x06321330
VibeResult __cdecl Reputation::Vibe::SetInfocard(int const& groupID, unsigned infocard)
{
    VibeValue* v = FindVibe(groupID);
    if (v == nullptr)
        return VIBE_RESULT_NOT_FOUND;
    v->Infocard = infocard;
    return VIBE_RESULT_OK;
}

// Retail: 0x063216a0
VibeResult __cdecl Reputation::Vibe::GetRank(int const& groupID, unsigned& out)
{
    out = 0;
    VibeValue const* v = FindVibe(groupID);
    if (v == nullptr)
        return VIBE_RESULT_NOT_FOUND;
    out = v->Rank;
    return VIBE_RESULT_OK;
}

// Retail: 0x063210e0
VibeResult __cdecl Reputation::Vibe::SetRank(int const& groupID, unsigned rank)
{
    VibeValue* v = FindVibe(groupID);
    if (v == nullptr)
        return VIBE_RESULT_NOT_FOUND;
    v->Rank = rank;
    return VIBE_RESULT_OK;
}

// Copy the formatted names and return a pointer to the record's own display name.
// Retail: 0x06321160
VibeResult __cdecl Reputation::Vibe::GetName(int const& groupID, FmtStr& nameOut, FmtStr& pilotNameOut,
                                             wchar_t const*& displayNameOut)
{
    VibeValue* v = FindVibe(groupID);
    if (v == nullptr)
        return VIBE_RESULT_NOT_FOUND;
    nameOut = v->Name;
    pilotNameOut = v->PilotName;
    displayNameOut = v->DisplayName;
    return VIBE_RESULT_OK;
}

// Retail: 0x063211f0
VibeResult __cdecl Reputation::Vibe::SetName(int const& groupID, FmtStr const& name,
                                             FmtStr const& pilotName, wchar_t const* displayName)
{
    VibeValue* v = FindVibe(groupID);
    if (v == nullptr)
        return VIBE_RESULT_NOT_FOUND;
    v->Name = name;
    v->PilotName = pilotName;
    if (displayName != nullptr)
    {
        wcsncpy(v->DisplayName, displayName, DISPLAY_NAME_MAX_LENGTH);
        v->DisplayName[DISPLAY_NAME_MAX_LENGTH] = L'\0';
    }
    else
    {
        v->DisplayName[0] = L'\0';
    }
    return VIBE_RESULT_OK;
}

// Combine the other group's attitude towards this affiliation with the record's adjustment.
// Retail: 0x06320fc0
VibeResult __cdecl Reputation::Vibe::GetGroupFeelingsTowards(int const& groupID, unsigned const& otherGroupID, float& out)
{
    // A player-owned record ignores the faction base feeling.
    out = 0.0f;
    VibeValue const* v = FindVibe(groupID);
    if (v == nullptr)
        return VIBE_RESULT_NOT_FOUND;

    if (Reputation::GetFeelingsTowards(otherGroupID, v->Affiliation, out) != 0)
        return VIBE_RESULT_TARGET_NOT_FOUND;
    if (v->ClientID != 0)
        out = 0.0f;

    float override = 0.0f;
    if (otherGroupID != NO_AFFILIATION)
    {
        std::size_t index = 0;
        for (; index < v->GroupFeelings.size(); ++index)
        {
            if (v->GroupFeelings[index].GroupID == otherGroupID)
            {
                override = v->GroupFeelings[index].Feeling;
                break;
            }
        }
    }
    out = override + out;
    if (MAX_FEELING < out)
        out = MAX_FEELING;
    if (MIN_FEELING > out)
        out = MIN_FEELING;
    return VIBE_RESULT_OK;
}

// Store the feeling relative to the faction baseline. Player records use a zero baseline.
// Retail: 0x063214f0
VibeResult __cdecl Reputation::Vibe::SetGroupFeelingsTowards(int const& groupID, unsigned const& otherGroupID, float feeling)
{
    // The tail runs even when GetFeelingsTowards failed: a player whose feeling towards its own
    // affiliation is not above 0.65 loses it, then UpdatePlayerAffiliation runs.
    VibeValue* v = FindVibe(groupID);
    if (v == nullptr)
        return VIBE_RESULT_NOT_FOUND;

    VibeResult result = VIBE_RESULT_TARGET_NOT_FOUND;
    float base = 0.0f;
    if (Reputation::GetFeelingsTowards(otherGroupID, v->Affiliation, base) == 0)
    {
        result = VIBE_RESULT_OK;
        float const delta = feeling - (v->ClientID != 0 ? 0.0f : base);
        if (FindGroupConst(otherGroupID) != nullptr)
        {
            float clamped = (MAX_FEELING < delta) ? MAX_FEELING : delta;
            if (clamped < MIN_FEELING)
                clamped = MIN_FEELING;

            bool stored = false;
            std::size_t index = 0;
            for (; index < v->GroupFeelings.size(); ++index)
            {
                if (v->GroupFeelings[index].GroupID == otherGroupID)
                {
                    v->GroupFeelings[index].Feeling = clamped;
                    stored = true;
                    break;
                }
            }
            if (!stored)
            {
                Relation entry;
                entry.GroupID = otherGroupID;
                entry.Feeling = clamped;
                v->GroupFeelings.push_back(entry);
            }
        }
    }

    if (v->ClientID == 0)
        return result;
    if (v->Affiliation != NO_AFFILIATION)
    {
        float own = 0.0f;
        std::size_t index = 0;
        for (; index < v->GroupFeelings.size(); ++index)
        {
            if (v->GroupFeelings[index].GroupID == v->Affiliation)
            {
                own = v->GroupFeelings[index].Feeling;
                break;
            }
        }
        if (!(own <= AFFILIATION_KEEP_FEELING))
            return result;
        v->Affiliation = NO_AFFILIATION;
    }
    v->UpdatePlayerAffiliation();
    return result;
}

// Retail: 0x06321a80
VibeResult __cdecl Reputation::Vibe::SetAttitudeTowardsPlayer(int groupID, float attitude)
{
    VibeValue* v = FindVibe(groupID);
    if (v == nullptr)
        return VIBE_RESULT_NOT_FOUND;
    v->AttitudeTowardsPlayer = attitude;
    return VIBE_RESULT_OK;
}

// Copy the record and its relations, leaving displayNameOut pointing into the record.
// Retail: 0x06320bc0
VibeResult __cdecl Reputation::Vibe::Get(int const& groupID, unsigned& affiliationOut, unsigned& rankOut,
                                         unsigned char& countOut, Relation* const relations,
                                         FmtStr& nameOut, FmtStr& pilotNameOut,
                                         wchar_t const*& displayNameOut)
{
    VibeValue* v = FindVibe(groupID);
    if (v == nullptr)
        return VIBE_RESULT_NOT_FOUND;

    affiliationOut = v->Affiliation;
    rankOut = v->Rank;

    // Single-byte counter: wraps at 256 (see the declaration in Reputation.h).
    countOut = 0;
    for (std::size_t i = 0; i < v->GroupFeelings.size(); ++i)
    {
        relations[countOut].GroupID = v->GroupFeelings[i].GroupID;
        relations[countOut].Feeling = v->GroupFeelings[i].Feeling;
        ++countOut;
    }

    nameOut = v->Name;
    pilotNameOut = v->PilotName;
    displayNameOut = v->DisplayName;
    return VIBE_RESULT_OK;
}

// Replace the record's registered group feelings and names, then reconsider player affiliation.
// Retail: 0x06320cb0
VibeResult __cdecl Reputation::Vibe::Set(int const& groupID, unsigned affiliation, unsigned rank,
                                         unsigned char count, Relation const* const relations,
                                         FmtStr const& name, FmtStr const& pilotName,
                                         wchar_t const* displayName)
{
    if (groupID == NO_VIBE_ID)
        return VIBE_RESULT_INVALID_ID;
    VibeValue* v = FindVibe(groupID);
    if (v == nullptr)
        return VIBE_RESULT_NOT_FOUND;

    // See the declaration in Reputation.h.
    v->Affiliation = affiliation;
    // NPC entries cache the new affiliation's group record (null when not registered); player
    // entries leave AffiliationGroup as it was.
    if (v->ClientID == 0)
        v->AffiliationGroup = FindGroupConst(affiliation);
    v->Rank = rank;

    // Only registered groups are kept.
    v->GroupFeelings.clear();
    v->GroupFeelings.reserve(count);
    for (unsigned char i = 0; i < count; ++i)
    {
        if (FindGroupConst(relations[i].GroupID) == nullptr)
            continue;
        Relation entry;
        entry.GroupID = relations[i].GroupID;
        entry.Feeling = relations[i].Feeling;
        v->GroupFeelings.push_back(entry);
    }

    v->Name = name;
    v->PilotName = pilotName;
    wcsncpy(v->DisplayName, displayName, DISPLAY_NAME_MAX_LENGTH);
    v->DisplayName[DISPLAY_NAME_MAX_LENGTH] = L'\0';
    v->UpdatePlayerAffiliation();
    return VIBE_RESULT_OK;
}

// Helpers local to this file.
namespace
{
    // The attitude-blend core of AttitudeTowardsCore.
    //  MP client (not SinglePlayer() and not IsMPServer()): from.AttitudeTowardsPlayer, no
    //  blend -- a networked client trusts its last-replicated value.
    //  Authoritative side: base comes from the CACHED from.AffiliationGroup, not from
    //  GetFeelingsTowards: that pointer is cleared by Alloc, SetAffiliation's MP-notify path
    //  and the auto-affiliation pass, so base is 0 for such an entry until its affiliation is
    //  set again. base is 0 for a player-owned to. override is the TARGET's GroupFeelings entry
    //  for the FROM side's faction. The delta is looked up by the *raw* target group id, not
    //  its affiliation, matching AdjustAttitude's bookkeeping.
    // The result is returned unrounded as double.
    // Retail: 0x0631ff70
    double BlendAttitudeRaw(Reputation::Vibe::VibeValue const& from, Reputation::Vibe::VibeValue const& to, int rawToGroupID)
    {
        if (!SinglePlayer() && !IsMPServer())
            return from.AttitudeTowardsPlayer;

        float base = 0.0f;
        Group const* fromGroup = from.AffiliationGroup;
        if (fromGroup != nullptr && to.Affiliation != NO_AFFILIATION)
        {
            if (from.Affiliation == to.Affiliation)
            {
                base = MAX_FEELING;
            }
            else
            {
                std::map<unsigned, float>::const_iterator it = fromGroup->Feelings.find(to.Affiliation);
                if (it != fromGroup->Feelings.end())
                    base = it->second;
            }
        }
        if (to.ClientID != 0)
            base = 0.0f;

        float override = 0.0f;
        if (from.Affiliation != NO_AFFILIATION)
        {
            for (std::size_t i = 0; i < to.GroupFeelings.size(); ++i)
            {
                if (to.GroupFeelings[i].GroupID == from.Affiliation)
                {
                    override = to.GroupFeelings[i].Feeling;
                    break;
                }
            }
        }

        double sum = (double)base + override;

        unsigned rawTo = (unsigned)rawToGroupID;
        for (Reputation::Vibe::AttitudeDelta const* node = from.Deltas; node != nullptr; node = node->Next)
        {
            if (node->GroupID == rawTo)
            {
                sum += node->Delta;
                break;
            }
        }

        return sum;
    }

    // AttitudeTowardsCore's clamp to [MIN_FEELING, MAX_FEELING].
    double ClampAttitude(double value)
    {
        if (value > MAX_FEELING)
            return MAX_FEELING;
        if (value < MIN_FEELING)
            return MIN_FEELING;
        return value;
    }

    // AttitudeTowardsCore's quantize step, after ClampAttitude: the attitude is rounded half
    // away from zero to two decimal places, and a value within 1e-8 of zero snaps to 0. The
    // divisions compute step and halfStep.
    float QuantizeAttitude(double value)
    {
        double const step = 1.0 / 0.01;
        double const halfStep = 0.5 / step;
        double const epsilon = 1.0e-8;

        double const v = value;
        if (v < -epsilon)
            return (float)((double)(long)((v - halfStep) * step) / step - epsilon);
        if (v > epsilon)
            return (float)((double)(long)((v + halfStep) * step) / step + epsilon);
        return 0.0f;
    }
} // namespace

// Called only by AdjustAttitude: the same GroupFeelings override lookup BlendAttitudeRaw
// does.
// Retail: 0x0631ff30
float Reputation::Vibe::VibeValue::FindGroupFeelingOverride(unsigned sourceAffiliation) const
{
    if (sourceAffiliation == NO_AFFILIATION)
        return 0.0f;

    for (std::size_t i = 0; i < GroupFeelings.size(); ++i)
    {
        if (GroupFeelings[i].GroupID == sourceAffiliation)
            return GroupFeelings[i].Feeling;
    }
    return 0.0f;
}

// Helpers local to this file.
namespace
{
    // The body of AttitudeTowards (null outReverseAttitude) and AttitudeTowardsSymmetrical.
    // outReverseAttitude is not touched before the end. The blend, the clamp and the quantize
    // input are double.
    // Retail: 0x063217e0
    VibeResult AttitudeTowardsCore(int const& fromGroupID, int const& toGroupID, float& outAttitude,
                                   float* outReverseAttitude)
    {
        outAttitude = 0.0f;
        Reputation::Vibe::VibeValue const* from = FindVibe(fromGroupID);
        if (from == nullptr)
            return VIBE_RESULT_NOT_FOUND;
        Reputation::Vibe::VibeValue const* to = FindVibe(toGroupID);
        if (to == nullptr)
            return VIBE_RESULT_TARGET_NOT_FOUND;

        outAttitude = QuantizeAttitude(ClampAttitude(BlendAttitudeRaw(*from, *to, toGroupID)));
        if (outReverseAttitude == nullptr)
            return VIBE_RESULT_OK;
        *outReverseAttitude = QuantizeAttitude(ClampAttitude(BlendAttitudeRaw(*to, *from,
                                                                              fromGroupID)));
        return VIBE_RESULT_OK;
    }
} // namespace

// Retail: 0x063217c0
VibeResult __cdecl Reputation::Vibe::AttitudeTowards(int const& fromGroupID, int const& toGroupID, float& out)
{
    return AttitudeTowardsCore(fromGroupID, toGroupID, out, nullptr);
}

// Compute each direction separately. A failed lookup leaves outReverseAttitude unchanged.
// Retail: 0x06321a70
VibeResult __cdecl Reputation::Vibe::AttitudeTowardsSymmetrical(int const& fromGroupID,
                                                                int const& toGroupID, float& outAttitude,
                                                                float& outReverseAttitude)
{
    return AttitudeTowardsCore(fromGroupID, toGroupID, outAttitude, &outReverseAttitude);
}

// Treat delta as the requested attitude. Store the difference from the current faction blend.
// Retail: 0x06321af0
VibeResult __cdecl Reputation::Vibe::AdjustAttitude(int const& fromGroupID, int const& toGroupID, float delta)
{
    // When GetFeelingsTowards fails the delta is stored unclamped.
    VibeValue* from = FindVibe(fromGroupID);
    if (from == nullptr)
        return VIBE_RESULT_NOT_FOUND;
    VibeValue* to = FindVibe(toGroupID);
    if (to == nullptr)
        return VIBE_RESULT_TARGET_NOT_FOUND;

    unsigned const toID = (unsigned)toGroupID;
    AttitudeDelta* node = from->Deltas;
    while (node != nullptr && node->GroupID != toID)
        node = node->Next;
    if (node == nullptr)
    {
        node = new AttitudeDelta();
        node->Next = from->Deltas;
        from->Deltas = node;
        node->Delta = 0.0f;
        node->GroupID = toID;
    }

    float base = 0.0f;
    if (Reputation::GetFeelingsTowards(from->Affiliation, to->Affiliation, base) != 0)
    {
        node->Delta = (float)((double)delta - base);
        return VIBE_RESULT_OK;
    }
    if (to->ClientID != 0)
        base = 0.0f;

    // override + base stays on the x87 stack through the clamp.
    double sum = (double)to->FindGroupFeelingOverride(from->Affiliation) + base;
    if (MAX_FEELING < sum)
        sum = MAX_FEELING;
    if (MIN_FEELING > sum)
        sum = MIN_FEELING;
    node->Delta = (float)((double)delta - sum);
    return VIBE_RESULT_OK;
}
