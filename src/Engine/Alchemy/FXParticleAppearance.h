// CFXParticleAppearance, whose particles are effects themselves.
//
// Retail: alchemy.dll.

#pragma once

#include "GenericFXObjectBase.h"

namespace AlchemyImpl
{
    // A particle of the pool POOL_PARTICLE. It holds references to its life effect, which starts
    // with the particle, and to its death effect, which starts when the particle's life is over.
    struct ParticleAppRecord : PooledParticle
    {
        Quaternion BlendQuat;   // the smoothed orientation
        Quaternion VelQuat;     // the orientation along the velocity
        float Blend;
        IFxEffect* LifeEffect;
        IFxEffect* DeathEffect;
    };

    // Draws nothing itself: every particle is an effect.
    class CFXParticleAppearance final : public CGenericFXObjectBase
    {
    public:
        CFXParticleAppearance();

        Genresult DACOM_API ComposeNodeTransform(float dt, const Transform* parent) override;
        Genresult DACOM_API UpdateNode(float dt) override;
        Genresult DACOM_API SetNodeOuterTime(float outerTime) override;
        Genresult DACOM_API SetNodeLODInput(float lodInput) override;
        Genresult DACOM_API GetBoundingSphere(BoundingSphere* outSphere) override;
        Genresult DACOM_API SpawnParticle(const ParticleSpawn* spawn, float age, float duration) override;

        Genresult DACOM_API GetQueuedVertCount(unsigned long* out) override;
        Genresult DACOM_API GetQueuedIndexCount(unsigned long* out) override;

        Genresult DACOM_API CloneNode(IDAComponent** out) override;

    protected:
        void CreatePropertySet() override;

    private:
        void SetChildValue(Genresult (DACOM_API IFxEffect::*method)(float), float value);

        CFXParticleAppearancePropertySet* ParticleProps() const
        {
            return static_cast<CFXParticleAppearancePropertySet*>(m_PropertySet);
        }

        // Moves the particle and passes its transform to the life effect.
        void IntegrateRecord(PooledParticle* record, float dt);
        // Gives a new effect the outer time and the LOD input of this node.
        void PassLevels(IFxEffect* effect) const;
        // Removes a particle with its effects. Returns the next one.
        PooledParticle* EraseRecord(PooledParticle* record);
    };

} // namespace AlchemyImpl
