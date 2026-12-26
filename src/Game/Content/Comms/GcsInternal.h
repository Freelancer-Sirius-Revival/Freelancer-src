// The line classes and the conversation classes of GCS; their bases are in Gcs.h. Only the
// files of this folder use them.
//
// Retail: Content.dll.

#pragma once

#include "Gcs.h"
#include "Guides/Guides.h"

#include <vector>

class CContentGuide;

// Null for a ship without a guide. The ship owns it.
CContentGuide* GetShipGuide(CContentSpaceObj* ship);

// The dock clears a launching ship (the listener) and wishes it well.
class CGcsLineLaunchClearance : public CGcsLine
{
public:
    CGcsLineLaunchClearance(CSystemInfo* system, WorldObjectID speaker,
                            WorldObjectID listener, TerminalType terminalType);
};

// "Acknowledged."
class CGcsLineAck : public CGcsLine
{
public:
    CGcsLineAck(CSystemInfo* system, WorldObjectID speaker, WorldObjectID listener);
};

// The lines of CGcsDockConversation.

// The ship asks the dock (the listener) for a berth.
class CGcsLineDockRequest : public CGcsLine
{
public:
    CGcsLineDockRequest(CSystemInfo* system, WorldObjectID speaker, WorldObjectID listener,
                        TerminalType dockType);
};

// The dock refuses a hostile ship.
class CGcsLineDockHostile : public CGcsLine
{
public:
    CGcsLineDockHostile(CSystemInfo* system, WorldObjectID speaker, WorldObjectID listener);
};

// The dock grants the request and names the terminal; a landing ring has no number.
class CGcsLineDockGranted : public CGcsLine
{
public:
    CGcsLineDockGranted(CSystemInfo* system, WorldObjectID speaker, WorldObjectID listener,
                        TerminalType dockType, int dockIndex);
};

// The dock tells the ship to wait.
class CGcsLineDockStandby : public CGcsLine
{
public:
    CGcsLineDockStandby(CSystemInfo* system, WorldObjectID speaker, WorldObjectID listener);
};

// The dock has no terminal for a ship of this size.
class CGcsLineDockDenied : public CGcsLine
{
public:
    CGcsLineDockDenied(CSystemInfo* system, WorldObjectID speaker, WorldObjectID listener,
                       TerminalType dockType);
};

// The dock calls a ship that has waited in the queue.
class CGcsLineDockNowCleared : public CGcsLine
{
public:
    CGcsLineDockNowCleared(CSystemInfo* system, WorldObjectID speaker,
                           WorldObjectID listener, TerminalType dockType);
};

// The leader at a jump gate or hole: it is open, and where it leads.
class CGcsLineJumpGateOpen : public CGcsLine
{
public:
    CGcsLineJumpGateOpen(CSystemInfo* system, WorldObjectID speaker, WorldObjectID listener,
                         StarSystemID targetSystem);
};

// The leader at a jump gate: it is delayed, and where it leads.
class CGcsLineJumpGateDelayed : public CGcsLine
{
public:
    CGcsLineJumpGateDelayed(CSystemInfo* system, WorldObjectID speaker,
                            WorldObjectID listener, StarSystemID targetSystem);
};

// The leader at a jump gate: it is open after the delay.
class CGcsLineJumpGateOpenAfterDelay : public CGcsLine
{
public:
    CGcsLineJumpGateOpenAfterDelay(CSystemInfo* system, WorldObjectID speaker,
                                   WorldObjectID listener);
};

// The leader at a trade lane ring.
class CGcsLineTradeLaneStart : public CGcsLine
{
public:
    CGcsLineTradeLaneStart(CSystemInfo* system, WorldObjectID speaker,
                           WorldObjectID listener);
};

// The leader at the dock thanks its escort.
class CGcsLineThisOurStop : public CGcsLine
{
public:
    CGcsLineThisOurStop(CSystemInfo* system, WorldObjectID speaker, WorldObjectID listener);
};

