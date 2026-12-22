// The fuses: CFuse, CFuseAction and FuseDB.
//
// Retail: Common.dll, the Fuse classes.

#include "Common/Fuse.h"

#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "DALib/DALib.h"
#include "DACOM/CallDacomStricmp.h"

#include <algorithm>
#include <cstdlib>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <utility>

// Constants local to this file.
namespace
{
    // Without an "at_t" key. No burn reaches this time.
    float const NO_TRIGGER_TIME = -1.0f;
    // "at_t" without a second value.
    float const NO_RANDOM_RANGE = -1.0f;
    // In seconds, for a "lifetime" that is missing or not above 0. The fuse burns in one update.
    float const SHORTEST_LIFETIME = 0.001f;
    // 1 / 32768, for rand().
    float const RAND_SCALE = 3.0517578125e-05f;
} // namespace

std::list<FixedString<260>> FuseDB::s_FuseINIFiles;

// Retail: 0x062be260
void __cdecl FuseDB::AddFuseINIFile(char const* path)
{
    FixedString<260> stored;
    stored = path;
    s_FuseINIFiles.push_back(stored);
}

// Retail: 0x062be310
void __cdecl FuseDB::Shutdown()
{
    s_FuseINIFiles.clear();
}

// Retail: 0x062bd3d0
CFuseAction::CFuseAction()
    : m_AtT(NO_TRIGGER_TIME)
    , m_AtTEnd(NO_RANDOM_RANGE)
    , m_RefCount(0)
    , m_Triggered(false)
{
}

// Retail: 0x062bd400
CFuseAction::~CFuseAction()
{
}

// Retail: 0x062bee90
int CFuseAction::Load()
{
    ++m_RefCount;
    return m_RefCount;
}

// Retail: 0x062beea0
int CFuseAction::UnLoad()
{
    --m_RefCount;
    return m_RefCount;
}

// Retail: 0x06286e60
bool CFuseAction::IsTriggered() const
{
    return m_Triggered;
}

// Retail: 0x062bd6f0
bool CFuseAction::IsTriggered(unsigned short subObjID) const
{
    if (!m_Triggered)
        return false;
    std::vector<unsigned short>::const_iterator it =
        std::find(m_TriggeredSubObjs.begin(), m_TriggeredSubObjs.end(), subObjID);
    return it != m_TriggeredSubObjs.end();
}

// Retail: 0x062bd730
void CFuseAction::Trigger(unsigned sourceID, unsigned short subObjID)
{
    (void)sourceID;
    m_Triggered = true;
    std::vector<unsigned short>::iterator it =
        std::find(m_TriggeredSubObjs.begin(), m_TriggeredSubObjs.end(), subObjID);
    if (it == m_TriggeredSubObjs.end())
        m_TriggeredSubObjs.push_back(subObjID);
}

// Retail: 0x062bd790
void CFuseAction::UnTrigger(unsigned short subObjID)
{
    std::vector<unsigned short>::iterator it =
        std::find(m_TriggeredSubObjs.begin(), m_TriggeredSubObjs.end(), subObjID);
    if (it != m_TriggeredSubObjs.end())
        m_TriggeredSubObjs.erase(it);
}

// Retail: 0x062bd430
bool CFuseAction::ShouldRandomize() const
{
    return m_AtTEnd != NO_RANDOM_RANGE;
}

// Retail: 0x062bef20
float CFuseAction::Randomize()
{
    float const begin = m_AtT;
    float const end = m_AtTEnd;
    int const roll = rand();
    m_AtTEnd = NO_RANDOM_RANGE;
    double const scaled = (double)roll * RAND_SCALE;
    double const span = (double)end - begin;
    m_AtT = (float)(scaled * span + begin);
    return m_AtT;
}

// Retail: 0x062bd450
float CFuseAction::GetTriggerTime() const
{
    return m_AtT;
}

// Retail: 0x062beeb0
void CFuseAction::CopyArchProperties(CFuseAction const& other)
{
    m_AtT = other.m_AtT;
    m_AtTEnd = other.m_AtTEnd;
}

