// The voice line names and the conversation lines of GCS declared in Gcs.h and GcsInternal.h.
//
// Retail: Content.dll.

#include "GcsInternal.h"

#include "Bases/BaseDB.h"
#include "NPCs/ContentShipBase.h"
#include "Common/Archetype.h"
#include "Common/IObjInspect.h"
#include "Core/ContentInternal.h"
#include "Core/ContentPlayerState.h"
#include "SpaceSupport/ShipFormations.h"
#include "Core/RandomIndex.h"
#include "NPCs/FactionProps.h"
#include "Guides/Guides.h"
#include "Guides/GuidesInternal.h"
#include "NPCs/NpcNames.h"
#include "NPCs/ContentNpcShip.h"
#include "Universe/SystemInfo.h"
#include "Voices.h"
#include "Server/Pub.h"
#include "Decomp/PluginServer.h"
#include "Common/DecompExtended.h"

#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

// The id of a designation minus this value is the number in "gcs_refer_formationdesig_NN".
constexpr int FORMATION_DESIG_STRID_BASE = 0x304af;

// Constants local to this file.
namespace
{
    // The room for the texts of one comm; no line has more than eleven.
    constexpr int MAX_COMM_TEXTS = 16;
    // The pause between the end of a line and the report that it has ended.
    constexpr double LINE_DONE_DELAY_SECONDS = 1.25;
    // The number in a player's call sign repeats after this many players.
    constexpr int PLAYER_CALL_SIGN_NUMBER_COUNT = 20;
} // namespace

// The keys of decomp_extended.ini this file reads.
namespace
{
    // Appended to the voice name of a base and of a system ([Comm] base_name_separator,
    // jump_target_separator).
    char s_BaseNameSeparator[0x10] = "-";
    char s_JumpTargetSeparator[0x10] = "-";
    // Appended to the voice name of a faction, and the name of a faction without one ([Comm]
    // short_faction_suffix, short_faction_fallback).
    char s_ShortFactionSuffix[0x20] = "_short";
    char s_ShortFactionFallback[0x40] = "gcs_refer_faction_player";
    // How NPCs call a player ([Comm] player_faction, player_formation, player_number,
    // player_second_number).
    char s_PlayerFaction[0x40] = "player";
    int s_PlayerFormation = 1;
    int s_PlayerNumber = 1;
    int s_PlayerSecondNumber = 1;

    const DecompExtended::Key GCS_LINE_KEYS[] = {
        DecompExtended::Text("Comm", "base_name_separator", s_BaseNameSeparator, "-",
                           DecompExtended::SIDE_SERVER,
                           "Appended to a base's msg_id_prefix where NPC voice lines name the "
                           "base as a place; the voice lines have to exist under the new names."),
        DecompExtended::Text("Comm", "jump_target_separator", s_JumpTargetSeparator, "-",
                           DecompExtended::SIDE_SERVER,
                           "Appended to a jump gate's or jump hole's target system msg_id_prefix "
                           "where NPC voice lines name it as a place."),
        DecompExtended::Text("Comm", "short_faction_suffix", s_ShortFactionSuffix, "_short",
                           DecompExtended::SIDE_SERVER,
                           "Appended to a faction's msg_id_prefix (faction_prop.ini), or to "
                           "short_faction_fallback, for the short faction name in NPC voice "
                           "lines."),
        DecompExtended::Text("Comm", "short_faction_fallback", s_ShortFactionFallback,
                           "gcs_refer_faction_player", DecompExtended::SIDE_SERVER,
                           "Voice line name for a faction without a msg_id_prefix, before "
                           "short_faction_suffix."),
        DecompExtended::Text("Comm", "player_faction", s_PlayerFaction, "player",
                           DecompExtended::SIDE_SERVER,
                           "Faction in the call sign NPCs use for every player: a nickname of "
                           "faction_prop.ini such as li_n_grp, player for the "
                           "short_faction_fallback line (Freelancer), or empty, as in the "
                           "original, for the player's affiliation."),
        DecompExtended::Int("Comm", "player_formation", &s_PlayerFormation, 1,
                          DecompExtended::SIDE_SERVER, "formation designation",
                          "Formation designation in the player's call sign: the number NN of "
                          "the gcs_refer_formationdesig_NN voice lines (1 Alpha, 2 Beta, ... 13 "
                          "Omega, 14 Red to 21 Yellow, 22 Matsu to 29 Yanagi).")
            .Range(1.0, 99.0),
        DecompExtended::Int("Comm", "player_number", &s_PlayerNumber, 1,
                          DecompExtended::SIDE_SERVER, "number",
                          "First number of the player's call sign (Alpha 1-1); -1, as in the "
                          "original, takes it from the player's ID (1 to 20).")
            .Range(-1.0, 20.0),
        DecompExtended::Int("Comm", "player_second_number", &s_PlayerSecondNumber, 1,
                          DecompExtended::SIDE_SERVER, "number",
                          "Number after the dash in the player's call sign (Alpha 1-1).")
            .Range(0.0, 20.0),
    };

    DecompExtended::Registration s_GcsLineKeysRegistration(GCS_LINE_KEYS);
} // namespace

// A text of more than 63 characters is cut.
// Retail: 0x06eec2b0
void FormatTString64(FixedString<0x40>* out, char const* format, ...)
{
    char buffer[0x40];
    va_list args;
    va_start(args, format);
    _vsnprintf_s(buffer, sizeof(buffer), _TRUNCATE, format, args);
    va_end(args);
    *out = buffer;
}

// The cosine makes the lower numbers more likely.
// Retail: 0x06eeb010
int __cdecl PickVoiceLine(char const* name, char const* suffix, VoiceProfileID voiceID,
                          FixedString<0x40>* out)
{
    int result = GCS_NAME_NO_VOICE;
    VoiceProperties const* const voice = FindVoiceProperties(voiceID);
    if (voice != nullptr)
    {
        int const count = voice->GetPermutationCount(pub::GetNicknameID(name));
        if (count > 0)
        {
            float const countFloat = (float)count;
            double const countDouble = (double)count;
            double const spread = cos((double)rand() *
                                      (double)(1.0f / 32768.0f) * (double)HALF_PI_FLOAT);
            double const pick = floor(countDouble -
                                      spread * (double)(countFloat - 1.0f) + 0.5);
            FormatTString64(out, "%s_%02d%s", name, (int)pick, suffix);
            return GCS_NAME_OK;
        }
        result = GCS_NAME_NO_PERMUTATIONS;
    }
    out->Clear();
    return result;
}

// Retail: 0x06eeaf10
FixedString<0x40> __cdecl MakeVoiceLineName(char const* name, char const* suffix,
                                        VoiceProfileID voiceID)
{
    FixedString<0x40> result;
    PickVoiceLine(name, suffix, voiceID, &result);
    return result;
}

// Retail: 0x06eeb110
int __cdecl GetBaseMsgIDPrefix(UniverseBaseID baseID, FixedString<0x40>* out)
{
    CContentBase* const base = FindContentBaseInfo(baseID);
    if (base == nullptr)
        return GCS_NAME_NO_RECORD;
    *out = base->GetMsgIDPrefix().Data;
    return GCS_NAME_OK;
}

// Retail: 0x06eeb190
int __cdecl GetFactionMsgIDPrefix(ReputationGroupID factionID, FixedString<0x40>* out)
{
    CFactionProps const* const props = GetFactionProps(factionID);
    if (props == nullptr)
        return GCS_NAME_NO_RECORD;
    *out = props->GetMsgIDPrefix().Data;
    return GCS_NAME_OK;
}

// Helpers local to this file.
namespace
{
    // How NPCs call the player of the ship: the settings, which a plugin of the server can change.
    DecompServerCallSignArgs GetPlayerCallSign(CContentSpaceObj const* ship)
    {
        CContentPlayerState const* const player = FindContentPlayerStateByShip(ship->SpaceObjID);
        DecompServerCallSignArgs callSign = {sizeof(callSign)};
        callSign.ClientID = player != nullptr ? (unsigned int)player->GetPlayerID() : 0;
        callSign.Formation = s_PlayerFormation;
        callSign.Number = s_PlayerNumber;
        callSign.SecondNumber = s_PlayerSecondNumber;
        strcpy_s(callSign.Faction, s_PlayerFaction);
        if (callSign.ClientID != 0)
            pub::Player::ChangeCallSign(callSign);
        if (callSign.Number < 0)
            callSign.Number = ((int)callSign.ClientID - 1) % PLAYER_CALL_SIGN_NUMBER_COUNT + 1;
        return callSign;
    }
} // namespace

