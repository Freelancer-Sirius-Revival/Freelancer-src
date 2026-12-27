// The server commands of the console other than movement: saving, cash, cargo, reputation, the
// player's ship, costume and voice, and the commands on the own ship and the target.
//
// Decomp-only: no retail counterpart.

#include "ConsoleServer.h"
#include "ConsoleCommands.h"

#include "Server/Pub.h"
#include "Server/PlayerDB.h"
#include "Server/SpaceObjInfo.h"
#include "Common/Archetype.h"
#include "Common/Costume.h"
#include "Common/EqObjArchetype.h"
#include "Common/EquipDesc.h"
#include "Common/FLIDMaker.h"
#include "Common/GoodList.h"
#include "Common/INIReader.h"
#include "Common/Loadout.h"
#include "Common/Reputation.h"
#include "ReadFile/ReadFile.h"

#include <windows.h>

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <cwctype>
#include <utility>
#include <vector>

namespace ConsoleServer
{
    // Types and helpers local to this file.
    namespace
    {
        // A non-combinable good is added at most this many times per command: too many unique
        // items can corrupt the save game.
        const unsigned int MAX_UNIQUE_CARGO = 10;
        // The info card of the faction groups the reputation search skips (the "fc_?n_grp"
        // groups), except fc_n_grp.
        const unsigned int SKIPPED_GROUP_INFO_CARD = 66205;
        const float FRIENDLY_REPUTATION = 0.6f;
        const float HOSTILE_REPUTATION = -0.6f;

        // The reputation of every group, as rep = stored it for rep undo.
        std::vector<std::pair<ReputationGroupID, float>> s_StoredReputation;

        PlayerData& Slot()
        {
            GameClientID const player = Player();
            return g_Players[player];
        }

        // The player's ship in space, else 0 after an error line.
        WorldObjectID ShipInSpace()
        {
            PlayerData const& slot = Slot();
            if (IsSetID(slot.CurrentBase) || slot.ShipObjectID == NO_OBJECT_ID)
            {
                Print(COLOUR_ERROR, L"Not in space.");
                return NO_OBJECT_ID;
            }
            return slot.ShipObjectID;
        }

        // The target of the player's ship in space, else 0 after an error line.
        WorldObjectID ShipTarget()
        {
            WorldObjectID const ship = ShipInSpace();
            if (ship == NO_OBJECT_ID)
                return NO_OBJECT_ID;
            WorldObjectID target = NO_OBJECT_ID;
            pub::SpaceObj::GetTarget(ship, target);
            if (target == NO_OBJECT_ID)
                Print(COLOUR_ERROR, L"No target.");
            return target;
        }

        // A number written with commas between the thousands.
        void FormatGrouped(int value, wchar_t* out, size_t capacity)
        {
            wchar_t digits[16];
            swprintf(digits, sizeof(digits) / sizeof(digits[0]), L"%u",
                     value < 0 ? (unsigned int)-(long long)value : (unsigned int)value);
            size_t const count = wcslen(digits);
            size_t length = 0;
            if (value < 0 && length + 1 < capacity)
                out[length++] = L'-';
            for (size_t index = 0; index < count && length + 1 < capacity; ++index)
            {
                if (index != 0 && (count - index) % 3 == 0 && length + 2 < capacity)
                    out[length++] = L',';
                out[length++] = digits[index];
            }
            out[length] = L'\0';
        }

        // An amount of credits that fits an int.
        int ClampCredits(double value)
        {
            if (value > 2147483647.0)
                return 2147483647;
            if (value < -2147483647.0)
                return -2147483647;
            return (int)value;
        }

        // ---- Game ----

        void CommandAutosave(wchar_t const* /*args*/)
        {
            pub::Save(Player(), 1);
            Print(COLOUR_TEXT, L"Game saved.");
        }