// The lines of CGcsDockHailConversation.

// The station asks the ship to identify itself, or refuses a hostile ship.
class CGcsLineDockHail : public CGcsLine
{
public:
    CGcsLineDockHail(CSystemInfo* system, WorldObjectID speaker, WorldObjectID listener,
                     float attitude);
};

// The station has the ship's data and asks where it is going.
class CGcsLineDockHailReceived : public CGcsLine
{
public:
    CGcsLineDockHailReceived(CSystemInfo* system, WorldObjectID speaker,
                             WorldObjectID listener);
};

// The ship identifies itself.
class CGcsLineHaileeDataSubmit : public CGcsLine
{
public:
    CGcsLineHaileeDataSubmit(CSystemInfo* system, WorldObjectID speaker,
                             WorldObjectID listener);
};

// The answer of a refused ship.
class CGcsLineHaileeAngry : public CGcsLine
{
public:
    CGcsLineHaileeAngry(CSystemInfo* system, WorldObjectID speaker, WorldObjectID listener);
};

// Names the place the ship's guide leads to.
class CGcsLineGoingTo : public CGcsLine
{
public:
    CGcsLineGoingTo(CSystemInfo* system, WorldObjectID speaker, WorldObjectID listener);
};

// Names the place the patrol comes from.
class CGcsLinePatrolIDHome : public CGcsLine
{
public:
    CGcsLinePatrolIDHome(CSystemInfo* system, WorldObjectID speaker,
                         WorldObjectID listener);
};

// How many points of its path the patrol still has to visit.
class CGcsLinePatrolStatus : public CGcsLine
{
public:
    CGcsLinePatrolStatus(CSystemInfo* system, WorldObjectID speaker,
                         WorldObjectID listener);
};

// What the trader brings to its destination, or what it wants to buy there.
class CGcsLineTradeStatus : public CGcsLine
{
public:
    CGcsLineTradeStatus(CSystemInfo* system, WorldObjectID speaker, WorldObjectID listener);
};

// Names the place the trader comes from.
class CGcsLineTradeIDHome : public CGcsLine
{
public:
    CGcsLineTradeIDHome(CSystemInfo* system, WorldObjectID speaker, WorldObjectID listener);
};

// The lines of CGcsPlayerHailConversation: an NPC answers a player.

// The player hails again too soon.
class CGcsLinePlayerHailBlowOff : public CGcsLine
{
public:
    CGcsLinePlayerHailBlowOff(CSystemInfo* system, WorldObjectID speaker,
                              WorldObjectID listener);
};

// The hailed ship is in combat.
class CGcsLinePlayerHailCombatBlowOff : public CGcsLine
{
public:
    CGcsLinePlayerHailCombatBlowOff(CSystemInfo* system, WorldObjectID speaker,
                                    WorldObjectID listener);
};

// The hailed ship says its name.
class CGcsLinePlayerHailIdentify : public CGcsLine
{
public:
    CGcsLinePlayerHailIdentify(CSystemInfo* system, WorldObjectID speaker,
                               WorldObjectID listener);
};

// The lines of CGcsCombatConversation. They have no listener unless one is given.

// The leader has lost a wingman.
class CGcsLineCombatDeathSympathy : public CGcsLine
{
public:
    CGcsLineCombatDeathSympathy(CSystemInfo* system, WorldObjectID speaker);
};

// The speaker is the new leader.
class CGcsLineCombatTakingLead : public CGcsLine
{
public:
    CGcsLineCombatTakingLead(CSystemInfo* system, WorldObjectID speaker);
};

// The speaker is dying.
class CGcsLineCombatScream : public CGcsLine
{
public:
    CGcsLineCombatScream(CSystemInfo* system, WorldObjectID speaker, WorldObjectID listener);
};