// Retail: 0x06eeb210
FixedString<0x40> __cdecl MakeObjectReferenceName(GcsObjectReference kind, CContentSpaceObj* object,
                                              char const* suffix)
{
    FixedString<0x40> result;
    result.Clear();
    switch (kind)
    {
    case GCS_OBJECT_REFERENCE_BUSINESS:
    {
        // Plural for a ship with wingmen, then "_leg" or "_ill" for a lawful or unlawful
        // faction.
        if (!static_cast<CContentShipBase*>(object)->IsNpcShip())
            return result;
        char const* name = nullptr;
        switch (static_cast<CContentNpcShip*>(object)->GetGuideType())
        {
        case GUIDE_TYPE_TRADE:
            name = HasFormationWingmen(object) ? "gcs_dhail_mbid_traders"
                                               : "gcs_dhail_mbid_trader";
            break;
        case GUIDE_TYPE_PATROL_PATH:
        case GUIDE_TYPE_WANDER:
        case GUIDE_TYPE_PATROL_GUIDE:
            name = HasFormationWingmen(object) ? "gcs_dhail_mbid_patrollers"
                                               : "gcs_dhail_mbid_patrol";
            break;
        default:
            return result;
        }
        result = name;
        CFactionProps const* const props = GetFactionProps(object->ReputationHandle->GetAffiliation());
        if (props == nullptr)
        {
            result.Clear();
            return result;
        }
        result.Append(props->Legality == FACTION_LEGALITY_LAWFUL ? "_leg" : "_ill");
        return result;
    }
    case GCS_OBJECT_REFERENCE_FORMATION_DESIG:
    {
        if (static_cast<CContentShipBase*>(object)->IsNpcShip())
        {
            int value = 0;
            if (!static_cast<CNpcNameReputation*>(object->ReputationHandle.Get())
                     ->GetFormationDesig(&value))
                return result;
            FormatTString64(&result, "gcs_refer_formationdesig_%02d",
                            value - FORMATION_DESIG_STRID_BASE);
            return result;
        }
        FormatTString64(&result, "gcs_refer_formationdesig_%02d", GetPlayerCallSign(object).Formation);
        return result;
    }
    case GCS_OBJECT_REFERENCE_NUMBER:
    {
        if (static_cast<CContentShipBase*>(object)->IsNpcShip())
        {
            int value = 0;
            if (!static_cast<CNpcNameReputation*>(object->ReputationHandle.Get())
                     ->GetFormationDesigNumber(&value))
                return result;
            if (suffix != nullptr)
                FormatTString64(&result, "gcs_misc_number_%d%s", value, suffix);
            else
                FormatTString64(&result, "gcs_misc_number_%d", value);
            return result;
        }
        FormatTString64(&result, "gcs_misc_number_%d", GetPlayerCallSign(object).Number);
        return result;
    }
    case GCS_OBJECT_REFERENCE_ROLLED_NUMBER:
    {
        if (static_cast<CContentShipBase*>(object)->IsNpcShip())
        {
            int value = 0;
            static_cast<CNpcNameReputation*>(object->ReputationHandle.Get())->RollNameValue(&value);
            FormatTString64(&result, "gcs_misc_number_%d-", value);
            return result;
        }
        FormatTString64(&result, "gcs_misc_number_%d-", GetPlayerCallSign(object).SecondNumber);
        return result;
    }
    default:
        return result;
    }
}

// The separator is added even when the base or system has no voice name.
// Retail: 0x06eeb730
FixedString<0x40> __cdecl MakeObjectLocationName(WorldObjectID spaceObjID)
{
    FixedString<0x40> result;
    result.Clear();
    UniverseBaseID baseID = NO_BASE_ID;
    pub::SpaceObj::GetDockingTarget(spaceObjID, baseID);
    if (baseID == NO_BASE_ID)
    {
        unsigned int type = 0;
        pub::SpaceObj::GetType(spaceObjID, type);
        if ((type & (OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE)) == 0)
            return result;
        StarSystemID targetSystem = NO_SYSTEM_ID;
        WorldObjectID targetGate = NO_OBJECT_ID;
        pub::SpaceObj::GetJumpTarget(spaceObjID, targetSystem, targetGate);
        pub::TranslateSystemToMsgIDPrefix(targetSystem, result);
        result.Append(s_JumpTargetSeparator);
        return result;
    }

    CContentBase const* const base = FindContentBaseInfo(baseID);
    if (base != nullptr)
        result = base->GetMsgIDPrefix().Data;
    result.Append(s_BaseNameSeparator);
    return result;
}

// Retail: 0x06eeb870
bool __cdecl HasFormationWingmen(CContentSpaceObj* ship)
{
    std::vector<CContentShipBase*> members;
    CollectFormationMembers(&members, static_cast<CContentShipBase*>(ship)->GetFormationID());
    return members.size() > 1;
}

// Retail: 0x06eeb590
void __cdecl MakeNumberNames(int number, char const* suffix, std::vector<FixedString<0x40>>* out)
{
    if (out->capacity() < 3)
        out->reserve(3);
    FixedString<0x40> name;
    if (number == 0)
    {
        name.Clear();
        FormatTString64(&name, "gcs_misc_number_%d%s", 0, suffix);
        out->push_back(name);
        return;
    }
    // The last digit comes first here and gets the suffix.
    bool first = true;
    while (number > 0)
    {
        int const digit = number % 10;
        number /= 10;
        name.Clear();
        FormatTString64(&name, "gcs_misc_number_%d", digit);
        if (first)
        {
            if (suffix != nullptr)
                name.Append(suffix);
            first = false;
        }
        out->insert(out->begin(), 1, name);
    }
}

// Retail: 0x06eec0c0
FixedString<0x40> __cdecl MakeDockApproachName(TerminalType dockType, char const* suffix)
{
    FixedString<0x40> result;
    result.Clear();
    switch (dockType)
    {
    case TERM_BERTH:
        FormatTString64(&result, "gcs_dockrequest_todock%s", suffix);
        break;
    case TERM_MOOR_SMALL:
    case TERM_MOOR_MEDIUM:
    case TERM_MOOR_LARGE:
        FormatTString64(&result, "gcs_dockrequest_tomoor%s", suffix);
        break;
    case TERM_RING:
        FormatTString64(&result, "gcs_dockrequest_toland%s", suffix);
        break;
    default:
        break;
    }
    return result;
}

// Retail: 0x06eec030
FixedString<0x40> __cdecl MakeFleeReasonName(pub::AI::CContentCallback::FleeReason reason,
                                             VoiceProfileID voiceID)
{
    switch (reason)
    {
    case pub::AI::CContentCallback::FLEE_REASON_TOUGH:
        return MakeVoiceLineName("gcs_combat_fleereason_tough", "-", voiceID);
    case pub::AI::CContentCallback::FLEE_REASON_DAMAGED:
        return MakeVoiceLineName("gcs_combat_fleereason_damaged", "-", voiceID);
    case pub::AI::CContentCallback::FLEE_REASON_NO_WEAPONS:
        return MakeVoiceLineName("gcs_combat_fleereason_noweapons", "-", voiceID);
    default:
        return MakeVoiceLineName("gcs_combat_fleereason_other", "-", voiceID);
    }
}

// Retail: 0x06eeb900
bool __cdecl GivesFormationOrders(CContentSpaceObj const* leader)
{
    constexpr unsigned int ORDERING_LEADER_ID_DIVISOR = 5;
    return (unsigned int)leader->SpaceObjID % ORDERING_LEADER_ID_DIVISOR == 0;
}

CGcsLine::CGcsLine(CSystemInfo* system, WorldObjectID speaker, WorldObjectID listener)
    : Speaker(speaker)
    , Listener(listener)
    , VoiceID(NO_VOICE_ID)
    , CostumeID(0)
    , System(system)
    , PermutationIDs(0)
    , CaptionIDs(0)
{
}

// Retail: 0x06ed61d0
CGcsLine::~CGcsLine()
{
}

// Retail: 0x06ed6780
bool CGcsLine::CanPlay() const
{
    return PermutationIDs != 0 && System != nullptr && System->FindShipOrSolar(Speaker) != nullptr &&
           !TextIDs.empty();
}

// Retail: 0x06ed6a40
void CGcsLine::Play()
{
    VoiceLineID texts[MAX_COMM_TEXTS];
    int const textCount = (int)TextIDs.size();
    for (int index = 0; index < textCount; ++index)
        texts[index] = TextIDs[index];
    if (CostumeID != 0)
    {
        Costume commCostume;
        commCostume.PartIDs[COSTUME_HEAD] = 0;
        commCostume.PartIDs[COSTUME_BODY] = 0;
        commCostume.PartIDs[COSTUME_LEFT_HAND] = 0;
        commCostume.PartIDs[COSTUME_RIGHT_HAND] = 0;
        commCostume.AccessoryCount = 0;
        pub::GF::GetCostumeByID(CostumeID, commCostume);
        SendSpaceComm(Speaker, Listener, texts, textCount, VoiceID, CaptionIDs,
                      &commCostume, PermutationIDs, 0.5f, true);
    }
    else
    {
        SendSpaceComm(Speaker, Listener, texts, textCount, VoiceID, CaptionIDs,
                      nullptr, PermutationIDs, 0.5f, true);
    }

    if (pub::SinglePlayer())
        return;
    GcsDelayedMessage entry;
    entry.Delay = (float)((double)GetDuration() + LINE_DONE_DELAY_SECONDS);
    entry.SystemID = System->GetSystemID();
    entry.Speaker = Speaker;
    entry.Listener = Listener;
    entry.LastTextID = TextIDs.back();
    entry.Elapsed = 0.0f;
    g_GcsConversations.AppendDelayedMessage(entry);
}