        void CommandSave(wchar_t const* args)
        {
            // The file name the client part's load takes: one character qsave<C>, longer text
            // the hex id of the text, nothing qsave.
            char file[64];
            wchar_t description[0x200];
            size_t const length = wcslen(args);
            if (length == 0)
            {
                strcpy_s(file, sizeof(file), "qsave");
                wcscpy_s(description, sizeof(description) / sizeof(description[0]), L"Quick Save");
            }
            else if (length == 1)
            {
                // A colon would name an alternate data stream.
                wchar_t const slot = args[0] == L':' ? L'?' : (wchar_t)towupper(args[0]);
                wchar_t const text[2] = {slot, L'\0'};
                char narrow[8];
                Narrow(text, narrow, sizeof(narrow));
                sprintf_s(file, sizeof(file), "qsave%s", narrow);
                swprintf(description, sizeof(description) / sizeof(description[0]),
                         L"Quick Save %s", text);
            }
            else
            {
                sprintf_s(file, sizeof(file), "%08x", NicknameID(args));
                // The leading blank marks a description typed in the console.
                swprintf(description, sizeof(description) / sizeof(description[0]), L" %s", args);
            }
            bool const saved = Server().SaveGame((unsigned int)Player(), file, description) != 0;
            Print(saved ? COLOUR_TEXT : COLOUR_ERROR, saved ? L"Game saved." : L"Game NOT saved.");
        }

        // ---- Base ----

        void CommandSetShip(wchar_t const* args)
        {
            if (!IsSetID(Slot().CurrentBase))
            {
                Print(COLOUR_ERROR, L"Only when docked.");
                return;
            }
            wchar_t loadoutName[128];
            wchar_t shipName[64];
            TakeWord(args, loadoutName, sizeof(loadoutName) / sizeof(loadoutName[0]));
            TakeWord(args, shipName, sizeof(shipName) / sizeof(shipName[0]));
            if (loadoutName[0] == L'\0')
            {
                Print(COLOUR_ERROR, L"setship loadout [ship]");
                return;
            }
            unsigned int const loadoutID = NicknameID(loadoutName);
            if (Loadout::Get(loadoutID) == nullptr)
            {
                Print(COLOUR_ERROR, L"Loadout not found.");
                return;
            }
            GameArchetypeID shipArchID = NO_ARCHETYPE_ID;
            if (shipName[0] != L'\0')
            {
                shipArchID = (GameArchetypeID)NicknameID(shipName);
            }
            else
            {
                shipArchID = (GameArchetypeID)Server().GetLoadoutArchetype(loadoutID);
                if (shipArchID == NO_ARCHETYPE_ID)
                {
                    Print(COLOUR_ERROR, L"Ship associated with loadout not found.");
                    return;
                }
            }
            Archetype::CShipArchetype const* const ship = Archetype::GetShip(shipArchID);
            if (ship == nullptr)
            {
                Print(COLOUR_ERROR, L"Ship not found.");
                return;
            }
            EquipDescVector equipment;
            pub::GetLoadout(equipment, loadoutID);
            wchar_t name[128];
            if (!GetResourceText((unsigned int)ship->IDsName, name, sizeof(name) / sizeof(name[0])))
                wcscpy_s(name, sizeof(name) / sizeof(name[0]), shipName);
            if (pub::Player::SetShipAndLoadout(Player(), shipArchID, equipment) != 0)
            {
                Printf(COLOUR_ERROR, L"Could not set %s and %s.", name, loadoutName);
                return;
            }
            Printf(COLOUR_TEXT, L"%s and %s.", name, loadoutName);
        }

        // ---- Ship ----

        void CommandKillSelf(wchar_t const* /*args*/)
        {
            WorldObjectID const ship = ShipInSpace();
            if (ship != NO_OBJECT_ID)
                pub::SpaceObj::Destroy(ship, DESTROY_FUSE);
        }

        void CommandKillTarget(wchar_t const* /*args*/)
        {
            WorldObjectID const target = ShipTarget();
            if (target == NO_OBJECT_ID)
                return;
            unsigned int type = 0;
            pub::SpaceObj::GetType(target, type);
            if ((type & OBJ_SHIP_MASK) == 0)
            {
                Print(COLOUR_ERROR, L"The target is not a ship.");
                return;
            }
            pub::SpaceObj::Destroy(target, DESTROY_FUSE);
        }

