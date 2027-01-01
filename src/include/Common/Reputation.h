// The factions with their feelings (Reputation) and the reputation of each object
// (Reputation::Vibe).
//
// Retail: Common.dll.

#pragma once

#include "Common/INIReader.h"

#include "Exports.h"

#include "Common/FixedString.h"
#include "FmtStr.h"
#include "IDTypes.h"

#include <cstddef>
#include <cstring>
#include <list>
#include <map>
#include <string>
#include <forward_list>
#include <utility>
#include <vector>

// No faction: the affiliation of a vibe without one, and the id of an unknown nickname.
constexpr ReputationGroupID NO_AFFILIATION = (ReputationGroupID)0xffffffff;

// No vibe. The vibe id of an object is the id of its nickname.
constexpr int NO_VIBE_ID = -1;

enum VibeResult : int
{
    VIBE_RESULT_OK = 0,
    VIBE_RESULT_INVALID_ID = -1,       // the vibe is NO_VIBE_ID
    VIBE_RESULT_NOT_FOUND = -2,        // the first vibe does not exist
    VIBE_RESULT_TARGET_NOT_FOUND = -3  // no second vibe, faction or relation
};

class INIReader;
struct ISave;

namespace CmnReputation
{
    struct Group;
}

namespace Reputation
{
    // The feeling towards a faction, -1 to 1.
    struct Relation
    {
        ReputationGroupID GroupID;
        float Feeling;
    };

    struct CRepGroupCB  // retail: RepGroupCB
    {
        virtual char Execute(const ReputationGroupID* groupID) = 0;
    };

    COMMON_API bool __cdecl Startup(const char* path);
    COMMON_API void __cdecl Shutdown();
    COMMON_API void __cdecl Save(ISave* writer);
    // Adds the saved relations to the registered factions. A relation that already exists stays.
    COMMON_API void __cdecl LoadFeelings(INIReader& reader);
    COMMON_API void __cdecl FreeFeelings();

    COMMON_API ReputationGroupID __cdecl GetID(const FixedString<16>& name);  // retail: get_id
    // retail: get_nickname
    COMMON_API int __cdecl GetNickname(FixedString<16>& out, ReputationGroupID groupID);
    COMMON_API unsigned __cdecl GetName(ReputationGroupID groupID);  // retail: get_name
    COMMON_API unsigned __cdecl GetShortName(ReputationGroupID groupID);  // retail: get_short_name
    COMMON_API unsigned __cdecl GetInfoCard(ReputationGroupID groupID);  // retail: get_info_card
    // The visit key of the faction (VisitFlag): what a player knows of it from the start. 0 for an
    // unknown faction.
    COMMON_API unsigned char __cdecl GetVisit(ReputationGroupID groupID);
    COMMON_API unsigned __cdecl GroupCount();  // retail: group_count
    COMMON_API void __cdecl Enumerate(CRepGroupCB* callback);  // retail: enumerate
    // The feeling is 0 if one of the two is NO_AFFILIATION. Returns -1 for an unknown source and -2
    // for an unknown target.
    // retail: get_feelings_towards
    COMMON_API int __cdecl GetFeelingsTowards(ReputationGroupID fromID, ReputationGroupID toID, float& out);
    // Changes only the relation from fromID to toID and keeps it in the range -1 to 1.
    // retail: affect_relation
    COMMON_API int __cdecl AffectRelation(ReputationGroupID fromID, ReputationGroupID toID, float delta);
    // Replaces the relations of the faction.
    // retail: set
    COMMON_API void __cdecl Set(const FixedString<16>& name, const Relation* const rels, unsigned count);

    // The previous affiliation by client id, for the changes in multiplayer that nobody has handled
    // yet. Null if there are none. The caller empties the map.
    COMMON_API std::map<GameClientID, ReputationGroupID>* __cdecl GetChangedAffiliationClientMap();

    // The reputation of single objects: name, infocard, rank, attitude, and feelings that differ
    // from those of the object's faction.
    //
    // Vibes that are made while the universe loads are in the static store, later ones in the
    // dynamic store. A lookup tries the dynamic store first.
    namespace Vibe
    {
        // A change of the attitude towards one other vibe.
        struct AttitudeDelta
        {
            int VibeID;
            float Delta;
        };

        struct VibeValue
        {
            ReputationGroupID Affiliation;
            float AttitudeTowardsPlayer;
            GameClientID ClientID;               // 0 if no player owns the object
            // The record of Affiliation. While it is null, the attitude starts from 0 even with an
            // affiliation.
            const CmnReputation::Group* AffiliationGroup;
            // Name is the caption of the object. PilotName is empty for a solar.
            FmtStr Name;
            FmtStr PilotName;
            unsigned Infocard;
            wchar_t DisplayName[0x18];
            unsigned Rank;
            std::forward_list<AttitudeDelta> Deltas;       // the newest first
            // Added to the feelings of the factions.
            std::vector<Relation> GroupFeelings;