// Retail: 0x062beed0
bool CFuseAction::ReadFuseActionValue(INIReader& reader)
{
    // A second value of "at_t" makes a random range.
    if (!reader.IsValue("at_t"))
        return false;
    m_AtT = reader.GetValueFloat(0);
    if (!reader.IsValueEmpty(1))
        m_AtTEnd = reader.GetValueFloat(1);
    return true;
}

// Retail: 0x062bd020
CFuse::CFuse(IDString const& nicknameIn, float lifetimeIn)
    : m_Nickname(nicknameIn)
    , m_LifetimeSec(lifetimeIn)
    , m_DeathFuse(false)
    , m_NeedsRandomize(false)
{
}

// Retail: 0x062bd960
CFuse::CFuse(CFuse const& other)
    : m_Nickname(other.m_Nickname)
    , m_LifetimeSec(other.m_LifetimeSec)
    , m_DeathFuse(other.m_DeathFuse)
    , m_NeedsRandomize(other.m_NeedsRandomize)
{
    // The burns are not copied.
    for (auto const& [time, action] : other.m_Actions)
    {
        CFuseAction* clone = action->Clone();
        m_Actions.insert(std::pair<float const, CFuseAction*>(time, clone));
    }
}

// Retail: 0x062bd7e0
CFuse::~CFuse()
{
    for (auto const& [time, action] : m_Actions)
    {
        delete action;
    }
}

// Retail: 0x062bd100
CFuse& CFuse::operator=(CFuse const& other)
{
    // The actions are shared with other, not copied.
    m_Nickname = other.m_Nickname;
    m_LifetimeSec = other.m_LifetimeSec;
    m_DeathFuse = other.m_DeathFuse;
    if (&m_Actions != &other.m_Actions)
        m_Actions = other.m_Actions;
    m_NeedsRandomize = other.m_NeedsRandomize;
    if (&m_Burns != &other.m_Burns)
        m_Burns = other.m_Burns;
    return *this;
}

// Retail: 0x062bdb80
void CFuse::FreeActions()
{
    for (auto const& [time, action] : m_Actions)
    {
        delete action;
    }
    m_Actions.clear();
}

// Retail: 0x062bdc50
bool CFuse::ReadFuseValues(INIReader& reader)
{
    FreeActions();
    m_Nickname.Clear();
    m_LifetimeSec = FUSE_NO_LIFETIME;
    m_DeathFuse = false;
    while (reader.ReadValue())
    {
        if (reader.IsValue("name"))
            m_Nickname.ID = CreateNicknameID(reader.GetValueString());
        else if (reader.IsValue("lifetime"))
            m_LifetimeSec = reader.GetValueFloat(0);
        else if (reader.IsValue("death_fuse"))
            m_DeathFuse = reader.GetValueBool(0);
    }

    // Without a lifetime above 0 the burn position is undefined or moves backwards.
    if (!(m_LifetimeSec > 0.0f))
    {
        g_Fdump(FDUMP_ERROR,
                "%s(%d) : *** ERROR: %s: [fuse] %s has the lifetime %g, which is not above 0; the "
                "fuse burns at once\n",
                __FILE__, __LINE__, reader.GetFileName(), m_Nickname.GetLogString(),
                (double)m_LifetimeSec);
        m_LifetimeSec = SHORTEST_LIFETIME;
    }
    return true;
}

// Retail: 0x062bd0f0
bool CFuse::IsBurning() const
{
    return !m_Burns.empty();
}

// Retail: 0x062bdcf0
bool CFuse::IsSpent() const
{
    for (FuseBurn const& burn : m_Burns)
    {
        if (burn.Lower <= 0.0f && burn.Upper >= 1.0f)
            return true;
    }
    return false;
}

// Retail: 0x062bdd30
bool CFuse::IsSpentAt(float t) const
{
    if (!(t >= 0.0f))
        return false;
    if (!(t <= 1.0f))
        return false;
    for (FuseBurn const& burn : m_Burns)
    {
        if (burn.Lower <= t && t <= burn.Upper)
            return true;
    }
    return false;
}

