// CFLDustAppearance, streaks of dust near the camera.
//
// Retail: alchemy.dll.

#pragma once

#include "FXBillboardAppearance.h"

namespace AlchemyImpl
{
    // Draws a streak from the position of each particle in camera space at the last draw to its
    // present one. The streaks fade with the speed of the camera.
    class CFLDustAppearance final : public CFXBillboardAppearance
    {
    public:
        CFLDustAppearance();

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

        Transform m_ViewXform;    // the view transform of the last draw
        float m_LastDt;           // the dt of the last update
        Vector m_LastCameraPos;   // the position of the camera at the last draw
        float m_LastCameraStep;   // how far the camera moved up to the last draw
        float m_Fade;
    };

} // namespace AlchemyImpl