        void CommandDrainSelf(wchar_t const* /*args*/)
        {
            WorldObjectID const ship = ShipInSpace();
            if (ship != NO_OBJECT_ID)
                pub::SpaceObj::DrainShields(ship);
        }

        void CommandDrainTarget(wchar_t const* /*args*/)
        {
            WorldObjectID const target = ShipTarget();
            if (target != NO_OBJECT_ID)
                pub::SpaceObj::DrainShields(target);
        }

        // ---- HUD ----

        void CommandMark(wchar_t const* /*args*/)
        {
            WorldObjectID const target = ShipTarget();
            if (target != NO_OBJECT_ID)
                pub::Player::MarkObj(Player(), target, MARK_OBJ_MARK);
        }

        void CommandUnmark(wchar_t const* /*args*/)
        {
            WorldObjectID const target = ShipTarget();
            if (target != NO_OBJECT_ID)
                pub::Player::MarkObj(Player(), target, MARK_OBJ_UNMARK);
        }

        // ---- Player ----

        void CommandCash(wchar_t const* args)
        {
            int cash = 0;
            if (*args != L'\0')
            {
                double value = 0.0;
                if (!Console::ParseNumber(args, value))
                {
                    Printf(COLOUR_ERROR, L"Not a number: %s", args);
                    return;
                }
                // With a sign the amount changes the cash, without it the amount is the cash.
                bool const relative = *args == L'+' || *args == L'-';
                if (!relative)
                {
                    pub::Player::InspectCash(Player(), cash);
                    value -= (double)cash;
                }
                pub::Player::AdjustCash(Player(), ClampCredits(value));
            }
            pub::Player::InspectCash(Player(), cash);
            wchar_t text[32];
            FormatGrouped(cash, text, sizeof(text) / sizeof(text[0]));
            Printf(COLOUR_TEXT, L"Cash: %s credits", text);
        }

        void CommandCargo(wchar_t const* args)
        {
            wchar_t goodName[64];
            wchar_t countText[64];
            TakeWord(args, goodName, sizeof(goodName) / sizeof(goodName[0]));
            TakeWord(args, countText, sizeof(countText) / sizeof(countText[0]));
            if (goodName[0] == L'\0')
            {
                Print(COLOUR_ERROR, L"cargo good [count]");
                return;
            }
            unsigned int count = 1;
            if (countText[0] != L'\0')
            {
                count = (unsigned int)wcstoul(countText, nullptr, 10);
                if (count == 0)
                {
                    Print(COLOUR_ERROR, L"Quantity must be at least 1.");
                    return;
                }
            }
            CGoodInfo const* const good = GoodList::FindByArchetype((GameArchetypeID)NicknameID(goodName));
            if (good == nullptr)
            {
                Print(COLOUR_ERROR, L"Cargo not found.");
                return;
            }
            TradeGoodID const goodID = good->ID;
            unsigned int added = 0;
            if (good->Combinable)
            {
                if (pub::Player::AddCargo(Player(), goodID, count, 1.0f, false) == 0)
                    added = count;
            }
            else
            {
                if (count > MAX_UNIQUE_CARGO)
                    count = MAX_UNIQUE_CARGO;
                for (unsigned int index = 0; index < count; ++index)
                {
                    if (pub::Player::AddCargo(Player(), goodID, 1, 1.0f, false) == 0)
                        ++added;
                }
            }
            wchar_t name[128];
            if (!GetResourceText((unsigned int)good->IDsName, name, sizeof(name) / sizeof(name[0])))
                wcscpy_s(name, sizeof(name) / sizeof(name[0]), goodName);
            if (added == 0)
                Printf(COLOUR_ERROR, L"Could not add %s (%u) to cargo hold.", name, count);
            else
                Printf(COLOUR_TEXT, L"Added %s (%u) to cargo hold.", name, added);
        }