// Retail: 0x06ed67c0
bool CGcsLine::IsDone(pub::Controller::CommCompleteMessage const* done) const
{
    return System->GetSystemID() == done->SystemID && Listener == done->ListenerID &&
           Speaker == done->SpeakerID && TextIDs.back() == done->LastTextID;
}

// Retail: 0x06ed69c0
float CGcsLine::GetDuration() const
{
    VoiceProfileID voice = VoiceID;
    if (voice == NO_VOICE_ID)
        pub::SpaceObj::GetVoiceID(Speaker, voice);
    constexpr float UNKNOWN_LINE_DURATION = 5.0f;
    float sum = 0.0f;
    for (VoiceLineID const& textID : TextIDs)
    {
        float const duration = FindVoiceLineDuration(voice, textID);
        if (duration == -1.0f)
            return UNKNOWN_LINE_DURATION;
        sum = (float)((double)duration + (double)sum);
    }
    return sum;
}

bool CGcsLine::HasVoiceRoles(unsigned int roles)
{
    pub::SpaceObj::GetVoiceID(Speaker, VoiceID);
    VoiceProperties const* const voice = FindVoiceProperties(VoiceID);
    if (voice == nullptr || !voice->SupportsRoles(roles))
    {
        System = nullptr;
        return false;
    }
    return true;
}

// The chance to stay silent is 0. The draw stays because the random numbers after it depend on
// it.
void CGcsLine::DrawSpeakChance()
{
    rand();
}

bool CGcsLine::CanSpeak(unsigned int roles)
{
    if (!HasVoiceRoles(roles))
        return false;
    DrawSpeakChance();
    return true;
}

void CGcsLine::PushText(char const* name)
{
    TextIDs.push_back((VoiceLineID)pub::GetNicknameID(name));
}

// Retail: 0x06ed6800
void CGcsLine::PushText(FixedString<0x40> const& name)
{
    PushText(name.Data);
}

void CGcsLine::PushVoiceLine(char const* name, char const* suffix)
{
    PushText(MakeVoiceLineName(name, suffix, VoiceID));
}

void CGcsLine::BuildSingleVoiceLine(unsigned int roles, char const* name)
{
    if (!CanSpeak(roles))
        return;
    BeginText(1);
    PushVoiceLine(name, "-");
}

// Retail: 0x06ed6180
CGcsPlayerListLine::CGcsPlayerListLine(CSystemInfo* system)
    : CGcsCloneableLine(system, NO_OBJECT_ID, NO_OBJECT_ID)
{
}

// Retail: 0x06ed6710
bool CGcsPlayerListLine::CanPlay() const
{
    // The first player with a ship decides.
    for (GameClientID playerID : m_PlayerIDs)
    {
        CContentPlayerState const* const state = FindContentPlayerState(playerID);
        if (state == nullptr || state->GetShipObject() == nullptr)
            continue;
        if (Speaker != NO_OBJECT_ID && pub::SpaceObj::ExistsAndAlive(Speaker) != 0)
            return false;
        return !TextIDs.empty();
    }
    return false;
}

// In multiplayer only the last player of the list reports the end of the line, and only with a
// ship.
// Retail: 0x06ed6200
void CGcsPlayerListLine::Play()
{
    VoiceLineID texts[MAX_COMM_TEXTS];
    int const copyCount = (int)TextIDs.size();
    for (int index = 0; index < copyCount; ++index)
        texts[index] = TextIDs[index];

    Costume commCostume;
    Costume const* commCostumePtr = nullptr;
    if (CostumeID != 0)
    {
        commCostume.PartIDs[COSTUME_HEAD] = 0;
        commCostume.PartIDs[COSTUME_BODY] = 0;
        commCostume.PartIDs[COSTUME_LEFT_HAND] = 0;
        commCostume.PartIDs[COSTUME_RIGHT_HAND] = 0;
        commCostume.AccessoryCount = 0;
        pub::GF::GetCostumeByID(CostumeID, commCostume);
        commCostumePtr = &commCostume;
    }

    // Also null when the last player has no state.
    CContentPlayerState const* lastState = nullptr;
    for (GameClientID playerID : m_PlayerIDs)
    {
        lastState = FindContentPlayerState(playerID);
        if (lastState == nullptr)
            continue;
        if (lastState->GetShipObject() == nullptr)
        {
            lastState = nullptr;
            continue;
        }
        System = lastState->GetSystemRecord();
        SendSpaceComm(Speaker, lastState->GetShipID(), texts, (int)TextIDs.size(), VoiceID,
                      CaptionIDs, commCostumePtr, PermutationIDs, 0.0f, false);
    }

    if (pub::SinglePlayer() || lastState == nullptr)
        return;
    GcsDelayedMessage entry;
    entry.Delay = (float)((double)GetDuration() + LINE_DONE_DELAY_SECONDS);
    entry.Listener = lastState->GetShipID();
    entry.SystemID = System->GetSystemID();
    entry.Speaker = Speaker;
    entry.LastTextID = TextIDs.back();
    entry.Elapsed = 0.0f;
    g_GcsConversations.AppendDelayedMessage(entry);
}

// Retail: 0x06ed6560
bool CGcsPlayerListLine::IsDone(pub::Controller::CommCompleteMessage const* done) const
{
    for (GameClientID playerID : m_PlayerIDs)
    {
        CContentPlayerState const* const state = FindContentPlayerStateByShip(done->ListenerID);
        if (state != nullptr && state->GetPlayerID() == playerID && Speaker == done->SpeakerID &&
            TextIDs.back() == done->LastTextID)
            return true;
    }
    return false;
}

// Retail: 0x06ed65c0
CGcsCloneableLine* CGcsPlayerListLine::Clone()
{
    return new CGcsPlayerListLine(*this);
}

// Helpers local to this file.
namespace
{
    // The voice name of the ship's faction with the short suffix.
    FixedString<0x40> MakeShortFactionName(CContentSpaceObj* ship)
    {
        FixedString<0x40> name;
        name.Clear();
        ReputationGroupID faction = ship->ReputationHandle->GetAffiliation();
        bool const player = !static_cast<CContentShipBase*>(ship)->IsNpcShip();
        if (player)
        {
            // The value "player" stands for the fallback name, any other for a faction. An empty one
            // keeps the affiliation of the player.
            DecompServerCallSignArgs const callSign = GetPlayerCallSign(ship);
            ReputationGroupID group = NO_AFFILIATION;
            if (strcmp(callSign.Faction, "player") == 0)
                faction = (ReputationGroupID)0;
            else if (callSign.Faction[0] != '\0' &&
                     pub::Reputation::GetReputationGroup(group, callSign.Faction) == 0)
                faction = group;
        }
        if (GetFactionMsgIDPrefix(faction, &name) != 0)
            name = s_ShortFactionFallback;
        name.Append(s_ShortFactionSuffix);
        return name;
    }

    FixedString<0x40> MakeSystemPrefixName(StarSystemID systemID)
    {
        FixedString<0x40> name;
        name.Clear();
        pub::TranslateSystemToMsgIDPrefix(systemID, name);
        name.Append("-");
        return name;
    }

    // Empty for an unknown good.
    FixedString<0x40> MakeGoodName(TradeGoodID goodID)
    {
        FixedString<0x40> name;
        name.Clear();
        pub::TranslateGoodToMsgIDPrefix(goodID, name);
        return name;
    }

    // A speaker that is no ship is a station.
    VoiceRole GetCombatVoiceRole(WorldObjectID speaker)
    {
        unsigned int type = 0;
        pub::SpaceObj::GetType(speaker, type);
        return (type & OBJ_SHIP_MASK) != 0 ? VOICE_ROLE_COMBAT_LEV_1 : VOICE_ROLE_COMBAT_DOCK;
    }

    WorldObjectID GetRouteOrigin(CContentGuide* guide)
    {
        WorldObjectID originID = NO_OBJECT_ID;
        WorldObjectID destinationID = NO_OBJECT_ID;
        guide->GetTargets(&originID, &destinationID, nullptr, nullptr);
        return originID;
    }

    WorldObjectID GetRouteDestination(CContentGuide* guide)
    {
        WorldObjectID originID = NO_OBJECT_ID;
        WorldObjectID destinationID = NO_OBJECT_ID;
        guide->GetTargets(&originID, &destinationID, nullptr, nullptr);
        return destinationID;
    }
} // namespace

void CGcsLine::PushShipName(CContentSpaceObj* ship)
{
    PushText(MakeShortFactionName(ship));
    PushCallSign(ship);
}