            VibeValue();
            VibeValue(const VibeValue& other);
            VibeValue& operator=(const VibeValue& other) = delete; // use CopyFieldsFrom

            // The deltas of other are added to those of this record.
            void CopyFieldsFrom(const VibeValue& other);

            // Chooses the affiliation of a player from the feelings.
            void UpdatePlayerAffiliation();
            // 0 without an entry.
            float FindGroupFeelingOverride(ReputationGroupID sourceAffiliation) const;
        };

        COMMON_API unsigned __cdecl Count();
        COMMON_API bool __cdecl Verify(int vibeID);
        // Makes the vibe, or sets an existing one to the default values. An existing one keeps its
        // attitude deltas.
        COMMON_API VibeResult __cdecl Alloc(int vibeID);
        // Always returns VIBE_RESULT_OK.
        COMMON_API VibeResult __cdecl EnsureExists(int vibeID);
        // Only for a vibe of the dynamic store. Also removes the attitude deltas of other vibes
        // towards it.
        COMMON_API VibeResult __cdecl Free(int vibeID);
        COMMON_API void __cdecl FreeDynamic();

        // New vibes go to the static store between these two calls.
        void __cdecl BeginStaticLoad();
        void __cdecl EndStaticLoad();
        // Empties the static store.
        void __cdecl FreeStatic();

        // With excludeIfPlayerOwned a player's vibe gives NO_AFFILIATION.
        COMMON_API VibeResult __cdecl GetAffiliation(int vibeID, ReputationGroupID& out, bool excludeIfPlayerOwned);
        // With notify a change in multiplayer goes to GetChangedAffiliationClientMap.
        COMMON_API VibeResult __cdecl SetAffiliation(int vibeID, ReputationGroupID affiliation, bool notify);
        // Only for vibes of the dynamic store.
        COMMON_API VibeResult __cdecl SetClientID(int vibeID, GameClientID clientID);
        COMMON_API GameClientID __cdecl GetClientID(int vibeID);
        COMMON_API VibeResult __cdecl GetInfocard(int vibeID, unsigned& out);
        COMMON_API VibeResult __cdecl SetInfocard(int vibeID, unsigned infocard);
        COMMON_API VibeResult __cdecl GetRank(int vibeID, unsigned& out);
        COMMON_API VibeResult __cdecl SetRank(int vibeID, unsigned rank);
        // displayNameOut points into the vibe.
        COMMON_API VibeResult __cdecl GetName(int vibeID, FmtStr& nameOut, FmtStr& pilotNameOut, const wchar_t*& displayNameOut);
        // displayName is cut to 23 characters. Null clears it.
        COMMON_API VibeResult __cdecl SetName(int vibeID, const FmtStr& name, const FmtStr& pilotName, const wchar_t* displayName);
        // How the faction factionID feels about the vibe, -1 to 1.
        COMMON_API VibeResult __cdecl GetGroupFeelingsTowards(int vibeID, ReputationGroupID factionID, float& out);
        // Stores the difference from the feeling towards the vibe's faction; for a player the whole
        // feeling.
        COMMON_API VibeResult __cdecl SetGroupFeelingsTowards(int vibeID, ReputationGroupID factionID, float feeling);
        COMMON_API VibeResult __cdecl SetAttitudeTowardsPlayer(int vibeID, float attitude);

        // relations needs room for 255 entries. After 255 the count starts again at 0.
        // displayNameOut points into the vibe.
        COMMON_API VibeResult __cdecl Get(int vibeID, ReputationGroupID& affiliationOut, unsigned& rankOut, unsigned char& countOut, Relation* const relations, FmtStr& nameOut, FmtStr& pilotNameOut, const wchar_t*& displayNameOut);
        // Replaces these fields of an existing vibe. Relations with unknown factions are left out.
        // displayName must not be null. A player's affiliation is then chosen again from the
        // feelings.
        COMMON_API VibeResult __cdecl Set(int vibeID, ReputationGroupID affiliation, unsigned rank, unsigned char count, const Relation* const relations, const FmtStr& name, const FmtStr& pilotName, const wchar_t* displayName);

        // An attitude is between -1 and 1 in steps of 0.01. outReverseAttitude stays as it is after
        // a failure.
        COMMON_API VibeResult __cdecl AttitudeTowards(int fromVibeID, int toVibeID, float& out);
        COMMON_API VibeResult __cdecl AttitudeTowardsSymmetrical(int fromVibeID, int toVibeID,
                                                                 float& outAttitude,
                                                                 float& outReverseAttitude);
        // Sets the attitude of the first vibe towards the second.
        COMMON_API VibeResult __cdecl AdjustAttitude(int fromVibeID, int toVibeID, float attitude);
    }
}