        void CommandMonkey(wchar_t const* /*args*/)
        {
            pub::Player::SetMonkey(Player());
            Print(COLOUR_TEXT, L"Monkey.");
        }

        void CommandRobot(wchar_t const* /*args*/)
        {
            pub::Player::SetRobot(Player());
            Print(COLOUR_TEXT, L"Robot.");
        }

        void CommandTrent(wchar_t const* /*args*/)
        {
            pub::Player::SetTrent(Player());
            Print(COLOUR_TEXT, L"Trent.");
        }

        void CommandCostume(wchar_t const* args)
        {
            char name[64];
            Narrow(args, name, sizeof(name));
            CostumeDescriptions const* const costumes = GetCostumeDescriptions();
            if (name[0] == '\0' || costumes == nullptr || costumes->FindCostume(name) == nullptr)
            {
                Print(COLOUR_ERROR, L"Costume not found.");
                return;
            }
            costumes->GetCostume(name, Slot().BaseCostume);
            Printf(COLOUR_TEXT, L"Costume: %s (shown from the next base).", args);
        }

        // The voice has [mVoiceProp] data in the files the missions read.
        bool VoiceExists(VoiceProfileID voiceID)
        {
            char const* const FILES[] = {"audio\\voices_space_male.ini",
                                         "audio\\voices_space_female.ini",
                                         "audio\\voices_recognizable.ini",
                                         "missions\\voice_properties.ini"};
            IFileSystem* const dataPath = pub::GetDataPath();
            if (dataPath == nullptr)
                return false;
            char dataDir[MAX_PATH];
            dataPath->GetFileSysPath(dataDir, MAX_PATH);
            for (char const* file : FILES)
            {
                char path[MAX_PATH];
                _makepath(path, nullptr, dataDir, file, nullptr);
                INIReader reader;
                if (!reader.Open(path, false))
                    continue;
                while (reader.ReadHeader())
                {
                    if (!reader.IsHeader("mVoiceProp"))
                        continue;
                    while (reader.ReadValue())
                    {
                        if (reader.IsValue("voice") &&
                            (VoiceProfileID)CreateID(reader.GetValueString()) == voiceID)
                            return true;
                    }
                }
            }
            return false;
        }

        void CommandVoice(wchar_t const* args)
        {
            PlayerData& slot = Slot();
            if (*args == L'\0')
            {
                wchar_t voice[sizeof(slot.Voice)];
                MultiByteToWideChar(CP_ACP, 0, slot.Voice, -1, voice, (int)sizeof(slot.Voice));
                voice[sizeof(slot.Voice) - 1] = L'\0';
                Printf(COLOUR_TEXT, L"Voice: %s", voice);
                return;
            }
            // "!" forces a voice the campaign may not have; the console checks no campaign
            // state, so it only marks the line.
            if (*args == L'!')
                ++args;
            char name[sizeof(slot.Voice)];
            Narrow(args, name, sizeof(name));
            bool const trent = _stricmp(name, "trent_voice") == 0;
            if (name[0] == '\0' || (!trent && !VoiceExists((VoiceProfileID)CreateID(name))))
            {
                Print(COLOUR_ERROR, L"Voice not found.");
                return;
            }
            strcpy_s(slot.Voice, sizeof(slot.Voice), name);
            Print(COLOUR_TEXT, L"Save game and reload to apply changes.");
            if (!trent)
            {
                Print(COLOUR_INFO, L"Beware of possible softlocks and missing player voice "
                                   L"dialogs during the campaign missions.");
            }
        }

        // ---- Reputation ----

        // A reputation word: H, h, nh, n, nf, f, F (hostile to friendly), a value from -1 to 1,
        // or a percentage.
        bool ParseReputation(wchar_t const* text, float& out)
        {
            struct Named
            {
                wchar_t const* Word;
                float Value;
            };
            Named const NAMED[] = {{L"H", -0.9f}, {L"h", -0.6f}, {L"nh", -0.2f}, {L"n", 0.0f},
                                   {L"nf", 0.2f},  {L"f", 0.6f},  {L"F", 0.9f}};
            for (Named const& named : NAMED)
            {
                if (wcscmp(text, named.Word) == 0)
                {
                    out = named.Value;
                    return true;
                }
            }
            double value = 0.0;
            if (!Console::ParseNumber(text, value))
                return false;
            if (value < -1.0 || value > 1.0)
                value /= 100.0;
            if (value < -1.0)
                value = -1.0;
            else if (value > 1.0)
                value = 1.0;
            out = (float)value;
            return true;
        }

