// The three generic emitters (CFXConeEmitter, CFXCubeEmitter, CFXSphereEmitter): their property
// sets, the shared emitter base CFXEmitterBase (lifetime and particle spawning) and the
// per-shape samplers.
//
// Retail: alchemy.dll.

#pragma once

#include "GenericFXObjectBase.h"

// Each emitter is one CGenericFXObjectBase-derived class.
//
// Per frame: CAlchemy::UpdateNodes calls IGenericFx::UpdateNode on every node. For an
// emitter that is the per-type update: evaluate the shape properties at (outer time,
// dt + age), cache them, then run the shared emitter body CFXEmitterBase::UpdateEmitter,
// which ticks the lifetime and spawns particles through the per-type sampler
// (EmitParticle below).
//
// Properties live in the emitter's property set (made by CreatePropertySet and shared
// with clones): the emitter part built by CFXEmitterPropertySet and the shape part by the
// per-type set. Every value but InitialParticles is a ramp with a default key, evaluated
// by the update. The sets below hold them; the reader fills the ramps in place through
// the getters.
namespace AlchemyImpl
{
    // The emitter part of every emitter's property set; the values after each member are
    // its property name and default.
    class CFXEmitterPropertySet : public CFXNodePropertySet
    {
    public:
        CFXEmitterPropertySet();
        ~CFXEmitterPropertySet() override;

        // Emitter_InitialParticles (int), Emitter_LODCurve, the six animated ramps, and
        // the enumeration (the base rows, then the emitter rows).
        Genresult DACOM_API GetPropInt(unsigned long hash, unsigned long* out) override;
        Genresult DACOM_API SetPropInt(unsigned long hash, unsigned long value) override;
        Genresult DACOM_API GetPropSingleRampRamp(unsigned long hash,
                                                  INestedSingleRamp** out) override;
        Genresult DACOM_API GetPropAnimatedSingleRamp(unsigned long hash,
                                                      INestedSingleRamp** out) override;
        int DACOM_API EnumerateProps(NodePropertyRowCallback callback, void* context) override;

        INestedSingleRamp* FrequencyRamp;       // Emitter_Frequency, 100
        INestedSingleRamp* MaxParticlesRamp;     // Emitter_MaxParticles, 10000
        INestedSingleRamp* InitLifeSpanRamp;     // Emitter_InitLifeSpan, 2
        INestedSingleRamp* PressureRamp;         // Emitter_Pressure, 10
        INestedSingleRamp* EmitCountRamp;        // Emitter_EmitCount, 0
        INestedSingleRamp* VelocityApproachRamp; // Emitter_VelocityApproach, 0
        unsigned long InitialParticles;          // Emitter_InitialParticles, 0
        INestedSingleRamp* LODCurveRamp;         // Emitter_LODCurve (single-ramp ramp), 1
    };

    // The cone emitter's property set.
    class CFXConeEmitterPropertySet final : public CFXEmitterPropertySet
    {
    public:
        CFXConeEmitterPropertySet();
        ~CFXConeEmitterPropertySet() override;

        // The four shape ramps, else the emitter set's; the enumeration adds the cone rows
        // after the emitter rows.
        Genresult DACOM_API GetPropAnimatedSingleRamp(unsigned long hash,
                                                      INestedSingleRamp** out) override;
        int DACOM_API EnumerateProps(NodePropertyRowCallback callback, void* context) override;

        INestedSingleRamp* MinRadiusRamp; // ConeEmitter_MinRadius, 0
        INestedSingleRamp* MaxRadiusRamp; // ConeEmitter_MaxRadius, 1
        INestedSingleRamp* MinSpreadRamp; // ConeEmitter_MinSpread, 0 (deg)
        INestedSingleRamp* MaxSpreadRamp; // ConeEmitter_MaxSpread, 0 (deg)
    };

    // The cube emitter's property set.
    class CFXCubeEmitterPropertySet final : public CFXEmitterPropertySet
    {
    public:
        CFXCubeEmitterPropertySet();
        ~CFXCubeEmitterPropertySet() override;

        // The five shape ramps, else the emitter set's; the enumeration adds the cube rows
        // after the emitter rows.
        Genresult DACOM_API GetPropAnimatedSingleRamp(unsigned long hash,
                                                      INestedSingleRamp** out) override;
        int DACOM_API EnumerateProps(NodePropertyRowCallback callback, void* context) override;

        INestedSingleRamp* WidthRamp;     // CubeEmitter_Width, 5
        INestedSingleRamp* HeightRamp;    // CubeEmitter_Height, 5
        INestedSingleRamp* DepthRamp;     // CubeEmitter_Depth, 5
        INestedSingleRamp* MinSpreadRamp; // CubeEmitter_MinSpread, 0 (deg)
        INestedSingleRamp* MaxSpreadRamp; // CubeEmitter_MaxSpread, 15 (deg)
    };

    // The sphere emitter's property set.
    class CFXSphereEmitterPropertySet final : public CFXEmitterPropertySet
    {
    public:
        CFXSphereEmitterPropertySet();
        ~CFXSphereEmitterPropertySet() override;

