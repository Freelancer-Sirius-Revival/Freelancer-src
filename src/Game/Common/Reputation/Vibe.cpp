// Reputation::Vibe: the affiliation, rank, names, infocard and feelings of each object.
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
    constexpr std::size_t STATIC_VIBE_RESERVE = 0x1000;

    // Without the terminator.
    constexpr std::size_t DISPLAY_NAME_MAX_LENGTH =
        sizeof(Reputation::Vibe::VibeValue::DisplayName) / sizeof(wchar_t) - 1;
} // namespace

// Types and helpers local to this file.
namespace
{
    struct VibeSlot
    {
        int Key;
        Reputation::Vibe::VibeValue Value;

        // For the sort. CopyFieldsFrom adds the deltas of other to those of this slot.
        VibeSlot& operator=(VibeSlot const& other)
        {
            Key = other.Key;
            Value.CopyFieldsFrom(other.Value);
            return *this;
        }
    };
    std::vector<VibeSlot> s_StaticVibes;
    // While set, new vibes go to the static store, which is not sorted yet.
    bool s_StaticVibeLoading = false;
    // The last result of FindStaticVibe.
    VibeSlot* s_StaticVibeHit = nullptr;

    typedef std::map<int, Reputation::Vibe::VibeValue> DynamicVibeMap;
    DynamicVibeMap s_DynamicVibes;
    // The last result of FindDynamicVibe.
    DynamicVibeMap::iterator s_DynamicVibeHit = s_DynamicVibes.end();

    // The previous affiliation by client id. The callers of GetChangedAffiliationClientMap empty
    // it.
    std::map<unsigned int, unsigned int> s_ChangedAffiliationClientMap;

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

    // The difference wraps for keys more than 2^31 apart, so the order of the static store is not
    // consistent, and which vibes a search finds depends on the algorithms. Vc6Sort and MSVCRT's
    // bsearch find the same ones as Freelancer 1.1.
    int StaticVibeKeyDiff(int a, int b)
    {
        return (int)((unsigned)a - (unsigned)b);
    }

    struct StaticVibeSlotBefore
    {
        bool operator()(VibeSlot const& a, VibeSlot const& b) const
        {
            return StaticVibeKeyDiff(a.Key, b.Key) < 0;
        }
    };

    // Retail: 0x063782e0
    int __cdecl StaticVibeKeyCompare(void const* keyPtr, void const* slotPtr)
    {
        return StaticVibeKeyDiff(*static_cast<int const*>(keyPtr), static_cast<VibeSlot const*>(slotPtr)->Key);
    }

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

    Reputation::Vibe::VibeValue* FindDynamicVibe(int key)
    {
        if (s_DynamicVibeHit == s_DynamicVibes.end() || s_DynamicVibeHit->first != key)
            s_DynamicVibeHit = s_DynamicVibes.find(key);
        if (s_DynamicVibeHit == s_DynamicVibes.end())
            return nullptr;
        return &s_DynamicVibeHit->second;
    }

    // The dynamic store first.
    Reputation::Vibe::VibeValue* FindVibe(int key)
    {
        Reputation::Vibe::VibeValue* value = FindDynamicVibe(key);
        if (value != nullptr)
            return value;
        return FindStaticVibe(key);
    }