// The speaker has destroyed a ship.
class CGcsLineCombatBrag : public CGcsLine
{
public:
    CGcsLineCombatBrag(CSystemInfo* system, WorldObjectID speaker, WorldObjectID listener);
};

// Another recording below 0.49 relative health.
class CGcsLineCombatTakingDamage : public CGcsLine
{
public:
    CGcsLineCombatTakingDamage(CSystemInfo* system, WorldObjectID speaker,
                               WorldObjectID listener, float health);
};

// Another recording below 0.33 relative health of the victim.
class CGcsLineCombatInflictingDamage : public CGcsLine
{
public:
    CGcsLineCombatInflictingDamage(CSystemInfo* system, WorldObjectID speaker,
                                   WorldObjectID listener, float health);
};

// The speaker is in someone's sights.
class CGcsLineCombatInSights : public CGcsLine
{
public:
    CGcsLineCombatInSights(CSystemInfo* system, WorldObjectID speaker,
                           WorldObjectID listener);
};

// The speaker has a target in its sights.
class CGcsLineCombatHasInSights : public CGcsLine
{
public:
    CGcsLineCombatHasInSights(CSystemInfo* system, WorldObjectID speaker,
                              WorldObjectID listener);
};

// A wingman returns to its formation.
class CGcsLineCombatRejoiningForm : public CGcsLine
{
public:
    CGcsLineCombatRejoiningForm(CSystemInfo* system, WorldObjectID speaker,
                                WorldObjectID listener);
};

// The leader ends the fight.
class CGcsLineCombatOrderDisengage : public CGcsLine
{
public:
    CGcsLineCombatOrderDisengage(CSystemInfo* system, WorldObjectID speaker,
                                 WorldObjectID listener);
};

// The fight is over.
class CGcsLineCombatAllClear : public CGcsLine
{
public:
    CGcsLineCombatAllClear(CSystemInfo* system, WorldObjectID speaker,
                           WorldObjectID listener);
};

// The leader orders the formation back to its trade route.
class CGcsLineCombatResumeTrade : public CGcsLine
{
public:
    CGcsLineCombatResumeTrade(CSystemInfo* system, WorldObjectID speaker,
                              WorldObjectID listener);
};

// The leader orders the formation back to its patrol.
class CGcsLineCombatResumePatrol : public CGcsLine
{
public:
    CGcsLineCombatResumePatrol(CSystemInfo* system, WorldObjectID speaker,
                               WorldObjectID listener);
};

// Names the target. The target is not the listener: the comm is addressed to nobody, and the
// client plays it without the talking head.
class CGcsLineCombatEngaging : public CGcsLine
{
public:
    CGcsLineCombatEngaging(CSystemInfo* system, WorldObjectID speaker,
                           WorldObjectID targetID);
};

// The speaker does not attack: the enemy is too strong or too far away.
class CGcsLineCombatNoEngaging : public CGcsLine
{
public:
    CGcsLineCombatNoEngaging(CSystemInfo* system, WorldObjectID speaker,
                             WorldObjectID listener,
                             pub::AI::CContentCallback::CSNType reason);
};

// A wingman asks to attack.
class CGcsLineCombatAskEngage : public CGcsLine
{
public:
    CGcsLineCombatAskEngage(CSystemInfo* system, WorldObjectID speaker,
                            WorldObjectID listener);
};

// The leader orders the attack.
class CGcsLineCombatOrderEngage : public CGcsLine
{
public:
    CGcsLineCombatOrderEngage(CSystemInfo* system, WorldObjectID speaker,
                              WorldObjectID listener);
};

// The leader forbids the attack and gives the reason.
class CGcsLineCombatOrderNoEngage : public CGcsLine
{
public:
    CGcsLineCombatOrderNoEngage(CSystemInfo* system, WorldObjectID speaker,
                                WorldObjectID listener,
                                pub::AI::CContentCallback::CSNType reason);
};