        // The two shape ramps, else the emitter set's; the enumeration adds the sphere rows
        // after the emitter rows.
        Genresult DACOM_API GetPropAnimatedSingleRamp(unsigned long hash,
                                                      INestedSingleRamp** out) override;
        int DACOM_API EnumerateProps(NodePropertyRowCallback callback, void* context) override;

        INestedSingleRamp* GetMinRadiusRamp() const { return m_MinRadiusRamp; }
        INestedSingleRamp* GetMaxRadiusRamp() const { return m_MaxRadiusRamp; }

    private:
        INestedSingleRamp* m_MinRadiusRamp; // SphereEmitter_MinRadius, 0
        INestedSingleRamp* m_MaxRadiusRamp; // SphereEmitter_MaxRadius, 1
    };

    class CFXEmitterBase : public CGenericFXObjectBase
    {
    public:
        // The same for the cone, cube and sphere: the emit state zeroed,
        // m_ResetEmitHistory = 1, m_EmitterXform = identity, m_IsEmitterNode = 1.
        CFXEmitterBase(const char* primaryIID, const char* factoryName);

        // Swap the associated appearance (Release old, AddRef new), always set
        // m_ResetEmitHistory = 1, then AddEmitterRef on the (possibly unchanged) appearance
        // when it is set. Returns 0.
        Genresult DACOM_API AssociateAppearance(IDAComponent* appearance) override;
        // With an appearance associated and the new flags negative (dead), call its
        // ReleaseEmitterRef first; then store.
        Genresult DACOM_API SetNodeFlags(unsigned long flags) override;

    protected:
        CFXEmitterPropertySet* EmitterProps() const
        {
            return static_cast<CFXEmitterPropertySet*>(m_PropertySet);
        }

        // Called by each per-type update with the frame dt.
        Genresult UpdateEmitter(float dt);
        long AddKeyedBursts(CFXEmitterPropertySet* set, long emitCount) const;

        // The per-type sampler: spawn one particle. ageOffset = how long ago inside this
        // frame it was emitted, posOffset = the emitter-motion compensation (emitter-local),
        // inheritedVelocity = the emitter's own velocity share.
        virtual void EmitParticle(float ageOffset, const Vector& posOffset, const Vector& inheritedVelocity) = 0;

        // The common tail of all three samplers: moves the sampled particle by ageOffset along
        // its velocity, brings it into the appearance's space (m_EmitterXform) and spawns it
        // when TestParticleSpawn accepts it.
        void SubmitParticle(const Vector& pos, const Vector& velocity, float ageOffset, const Vector& posOffset,
                            const Vector& inheritedVelocity);

        Vector m_PrevNodePos;        // world translation at the last emit
        float m_LastEmitTime;        // age at which emission was last settled
        float m_Pressure;            // Emitter_Pressure, this frame
        float m_InitLifeSpan;        // Emitter_InitLifeSpan, this frame
        bool m_ResetEmitHistory; // set by the constructor / AssociateAppearance
        Transform m_EmitterXform;    // this node in the appearance's frame
        float m_EmitFraction;        // fractional particle carry-over
    };

    class CFXConeEmitter final : public CFXEmitterBase
    {
    public:
        CFXConeEmitter(const char* primaryIID, const char* factoryName);

        Genresult DACOM_API UpdateNode(float dt) override;
        Genresult DACOM_API CloneNode(IDAComponent** out) override;

    protected:
        void CreatePropertySet() override;
        void EmitParticle(float ageOffset, const Vector& posOffset, const Vector& inheritedVelocity) override;

    private:
        CFXConeEmitterPropertySet* ConeProps() const
        {
            return static_cast<CFXConeEmitterPropertySet*>(m_PropertySet);
        }

        float m_MinSpreadRad;
        float m_SpreadRangeRad;
        float m_MinRadius;
        float m_RadiusRange;
    };

    class CFXCubeEmitter final : public CFXEmitterBase
    {
    public:
        CFXCubeEmitter(const char* primaryIID, const char* factoryName);

        Genresult DACOM_API UpdateNode(float dt) override;
        Genresult DACOM_API CloneNode(IDAComponent** out) override;

    protected:
        void CreatePropertySet() override;
        void EmitParticle(float ageOffset, const Vector& posOffset, const Vector& inheritedVelocity) override;

    private:
        CFXCubeEmitterPropertySet* CubeProps() const
        {
            return static_cast<CFXCubeEmitterPropertySet*>(m_PropertySet);
        }

        float m_MinSpreadRad;
        float m_SpreadRangeRad;
        float m_Width;
        float m_Height;
        float m_Depth;
    };

    class CFXSphereEmitter final : public CFXEmitterBase
    {
    public:
        CFXSphereEmitter(const char* primaryIID, const char* factoryName);

        Genresult DACOM_API UpdateNode(float dt) override;
        Genresult DACOM_API CloneNode(IDAComponent** out) override;

    protected:
        void CreatePropertySet() override;
        void EmitParticle(float ageOffset, const Vector& posOffset, const Vector& inheritedVelocity) override;

    private:
        CFXSphereEmitterPropertySet* SphereProps() const
        {
            return static_cast<CFXSphereEmitterPropertySet*>(m_PropertySet);
        }

        float m_MinRadius;
        float m_RadiusRange;
    };

} // namespace AlchemyImpl