void CGcsLine::PushShortShipName(CContentSpaceObj* ship, char const* suffix)
{
    PushText(MakeShortFactionName(ship));
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_FORMATION_DESIG, ship, nullptr));
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_NUMBER, ship, suffix));
}

void CGcsLine::PushCallSign(CContentSpaceObj* ship)
{
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_FORMATION_DESIG, ship, nullptr));
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_NUMBER, ship, nullptr));
    PushText("gcs_misc_dash");
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_ROLLED_NUMBER, ship, nullptr));
}

void CGcsLine::PushShipType(CContentShipBase* ship)
{
    FixedString<0x40> shipPrefix;
    shipPrefix.Clear();
    pub::TranslateShipToMsgIDPrefix(ship->GetShipArchID(), shipPrefix);
    PushText(shipPrefix);
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_BUSINESS, ship, nullptr));
}

void CGcsLine::PushFormationVoiceLine(CContentSpaceObj* ship, char const* name,
                                      char const* suffix)
{
    FixedString<0x40> formationName;
    formationName.Clear();
    FormatTString64(&formationName, "%s%s", name, HasFormationWingmen(ship) ? "_p" : "_s");
    PushVoiceLine(formationName.Data, suffix);
}

void CGcsLine::PushNumber(int number, char const* suffix)
{
    FixedString<0x40> name;
    name.Clear();
    FormatTString64(&name, "gcs_misc_number_%d%s", number, suffix);
    PushText(name);
}

CContentGuide* GetShipGuide(CContentSpaceObj* ship)
{
    return static_cast<CContentNpcShip*>(ship)->GetGuide();
}

// Retail: 0x06ed9330
CGcsLineLaunchClearance::CGcsLineLaunchClearance(CSystemInfo* system, WorldObjectID speaker,
                                                 WorldObjectID listener,
                                                 TerminalType terminalType)
    : CGcsLine(system, speaker, listener)
{
    if (!CanSpeak(VOICE_ROLE_DOCKREQUEST_DOCK))
        return;
    CContentSpaceObj* const ship = System->FindShip(Listener);
    BeginText(9);

    PushShipName(ship);
    PushText("gcs_misc_thisis+");

    PushText(MakeObjectLocationName(Speaker));

    char const* clearance = "";
    switch (terminalType)
    {
    case TERM_BERTH:
        clearance = "gcs_docklaunch_clear_berth";
        break;
    case TERM_MOOR_SMALL:
    case TERM_MOOR_MEDIUM:
    case TERM_MOOR_LARGE:
        clearance = "gcs_docklaunch_clear_moor";
        break;
    case TERM_RING:
        clearance = "gcs_docklaunch_clear_ring";
        break;
    default:
        break;
    }
    PushVoiceLine(clearance, "-");

    PushVoiceLine("gcs_misc_wellwish", "-");
}

// Retail: 0x06edf7a0
CGcsLineAck::CGcsLineAck(CSystemInfo* system, WorldObjectID speaker,
                         WorldObjectID listener)
    : CGcsLine(system, speaker, listener)
{
    BuildSingleVoiceLine(VOICE_ROLE_MISC_CHATTER, "gcs_misc_ack");
}

// Retail: 0x06ed6dd0
CGcsLineDockRequest::CGcsLineDockRequest(CSystemInfo* system, WorldObjectID speaker,
                                         WorldObjectID listener, TerminalType dockType)
    : CGcsLine(system, speaker, listener)
{
    if (!CanSpeak(VOICE_ROLE_DOCKREQUEST_DOCKER))
        return;
    CContentSpaceObj* const ship = System->FindShip(Speaker);
    BeginText(10);

    PushText("gcs_misc_thisis+");
    PushShipName(ship);
    PushText("gcs_misc_to");
    PushText(MakeObjectLocationName(Listener));
    PushVoiceLine("gcs_dockrequest_request", "+");
    PushText(MakeDockApproachName(dockType, "-"));
}

// Retail: 0x06ed72e0
CGcsLineDockHostile::CGcsLineDockHostile(CSystemInfo* system, WorldObjectID speaker,
                                         WorldObjectID listener)
    : CGcsLine(system, speaker, listener)
{
    BuildSingleVoiceLine(VOICE_ROLE_DOCKREQUEST_DOCK, "gcs_dockrequest_responsehostile");
}

// Numbers up to 21 are spoken as one name, higher ones digit by digit.
// Retail: 0x06ed74d0
CGcsLineDockGranted::CGcsLineDockGranted(CSystemInfo* system, WorldObjectID speaker,
                                         WorldObjectID listener, TerminalType dockType,
                                         int dockIndex)
    : CGcsLine(system, speaker, listener)
{
    constexpr int MAX_ONE_NAME_TERMINAL_INDEX = 20;
    if (!HasVoiceRoles(VOICE_ROLE_DOCKREQUEST_DOCK))
        return;
    if (dockType == TERM_RING)
    {
        BeginText(6);
        PushVoiceLine("gcs_misc_ack", "-");
        PushText("gcs_dockrequest_yourrequest+");
        PushText("gcs_dockrequest_toland");
        PushVoiceLine("gcs_dockrequest_granted", "-");
        PushVoiceLine("gcs_dockrequest_proceed", "+");
        PushText("gcs_dockrequest_toland-");
        return;
    }
    if (dockIndex <= MAX_ONE_NAME_TERMINAL_INDEX)
    {
        BeginText(7);
        PushVoiceLine("gcs_misc_ack", "-");
        PushText("gcs_dockrequest_yourrequest+");
        PushText(MakeDockApproachName(dockType, ""));
        PushVoiceLine("gcs_dockrequest_granted", "-");
        PushVoiceLine("gcs_dockrequest_proceed", "+");
        PushText(MakeDockApproachName(dockType, "_number"));
        PushNumber(dockIndex + 1, "-");
        return;
    }
    BeginText(8);
    PushVoiceLine("gcs_misc_ack", "-");
    PushText("gcs_dockrequest_yourrequest+");
    PushText(MakeDockApproachName(dockType, ""));
    PushVoiceLine("gcs_dockrequest_granted", "-");
    PushVoiceLine("gcs_dockrequest_proceed", "+");
    PushText(MakeDockApproachName(dockType, "_number"));
    // The number has at least two digits here.
    std::vector<FixedString<0x40>> digits;
    MakeNumberNames(dockIndex + 1, "-", &digits);
    PushText(digits[0]);
    PushText(digits[1]);
}

// Retail: 0x06ed7dc0
CGcsLineDockStandby::CGcsLineDockStandby(CSystemInfo* system, WorldObjectID speaker,
                                         WorldObjectID listener)
    : CGcsLine(system, speaker, listener)
{
    if (!CanSpeak(VOICE_ROLE_DOCKREQUEST_DOCK))
        return;
    BeginText(4);
    PushVoiceLine("gcs_misc_ack", "-");
    PushVoiceLine("gcs_dockrequest_standby", "-");
    PushVoiceLine("gcs_dockrequest_delayedreason", "-");
    PushVoiceLine("gcs_dockrequest_willbecleared", "-");
}

// Retail: 0x06ed80d0
CGcsLineDockDenied::CGcsLineDockDenied(CSystemInfo* system, WorldObjectID speaker,
                                       WorldObjectID listener, TerminalType dockType)
    : CGcsLine(system, speaker, listener)
{
    if (!CanSpeak(VOICE_ROLE_DOCKREQUEST_DOCK))
        return;
    BeginText(5);
    PushVoiceLine("gcs_misc_ack", "-");
    PushText("gcs_dockrequest_yourrequest+");
    PushText(MakeDockApproachName(dockType, ""));
    PushVoiceLine("gcs_dockrequest_denied", "-");
    PushVoiceLine("gcs_dockrequest_nofit", "-");
}

// Retail: 0x06ed8450
CGcsLineDockNowCleared::CGcsLineDockNowCleared(CSystemInfo* system, WorldObjectID speaker,
                                               WorldObjectID listener, TerminalType dockType)
    : CGcsLine(system, speaker, listener)
{
    if (!CanSpeak(VOICE_ROLE_DOCKREQUEST_DOCK))
        return;
    CContentSpaceObj* const ship = System->FindShip(Listener);
    BeginText(7);
    PushShipName(ship);
    PushVoiceLine("gcs_dockrequest_nowcleared", "+");
    PushText(MakeDockApproachName(dockType, "-"));
}

// Retail: 0x06ed8810
CGcsLineJumpGateOpen::CGcsLineJumpGateOpen(CSystemInfo* system, WorldObjectID speaker,
                                           WorldObjectID listener, StarSystemID targetSystem)
    : CGcsLine(system, speaker, listener)
{
    if (!CanSpeak(VOICE_ROLE_DOCKREQUEST_DOCKER))
        return;
    BeginText(3);
    PushVoiceLine("gcs_dockrequest_jumpgateopen", "-");
    PushVoiceLine("gcs_dockrequest_goingto", "+");
    PushText(MakeSystemPrefixName(targetSystem));
}

