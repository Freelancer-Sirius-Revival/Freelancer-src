// CMissionPlayer, the mission's record of one player: its objective list and the sends of the
// objectives to the client (pub::Player::SetMissionObjectives).
//
// Retail: Content.dll.

#include "MissionObject.h"

#include "Core/ContentPlayerState.h"
#include "Server/Pub.h"
#include "Resources/StringIDs.h"

// ---------------------------------------------------------------------------------------
// CMissionPlayer
// ---------------------------------------------------------------------------------------

CMissionPlayer::CMissionPlayer(unsigned int playerID, CMissionObject* mission)
    : m_PlayerID(playerID)
    , m_Mission(mission)
    , PlayerState(FindContentPlayerState(playerID))
    , m_TradelanePathChecked(false)
    , m_ForceResendObjectives(false)
{
    m_Objectives.Owner = this;
}

// Retail: 0x06f1cd40
CMissionPlayer::~CMissionPlayer()
{
    m_SentObjectives.Clear();
}

// Turning off forced resends also discards the copies used to detect repeated objectives.
// Retail: 0x06f1d3d0
void CMissionPlayer::SetForceResendObjectives(bool value)
{
    m_ForceResendObjectives = value;
    if (value)
        return;
    m_SentObjectives.Clear();
}

// Retail: 0x06f1d420
bool CMissionPlayer::GetForceResendObjectives()
{
    return m_ForceResendObjectives;
}

// Send the visible objectives in list order. Unless forced, compare pending objectives
// with earlier copies to suppress repeated requests.
// Retail: 0x06f1d110
void CMissionPlayer::SendObjectives()
{
    // The player's live mission must be this one or none.
    if (m_Mission == nullptr)
        return;
    if (FindContentPlayerState(m_Mission->PlayerID) == nullptr)
        return;
    unsigned int liveMission = PlayerState->GetLiveMission();
    if (liveMission != m_Mission->ControllerID && liveMission != 0)
        return;

    m_Mission->ObjectiveResendTimer = 0.0f;

    // Visible objectives whose BuildDescription succeeds.
    unsigned int count = 0;
    std::list<CMissionObjective*>::const_iterator it = m_Objectives.GetObjectives().begin();
    for (; it != m_Objectives.GetObjectives().end(); ++it)
    {
        if ((*it)->Hidden)
            continue;
        if ((*it)->BuildDescription())
            ++count;
    }

    if (count == 0)
    {
        pub::Player::SetMissionObjectives(m_PlayerID, m_Mission->ControllerID, nullptr, 0,
                                          m_Mission->MissionTitle, m_Mission->MissionType,
                                          m_Mission->MissionOffer);
        return;
    }

    // Every element starts active. The fill loop below writes one entry per visible objective
    // without the BuildDescription test, so it would write past the array if a
    // BuildDescription failed above (every override returns true).
    pub::Player::MissionObjective* sent = new pub::Player::MissionObjective[count];
    for (unsigned int slot = 0; slot < count; ++slot)
        sent[slot].Type = NN_OBJECTIVE_ACTIVE;
    unsigned int index = 0;
    it = m_Objectives.GetObjectives().begin();
    for (; it != m_Objectives.GetObjectives().end(); ++it)
    {
        CMissionObjective* objective = *it;
        if (objective->Hidden)
        {
            objective->Index = -1;
            continue;
        }
        if (!m_ForceResendObjectives && (objective->Objective.Type & OBJECTIVE_REQUEST_PENDING) != 0)
        {
            // Already sent (IsSame on a kept clone)?
            bool known = false;
            std::list<CMissionObjective*>::const_iterator keptIt = m_SentObjectives.GetObjectives().begin();
            for (; keptIt != m_SentObjectives.GetObjectives().end(); ++keptIt)
            {
                if ((*keptIt)->IsSame(objective))
                {
                    known = true;
                    break;
                }
            }
            if (known)
            {
                // Clear OBJECTIVE_KEEP_REQUESTS if set; else the history request, and then
                // OBJECTIVE_KEEP_PENDING if set, otherwise the pending request.
                unsigned int type = objective->Objective.Type;
                if ((type & OBJECTIVE_KEEP_REQUESTS) != 0)
                {
                    objective->Objective.Type = type & ~(unsigned int)OBJECTIVE_KEEP_REQUESTS;
                }
                else
                {
                    if ((type & OBJECTIVE_REQUEST_HISTORY) != 0)
                        objective->Objective.Type = type & ~(unsigned int)OBJECTIVE_REQUEST_HISTORY;
                    type = objective->Objective.Type;
                    if ((type & OBJECTIVE_KEEP_PENDING) != 0)
                        objective->Objective.Type = type & ~(unsigned int)OBJECTIVE_KEEP_PENDING;
                    else
                        objective->Objective.Type = type & ~(unsigned int)OBJECTIVE_REQUEST_PENDING;
                }
            }
            else
            {
                // Keep a clone in m_SentObjectives.
                objective->Objective.Type &= ~(unsigned int)OBJECTIVE_KEEP_PENDING;
                CMissionObjective* kept = objective->Clone();
                m_SentObjectives.PushBack(kept);
            }
        }
        if (objective->IDs == IDS_BLANK)
            objective->Objective.Type =
                (objective->Objective.Type & OBJECTIVE_REQUEST_RESET) | OBJECTIVE_STATE_NO_NUMBER;
        objective->Index = (int)index;
        sent[index].Type = objective->Objective.Type;
        sent[index].Description = objective->Objective.Description;
        ++index;
    }

    pub::Player::SetMissionObjectives(m_PlayerID, m_Mission->ControllerID, sent, count,
                                      m_Mission->MissionTitle, m_Mission->MissionType,
                                      m_Mission->MissionOffer);
    delete[] sent;
}

// Retail: 0x06f1cea0
void CMissionPlayer::ClearObjectives()
{
    m_Objectives.Clear();
}

// temp is destroyed before backup; both delete their elements.
// Retail: 0x06f1cee0
void CMissionPlayer::SendPlaceholderObjective()
{
    MissionOwnedObjectiveList backup(m_Objectives);
    MissionOwnedObjectiveList temp;

    CMissionObjective* placeholder = nullptr;
    CreateMissionObjective(NNOBJ_TEXT, m_Mission, &placeholder);
    if (placeholder != nullptr)
        temp.PushBack(placeholder);
    placeholder->Objective.Type = OBJECTIVE_REQUEST_RESET | OBJECTIVE_STATE_NO_NUMBER;

    m_Objectives = temp;
    SendObjectives();
    m_Objectives = backup;
}
