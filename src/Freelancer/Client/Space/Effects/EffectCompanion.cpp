// The effect companion (an effect, its sound and its light kept as one record) and the game
// object's effect list of companions: insert, remove, sweep, clear, the part detach and the stop
// helper.
//
// EffectCompanion is declared in EffectBase.h, the list in Objects/GameObj.h, the two Cli*
// helpers in CliLauncher.h.
//
// Retail: freelancer.exe, no single file (the list functions follow Effect.cpp's beam effect,
// Init and StopAndClear lie among tradelane.cpp's functions, the list destructors and Erase
// among Gameobj.cpp's; the file of EffectCompanion::Clear is not known).

#include "EffectBase.h"
#include "EffectTypes.h"
#include "Space/Objects/GameObj.h"
#include "CliLauncher.h"
#include "Common/Graphics/GameLight.h"
#include "Common/Graphics/VisEffectArch.h"
#include "Common/Hierarchy.h"
#include "SoundManager/SoundManager.h"

// Retail: 0x004fd480
GameobjEffectList::Entry::Entry(EffectCompanion const& source)
{
    Companion.Init(source.EffectArchetype, source.Effect, source.Sound, source.Light);
}

// Retail: 0x004fcea0
void GameobjEffectList::Insert(EffectCompanion const& companion)
{
    m_Entries.emplace_back(companion);
}

// Retail: 0x004fcef0
bool GameobjEffectList::Remove(EffectCompanion* companion)
{
    for (Entry& entry : m_Entries)
    {
        if (entry.Companion.Effect != companion->Effect || entry.Companion.Sound != companion->Sound ||
            entry.Companion.Light != companion->Light)
            continue;

        entry.Companion.Clear();
        CliEffectCompanionArmStop(companion);
        companion->Clear();
        return true;
    }
    return false;
}

// Helpers local to this file.
namespace
{
    // A particle that is not deactivated, a sound that plays or a light without animation keys.
    bool IsCompanionAlive(EffectCompanion const& companion)
    {
        if (companion.Effect != nullptr && (companion.Effect->EffectFlags & EFFECT_FLAG_DEACTIVATED) == 0)
            return true;
        if (companion.Sound != nullptr && companion.Sound->IsActive())
            return true;
        return companion.Light != nullptr && companion.Light->GetAnim().Keys == nullptr;
    }
} // namespace

// Retail: 0x004fd040
void GameobjEffectList::Sweep()
{
    std::list<Entry>::iterator it = m_Entries.begin();
    while (it != m_Entries.end())
    {
        if (!IsCompanionAlive(it->Companion))
        {
            it = m_Entries.erase(it);
            continue;
        }

        if (it->Companion.Effect != nullptr)
        {
            it->Companion.Effect->EffectFlags |= EFFECT_FLAG_LIVE;
            it->Companion.Effect->LinkToTypeList();
        }
        ++it;
    }
}

// The type filter controls which effects stop. Every entry leaves the list.
// Retail: 0x004fd0d0
void GameobjEffectList::Clear(EffectType effectType)
{
    // With a filter, an effect without an arch or of another type is not stopped, only released.
    for (Entry& entry : m_Entries)
    {
        EffectArch const* const arch = entry.Companion.EffectArchetype;
        if (effectType == EFT_NONE || (arch != nullptr && arch->EffectType == effectType))
            entry.Companion.StopAndClear();
    }
    m_Entries.clear();
}

// Transfer live effects on the detached subtree to the new owner or stop them in place.
// Retail: 0x004fd230
void GameobjEffectList::DetachPart(long partIndex, CClientGameobj* newOwner)
{
    std::list<Entry>::iterator it = m_Entries.begin();
    while (it != m_Entries.end())
    {
        EffectCompanion& companion = it->Companion;

        // The engine instance: the particle's EngineIndex, else the sound's attach handle. An
        // entry with neither, or with INVALID_INSTANCE_INDEX, stays; so does one that holds only
        // a light.
        long instIndex = INVALID_INSTANCE_INDEX;
        if (companion.Effect != nullptr)
            instIndex = companion.Effect->EngineIndex;
        else if (companion.Sound != nullptr)
            instIndex = companion.Sound->GetAttachHandle();
        if (instIndex == INVALID_INSTANCE_INDEX || !IsDescendant(partIndex, instIndex))
        {
            ++it;
            continue;
        }

        if (newOwner != nullptr && IsCompanionAlive(companion))
        {
            newOwner->InsertEffect(&companion);
            if (companion.Effect != nullptr)
                companion.Effect->SetOwner(newOwner);
        }
        else
        {
            companion.StopAndClear();
        }
        it = m_Entries.erase(it);
    }
}

// Retail: 0x00502d90
void EffectCompanion::Clear()
{
    if (Effect != nullptr)
    {
        Effect->Release();
        Effect = nullptr;
    }
    if (Sound != nullptr)
    {
        ISoundSource* const source = Sound;
        source->Release();
        Sound = nullptr;
    }
    if (Light != nullptr)
    {
        Light->Release();
        Light = nullptr;
    }
    EffectArchetype = nullptr;
}

// Retail: 0x005154a0
void EffectCompanion::Init(EffectArch* arch, CEffectBase* particle, ISoundSource* newSound,
                           CGameLight* newLight)
{
    // Sound from the third argument, Effect from the second; then AddRef each non-null one.
    Sound = newSound;
    EffectArchetype = arch;
    Effect = particle;
    Light = newLight;
    if (particle != nullptr)
        particle->AddRef();
    if (newSound != nullptr)
        newSound->AddRef();
    if (newLight != nullptr)
        newLight->AddRef();
}

// The stop sequence, then Clear.
// Retail: 0x00515640
void EffectCompanion::StopAndClear()
{
    CliEffectCompanionArmStop(this);
    Clear();
}

// Retail: 0x005393e0
GameobjEffectList::~GameobjEffectList()
{
    Clear(EFT_NONE);
}

void CliEffectCompanionArmStop(EffectCompanion* companion)
{
    // The effect's own Kill (dispatched): the slot holds a particle, a beam or a
    // CCliEquipLight.
    if (companion->Effect != nullptr)
    {
        companion->Effect->Kill();
    }
    if (companion->Sound != nullptr)
    {
        ISoundSource* const sound = companion->Sound;
        Transform ident;
        TransformSetIdentity(ident);
        sound->SetPose(INVALID_INSTANCE_INDEX, &ident);
        companion->Sound->Stop();
    }
    // AnimDetach, then the light's own disable, the same on a CGameLight and a CCliEquipLight
    // but dispatched.
    if (companion->Light != nullptr)
    {
        CGameLight* const light = companion->Light;
        light->AnimDetach();
        GameLightVirtualDisable(companion->Light);
    }
}