// Retail: 0x06ed8ac0
CGcsLineJumpGateDelayed::CGcsLineJumpGateDelayed(CSystemInfo* system, WorldObjectID speaker,
                                                 WorldObjectID listener,
                                                 StarSystemID targetSystem)
    : CGcsLine(system, speaker, listener)
{
    if (!CanSpeak(VOICE_ROLE_DOCKREQUEST_DOCKER))
        return;
    BeginText(2);
    PushVoiceLine("gcs_dockrequest_jumpgatedelayed", "-");
    PushText(MakeSystemPrefixName(targetSystem));
}

// Retail: 0x06ed8d20
CGcsLineJumpGateOpenAfterDelay::CGcsLineJumpGateOpenAfterDelay(CSystemInfo* system,
                                                               WorldObjectID speaker,
                                                               WorldObjectID listener)
    : CGcsLine(system, speaker, listener)
{
    BuildSingleVoiceLine(VOICE_ROLE_DOCKREQUEST_DOCKER, "gcs_dockrequest_jumpgateopenafterdelay");
}

// Retail: 0x06ed8f10
CGcsLineTradeLaneStart::CGcsLineTradeLaneStart(CSystemInfo* system, WorldObjectID speaker,
                                               WorldObjectID listener)
    : CGcsLine(system, speaker, listener)
{
    BuildSingleVoiceLine(VOICE_ROLE_DOCKREQUEST_DOCKER, "gcs_dockrequest_tradelanestart");
}

// Retail: 0x06ed9100
CGcsLineThisOurStop::CGcsLineThisOurStop(CSystemInfo* system, WorldObjectID speaker,
                                         WorldObjectID listener)
    : CGcsLine(system, speaker, listener)
{
    if (!CanSpeak(VOICE_ROLE_DOCKREQUEST_DOCKER))
        return;
    BeginText(2);
    PushVoiceLine("gcs_dockrequest_thisourstop", "-");
    PushVoiceLine("gcs_dockrequest_thankshelp", "-");
}

// Retail: 0x06ed97e0
CGcsLineDockHail::CGcsLineDockHail(CSystemInfo* system, WorldObjectID speaker,
                                   WorldObjectID listener, float attitude)
    : CGcsLine(system, speaker, listener)
{
    if (!HasVoiceRoles(VOICE_ROLE_HAIL_DOCK))
        return;
    CContentShipBase* const ship = static_cast<CContentShipBase*>(System->FindShip(Listener));

    if (attitude <= REP_HOSTILE_THRESHOLD)
    {
        BeginText(4);
        PushText("gcs_dockhail_dock_incoming+");
        PushShipType(ship);
        PushVoiceLine("gcs_dhail_nopermission", "-");
        return;
    }

    int const pick = RandomIndex(2);
    if (pick == 1)
    {
        BeginText(7);
        PushText("gcs_dockhail_dock_incoming+");
        PushShipType(ship);
        PushText("gcs_misc_thisis+");
        PushText(MakeObjectLocationName(Speaker));
        PushVoiceLine("gcs_dockhail_dock_hailmethod", "-");
        PushVoiceLine("gcs_dockhail_dock_idreq", "-");
        return;
    }
    if (pick != 0)
        return;
    BeginText(6);
    PushText("gcs_misc_thisis+");
    PushText(MakeObjectLocationName(Speaker));
    PushText("gcs_misc_to");
    PushShipType(ship);
    PushVoiceLine("gcs_dockhail_dock_idreq", "-");
}

// Retail: 0x06ed9f70
CGcsLineDockHailReceived::CGcsLineDockHailReceived(CSystemInfo* system, WorldObjectID speaker,
                                                   WorldObjectID listener)
    : CGcsLine(system, speaker, listener)
{
    if (!HasVoiceRoles(VOICE_ROLE_HAIL_DOCK))
        return;
    CContentSpaceObj* const ship = System->FindShip(Listener);
    BeginText(5);
    PushVoiceLine("gcs_dockhail_dock_transreceived", "+");
    PushShortShipName(ship, "-");
    PushVoiceLine("gcs_dockhail_dock_whereheaded", "+");
}

// Retail: 0x06eda290
CGcsLineHaileeDataSubmit::CGcsLineHaileeDataSubmit(CSystemInfo* system, WorldObjectID speaker,
                                                   WorldObjectID listener)
    : CGcsLine(system, speaker, listener)
{
    if (!CanSpeak(VOICE_ROLE_HAIL_HAILEE))
        return;
    CContentSpaceObj* const ship = System->FindShip(Speaker);
    BeginText(5);
    PushText("gcs_misc_thisis+");
    PushShortShipName(ship, "-");
    PushVoiceLine("gcs_dockhail_hailee_datasubmit", "-");
}

// Retail: 0x06eda5a0
CGcsLineHaileeAngry::CGcsLineHaileeAngry(CSystemInfo* system, WorldObjectID speaker,
                                         WorldObjectID listener)
    : CGcsLine(system, speaker, listener)
{
    BuildSingleVoiceLine(VOICE_ROLE_HAIL_HAILEE, "gcs_dhail_angry_response");
}

// Retail: 0x06eda790
CGcsLineGoingTo::CGcsLineGoingTo(CSystemInfo* system, WorldObjectID speaker,
                                 WorldObjectID listener)
    : CGcsLine(system, speaker, listener)
{
    if (!CanSpeak(VOICE_ROLE_HAIL_HAILEE))
        return;
    CContentSpaceObj* const ship = System->FindShip(Speaker);
    BeginText(2);
    PushFormationVoiceLine(ship, "gcs_misc_goingto", "+");
    PushText(MakeObjectLocationName(GetRouteDestination(GetShipGuide(ship))));
}

// Retail: 0x06edab00
CGcsLinePatrolIDHome::CGcsLinePatrolIDHome(CSystemInfo* system, WorldObjectID speaker,
                                           WorldObjectID listener)
    : CGcsLine(system, speaker, listener)
{
    if (!CanSpeak(VOICE_ROLE_HAIL_HAILEE))
        return;
    CContentSpaceObj* const ship = System->FindShip(Speaker);
    BeginText(2);
    PushFormationVoiceLine(ship, "gcs_patrol_idhome", "+");
    PushText(MakeObjectLocationName(GetRouteOrigin(GetShipGuide(ship))));
}

// Retail: 0x06edae70
CGcsLinePatrolStatus::CGcsLinePatrolStatus(CSystemInfo* system, WorldObjectID speaker,
                                           WorldObjectID listener)
    : CGcsLine(system, speaker, listener)
{
    if (!HasVoiceRoles(VOICE_ROLE_HAIL_HAILEE))
        return;
    CContentSpaceObj* const ship = System->FindShip(Speaker);
    int const pointsToGo = static_cast<CPatrolGuide*>(GetShipGuide(ship))->GetPathPointsToGo();
    if (pointsToGo == 0)
    {
        BeginText(1);
        PushFormationVoiceLine(ship, "gcs_patrol_finished", "-");
        return;
    }
    BeginText(3);
    char const* have = nullptr;
    if (HasFormationWingmen(ship))
        have = pointsToGo == 1 ? "gcs_patrol_wehaveonly+" : "gcs_patrol_wehave+";
    else
        have = pointsToGo == 1 ? "gcs_patrol_ihaveonly+" : "gcs_patrol_ihave+";
    PushText(have);
    PushNumber(pointsToGo, "");
    PushText(pointsToGo == 1 ? "gcs_patrol_morewptogo-" : "gcs_patrol_morewpstogo-");
}

// A trader without a good to bring or to buy has no such line; the conversation then names only
// its destination.
// Retail: 0x06edb260
CGcsLineTradeStatus::CGcsLineTradeStatus(CSystemInfo* system, WorldObjectID speaker,
                                         WorldObjectID listener)
    : CGcsLine(system, speaker, listener)
{
    if (!CanSpeak(VOICE_ROLE_HAIL_HAILEE))
        return;
    CContentSpaceObj* const ship = System->FindShip(Speaker);
    BeginText(4);

    CTradeGuide* const guide = static_cast<CTradeGuide*>(GetShipGuide(ship));
    TradeGoodID const tradeGood = guide->GetTradeGood();
    char const* preposition = nullptr;
    if (tradeGood != NO_GOOD_ID)
    {
        PushFormationVoiceLine(ship, "gcs_trade_carrying", "+");
        PushText(MakeGoodName(tradeGood));
        preposition = "gcs_misc_to";
    }
    else
    {
        TradeGoodID const returnGood = guide->GetReturnGood();
        if (returnGood == NO_GOOD_ID)
        {
            System = nullptr;
            return;
        }
        PushFormationVoiceLine(ship, "gcs_trade_wanttoget", "+");
        PushText(MakeGoodName(returnGood));
        preposition = "gcs_misc_from";
    }
    PushText(preposition);

    PushText(MakeObjectLocationName(GetRouteDestination(guide)));
}

