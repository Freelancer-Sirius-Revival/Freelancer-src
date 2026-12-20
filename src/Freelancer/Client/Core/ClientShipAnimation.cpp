// The ship animations a plugin plays on the player's ship (ShipAnimation of
// Decomp/PluginClient.h, ClientPlugins.h).
//
// Decomp-only: no retail counterpart.

#include "ClientPlugins.h"

#include "Space/PlayerBehavior.h"
#include "Space/PlayerSpawn.h"
#include "Common/AnimDB.h"
#include "Common/Equip.h"
#include "Common/Ship.h"
#include "DALib/DALib.h"
#include "EngBase/EngBase.h"

#include <map>
#include <string>

// Constants local to this file.
namespace
{
    // ShipAnimation's answers (Decomp/PluginClient.h): nothing played, played forward, played
    // backward.
    constexpr int SHIP_ANIMATION_NOT_PLAYED = 0;
    constexpr int SHIP_ANIMATION_FORWARD = 1;
    constexpr int SHIP_ANIMATION_BACKWARD = 2;

    // IAnimation2::PlayScript's answer when the script cannot be played.
    constexpr unsigned long PLAYBACK_FAILED = 0xffffffff;

    // A run ends this long after the script's length, so the last frame is evaluated.
    constexpr double SCRIPT_END_MARGIN_SECONDS = 0.5;
} // namespace

// Variables local to this file.
namespace
{
    // A script played on the player's ship: the direction it last played, and the seconds until
    // that run ends (the animation list evaluates it until then).
    struct ScriptPlayback
    {
        unsigned long ID;
        bool Forward;
        bool Running;
        float Remaining;
    };

    // The ship the playbacks belong to, and the playbacks by script name.
    unsigned int s_AnimationShipID = 0;
    std::map<std::string, ScriptPlayback> s_Playbacks;

    bool PlaysForward(DecompAnimationDirection direction, bool forwardNow)
    {
        if (direction == DECOMP_ANIMATION_FORWARD)
            return true;
        if (direction == DECOMP_ANIMATION_BACKWARD)
            return false;
        return !forwardNow;
    }

    int ToggleBay(CShip* ship, DecompAnimationDirection direction)
    {
        BayState const state = ship->GetBayState();
        bool const open = state == BAY_OPEN || state == BAY_OPENING;
        bool const opening = PlaysForward(direction, open);
        if (opening == open)
            return opening ? SHIP_ANIMATION_FORWARD : SHIP_ANIMATION_BACKWARD;
        if (!opening)
        {
            ship->CloseBay();
            return SHIP_ANIMATION_BACKWARD;
        }
        ship->OpenBay();
        // An open bay keeps the shield up.
        EquipTraverser walk(EQUIP_TYPE_SHIELD);
        for (CEquip* equip = ship->GetEquipManager().Traverse(walk); equip != nullptr;
             equip = ship->GetEquipManager().Traverse(walk))
        {
            equip->Activate(true);
        }
        return SHIP_ANIMATION_FORWARD;
    }

    void ReleasePlaybacks()
    {
        for (std::map<std::string, ScriptPlayback>::iterator it = s_Playbacks.begin(); it != s_Playbacks.end(); ++it)
        {
            if (it->second.Running)
                AnimDB::Rem(it->second.ID);
            DALib::g_Anim->DestroyScript(it->second.ID);
        }
        s_Playbacks.clear();
        s_AnimationShipID = 0;
    }
} // namespace

void ClientShipAnimationsUpdate(float deltaSeconds)
{
    if (s_Playbacks.empty())
        return;
    // The ship is gone (docked, destroyed, another system): its playbacks go too.
    if (GetPlayerShipID() != s_AnimationShipID)
    {
        ReleasePlaybacks();
        return;
    }
    for (std::map<std::string, ScriptPlayback>::iterator it = s_Playbacks.begin(); it != s_Playbacks.end(); ++it)
    {
        ScriptPlayback& playback = it->second;
        if (!playback.Running)
            continue;
        playback.Remaining = (float)((double)playback.Remaining - deltaSeconds);
        if (playback.Remaining > 0.0f)
            continue;
        // The run is over; the pose stays.
        AnimDB::Rem(playback.ID);
        playback.Running = false;
    }
}

void ClientShipAnimationsRelease()
{
    ReleasePlaybacks();
}

int ClientShipAnimation(char const* script, DecompAnimationDirection direction)
{
    CShip* const ship = GetPlayerShipObject();
    if (ship == nullptr)
        return SHIP_ANIMATION_NOT_PLAYED;
    if (script == nullptr)
        return ToggleBay(ship, direction);

    if (s_AnimationShipID != ship->GetID())
    {
        ReleasePlaybacks();
        s_AnimationShipID = ship->GetID();
    }
    std::map<std::string, ScriptPlayback>::iterator it = s_Playbacks.find(script);
    if (it == s_Playbacks.end())
    {
        unsigned long const id = DALib::g_Anim->PlayScript(AsOpaqueDword(ship->GetArchetype()->GetScriptIndex()),
                                                         ship->GetIndex(), script, nullptr, nullptr);
        if (id == PLAYBACK_FAILED)
            return SHIP_ANIMATION_NOT_PLAYED;
        ScriptPlayback const playback = {id, false, false, 0.0f};
        it = s_Playbacks.insert(std::make_pair(std::string(script), playback)).first;
    }
    ScriptPlayback& playback = it->second;
    bool const forward = PlaysForward(direction, playback.Forward);
    playback.Forward = forward;
    DALib::g_Anim->EvalPlayback(playback.ID, forward ? 0 : PLAY_FLAG_REVERSE, CHANNEL_TIME_RESUME, 1.0f,
                                nullptr, AsOpaqueDword(1.0f), AsOpaqueDword(1.0f), nullptr);
    if (!playback.Running)
        AnimDB::Add(playback.ID);
    playback.Running = true;
    playback.Remaining =
        (float)((double)DALib::g_Anim->GetScriptDuration(playback.ID) + SCRIPT_END_MARGIN_SECONDS);
    return forward ? SHIP_ANIMATION_FORWARD : SHIP_ANIMATION_BACKWARD;
}
