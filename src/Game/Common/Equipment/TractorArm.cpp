// TractorArm.
// Retail: Common.dll, class TractorArm (CETractor).

#include "Common/Equip.h"
#include "Common/UtilityEquip.h"
#include "Common/Object.h"
#include "Common/Loot.h"
#include "Common/Archetype.h"

#include <cmath>
#include <cstddef>

// Helpers local to this file.
namespace
{
    const CWatchable* LootWatchable(const CLoot* target)
    {
        if (target == nullptr)
            return nullptr;
        return &target->GetSelfWatchable();
    }
} // namespace

// Retail: 0x0629db80
TractorArm::TractorArm(CETractor* ownerTractor)
    : Owner(ownerTractor)
    , State(MODE_OFF)
    , PullOffset{0.0f, 0.0f, 0.0f}
    , Timer(0.0f)
    , ErrorCode(TRACTOR_OK)
{
}

// Retail: 0x0629dbd0
TractorArm::~TractorArm()
{
}

// Retail: 0x0629d870
CLoot* TractorArm::GetTarget() const
{
    return static_cast<CLoot*>(CSimple::FromSelfWatchable(TargetWatch.Target()));
}

// Retail: 0x0629ded0
void TractorArm::SetTarget(const CLoot* target)
{
    TargetWatch.Set(LootWatchable(target));
    PullOffset = Vector{0.0f, 0.0f, 0.0f};
    Timer = 0.0f;
    ErrorCode = TRACTOR_OK;
    State = MODE_REACHING;
}

// Retail: 0x0629dea0
void TractorArm::TurnOff()
{
    TargetWatch.Set(nullptr);
    State = MODE_OFF;
    PullOffset = Vector{0.0f, 0.0f, 0.0f};
    Timer = 0.0f;
    ErrorCode = TRACTOR_OK;
}

// Listeners read ErrorCode, so TurnOff comes after the event.
// Retail: 0x0629dc40
void TractorArm::Update(float dt)
{
    // The tip moves towards the target with ReachSpeed. At the target the arm waits for
    // ACQUIRE_DELAY.
    if (State == MODE_OFF)
        return;

    const CLoot* target = GetTarget();
    const TractorFailureCode code = Owner->VerifyTarget(target);
    if (code != TRACTOR_OK)
    {
        ErrorCode = code;
        Owner->Notify(INotify::TRACTOR_ARM_FAILED, this);
        TurnOff();
        return;
    }

    if (State == MODE_REACHING)
    {
        const Vector sourcePos = Owner->GetSourcePos();
        const Vector candidate{sourcePos.x + PullOffset.x, sourcePos.y + PullOffset.y,
                                sourcePos.z + PullOffset.z};
        const Vector delta{target->GetPosition().x - candidate.x, target->GetPosition().y - candidate.y,
                            target->GetPosition().z - candidate.z};

        const double dx = delta.x;
        const double dy = (double)target->GetPosition().y - candidate.y;
        const double dz = delta.z;
        const double maxStep = (double)dt * static_cast<const Archetype::CTractorArchetype*>(Owner->EquipArch())->ReachSpeed;
        const double distSq = dz * dz + dy * dy + dx * dx;
        if (distSq > maxStep * maxStep)
        {
            const double frac = maxStep / sqrt(distSq);
            const float stepY = (float)(dy * frac);
            const float stepZ = (float)(dz * frac);
            PullOffset.x = (float)(dx * frac + PullOffset.x);
            PullOffset.y = stepY + PullOffset.y;
            PullOffset.z = stepZ + PullOffset.z;
            return;
        }

        PullOffset.x = target->GetPosition().x - sourcePos.x;
        PullOffset.y = target->GetPosition().y - sourcePos.y;
        PullOffset.z = target->GetPosition().z - sourcePos.z;
        Owner->Notify(INotify::TRACTOR_ARM_REACHED_TARGET, this);
        State = MODE_HOLDING;
        Timer = ACQUIRE_DELAY;
        return;
    }

    if (State == MODE_HOLDING)
    {
        Timer -= dt;
        if (Timer < 0.0f)
            Owner->Notify(INotify::TRACTOR_ARM_ACQUIRE_TIME_UP, this);
    }
}

// Retail: 0x0629df10
Vector TractorArm::GetTipPos() const
{
    if (State == MODE_REACHING)
    {
        const Vector source = Owner->GetSourcePos();
        return Vector{source.x + PullOffset.x, source.y + PullOffset.y, source.z + PullOffset.z};
    }

    if (State == MODE_HOLDING)
    {
        const CLoot* target = GetTarget();
        if (target != nullptr)
            return target->GetPosition();
    }

    return Owner->GetSourcePos();
}

const float TractorArm::ACQUIRE_DELAY = 1.0f;
const float TractorArm::GRAB_TOLERANCE_SQUARED = 1.0f;