// The leader has seen an enemy.
class CGcsLineCombatEnemySighted : public CGcsLine
{
public:
    CGcsLineCombatEnemySighted(CSystemInfo* system, WorldObjectID speaker,
                               WorldObjectID listener);
};

// Asks the listener for help.
class CGcsLineCombatAskForHelp : public CGcsLine
{
public:
    CGcsLineCombatAskForHelp(CSystemInfo* system, WorldObjectID speaker,
                             WorldObjectID listener);
};

// Comes to help the listener.
class CGcsLineCombatComingIn : public CGcsLine
{
public:
    CGcsLineCombatComingIn(CSystemInfo* system, WorldObjectID speaker,
                           WorldObjectID listener);
};

// Offers the listener help.
class CGcsLineCombatOfferHelp : public CGcsLine
{
public:
    CGcsLineCombatOfferHelp(CSystemInfo* system, WorldObjectID speaker,
                            WorldObjectID listener);
};

// The leader orders the retreat to the place its guide comes from and gives the reason.
class CGcsLineCombatRetreatTowards : public CGcsLine
{
public:
    CGcsLineCombatRetreatTowards(CSystemInfo* system, WorldObjectID speaker,
                                 WorldObjectID listener,
                                 pub::AI::CContentCallback::FleeReason reason);
};

// A single ship flees and gives the reason.
class CGcsLineCombatAnnounceFlee : public CGcsLine
{
public:
    CGcsLineCombatAnnounceFlee(CSystemInfo* system, WorldObjectID speaker,
                               WorldObjectID listener,
                               pub::AI::CContentCallback::FleeReason reason);
};

// The speaker was hit by a friend.
class CGcsLineCombatFriendlyFire : public CGcsLine
{
public:
    CGcsLineCombatFriendlyFire(CSystemInfo* system, WorldObjectID speaker,
                               WorldObjectID listener);
};

// The fight has moved far from the place where it began.
class CGcsLineCombatDrift : public CGcsLine
{
public:
    CGcsLineCombatDrift(CSystemInfo* system, WorldObjectID speaker, WorldObjectID listener);
};

// A station reports that the fight is over.
class CGcsLineStationAllClear : public CGcsLine
{
public:
    CGcsLineStationAllClear(CSystemInfo* system, WorldObjectID speaker,
                            WorldObjectID listener);
};

// A station under attack warns all ships or mans its turrets. A station without a voice name
// says nothing.
class CGcsLineStationEngage : public CGcsLine
{
public:
    CGcsLineStationEngage(CSystemInfo* system, WorldObjectID speaker, WorldObjectID listener);
};

// The lines of CGcsScanConversation.

// The patrol announces the scan to the ship.
class CGcsLineScanAnnounce : public CGcsLine
{
public:
    CGcsLineScanAnnounce(CSystemInfo* system, WorldObjectID speaker, WorldObjectID listener);
};

class CGcsLineScanNothingFound : public CGcsLine
{
public:
    CGcsLineScanNothingFound(CSystemInfo* system, WorldObjectID speaker,
                             WorldObjectID listener);
};

class CGcsLineScanOrderDrop : public CGcsLine
{
public:
    CGcsLineScanOrderDrop(CSystemInfo* system, WorldObjectID speaker, WorldObjectID listener);
};

class CGcsLineScanRefuse : public CGcsLine
{
public:
    CGcsLineScanRefuse(CSystemInfo* system, WorldObjectID speaker, WorldObjectID listener);
};

class CGcsLineScanComply : public CGcsLine
{
public:
    CGcsLineScanComply(CSystemInfo* system, WorldObjectID speaker, WorldObjectID listener);
};

class CGcsLineScanAngry : public CGcsLine
{
public:
    CGcsLineScanAngry(CSystemInfo* system, WorldObjectID speaker, WorldObjectID listener);
};

class CGcsLineScanHappy : public CGcsLine
{
public:
    CGcsLineScanHappy(CSystemInfo* system, WorldObjectID speaker, WorldObjectID listener);
};

