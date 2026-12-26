// The objects for the PSYS entities of a Thorn script.
//
// Retail: freelancer.exe, Client\GF\ScriptPsys.cpp.

#pragma once

// A CThornPsys plays a [VisEffect]. A CThornPlayerEnginePsys starts and stops the engine effects of
// the player's ship ("PlayerShipEngines").

#include "EngBase/IEngineInstance.h"
#include "Common/Csys.h"
#include "ThornComponent.h"
#include "Space/Effects/LightsCameraParticles.h"

struct VisEffectArch;

struct CThornPsys : CThornComponent
{
    CThornPsys(const Csys& scriptFrame, GFScript* owner, const ThornEntitySnap* desc);

    // Logs an error when no [VisEffect] has the name.
    void BindVisEffect(const char* effectName);

    Genresult DACOM_API SetTransform(const Transform* transform12) override;
    Genresult DACOM_API GetTransform(Transform* outTransform12) override;

    Genresult DACOM_API SetPosition(const Vector* position) override;
    Genresult DACOM_API SetOrientation(const Matrix* orient9) override;
    Genresult DACOM_API GetPosition(Vector* outPosition) override;
    Genresult DACOM_API GetOrientation(Matrix* outOrient9) override;

    Genresult DACOM_API Start() override;
    Genresult DACOM_API StopEffect() override;
    Genresult DACOM_API Tick(int deltaMs) override;
    Genresult DACOM_API SetSparam(float value) override;
    Genresult DACOM_API GetSparam(float* outValue) override;

    void Stop() override;
    InstanceIndex GetEngineInstance() const override;
    void DrawEffects(ICamera* camera) override;

private:
    LightsCameraParticles m_Particles;
    VisEffectArch* m_Vis;              // counted reference
    Csys m_Local;                       // relative to the world; the script frame is not used
    float m_Sparam;
};

struct CThornPlayerEnginePsys : CThornComponent
{
    CThornPlayerEnginePsys(const Csys& scriptFrame, GFScript* owner,
                           const ThornEntitySnap* desc);

    Genresult DACOM_API Start() override;
    Genresult DACOM_API StopEffect() override;
    Genresult DACOM_API SetSparam(float value) override;
    Genresult DACOM_API GetSparam(float* outValue) override;

    void Stop() override;
    InstanceIndex GetEngineInstance() const override;

private:
    float m_Sparam;
};
