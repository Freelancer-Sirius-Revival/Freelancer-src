// CMissionPlayer, the mission's record of one player: its objective list and the sends of the
// objectives to the client (pub::Player::SetMissionObjectives).
//
// Retail: Content.dll.

#include "MissionObject.h"

#include "Core/ContentPlayerState.h"
#include "Server/Pub.h"
#include "Resources/StringIDs.h"

#include <vector>

CMissionPlayer::CMissionPlayer(GameClientID playerID, CMissionObject* mission)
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
bool CMissionPlayer::GetForceResendObjectives() const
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
    if (m_Mission->GetPlayerState() == nullptr)
        return;
    ContentControllerID liveMission = PlayerState->GetLiveMission();
    if (liveMission != m_Mission->ControllerID && liveMission != NO_CONTROLLER_ID)
        return;

    m_Mission->ObjectiveResendTimer = 0.0f;

    unsigned int count = 0;
    for (CMissionObjective* objective : m_Objectives.GetObjectives())
    {
        if (objective->Hidden)
            continue;
        if (objective->BuildDescription())
            ++count;
    }

    if (count == 0)
    {
        pub::Player::SetMissionObjectives(m_PlayerID, m_Mission->ControllerID, nullptr, 0,
                                          m_Mission->MissionTitle, m_Mission->MissionType,
                                          m_Mission->MissionOffer);
        return;
    }

    std::vector<pub::Player::MissionObjective> sent(count);
    for (unsigned int slot = 0; slot < count; ++slot)
        sent[slot].Type = NN_OBJECTIVE_ACTIVE;
    unsigned int index = 0;
    for (CMissionObjective* objective : m_Objectives.GetObjectives())
    {
        if (objective->Hidden)
        {
            objective->Index = -1;
            continue;
        }
        if (!m_ForceResendObjectives && (objective->Objective.Type & OBJECTIVE_REQUEST_PENDING) != 0)
        {
            bool known = false;
            for (CMissionObjective const* keptObjective : m_SentObjectives.GetObjectives())
            {
                if (keptObjective->IsSame(objective))
                {
                    known = true;
                    break;
                }
            }
            if (known)
            {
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

    pub::Player::SetMissionObjectives(m_PlayerID, m_Mission->ControllerID, sent.data(), count,
                                      m_Mission->MissionTitle, m_Mission->MissionType,
                                      m_Mission->MissionOffer);
}

// Retail: 0x06f1cea0
void CMissionPlayer::ClearObjectives()
{
    m_Objectives.Clear();
}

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