// Retail: 0x06edb720
CGcsLineTradeIDHome::CGcsLineTradeIDHome(CSystemInfo* system, WorldObjectID speaker,
                                         WorldObjectID listener)
    : CGcsLine(system, speaker, listener)
{
    if (!CanSpeak(VOICE_ROLE_HAIL_HAILEE))
        return;
    CContentSpaceObj* const ship = System->FindShip(Speaker);
    BeginText(2);
    PushFormationVoiceLine(ship, "gcs_trade_idhome", "+");
    PushText(MakeObjectLocationName(GetRouteOrigin(GetShipGuide(ship))));
}

// Retail: 0x06ee11c0
CGcsLinePlayerHailBlowOff::CGcsLinePlayerHailBlowOff(CSystemInfo* system,
                                                     WorldObjectID speaker,
                                                     WorldObjectID listener)
    : CGcsLine(system, speaker, listener)
{
    BuildSingleVoiceLine(VOICE_ROLE_HAIL_HAILEE, "gcs_phail_blowoff");
}

// Retail: 0x06ee13b0
CGcsLinePlayerHailCombatBlowOff::CGcsLinePlayerHailCombatBlowOff(CSystemInfo* system,
                                                                 WorldObjectID speaker,
                                                                 WorldObjectID listener)
    : CGcsLine(system, speaker, listener)
{
    BuildSingleVoiceLine(VOICE_ROLE_HAIL_HAILEE, "gcs_phail_combatblowoff");
}

// Retail: 0x06ee15a0
CGcsLinePlayerHailIdentify::CGcsLinePlayerHailIdentify(CSystemInfo* system,
                                                       WorldObjectID speaker,
                                                       WorldObjectID listener)
    : CGcsLine(system, speaker, listener)
{
    if (!CanSpeak(VOICE_ROLE_HAIL_HAILEE))
        return;
    CContentSpaceObj* const ship = System->FindShip(Speaker);
    BeginText(4);
    PushText("gcs_misc_thisis+");
    PushShortShipName(ship, "-");
}

// Retail: 0x06edba90
CGcsLineCombatDeathSympathy::CGcsLineCombatDeathSympathy(CSystemInfo* system,
                                                         WorldObjectID speaker)
    : CGcsLine(system, speaker, NO_OBJECT_ID)
{
    BuildSingleVoiceLine(VOICE_ROLE_COMBAT_LEV_1, "gcs_combat_deathsympathy");
}

// Retail: 0x06edbc80
CGcsLineCombatTakingLead::CGcsLineCombatTakingLead(CSystemInfo* system, WorldObjectID speaker)
    : CGcsLine(system, speaker, NO_OBJECT_ID)
{
    if (!CanSpeak(VOICE_ROLE_COMBAT_LEV_2))
        return;
    CContentSpaceObj* const ship = System->FindShip(Speaker);
    BeginText(6);
    PushText("gcs_misc_thisis+");
    PushCallSign(ship);
    PushVoiceLine("gcs_combat_takinglead", "-");
}

// Retail: 0x06edbf60
CGcsLineCombatScream::CGcsLineCombatScream(CSystemInfo* system, WorldObjectID speaker,
                                           WorldObjectID listener)
    : CGcsLine(system, speaker, listener)
{
    BuildSingleVoiceLine(GetCombatVoiceRole(Speaker), "gcs_combat_scream");
}

// Retail: 0x06edc180
CGcsLineCombatBrag::CGcsLineCombatBrag(CSystemInfo* system, WorldObjectID speaker,
                                       WorldObjectID listener)
    : CGcsLine(system, speaker, listener)
{
    BuildSingleVoiceLine(VOICE_ROLE_COMBAT_LEV_1, "gcs_combat_brag");
}

// Retail: 0x06edc370
CGcsLineCombatTakingDamage::CGcsLineCombatTakingDamage(CSystemInfo* system,
                                                       WorldObjectID speaker,
                                                       WorldObjectID listener, float health)
    : CGcsLine(system, speaker, listener)
{
    // Relative health below which the speaker reports heavy damage.
    constexpr double WORST_DAMAGE_TAKEN_HEALTH = 0.49;
    BuildSingleVoiceLine(GetCombatVoiceRole(Speaker),
                         (double)health < WORST_DAMAGE_TAKEN_HEALTH
                             ? "gcs_combat_taking_damage_worst"
                             : "gcs_combat_taking_damage");
}

// Retail: 0x06edc5d0
CGcsLineCombatInflictingDamage::CGcsLineCombatInflictingDamage(CSystemInfo* system,
                                                               WorldObjectID speaker,
                                                               WorldObjectID listener,
                                                               float health)
    : CGcsLine(system, speaker, listener)
{
    // Relative health of the victim below which the speaker reports heavy damage.
    constexpr double WORST_DAMAGE_INFLICTED_HEALTH = 0.33;
    BuildSingleVoiceLine(VOICE_ROLE_COMBAT_LEV_1,
                         (double)health < WORST_DAMAGE_INFLICTED_HEALTH
                             ? "gcs_combat_inflicting_damage_worst"
                             : "gcs_combat_inflicting_damage");
}

// Retail: 0x06edc800
CGcsLineCombatInSights::CGcsLineCombatInSights(CSystemInfo* system, WorldObjectID speaker,
                                               WorldObjectID listener)
    : CGcsLine(system, speaker, listener)
{
    BuildSingleVoiceLine(VOICE_ROLE_COMBAT_LEV_1, "gcs_combat_insights");
}

// Retail: 0x06edc9f0
CGcsLineCombatHasInSights::CGcsLineCombatHasInSights(CSystemInfo* system,
                                                     WorldObjectID speaker,
                                                     WorldObjectID listener)
    : CGcsLine(system, speaker, listener)
{
    BuildSingleVoiceLine(VOICE_ROLE_COMBAT_LEV_1, "gcs_combat_hasinsights");
}

// Retail: 0x06edcbe0
CGcsLineCombatRejoiningForm::CGcsLineCombatRejoiningForm(CSystemInfo* system,
                                                         WorldObjectID speaker,
                                                         WorldObjectID listener)
    : CGcsLine(system, speaker, listener)
{
    BuildSingleVoiceLine(VOICE_ROLE_COMBAT_LEV_1, "gcs_combat_rejoiningform");
}

// Retail: 0x06edcdd0
CGcsLineCombatOrderDisengage::CGcsLineCombatOrderDisengage(CSystemInfo* system,
                                                           WorldObjectID speaker,
                                                           WorldObjectID listener)
    : CGcsLine(system, speaker, listener)
{
    if (!CanSpeak(VOICE_ROLE_COMBAT_LEV_1))
        return;
    BeginText(2);
    PushVoiceLine("gcs_combat_order_disengage", "-");
    PushVoiceLine("gcs_combat_announce_allclear", "-");
}

// Retail: 0x06edd000
CGcsLineCombatAllClear::CGcsLineCombatAllClear(CSystemInfo* system, WorldObjectID speaker,
                                               WorldObjectID listener)
    : CGcsLine(system, speaker, listener)
{
    BuildSingleVoiceLine(VOICE_ROLE_COMBAT_LEV_1, "gcs_combat_announce_allclear");
}

// Names the place the route starts at, although the text says "to".
// Retail: 0x06edd1f0
CGcsLineCombatResumeTrade::CGcsLineCombatResumeTrade(CSystemInfo* system,
                                                     WorldObjectID speaker,
                                                     WorldObjectID listener)
    : CGcsLine(system, speaker, listener)
{
    if (!CanSpeak(VOICE_ROLE_COMBAT_LEV_3))
        return;
    CContentSpaceObj* const ship = System->FindShip(Speaker);
    BeginText(3);
    PushVoiceLine("gcs_combat_resume_trade", "+");
    PushText("gcs_misc_to");
    PushText(MakeObjectLocationName(GetRouteOrigin(GetShipGuide(ship))));
}

// Retail: 0x06edd500
CGcsLineCombatResumePatrol::CGcsLineCombatResumePatrol(CSystemInfo* system,
                                                       WorldObjectID speaker,
                                                       WorldObjectID listener)
    : CGcsLine(system, speaker, listener)
{
    BuildSingleVoiceLine(VOICE_ROLE_COMBAT_LEV_2, "gcs_combat_resume_patrol");
}

// The line cannot play when a part of the target's call sign is missing.
// Retail: 0x06edd6f0
CGcsLineCombatEngaging::CGcsLineCombatEngaging(CSystemInfo* system, WorldObjectID speaker,
                                               WorldObjectID targetID)
    : CGcsLine(system, speaker, NO_OBJECT_ID)
{
    if (!HasVoiceRoles(VOICE_ROLE_COMBAT_LEV_2))
        return;
    CContentSpaceObj* const target = System->FindShip(targetID);
    if (target == nullptr)
    {
        System = nullptr;
        return;
    }
    DrawSpeakChance();
    BeginText(4);
    PushVoiceLine("gcs_combat_engaging", "+");
    PushText(MakeShortFactionName(target));
    if (TextIDs.back() == NO_LINE_ID)
    {
        System = nullptr;
        return;
    }
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_FORMATION_DESIG, target, nullptr));
    if (TextIDs.back() == NO_LINE_ID)
    {
        System = nullptr;
        return;
    }
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_NUMBER, target, "-"));
    if (TextIDs.back() == NO_LINE_ID)
        System = nullptr;
}