// The listener is the ship that took the loot, not the scanned ship.
class CGcsLineScanLootDestroyed : public CGcsLine
{
public:
    CGcsLineScanLootDestroyed(CSystemInfo* system, WorldObjectID speaker,
                              WorldObjectID listener);
};

// The lines of CGcsFidgetConversation. They have no listener unless one is given.

class CGcsLineFidgetTradeRumor : public CGcsLine
{
public:
    CGcsLineFidgetTradeRumor(CSystemInfo* system, WorldObjectID speaker,
                             WorldObjectID listener);
};

// The trader has heard something about the good.
class CGcsLineFidgetTradeIHear : public CGcsLine
{
public:
    CGcsLineFidgetTradeIHear(CSystemInfo* system, WorldObjectID speaker,
                             WorldObjectID listener, TradeGoodID good);
};

class CGcsLineFidgetTradeSimple : public CGcsLine
{
public:
    CGcsLineFidgetTradeSimple(CSystemInfo* system, WorldObjectID speaker,
                              WorldObjectID listener);
};

// The leader asks its wingmen for their status.
class CGcsLineFidgetStatusQuery : public CGcsLine
{
public:
    CGcsLineFidgetStatusQuery(CSystemInfo* system, WorldObjectID speaker,
                              WorldObjectID listener);
};

// The wingman reports its damage to the leader.
class CGcsLineFidgetStatusReport : public CGcsLine
{
public:
    CGcsLineFidgetStatusReport(CSystemInfo* system, WorldObjectID speaker,
                               WorldObjectID listener);
};

class CGcsLineFidgetPatrolRumor : public CGcsLine
{
public:
    CGcsLineFidgetPatrolRumor(CSystemInfo* system, WorldObjectID speaker,
                              WorldObjectID listener);
};

class CGcsLineFidgetPatrolSimple : public CGcsLine
{
public:
    CGcsLineFidgetPatrolSimple(CSystemInfo* system, WorldObjectID speaker,
                               WorldObjectID listener);
};

// The wingman asks the leader how many points of the patrol are left.
class CGcsLineFidgetWaypointQuery : public CGcsLine
{
public:
    CGcsLineFidgetWaypointQuery(CSystemInfo* system, WorldObjectID speaker,
                                WorldObjectID listener);
};

// The leader answers CGcsLineFidgetWaypointQuery.
class CGcsLineFidgetPatrolStatus : public CGcsLine
{
public:
    CGcsLineFidgetPatrolStatus(CSystemInfo* system, WorldObjectID speaker,
                               WorldObjectID listener);
};

// A conversation about an event in a system. The constructor of each class adds the lines. The
// conversation is cancelled when one of them cannot play.
class CGcsEventConversation : public CGcsConversation
{
public:
    bool IsValid() const override;

protected:
    explicit CGcsEventConversation(CSystemInfo* system);

    // Takes ownership. A line that cannot play is deleted and cancels the conversation; then
    // false is returned.
    bool AddLine(CGcsLine* line);
    // As AddLine, but without cancelling the conversation.
    bool AddOptionalLine(CGcsLine* line);
    void Cancel() { m_Cancelled = true; }

    CSystemInfo* const m_System;

private:
    bool m_Cancelled;
};

// Between a dock target and a ship. Both must be in the system.
class CGcsStationConversation : public CGcsEventConversation
{
public:
    bool IsValid() const override;

protected:
    CGcsStationConversation(CSystemInfo* system, WorldObjectID speaker, WorldObjectID listener)
        : CGcsEventConversation(system)
        , m_Speaker(speaker)
        , m_Listener(listener)
    {
    }

    const WorldObjectID m_Speaker;        // the dock target
    const WorldObjectID m_Listener;       // the ship
};