        unsigned int ReputationColour(float value)
        {
            if (value >= FRIENDLY_REPUTATION)
                return COLOUR_FRIENDLY;
            if (value <= HOSTILE_REPUTATION)
                return COLOUR_HOSTILE;
            return COLOUR_NEUTRAL;
        }

        // The short name of a faction group.
        void GroupName(ReputationGroupID groupID, wchar_t* out, size_t capacity)
        {
            unsigned int nameID = 0;
            pub::Reputation::GetShortGroupName(groupID, nameID);
            if (!GetResourceText(nameID, out, capacity))
                swprintf(out, capacity, L"group %u", (unsigned int)groupID);
        }

        // Calls Visit for every faction group.
        template <typename VisitType>
        void ForEachGroup(VisitType visit)
        {
            struct Enumerator : pub::Reputation::CEnumerator
            {
                VisitType* Visit;
                bool Execute(ReputationGroupID groupID) override
                {
                    (*Visit)(groupID);
                    return true;
                }
            };
            Enumerator enumerator;
            enumerator.Visit = &visit;
            pub::Reputation::EnumerateGroups(enumerator);
        }

        // The faction the first word of text names: a nickname, l, b, k or r for a house's
        // police, or the start of a short name (with *, ** or *N for a later match). Moves text
        // past the word. NO_AFFILIATION after an error line.
        ReputationGroupID FindFaction(wchar_t const*& text)
        {
            wchar_t word[64];
            TakeWord(text, word, sizeof(word) / sizeof(word[0]));
            char nickname[64];
            Narrow(word, nickname, sizeof(nickname));
            if (nickname[0] != '\0' && nickname[1] == '\0')
            {
                char const* police = nullptr;
                switch (nickname[0] | 0x20)
                {
                case 'l':
                    police = "li_p_grp";
                    break;
                case 'b':
                    police = "br_p_grp";
                    break;
                case 'k':
                    police = "ku_p_grp";
                    break;
                case 'r':
                    police = "rh_p_grp";
                    break;
                default:
                    break;
                }
                if (police != nullptr)
                    strcpy_s(nickname, sizeof(nickname), police);
            }
            ReputationGroupID groupID = NO_AFFILIATION;
            pub::Reputation::GetReputationGroup(groupID, nickname);
            if (groupID != NO_AFFILIATION)
                return groupID;

            unsigned int skip = Console::TakeMatchIndex(word);
            size_t const length = wcslen(word);
            ReputationGroupID freelancers = NO_AFFILIATION;
            pub::Reputation::GetReputationGroup(freelancers, "fc_n_grp");
            ReputationGroupID found = NO_AFFILIATION;
            ForEachGroup([&](ReputationGroupID group) {
                if (found != NO_AFFILIATION || length == 0)
                    return;
                if (Reputation::GetInfoCard(group) == SKIPPED_GROUP_INFO_CARD &&
                    group != freelancers)
                {
                    return;
                }
                wchar_t name[64];
                GroupName(group, name, sizeof(name) / sizeof(name[0]));
                if (_wcsnicmp(name, word, length) != 0)
                    return;
                if (skip == 0)
                    found = group;
                else
                    --skip;
            });
            if (found == NO_AFFILIATION)
                Print(COLOUR_ERROR, L"Faction not found.");
            return found;
        }