// Retail: 0x06edda20
CGcsLineCombatNoEngaging::CGcsLineCombatNoEngaging(CSystemInfo* system,
                                                   WorldObjectID speaker,
                                                   WorldObjectID listener,
                                                   pub::AI::CContentCallback::CSNType reason)
    : CGcsLine(system, speaker, listener)
{
    if (!CanSpeak(VOICE_ROLE_COMBAT_LEV_2))
        return;
    BeginText(2);
    PushVoiceLine("gcs_combat_noengaging", "+");
    PushText(reason == pub::AI::CContentCallback::CSN_NO_ENGAGE
                 ? "gcs_combat_noengagereason_tootough_01-"
                 : "gcs_combat_noengagereason_toofar_01-");
}

// Retail: 0x06eddc10
CGcsLineCombatAskEngage::CGcsLineCombatAskEngage(CSystemInfo* system, WorldObjectID speaker,
                                                 WorldObjectID listener)
    : CGcsLine(system, speaker, listener)
{
    BuildSingleVoiceLine(VOICE_ROLE_COMBAT_LEV_2, "gcs_combat_askengage");
}

// Retail: 0x06edde00
CGcsLineCombatOrderEngage::CGcsLineCombatOrderEngage(CSystemInfo* system,
                                                     WorldObjectID speaker,
                                                     WorldObjectID listener)
    : CGcsLine(system, speaker, listener)
{
    BuildSingleVoiceLine(VOICE_ROLE_COMBAT_LEV_1, "gcs_combat_order_engage");
}

// Retail: 0x06eddff0
CGcsLineCombatOrderNoEngage::CGcsLineCombatOrderNoEngage(CSystemInfo* system,
                                                         WorldObjectID speaker,
                                                         WorldObjectID listener,
                                                         pub::AI::CContentCallback::CSNType reason)
    : CGcsLine(system, speaker, listener)
{
    if (!CanSpeak(VOICE_ROLE_COMBAT_LEV_2))
        return;
    BeginText(2);
    PushVoiceLine("gcs_combat_order_noengage", "-");
    PushText(reason == pub::AI::CContentCallback::CSN_NO_ENGAGE
                 ? "gcs_combat_noengagereason_tootough_01-"
                 : "gcs_combat_noengagereason_toofar_01-");
}

// Retail: 0x06ede1e0
CGcsLineCombatEnemySighted::CGcsLineCombatEnemySighted(CSystemInfo* system,
                                                       WorldObjectID speaker,
                                                       WorldObjectID listener)
    : CGcsLine(system, speaker, listener)
{
    BuildSingleVoiceLine(VOICE_ROLE_COMBAT_LEV_1, "gcs_combat_announce_enemysighted");
}

// Retail: 0x06ede3d0
CGcsLineCombatAskForHelp::CGcsLineCombatAskForHelp(CSystemInfo* system,
                                                   WorldObjectID speaker,
                                                   WorldObjectID listener)
    : CGcsLine(system, speaker, listener)
{
    if (!CanSpeak(VOICE_ROLE_COMBAT_LEV_2))
        return;
    CContentSpaceObj* const ship = System->FindShip(Listener);
    BeginText(4);
    PushShortShipName(ship, "-");
    PushVoiceLine("gcs_combat_askforhelp", "-");
}

// Retail: 0x06ede6c0
CGcsLineCombatComingIn::CGcsLineCombatComingIn(CSystemInfo* system, WorldObjectID speaker,
                                               WorldObjectID listener)
    : CGcsLine(system, speaker, listener)
{
    if (!CanSpeak(VOICE_ROLE_COMBAT_LEV_2))
        return;
    CContentSpaceObj* const ship = System->FindShip(Speaker);
    BeginText(2);
    PushVoiceLine("gcs_misc_ack", "-");
    PushFormationVoiceLine(ship, "gcs_combat_comingin", "-");
}

// Retail: 0x06ede9b0
CGcsLineCombatOfferHelp::CGcsLineCombatOfferHelp(CSystemInfo* system, WorldObjectID speaker,
                                                 WorldObjectID listener)
    : CGcsLine(system, speaker, listener)
{
    if (!CanSpeak(VOICE_ROLE_COMBAT_LEV_2))
        return;
    CContentSpaceObj* const speakerShip = System->FindShip(Speaker);
    CContentSpaceObj* const listenerShip = System->FindShip(Listener);
    BeginText(9);
    PushText("gcs_misc_thisis+");
    PushShortShipName(speakerShip, nullptr);
    PushText("gcs_misc_to");
    PushShortShipName(listenerShip, "-");
    PushVoiceLine("gcs_combat_offerhelp", "-");
}

// Retail: 0x06ededd0
CGcsLineCombatRetreatTowards::CGcsLineCombatRetreatTowards(CSystemInfo* system,
                                                           WorldObjectID speaker,
                                                           WorldObjectID listener,
                                                           pub::AI::CContentCallback::FleeReason reason)
    : CGcsLine(system, speaker, listener)
{
    if (!HasVoiceRoles(VOICE_ROLE_COMBAT_LEV_3))
        return;
    CContentSpaceObj* const ship = System->FindShip(Speaker);
    // Without a guide there is no place to retreat to.
    CContentGuide* const guide = GetShipGuide(ship);
    if (guide == nullptr)
    {
        System = nullptr;
        return;
    }
    DrawSpeakChance();
    BeginText(4);
    PushVoiceLine("gcs_misc_attentionallwingmen", "+");
    PushVoiceLine("gcs_combat_order_retreattowards", "+");
    PushText(MakeObjectLocationName(GetRouteOrigin(guide)));
    PushText(MakeFleeReasonName(reason, VoiceID));
}

// Retail: 0x06edf160
CGcsLineCombatAnnounceFlee::CGcsLineCombatAnnounceFlee(CSystemInfo* system,
                                                       WorldObjectID speaker,
                                                       WorldObjectID listener,
                                                       pub::AI::CContentCallback::FleeReason reason)
    : CGcsLine(system, speaker, listener)
{
    if (!CanSpeak(VOICE_ROLE_COMBAT_LEV_2))
        return;
    BeginText(2);
    PushVoiceLine("gcs_combat_announce_flee", "-");
    PushText(MakeFleeReasonName(reason, VoiceID));
}

// Retail: 0x06edf3c0
CGcsLineCombatFriendlyFire::CGcsLineCombatFriendlyFire(CSystemInfo* system,
                                                       WorldObjectID speaker,
                                                       WorldObjectID listener)
    : CGcsLine(system, speaker, listener)
{
    BuildSingleVoiceLine(VOICE_ROLE_COMBAT_LEV_1, "gcs_combat_announce_ff");
}

// Retail: 0x06edf5b0
CGcsLineCombatDrift::CGcsLineCombatDrift(CSystemInfo* system, WorldObjectID speaker,
                                         WorldObjectID listener)
    : CGcsLine(system, speaker, listener)
{
    BuildSingleVoiceLine(VOICE_ROLE_COMBAT_LEV_1, "gcs_combat_announce_combatdrift");
}

// Retail: 0x06ee1830
CGcsLineStationAllClear::CGcsLineStationAllClear(CSystemInfo* system, WorldObjectID speaker,
                                                 WorldObjectID listener)
    : CGcsLine(system, speaker, listener)
{
    if (!CanSpeak(VOICE_ROLE_COMBAT_DOCK))
        return;
    BeginText(4);
    PushVoiceLine("gcs_combat_attentionallunits", "-");
    PushText("gcs_misc_thisis+");
    PushText(MakeObjectLocationName(Speaker));
    PushVoiceLine("gcs_combat_announce_allclear", "-");
}

// Retail: 0x06ee1b50
CGcsLineStationEngage::CGcsLineStationEngage(CSystemInfo* system, WorldObjectID speaker,
                                             WorldObjectID listener)
    : CGcsLine(system, speaker, listener)
{
    if (!HasVoiceRoles(VOICE_ROLE_COMBAT_DOCK))
        return;
    // Without a voice name the line stays empty and cannot play.
    FixedString<0x40> const place = MakeObjectLocationName(Speaker);
    if (place.Length == 0)
        return;
    int const pick = RandomIndex(2);
    if (pick == 1)
    {
        BeginText(4);
        PushVoiceLine("gcs_combat_attentionallunits", "-");
        PushText("gcs_misc_thisis+");
        PushText(place);
        PushVoiceLine("gcs_combat_announce_engage", "-");
        return;
    }
    if (pick != 0)
        return;
    BeginText(1);
    PushVoiceLine("gcs_combat_manturrets", "-");
}

