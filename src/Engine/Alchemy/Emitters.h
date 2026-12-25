// The three emitters. They differ in the shape in which particles start. Their properties are
// ramps, which UpdateNode evaluates once per frame.
//
// Retail: alchemy.dll.

#pragma once

#include "GenericFXObjectBase.h"

namespace AlchemyImpl
{
    // The properties of every emitter, with their defaults.
    class CFXEmitterPropertySet : public CFXNodePropertySet
    {
    public:
        CFXEmitterPropertySet();

        Genresult DACOM_API GetPropInt(unsigned long hash, unsigned long* out) override;
        Genresult DACOM_API SetPropInt(unsigned long hash, unsigned long value) override;
        Genresult DACOM_API GetPropSingleRampRamp(unsigned long hash,
                                                  INestedSingleRamp** out) const override;
        Genresult DACOM_API GetPropAnimatedSingleRamp(unsigned long hash,
                                                      INestedSingleRamp** out) const override;
        int DACOM_API EnumerateProps(NodePropertyRowCallback callback, void* context) override;

        ComReference<INestedSingleRamp> FrequencyRamp;       // Emitter_Frequency, 100
        ComReference<INestedSingleRamp> MaxParticlesRamp;     // Emitter_MaxParticles, 10000
        ComReference<INestedSingleRamp> InitLifeSpanRamp;     // Emitter_InitLifeSpan, 2
        ComReference<INestedSingleRamp> PressureRamp;         // Emitter_Pressure, 10
        ComReference<INestedSingleRamp> EmitCountRamp;        // Emitter_EmitCount, 0
        ComReference<INestedSingleRamp> VelocityApproachRamp; // Emitter_VelocityApproach, 0
        unsigned long InitialParticles;          // Emitter_InitialParticles, 0
        ComReference<INestedSingleRamp> LODCurveRamp;         // Emitter_LODCurve, 1
    };

    class CFXConeEmitterPropertySet final : public CFXEmitterPropertySet
    {
    public:
        CFXConeEmitterPropertySet();

        Genresult DACOM_API GetPropAnimatedSingleRamp(unsigned long hash,
                                                      INestedSingleRamp** out) const override;
        int DACOM_API EnumerateProps(NodePropertyRowCallback callback, void* context) override;

        ComReference<INestedSingleRamp> MinRadiusRamp; // ConeEmitter_MinRadius, 0
        ComReference<INestedSingleRamp> MaxRadiusRamp; // ConeEmitter_MaxRadius, 1
        ComReference<INestedSingleRamp> MinSpreadRamp; // ConeEmitter_MinSpread, 0 degrees
        ComReference<INestedSingleRamp> MaxSpreadRamp; // ConeEmitter_MaxSpread, 0 degrees
    };

    class CFXCubeEmitterPropertySet final : public CFXEmitterPropertySet
    {
    public:
        CFXCubeEmitterPropertySet();

        Genresult DACOM_API GetPropAnimatedSingleRamp(unsigned long hash,
                                                      INestedSingleRamp** out) const override;
        int DACOM_API EnumerateProps(NodePropertyRowCallback callback, void* context) override;

        ComReference<INestedSingleRamp> WidthRamp;     // CubeEmitter_Width, 5
        ComReference<INestedSingleRamp> HeightRamp;    // CubeEmitter_Height, 5
        ComReference<INestedSingleRamp> DepthRamp;     // CubeEmitter_Depth, 5
        ComReference<INestedSingleRamp> MinSpreadRamp; // CubeEmitter_MinSpread, 0 degrees
        ComReference<INestedSingleRamp> MaxSpreadRamp; // CubeEmitter_MaxSpread, 15 degrees
    };

    class CFXSphereEmitterPropertySet final : public CFXEmitterPropertySet
    {
    public:
        CFXSphereEmitterPropertySet();

        Genresult DACOM_API GetPropAnimatedSingleRamp(unsigned long hash,
                                                      INestedSingleRamp** out) const override;
        int DACOM_API EnumerateProps(NodePropertyRowCallback callback, void* context) override;

        INestedSingleRamp* GetMinRadiusRamp() const { return m_MinRadiusRamp.Pointer; }
        INestedSingleRamp* GetMaxRadiusRamp() const { return m_MaxRadiusRamp.Pointer; }

    private:
        ComReference<INestedSingleRamp> m_MinRadiusRamp; // SphereEmitter_MinRadius, 0
        ComReference<INestedSingleRamp> m_MaxRadiusRamp; // SphereEmitter_MaxRadius, 1
    };

    class CFXEmitterBase : public CGenericFXObjectBase
    {
    public:
        CFXEmitterBase(const char* factoryName);

        // Also counts this emitter at the appearance (AddEmitterRef) and starts the emission anew.
        Genresult DACOM_API AssociateAppearance(IDAComponent* appearance) override;
        // An emitter that dies releases its hold on the appearance first (ReleaseEmitterRef).
        Genresult DACOM_API SetNodeFlags(unsigned long flags) override;

    protected:
        CFXEmitterPropertySet* EmitterProps() const
        {
            return static_cast<CFXEmitterPropertySet*>(m_PropertySet);
        }

        // Adds dt to the age and spawns the particles that are due.
        Genresult UpdateEmitter(float dt);
        long AddKeyedBursts(CFXEmitterPropertySet const* set, long emitCount) const;

        // Spawns one particle of the shape. ageOffset is its age at the end of the frame, posOffset
        // is where the emitter was at that time, both in the space of the emitter, as is
        // inheritedVelocity.
        virtual void EmitParticle(float ageOffset, const Vector& posOffset, const Vector& inheritedVelocity) = 0;

        // Moves the particle by ageOffset along its velocity, transforms it into the appearance's
        // space and spawns it unless a field ends its life at once.
        void SubmitParticle(const Vector& pos, const Vector& velocity, float ageOffset, const Vector& posOffset,
                            const Vector& inheritedVelocity);

        Vector m_PrevNodePos;        // world position at the last emission
        float m_LastEmitTime;        // age up to which particles were emitted
        float m_Pressure;
        float m_InitLifeSpan;
        bool m_ResetEmitHistory; // the next update has no previous position and time
        Transform m_EmitterXform;    // this node in the appearance's space
        float m_EmitFraction;        // the part of a particle that is still due
    };

    class CFXConeEmitter final : public CFXEmitterBase
    {
    public:
        CFXConeEmitter();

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
        CFXCubeEmitter();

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
        CFXSphereEmitter();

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
