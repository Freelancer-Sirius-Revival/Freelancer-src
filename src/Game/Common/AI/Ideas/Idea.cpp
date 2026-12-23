// The base of the ideas, the small ideas and the choice of a direction.
//
// Declared in Idea.h.
//
// Retail: Common.dll, class BaseIdea and its subclasses.

#include "Idea.h"
#include "Common/AISteer.h"
#include "AI/Behavior.h"
#include "Common/Equip.h"
#include "Common/Csys.h"
#include "Common/IObjInspectImpl.h"
#include "Common/PathfindManager.h"
#include "Common/SystemManager.h"
#include "X86Math/X86Math.h"

#include <cmath>
#include <cstdlib>
#include <cstring>
#include "AI/AISteerInternal.h"

CBaseIdea::CBaseIdea()
    : m_Object(nullptr)
    , m_Handle(nullptr)
    , m_Context(nullptr)
{
}

// Retail: 0x062d7920
bool CBaseIdea::SetContext(IObjRW* object, SystemManager* handle, IBehaviorManager* context)
{
    if (object == nullptr || handle == nullptr)
    {
        return false;
    }

    m_Handle = handle;
    m_Context = context;
    m_Object = object;
    return true;
}

// Retail: 0x062d4e50
void CBaseIdea::PublishTargetID(unsigned int id)
{
    m_Context->GetPathfind()->SetAvoidExcludeID((int)id);
}

bool CBaseIdea::SteerOutOfZone()
{
    Vector wayOut;
    if (m_Context->GetPathfind()->GetUserZoneApproachDirection(&wayOut) != 0)
        return false;

    Matrix const& shipRotation = m_Handle->SelfTarget.Iface->GetTransform().rotation;
    Matrix frame;
    BuildOrientationBasis(frame, shipRotation, wayOut, nullptr);

    float const SPREAD_ANGLE = PI_FLOAT / 16.0f;
    Matrix spread;
    BuildRandomSpreadFrame(spread, frame, SPREAD_ANGLE, 0.0f);

    float turnAngle = 0.0f;
    Vector turn = TurnHelper::GetAngularThrottle(shipRotation, spread, &turnAngle);

    Vector command{ 0.0f, 0.0f, 0.0f };
    if (turnAngle > SPREAD_ANGLE)
    {
        Vector const up = m_Context->GetShipUpDirection();
        ComputeBankedSteeringFrame(&m_Handle->SelfTarget, up, spread, turn, BANK_VECTOR_WORLD);
        command = turn;
    }

    m_Handle->Thrust.SetAxisThrottle(command);
    m_Handle->Thrust.SetThrottle(1.0f, THROTTLE_MODE_ENGINE);
    return true;
}

CStopIdea::CStopIdea()
    : CBaseIdea()
{
}

// Retail: 0x062d76a0
bool CStopIdea::SetContext(IObjRW* /*object*/, SystemManager* /*handle*/,
                           IBehaviorManager* /*context*/)
{
    return true;
}

// Retail: 0x0632b010
int CStopIdea::Update(float /*deltaTime*/)
{
    return IDEA_RESULT_RUNNING;
}

// Retail: 0x062da500
CAfterburnerIdea::CAfterburnerIdea()
    : CBaseIdea()
{
}

// Retail: 0x062da520
int CAfterburnerIdea::Update(float /*deltaTime*/)
{
    if (m_Object == nullptr)
    {
        return IDEA_RESULT_NO_TARGET;
    }

    m_Handle->Thrust.SetThrustersActive(true);
    m_Handle->Thrust.SetThrottle(1.0f, THROTTLE_MODE_ENGINE);

    return IDEA_RESULT_RUNNING;
}

// Retail: 0x062da570
void CAfterburnerIdea::Commit()
{
    m_Handle->Thrust.SetThrustersActive(false);
}

// Retail: 0x062d9b10
CIdleIdea::CIdleIdea()
    : CBaseIdea()
{
}

// Retail: 0x062d9b30
int CIdleIdea::Update(float /*deltaTime*/)
{
    if (m_Object == nullptr)
        return IDEA_RESULT_NO_TARGET;

    ThrustManager* const thrust = &m_Handle->Thrust;
    thrust->SetThrottle(0.0f, THROTTLE_MODE_CRUISE);
    thrust->SetThrottle(0.0f, THROTTLE_MODE_ENGINE);
    Vector const zero = {0.0f, 0.0f, 0.0f};
    thrust->SetAxisThrottle(zero);
    thrust->SetNudgeDirection(zero);
    thrust->SetStrafeDir(STRAFE_NONE);
    thrust->SetThrustersActive(false);
    return IDEA_RESULT_RUNNING;
}

DirectionPicker::DirectionPicker()
    : LastDirection(0)
    , WeightLeft(1.0f)
    , WeightRight(1.0f)
    , WeightUp(1.0f)
    , WeightDown(1.0f)
    , Watcher()
    , AlongWatchedHeading(false)
{
}

// Retail: 0x062d88e0
void DirectionPicker::SetWatchObject(IObjRW const* object)
{
    Watcher.Set(object);
    AlongWatchedHeading = true;
}

// Retail: 0x062d76b0
void DirectionPicker::SetWeights(float left, float right, float up, float down)
{
    WeightLeft = left;
    WeightRight = right;
    WeightUp = up;
    WeightDown = down;
}

// The last direction does not come again, unless it was DODGE_DIR_DOWN and all other weights are 0.
// Retail: 0x062d76d0
int GenericWeightedPick(DirectionPicker& picker)
{
    int const lastDirection = picker.LastDirection;
    float const left = (lastDirection == DODGE_DIR_LEFT) ? 0.0f : picker.WeightLeft;
    float const right = (lastDirection == DODGE_DIR_RIGHT) ? 0.0f : picker.WeightRight;
    float const up = (lastDirection == DODGE_DIR_UP) ? 0.0f : picker.WeightUp;
    float const down = (lastDirection == DODGE_DIR_DOWN) ? 0.0f : picker.WeightDown;

    double const draw = ((double)rand() * ((((double)down + up) + right) + left)) * (1.0 / 32768.0);

    int direction;
    if (draw < left)
        direction = DODGE_DIR_LEFT;
    else if (draw < (double)right + left)
        direction = DODGE_DIR_RIGHT;
    else if (draw < ((double)up + right) + left)
        direction = DODGE_DIR_UP;
    else
        direction = DODGE_DIR_DOWN;

    picker.LastDirection = direction;
    return direction;
}