// Retail: 0x06ee5c20
CGcsLineScanAnnounce::CGcsLineScanAnnounce(CSystemInfo* system, WorldObjectID speaker,
                                           WorldObjectID listener)
    : CGcsLine(system, speaker, listener)
{
    if (!CanSpeak(VOICE_ROLE_SCAN))
        return;
    CContentSpaceObj* const speakerShip = System->FindShip(Speaker);
    CContentSpaceObj* const listenerShip = System->FindShip(Listener);
    BeginText(11);
    PushText("gcs_misc_thisis+");
    PushShortShipName(speakerShip, nullptr);
    PushText("gcs_misc_to");
    PushShipName(listenerShip);
    PushVoiceLine("gcs_scan_announce", "-");
}

// Retail: 0x06ee6090
CGcsLineScanNothingFound::CGcsLineScanNothingFound(CSystemInfo* system,
                                                   WorldObjectID speaker,
                                                   WorldObjectID listener)
    : CGcsLine(system, speaker, listener)
{
    BuildSingleVoiceLine(VOICE_ROLE_SCAN, "gcs_scan_nothingfound");
}

// Retail: 0x06ee6280
CGcsLineScanOrderDrop::CGcsLineScanOrderDrop(CSystemInfo* system, WorldObjectID speaker,
                                             WorldObjectID listener)
    : CGcsLine(system, speaker, listener)
{
    BuildSingleVoiceLine(VOICE_ROLE_SCAN, "gcs_scan_orderdrop");
}

// Retail: 0x06ee6470
CGcsLineScanRefuse::CGcsLineScanRefuse(CSystemInfo* system, WorldObjectID speaker,
                                       WorldObjectID listener)
    : CGcsLine(system, speaker, listener)
{
    BuildSingleVoiceLine(VOICE_ROLE_SCAN, "gcs_scan_refuse");
}

// Retail: 0x06ee6660
CGcsLineScanComply::CGcsLineScanComply(CSystemInfo* system, WorldObjectID speaker,
                                       WorldObjectID listener)
    : CGcsLine(system, speaker, listener)
{
    BuildSingleVoiceLine(VOICE_ROLE_SCAN, "gcs_scan_comply");
}

// Retail: 0x06ee6850
CGcsLineScanAngry::CGcsLineScanAngry(CSystemInfo* system, WorldObjectID speaker,
                                     WorldObjectID listener)
    : CGcsLine(system, speaker, listener)
{
    BuildSingleVoiceLine(VOICE_ROLE_SCAN, "gcs_scan_angry");
}

// Retail: 0x06ee6a40
CGcsLineScanHappy::CGcsLineScanHappy(CSystemInfo* system, WorldObjectID speaker,
                                     WorldObjectID listener)
    : CGcsLine(system, speaker, listener)
{
    BuildSingleVoiceLine(VOICE_ROLE_SCAN, "gcs_scan_happy");
}

// Retail: 0x06ee6c30
CGcsLineScanLootDestroyed::CGcsLineScanLootDestroyed(CSystemInfo* system,
                                                     WorldObjectID speaker,
                                                     WorldObjectID listener)
    : CGcsLine(system, speaker, listener)
{
    BuildSingleVoiceLine(VOICE_ROLE_SCAN, "gcs_scan_lootdestroyed");
}

// Retail: 0x06edf950
CGcsLineFidgetTradeRumor::CGcsLineFidgetTradeRumor(CSystemInfo* system, WorldObjectID speaker,
                                                   WorldObjectID listener)
    : CGcsLine(system, speaker, listener)
{
    BuildSingleVoiceLine(VOICE_ROLE_FIDGET, "gcs_fidget_traderumor");
}

// Retail: 0x06edfb40
CGcsLineFidgetTradeIHear::CGcsLineFidgetTradeIHear(CSystemInfo* system, WorldObjectID speaker,
                                                   WorldObjectID listener, TradeGoodID good)
    : CGcsLine(system, speaker, listener)
{
    if (!CanSpeak(VOICE_ROLE_FIDGET))
        return;
    BeginText(3);
    PushVoiceLine("gcs_fidget_trade_ihear", "+");
    PushText(MakeGoodName(good));
    PushVoiceLine("gcs_fidget_talkcargo", "-");
}

// Retail: 0x06edfde0
CGcsLineFidgetTradeSimple::CGcsLineFidgetTradeSimple(CSystemInfo* system,
                                                     WorldObjectID speaker,
                                                     WorldObjectID listener)
    : CGcsLine(system, speaker, listener)
{
    BuildSingleVoiceLine(VOICE_ROLE_FIDGET, "gcs_fidget_trade_simple");
}

// Retail: 0x06edffd0
CGcsLineFidgetStatusQuery::CGcsLineFidgetStatusQuery(CSystemInfo* system,
                                                     WorldObjectID speaker,
                                                     WorldObjectID listener)
    : CGcsLine(system, speaker, listener)
{
    if (!CanSpeak(VOICE_ROLE_FIDGET))
        return;
    CContentSpaceObj* const ship = System->FindShip(Speaker);
    BeginText(8);
    PushVoiceLine("gcs_misc_attentionallwingmen", "+");
    PushText("gcs_misc_thisis+");
    PushShipName(ship);
    PushVoiceLine("gcs_fidget_whatstatus", "-");
}

// Retail: 0x06ee0390
CGcsLineFidgetStatusReport::CGcsLineFidgetStatusReport(CSystemInfo* system,
                                                       WorldObjectID speaker,
                                                       WorldObjectID listener)
    : CGcsLine(system, speaker, listener)
{
    if (!CanSpeak(VOICE_ROLE_FIDGET))
        return;
    CContentSpaceObj* const ship = System->FindShip(Speaker);
    BeginText(6);
    PushText("gcs_misc_thisis+");
    PushCallSign(ship);
    float health = 0.0f;
    pub::SpaceObj::GetRelativeHealth(ship->SpaceObjID, health);
    // Relative health below which the damage is large, and medium. Any other damage is small.
    constexpr double LARGE_DAMAGE_HEALTH = 0.3;
    constexpr double MEDIUM_DAMAGE_HEALTH = 0.75;
    char const* name = "gcs_fidget_saystatus_damagenone";
    if ((double)health < LARGE_DAMAGE_HEALTH)
        name = "gcs_fidget_saystatus_damagelarge";
    else if ((double)health < MEDIUM_DAMAGE_HEALTH)
        name = "gcs_fidget_saystatus_damagemedium";
    else if ((double)health < 1.0)
        name = "gcs_fidget_saystatus_damagesmall";
    PushVoiceLine(name, "-");
}

// Retail: 0x06ee06d0
CGcsLineFidgetPatrolRumor::CGcsLineFidgetPatrolRumor(CSystemInfo* system,
                                                     WorldObjectID speaker,
                                                     WorldObjectID listener)
    : CGcsLine(system, speaker, listener)
{
    BuildSingleVoiceLine(VOICE_ROLE_FIDGET, "gcs_fidget_patrolrumor");
}

// Retail: 0x06ee08c0
CGcsLineFidgetPatrolSimple::CGcsLineFidgetPatrolSimple(CSystemInfo* system,
                                                       WorldObjectID speaker,
                                                       WorldObjectID listener)
    : CGcsLine(system, speaker, listener)
{
    BuildSingleVoiceLine(VOICE_ROLE_FIDGET, "gcs_fidget_patrolsimple");
}

// Retail: 0x06ee0ab0
CGcsLineFidgetWaypointQuery::CGcsLineFidgetWaypointQuery(CSystemInfo* system,
                                                         WorldObjectID speaker,
                                                         WorldObjectID listener)
    : CGcsLine(system, speaker, listener)
{
    if (!CanSpeak(VOICE_ROLE_FIDGET))
        return;
    CContentSpaceObj* const ship = System->FindShip(Speaker);
    BeginText(7);
    PushText("gcs_misc_thisis+");
    PushShipName(ship);
    PushVoiceLine("gcs_fidget_patrol_wpremainquery", "-");
}

// Retail: 0x06ee0e10
CGcsLineFidgetPatrolStatus::CGcsLineFidgetPatrolStatus(CSystemInfo* system,
                                                       WorldObjectID speaker,
                                                       WorldObjectID listener)
    : CGcsLine(system, speaker, listener)
{
    if (!HasVoiceRoles(VOICE_ROLE_FIDGET))
        return;
    CContentSpaceObj* const ship = System->FindShip(Speaker);
    int const pointsToGo = static_cast<CPatrolGuide*>(GetShipGuide(ship))->GetPathPointsToGo();
    if (pointsToGo == 0)
    {
        BeginText(1);
        PushFormationVoiceLine(ship, "gcs_patrol_finished", "-");
        return;
    }
    DrawSpeakChance();
    BeginText(3);
    PushText(pointsToGo == 1 ? "gcs_patrol_wehaveonly+" : "gcs_patrol_wehave+");
    PushNumber(pointsToGo, "");
    PushText(pointsToGo == 1 ? "gcs_patrol_morewptogo-" : "gcs_patrol_morewpstogo-");
}
