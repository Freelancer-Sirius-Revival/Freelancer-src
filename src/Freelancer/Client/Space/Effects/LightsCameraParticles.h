// A particle effect in a scene, for Thorn scripts and ships in rooms.

#pragma once

struct VisEffectArch;
struct ICamera;
struct IFxEffect;

struct LightsCameraParticles
{
    // False when Alchemy is missing or does not know the effect. Holds a reference to vis.
    bool Create(VisEffectArch* vis);

    void Destroy();

    // Only when the options for effects and particles are on and the effect is in view.
    void Draw(ICamera* camera);

    IFxEffect* GetEffect() const { return m_Effect; }
    // Releases nothing.
    void Clear()
    {
        m_Effect = nullptr;
        m_Vis = nullptr;
    }

private:
    IFxEffect* m_Effect;
    VisEffectArch* m_Vis;
};
