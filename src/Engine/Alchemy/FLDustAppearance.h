// CFLDustAppearance, the camera-space dust streaks.
//
// Retail: alchemy.dll.

#pragma once

#include "FXBillboardAppearance.h"

namespace AlchemyImpl
{
    // Dust appearance: camera-space streaks from each particle's previous view-space
    // position (PooledDustParticle::LastViewPos) to its current one, faded by how fast
    // the camera moves.
    class CFLDustAppearance final : public CFXBillboardAppearance
    {
    public:
        CFLDustAppearance(const char* primaryIID, const char* factoryName);

        Genresult DACOM_API SpawnParticle(const ParticleSpawn* spawn, float age, float duration) override;
        Genresult DACOM_API UpdateNode(float dt) override;
        Genresult DACOM_API GetBoundingSphere(BoundingSphere* outSphere) override;
        Genresult DACOM_API DrawOrEnqueue() override;

    protected:
        CFXBillboardAppearance* NewNode() const override;
        void FillGeometry() override;

    private:
        float ComputeFade(float cameraStep) const;
        void StoreStreak(const PooledDustParticle* particle, const Vector& viewPos,
                         const TextureFrame& frame);

        Transform m_ViewXform;    // the view transform of the last draw (starts as identity)
        float m_LastDt;           // the last update's dt (starts at 0.05)
        Vector m_LastCameraPos;   // the camera position of the last draw
        float m_LastCameraStep;   // its view-space step length
        float m_Fade;             // ComputeFade of the draw in progress
    };

} // namespace AlchemyImpl