    // Removes the deltas towards key.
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

// A player keeps an affiliation with a feeling above AFFILIATION_KEEP_FEELING. Otherwise the
// faction with the highest feeling above s_AffiliationJoinFeeling becomes the affiliation, or none.
// Story factions do not count.
// Retail: 0x0631fdd0
void Reputation::Vibe::VibeValue::UpdatePlayerAffiliation()
{
    if (ClientID == 0)
        return;

    float bestFeeling = s_AffiliationJoinFeeling;
    unsigned newAffiliation = NO_AFFILIATION;
    for (Reputation::Relation const& relation : GroupFeelings)
    {
        if (relation.GroupID == Affiliation && relation.Feeling > AFFILIATION_KEEP_FEELING)
            return;
        if (!(relation.Feeling > bestFeeling))
            continue;

        EnsureStoryFactionIDs();
        bool storyFaction = false;
        std::size_t index = 0;
        for (; index < g_StoryFactionIDs.size(); ++index)
        {
            if (g_StoryFactionIDs[index] == relation.GroupID)
            {
                storyFaction = true;
                break;
            }
        }
        if (storyFaction)
            continue;

        newAffiliation = relation.GroupID;
        bestFeeling = relation.Feeling;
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
    DisplayName[0] = L'\0';
}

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

// Retail: 0x06320430
void __cdecl Reputation::Vibe::BeginStaticLoad()
{
    s_StaticVibeLoading = true;
    if (s_StaticVibes.capacity() < STATIC_VIBE_RESERVE)
        s_StaticVibes.reserve(STATIC_VIBE_RESERVE);
}

// Retail: 0x06320530
void __cdecl Reputation::Vibe::EndStaticLoad()
{
    s_StaticVibeLoading = false;
    Vc6Sort::Sort(s_StaticVibes.data(), s_StaticVibes.data() + s_StaticVibes.size(), StaticVibeSlotBefore());
}

// Retail: 0x06320550
void __cdecl Reputation::Vibe::FreeStatic()
{
    s_StaticVibes.clear();
    s_StaticVibeHit = nullptr;
}

// Retail: 0x06320720
VibeResult __cdecl Reputation::Vibe::Alloc(int const& groupID)
{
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

// Retail: 0x06320a70
VibeResult __cdecl Reputation::Vibe::EnsureExists(int const& groupID)
{
    if (FindVibe(groupID) == nullptr)
        Alloc(groupID);
    return VIBE_RESULT_OK;
}

// Retail: 0x06320ae0
VibeResult __cdecl Reputation::Vibe::Free(int const& groupID)
{
    std::size_t const erased = s_DynamicVibes.erase(groupID);
    s_DynamicVibeHit = s_DynamicVibes.end();
    if (erased == 0)
        return VIBE_RESULT_NOT_FOUND;

    for (auto& [vibeID, vibe] : s_DynamicVibes)
        PurgeVibeDeltas(vibe, groupID);

    std::size_t index = 0;
    for (; index < s_StaticVibes.size(); ++index)
        PurgeVibeDeltas(s_StaticVibes[index].Value, groupID);
    return VIBE_RESULT_OK;
}

// Also removes the deltas of the static vibes towards the dynamic ones.
// Retail: 0x06320590
void __cdecl Reputation::Vibe::FreeDynamic()
{
    for (auto& [vibeID, vibe] : s_DynamicVibes)
    {
        std::size_t index = 0;
        for (; index < s_StaticVibes.size(); ++index)
            PurgeVibeDeltas(s_StaticVibes[index].Value, vibeID);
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
    VibeValue const* v = FindDynamicVibe(groupID);
    if (v == nullptr)
        return 0;
    return v->ClientID;
}

// Retail: 0x06320ea0
VibeResult __cdecl Reputation::Vibe::SetClientID(int groupID, unsigned clientID)
{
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

// Retail: 0x06320fc0
VibeResult __cdecl Reputation::Vibe::GetGroupFeelingsTowards(int const& groupID, unsigned const& otherGroupID, float& out)
{
    // The feelings of a player do not start from those of the faction.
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

// Retail: 0x063214f0
VibeResult __cdecl Reputation::Vibe::SetGroupFeelingsTowards(int const& groupID, unsigned const& otherGroupID, float feeling)
{
    // A player's affiliation is checked even if the relation does not exist.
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

    // It starts again at 0 after 255.
    countOut = 0;
    for (Reputation::Relation const& relation : v->GroupFeelings)
    {
        relations[countOut].GroupID = relation.GroupID;
        relations[countOut].Feeling = relation.Feeling;
        ++countOut;
    }

    nameOut = v->Name;
    pilotNameOut = v->PilotName;
    displayNameOut = v->DisplayName;
    return VIBE_RESULT_OK;
}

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

    v->Affiliation = affiliation;
    // Only an NPC keeps the record of its faction.
    if (v->ClientID == 0)
        v->AffiliationGroup = FindGroupConst(affiliation);
    v->Rank = rank;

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
    // How from feels about to. A multiplayer client takes the value from the server. Otherwise it
    // is the relation of the two factions (0 if to is a player) plus what to has for the faction of
    // from, plus the delta towards the vibe rawToGroupID.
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
            for (Reputation::Relation const& relation : to.GroupFeelings)
            {
                if (relation.GroupID == from.Affiliation)
                {
                    override = relation.Feeling;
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

    double ClampAttitude(double value)
    {
        if (value > MAX_FEELING)
            return MAX_FEELING;
        if (value < MIN_FEELING)
            return MIN_FEELING;
        return value;
    }

    // Rounds to two decimal places. value is not rounded to float before.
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

// Retail: 0x0631ff30
float Reputation::Vibe::VibeValue::FindGroupFeelingOverride(unsigned sourceAffiliation) const
{
    if (sourceAffiliation == NO_AFFILIATION)
        return 0.0f;

    for (Reputation::Relation const& relation : GroupFeelings)
    {
        if (relation.GroupID == sourceAffiliation)
            return relation.Feeling;
    }
    return 0.0f;
}

// Helpers local to this file.
namespace
{
    // outReverseAttitude is null for one direction.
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

// Retail: 0x06321a70
VibeResult __cdecl Reputation::Vibe::AttitudeTowardsSymmetrical(int const& fromGroupID,
                                                                int const& toGroupID, float& outAttitude,
                                                                float& outReverseAttitude)
{
    return AttitudeTowardsCore(fromGroupID, toGroupID, outAttitude, &outReverseAttitude);
}

// Retail: 0x06321af0
VibeResult __cdecl Reputation::Vibe::AdjustAttitude(int const& fromGroupID, int const& toGroupID, float delta)
{
    // Without a relation of the two factions delta is stored as it is.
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

    double sum = (double)to->FindGroupFeelingOverride(from->Affiliation) + base;
    if (MAX_FEELING < sum)
        sum = MAX_FEELING;
    if (MIN_FEELING > sum)
        sum = MIN_FEELING;
    node->Delta = (float)((double)delta - sum);
    return VIBE_RESULT_OK;
}