// Retail: 0x062bdd90
bool CFuse::IgniteAt(unsigned sourceID, unsigned short subObjID, float atTIn)
{
    for (FuseBurn const& burn : m_Burns)
    {
        if (burn.SubObjID == subObjID && burn.IgniteT == atTIn)
            return false;
    }
    FuseBurn newBurn;
    newBurn.SourceID = sourceID;
    newBurn.SubObjID = subObjID;
    newBurn.IgniteT = atTIn;
    newBurn.Lower = atTIn;
    newBurn.Upper = atTIn;
    m_Burns.push_back(newBurn);
    return true;
}

// Retail: 0x062bde40
void CFuse::Burn(float dt)
{
    // First all burns grow, then each burn triggers the actions it has reached, once for its
    // sub-object. The step is rounded to float.
    if (m_Burns.empty())
        return;
    float const step = (float)((double)dt / m_LifetimeSec);

    for (FuseBurn& burn : m_Burns)
    {
        double const lowerX = (double)burn.Lower - step;
        burn.Lower = (lowerX < 0.0) ? 0.0f : (float)lowerX;
        double const upperX = (double)step + burn.Upper;
        burn.Upper = (upperX > 1.0) ? 1.0f : (float)upperX;
    }

    for (std::list<FuseBurn>::iterator it = m_Burns.begin(); it != m_Burns.end(); ++it)
    {
        FuseBurn const& burn = *it;
        // Lit at a time outside 0..1.
        if (burn.Lower > burn.Upper)
            continue;
        std::multimap<float, CFuseAction*>::iterator first = m_Actions.lower_bound(burn.Lower);
        std::multimap<float, CFuseAction*>::iterator last = m_Actions.upper_bound(burn.Upper);
        for (std::multimap<float, CFuseAction*>::iterator actionIt = first; actionIt != last;
             ++actionIt)
        {
            CFuseAction* action = actionIt->second;
            if (!action->IsTriggered(burn.SubObjID))
                action->Trigger(burn.SourceID, burn.SubObjID);
        }
    }
}

// Retail: 0x062bdf50
bool CFuse::UnBurn(unsigned short subObjID, float atTIn)
{
    // The burn is removed first, because an ignite_fuse action can lead back to this fuse. The
    // inner call then finds no burn.
    for (std::list<FuseBurn>::iterator it = m_Burns.begin(); it != m_Burns.end(); ++it)
    {
        if (it->SubObjID != subObjID || !(it->IgniteT == atTIn))
            continue;

        FuseBurn const burn = *it;
        m_Burns.erase(it);
        if (burn.Lower > burn.Upper)
            return true;

        std::multimap<float, CFuseAction*>::iterator first = m_Actions.lower_bound(burn.Lower);
        std::multimap<float, CFuseAction*>::iterator last = m_Actions.upper_bound(burn.Upper);
        for (std::multimap<float, CFuseAction*>::iterator actionIt = first; actionIt != last;
             ++actionIt)
        {
            CFuseAction* action = actionIt->second;
            if (action->IsTriggered())
                action->UnTrigger(burn.SubObjID);
        }
        return true;
    }
    return false;
}

// Retail: 0x062be040
void CFuse::Load() const
{
    for (auto const& [time, action] : m_Actions)
        action->Load();
}

// Retail: 0x062be070
void CFuse::UnLoad() const
{
    for (auto const& [time, action] : m_Actions)
        action->UnLoad();
}

// Retail: 0x062be0a0
void CFuse::RandomizeActions()
{
    // An action with a random range moves to its new time in the map.
    if (!m_NeedsRandomize)
        return;

    std::multimap<float, CFuseAction*>::iterator it = m_Actions.begin();
    while (it != m_Actions.end())
    {
        CFuseAction* action = it->second;
        if (action->ShouldRandomize())
        {
            it = m_Actions.erase(it);
            action->Randomize();
            m_Actions.insert(std::pair<float const, CFuseAction*>(action->GetTriggerTime(), action));
        }
        else
        {
            ++it;
        }
    }
    m_NeedsRandomize = false;
}

// Retail: 0x062be240
bool CFuse::OverrideLifetime(float newLifetime)
{
    if (!m_Burns.empty())
        return false;
    m_LifetimeSec = newLifetime;
    return true;
}

// For the other modules, see Fuse.h.
template class COMMON_API std::vector<unsigned short>;