// A station hails a SpacePop ship. A ship it is not hostile to identifies itself and says what
// it is doing.
class CGcsDockHailConversation : public CGcsStationConversation
{
public:
    explicit CGcsDockHailConversation(const CGcsObjectEvent* event);
};

// A ship asks a dock for a terminal and gets the answer. At a jump gate, jump hole or trade
// lane ring the leader of a formation speaks to its wingmen instead; an airlock gate says
// nothing.
class CGcsDockConversation : public CGcsStationConversation
{
public:
    explicit CGcsDockConversation(const CGcsDockGrantedEvent* event);

private:
    int m_DockIndex;
    TerminalType m_DockType;
    // Access denied and the higher values have no line.
    DockHostResponse m_Response;
    // The dock only calls the ship; the request is not spoken.
    bool m_WaitedInQueue;
};

// A dock clears a launching ship; an NPC ship acknowledges.
class CGcsLaunchConversation : public CGcsEventConversation
{
public:
    explicit CGcsLaunchConversation(const CGcsLaunchEvent* event);

private:
    WorldObjectID m_Speaker;              // the dock
    WorldObjectID m_Listener;             // the ship
    TerminalType m_TerminalType;
};

// A SpacePop ship answers a player it is not hostile to; the leader answers for a formation. It
// says its name and what it is doing, unless it is in combat or was hailed by this player 15
// seconds ago or less.
class CGcsPlayerHailConversation : public CGcsEventConversation
{
public:
    explicit CGcsPlayerHailConversation(const CGcsPlayerObjectEvent* event);

private:
    CContentPlayerState* m_Player;
    CContentSpaceObj* m_Object;
};

// The steps of a scan. The patrol speaks, and a scanned NPC answers.
class CGcsScanConversation : public CGcsEventConversation
{
public:
    explicit CGcsScanConversation(const CGcsScanEvent* event);

private:
    WorldObjectID m_Speaker;              // the patrol
    WorldObjectID m_Listener;             // the scanned ship
};

// The combat events.
class CGcsCombatConversation : public CGcsEventConversation
{
public:
    explicit CGcsCombatConversation(const CGcsCombatEvent* event);

private:
    // One function per event type.
    void AddDamagedLines(WorldObjectID objectA, WorldObjectID objectB, float health);
    // The killer brags, the victim screams, or the victim's leader mourns it.
    void AddKilledLines(WorldObjectID objectA, WorldObjectID objectB);
    void AddInSightsLines(WorldObjectID objectA, WorldObjectID objectB);
    void AddEngageLines(WorldObjectID objectA, WorldObjectID objectB);
    void AddCombatOverLines(const CGcsCombatOverEvent* event, WorldObjectID objectA);
    void AddNoEngageLines(const CGcsCombatNoEngageEvent* event, WorldObjectID objectA);
    // A offers B its help, or B asks A for help and A comes.
    void AddHelpLines(WorldObjectID objectA, WorldObjectID objectB);
    void AddFleeLines(const CGcsCombatFleeEvent* event, WorldObjectID objectA);
    // Every NPC wingman of the formation acknowledges.
    void AddFormationAcks(const CContentShipBase* ship);
    // The leader reports the enemy, or an NPC wingman asks to attack.
    bool AddEnemySightedLine(const CContentShipBase* ship);
};

// An NPC ship near a player talks to its wingmen. The subject depends on the ship's guide.
class CGcsFidgetConversation : public CGcsEventConversation
{
public:
    explicit CGcsFidgetConversation(const CGcsFidgetEvent* event);

private:
    CContentSpaceObj* m_Ship;             // an NPC ship
    GcsFidgetKind m_Kind;

private:
    // A trader can also talk about the good it carries.
    void AddSmallTalk(bool trader);
    // The members of the ship's formation, or small talk when it flies alone.
    void AddFormationStatus(GuideType guideType);
    // The leader asks and every wingman answers. False when a line cannot play.
    bool AddStatusQuery(const std::vector<CContentShipBase*>& members);
};