        void CommandReputation(wchar_t const* args)
        {
            if (*args == L'\0')
            {
                Print(COLOUR_ERROR, L"rep faction [value] | = [faction|value] | undo");
                return;
            }
            int vibe = -1;
            pub::Player::GetRep(Player(), vibe);

            if (_wcsicmp(args, L"undo") == 0)
            {
                if (s_StoredReputation.empty())
                {
                    Print(COLOUR_ERROR, L"No reputation stored (rep = stores it).");
                    return;
                }
                for (std::pair<ReputationGroupID, float> const& stored : s_StoredReputation)
                    pub::Reputation::SetReputation(vibe, stored.first, stored.second);
                s_StoredReputation.clear();
                Print(COLOUR_TEXT, L"Rep loaded.");
                return;
            }

            if (args[0] == L'=' && (args[1] == L'\0' || args[1] == L' ' || args[1] == L'\t'))
            {
                if (s_StoredReputation.empty())
                {
                    ForEachGroup([&](ReputationGroupID group) {
                        float value = 0.0f;
                        pub::Reputation::GetReputation(vibe, group, value);
                        s_StoredReputation.push_back(std::make_pair(group, value));
                    });
                    Print(COLOUR_INFO, L"Rep saved.");
                }
                wchar_t const* rest = args + 1;
                while (*rest == L' ' || *rest == L'\t')
                    ++rest;
                if (*rest == L'\0')
                    return;
                float value = 0.0f;
                if (ParseReputation(rest, value))
                {
                    // Every faction feels the same about the player.
                    ForEachGroup([&](ReputationGroupID group) {
                        pub::Reputation::SetReputation(vibe, group, value);
                    });
                    Printf(ReputationColour(value), L"Reputation: %g", (double)value);
                    return;
                }
                // Every faction feels about the player as it feels about this one.
                ReputationGroupID const model = FindFaction(rest);
                if (model == NO_AFFILIATION)
                    return;
                ForEachGroup([&](ReputationGroupID group) {
                    float feeling = 0.0f;
                    pub::Reputation::GetReputation(group, model, feeling);
                    pub::Reputation::SetReputation(vibe, group, feeling);
                });
                wchar_t name[64];
                GroupName(model, name, sizeof(name) / sizeof(name[0]));
                Print(COLOUR_FRIENDLY, name);
                return;
            }

            wchar_t const* rest = args;
            ReputationGroupID const group = FindFaction(rest);
            if (group == NO_AFFILIATION)
                return;
            if (*rest != L'\0')
            {
                float value = 0.0f;
                if (!ParseReputation(rest, value))
                {
                    Printf(COLOUR_ERROR, L"Not a reputation: %s", rest);
                    return;
                }
                pub::Reputation::SetReputation(vibe, group, value);
            }
            float value = 0.0f;
            pub::Reputation::GetReputation(vibe, group, value);
            wchar_t name[64];
            GroupName(group, name, sizeof(name) / sizeof(name[0]));
            Printf(ReputationColour(value), L"%s: %g", name, (double)value);
        }

        struct Handler
        {
            wchar_t const* Name;
            CommandFn Run;
        };

        Handler const HANDLERS[] = {
            {L"autosave", CommandAutosave},
            {L"cargo", CommandCargo},
            {L"cash", CommandCash},
            {L"costume", CommandCostume},
            {L"draintgt", CommandDrainTarget},
            {L"drainself", CommandDrainSelf},
            {L"killself", CommandKillSelf},
            {L"killtgt", CommandKillTarget},
            {L"mark", CommandMark},
            {L"monkey", CommandMonkey},
            {L"rep", CommandReputation},
            {L"robot", CommandRobot},
            {L"save", CommandSave},
            {L"setship", CommandSetShip},
            {L"trent", CommandTrent},
            {L"unmark", CommandUnmark},
            {L"voice", CommandVoice},
        };
    } // namespace

    CommandFn FindHandler(wchar_t const* name)
    {
        for (Handler const& handler : HANDLERS)
        {
            if (wcscmp(handler.Name, name) == 0)
                return handler.Run;
        }
        return nullptr;
    }

    void ResetSession()
    {
        s_StoredReputation.clear();
        ResetMoveSession();
    }
} // namespace ConsoleServer
