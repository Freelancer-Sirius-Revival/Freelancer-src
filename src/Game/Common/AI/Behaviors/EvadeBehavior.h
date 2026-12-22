// A ship evades an attacker or a missile: it dodges or breaks away.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class EvadeBehavior.

#pragma once

#include "Common/Exports.h"
#include "AI/Behavior.h"
#include "AI/Ideas/Idea.h"
#include "AI/Ideas/FaceIdea.h"
#include "AI/Ideas/DodgeIdea.h"
#include "AI/Ideas/BreakAwayIdea.h"
#include "AI/Ideas/DodgeMissileIdea.h"

#include <cstddef>

struct IObjRW;

enum EvadeMode
{
    EVADE_MODE_NONE = 0,
    EVADE_MODE_DODGE = 1,          // m_Dodge
    EVADE_MODE_BREAK = 2,          // m_BreakAway
    EVADE_MODE_BREAK_REVERSE = 3,   // m_BreakAway with BREAK_STYLE_REVERSE
    EVADE_MODE_MISSILE = 4,        // m_DodgeMissile
};

class CEvadeBehavior : public CBehavior  // retail: EvadeBehavior
{
public:
    CEvadeBehavior();
    ~CEvadeBehavior() override;

    CEvadeBehavior(CEvadeBehavior const&) = delete;
    CEvadeBehavior& operator=(CEvadeBehavior const&) = delete;

    bool SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys) override;

    // Chooses the styles at random by the weights of the personality.
    void OnEngage() override;

    void OnDisengage() override;

    int OnEvaluateReadiness(float elapsedTime) override;

    int OnUpdate() override;

    void PostUpdate() override;

    // Without directiveOp the nearest hostile ship is the threat.
    bool OnApplyDirective(pub::AI::CBaseOp const* directiveOp) override;

    void OnObjectLeftSystem(unsigned int leftID) override;

    IObjRW const* GetTarget() override;

    // A DodgeStyle, at random by the weights of the personality.
    int PickDodgeStyle();

private:
    int m_EvadeMode;                  // an EvadeMode
    CDodgeIdea m_Dodge;
    CBreakAwayIdea m_BreakAway;
    CDodgeMissileIdea m_DodgeMissile;
    CFaceIdea m_Face;
    CAfterburnerIdea m_Afterburner;
    BaseWatcher m_EvadedWatcher;      // the threat
    float m_DodgeTime;          // in seconds
    float m_BreakTime;          // in seconds, after m_DodgeTime
    // In seconds.
    float m_Elapsed;
    // The ship breaks away without a dodge.
    bool m_BreakDamageTriggered;
    // Larger angles and another interval, after damage. Stays on until OnDisengage.
    bool m_DodgeMore;
    float m_DodgeConeCos;            // cosine of the largest angle to the threat
    float m_EvadeConeCos;            // cosine of the largest angle to the threat
};
