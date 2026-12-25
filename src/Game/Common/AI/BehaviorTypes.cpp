// The list of the AI behaviors with their names.
//
// Retail: Common.dll, class BehaviorTypes.

#include "Common/IObjInspectImpl.h"
#include "Behavior.h"

#include "AI/Behaviors/BuzzBehavior.h"
#include "AI/Behaviors/CruiseBehavior.h"
#include "AI/Behaviors/DelayBehavior.h"
#include "AI/Behaviors/DockBehavior.h"
#include "AI/Behaviors/DrasticEvadeBehavior.h"
#include "AI/Behaviors/EvadeBehavior.h"
#include "AI/Behaviors/FaceBehavior.h"
#include "AI/Behaviors/FleeBehavior.h"
#include "AI/Behaviors/FollowBehavior.h"
#include "AI/Behaviors/FormationBehavior.h"
#include "AI/Behaviors/FreeFlightBehavior.h"
#include "AI/Behaviors/GotoBehavior.h"
#include "AI/Behaviors/GuideBehavior.h"
#include "AI/Behaviors/IdleBehavior.h"
#include "AI/Behaviors/InstantTradeLaneBehavior.h"
#include "AI/Behaviors/LargeShipBehavior.h"
#include "AI/Behaviors/LaunchBehavior.h"
#include "AI/Behaviors/LootBehavior.h"
#include "AI/Behaviors/NullBehavior.h"
#include "AI/Behaviors/StrafeBehavior.h"
#include "AI/Behaviors/TrailBehavior.h"
#include "DACOM/CallDacomStricmp.h"

#include <cstring>
#include <new>

class CBehaviorTypeDesc;

// Variables local to this file.
namespace
{
    // The descriptors below enter themselves here when the program starts.
    int s_BehaviorCount;
    CBehaviorTypeDesc* s_BehaviorRegistry[BEHAVIOR_REGISTRY_SIZE];
} // namespace

class CBehaviorTypeDesc
{
public:
    explicit CBehaviorTypeDesc(int typeID, char const* name)
        : m_TypeID(typeID)
    {
        int length = (int)strlen(name);
        int const MAX_NAME_LENGTH = (int)sizeof(m_Name) - 1;
        if (length > MAX_NAME_LENGTH)
            length = MAX_NAME_LENGTH;
        memcpy(m_Name, name, (size_t)length);
        m_Name[length] = '\0';
        s_BehaviorRegistry[m_TypeID] = this;
        ++s_BehaviorCount;
    }

    virtual int GetTypeID() const { return m_TypeID; }
    virtual CBehavior* CreateBehavior() = 0;
    virtual char const* GetName() const { return m_Name; }

protected:
    int m_TypeID;

private:
    char m_Name[32];
};

// Null without memory.
template <class BehaviorClassType>
class CBehaviorTypeDescImpl : public CBehaviorTypeDesc
{
public:
    CBehaviorTypeDescImpl(int typeID, char const* name)
        : CBehaviorTypeDesc(typeID, name)
    {
    }

    CBehavior* CreateBehavior() override
    {
        return new (std::nothrow) BehaviorClassType();
    }
};

// Variables local to this file.
namespace
{
    CBehaviorTypeDescImpl<CNullBehavior>             s_DescNull(BEHAVIOR_NULL, "NULL");
    CBehaviorTypeDescImpl<CBuzzBehavior>             s_DescBuzz(BEHAVIOR_BUZZ, "Buzz");
    CBehaviorTypeDescImpl<CGotoBehavior>             s_DescGoto(BEHAVIOR_GOTO, "Goto");
    CBehaviorTypeDescImpl<CTrailBehavior>            s_DescTrail(BEHAVIOR_TRAIL, "Trail");
    CBehaviorTypeDescImpl<CFleeBehavior>             s_DescFlee(BEHAVIOR_FLEE, "Flee");
    CBehaviorTypeDescImpl<CEvadeBehavior>            s_DescEvade(BEHAVIOR_EVADE, "Evade");
    CBehaviorTypeDescImpl<CIdleBehavior>             s_DescIdle(BEHAVIOR_IDLE, "Idle");
    CBehaviorTypeDescImpl<CDockBehavior>             s_DescDock(BEHAVIOR_DOCK, "Dock");
    CBehaviorTypeDescImpl<CLaunchBehavior>           s_DescLaunch(BEHAVIOR_LAUNCH, "Launch");
    CBehaviorTypeDescImpl<CInstantTradeLaneBehavior> s_DescItl(BEHAVIOR_INSTANT_TRADE_LANE, "InstantTradeLane");
    CBehaviorTypeDescImpl<CFormationBehavior>        s_DescFormation(BEHAVIOR_FORMATION, "Formation");
    CBehaviorTypeDescImpl<CLargeShipBehavior>        s_DescLargeShip(BEHAVIOR_LARGE_SHIP, "Large Ship (move)");
    CBehaviorTypeDescImpl<CCruiseBehavior>           s_DescCruise(BEHAVIOR_CRUISE, "Cruise");
    CBehaviorTypeDescImpl<CStrafeBehavior>           s_DescStrafe(BEHAVIOR_STRAFE, "Strafe");
    CBehaviorTypeDescImpl<CGuideBehavior>            s_DescGuide(BEHAVIOR_GUIDE, "Guide");
    CBehaviorTypeDescImpl<CFaceBehavior>             s_DescFace(BEHAVIOR_FACE, "Face");
    CBehaviorTypeDescImpl<CLootBehavior>             s_DescLoot(BEHAVIOR_LOOT, "Loot");
    CBehaviorTypeDescImpl<CFollowBehavior>           s_DescFollow(BEHAVIOR_FOLLOW, "Follow");
    CBehaviorTypeDescImpl<CDrasticEvadeBehavior>     s_DescDrasticEvade(BEHAVIOR_DRASTIC_EVADE, "DrasticEvade");
    CBehaviorTypeDescImpl<CFreeFlightBehavior>       s_DescFreeFlight(BEHAVIOR_FREE_FLIGHT, "FreeFlight");
    CBehaviorTypeDescImpl<CDelayBehavior>            s_DescDelay(BEHAVIOR_DELAY, "Delay");
} // namespace

// Retail: 0x062d1680
int __cdecl BehaviorTypes::GetBehaviorID(char const* name)
{
    for (int i = 0; i < s_BehaviorCount; ++i)
    {
        if (CallDacomStricmp(s_BehaviorRegistry[i]->GetName(), name) == 0)
            return i;
    }
    return BEHAVIOR_NONE;
}

// Retail: 0x062d1650
char const* __cdecl BehaviorTypes::GetBehaviorName(int id)
{
    if (id == BEHAVIOR_NONE)
        return "BEHAVIOR_ID_NONE";
    if (id < 0 || id >= BEHAVIOR_REGISTRY_SIZE)
        return nullptr;
    CBehaviorTypeDesc const* desc = s_BehaviorRegistry[id];
    if (desc == nullptr)
        return nullptr;
    return desc->GetName();
}

// Retail: 0x062d1630
CBehavior* __cdecl CreateBehavior(int typeID)
{
    if (typeID < 0 || typeID >= BEHAVIOR_REGISTRY_SIZE)
        return nullptr;
    CBehaviorTypeDesc* desc = s_BehaviorRegistry[typeID];
    if (desc == nullptr)
        return nullptr;
    return desc->CreateBehavior();
}
