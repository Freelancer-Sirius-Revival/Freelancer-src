// The seven fields. A field changes the velocity, position or age of the particles of the
// appearances it is associated with. Their properties are ramps, which UpdateNode evaluates once
// per frame.
//
// Retail: alchemy.dll.

#pragma once

#include "GenericFXObjectBase.h"

namespace AlchemyImpl
{
    class CFXGravityFieldPropertySet final : public CFXNodePropertySet
    {
    public:
        CFXGravityFieldPropertySet();
        Genresult DACOM_API GetPropAnimatedSingleRamp(unsigned long hash,
                                                      INestedSingleRamp** out) const override;
        int DACOM_API EnumerateProps(NodePropertyRowCallback callback, void* context) override;
        INestedSingleRamp* GetGravityRamp() const { return m_GravityRamp.Pointer; }

    private:
        ComReference<INestedSingleRamp> m_GravityRamp; // GravityField_Gravity, default 9.8
    };

    class CFXAirFieldPropertySet final : public CFXNodePropertySet
    {
    public:
        CFXAirFieldPropertySet();
        Genresult DACOM_API GetPropAnimatedSingleRamp(unsigned long hash,
                                                      INestedSingleRamp** out) const override;
        int DACOM_API EnumerateProps(NodePropertyRowCallback callback, void* context) override;
        INestedSingleRamp* GetApproachRamp() const { return m_ApproachRamp.Pointer; }
        INestedSingleRamp* GetMagnitudeRamp() const { return m_MagnitudeRamp.Pointer; }

    private:
        ComReference<INestedSingleRamp> m_ApproachRamp;  // AirField_Approach, default 1.0
        ComReference<INestedSingleRamp> m_MagnitudeRamp; // AirField_Magnitude, default 1.0
    };

    class CFXRadialFieldPropertySet final : public CFXNodePropertySet
    {
    public:
        CFXRadialFieldPropertySet();
        Genresult DACOM_API GetPropSingleRampRamp(unsigned long hash,
                                                  INestedSingleRamp** out) const override;
        Genresult DACOM_API GetPropAnimatedSingleRamp(unsigned long hash,
                                                      INestedSingleRamp** out) const override;
        int DACOM_API EnumerateProps(NodePropertyRowCallback callback, void* context) override;

        ComReference<INestedSingleRamp> MagnitudeRamp; // RadialField_Magnitude, default 10
        ComReference<INestedSingleRamp> ApproachRamp;  // RadialField_Approach, default 0.3
        ComReference<INestedSingleRamp> RadiusRamp;    // RadialField_Radius, default 50
        ComReference<INestedSingleRamp> FalloffRamp;   // RadialField_Attenuation, over the distance divided by the radius
    };

    class CFXTurbulenceFieldPropertySet final : public CFXNodePropertySet
    {
    public:
        CFXTurbulenceFieldPropertySet();
        Genresult DACOM_API GetPropAnimatedSingleRamp(unsigned long hash,
                                                      INestedSingleRamp** out) const override;
        int DACOM_API EnumerateProps(NodePropertyRowCallback callback, void* context) override;
        INestedSingleRamp* GetApproachRamp() const { return m_ApproachRamp.Pointer; }
        INestedSingleRamp* GetMagnitudeRamp() const { return m_MagnitudeRamp.Pointer; }

    private:
        ComReference<INestedSingleRamp> m_ApproachRamp;  // TurbulenceField_Approach, default 1
        ComReference<INestedSingleRamp> m_MagnitudeRamp; // TurbulenceField_Magnitude, default 10
    };

    class CFXCollideFieldPropertySet final : public CFXNodePropertySet
    {
    public:
        CFXCollideFieldPropertySet();
        Genresult DACOM_API GetPropAnimatedSingleRamp(unsigned long hash,
                                                      INestedSingleRamp** out) const override;
        int DACOM_API EnumerateProps(NodePropertyRowCallback callback, void* context) override;
        INestedSingleRamp* GetReflectRamp() const { return m_ReflectRamp.Pointer; }

    private:
        ComReference<INestedSingleRamp> m_ReflectRamp; // CollideField_Reflectivity, default 0.7
        ComReference<INestedSingleRamp> m_WidthRamp;   // CollideField_Width, default 10
        ComReference<INestedSingleRamp> m_HeightRamp;  // CollideField_Height, default 10
    };

    class CFXDustFieldPropertySet final : public CFXNodePropertySet
    {
    public:
        CFXDustFieldPropertySet();
        Genresult DACOM_API GetPropAnimatedSingleRamp(unsigned long hash,
                                                      INestedSingleRamp** out) const override;
        int DACOM_API EnumerateProps(NodePropertyRowCallback callback, void* context) override;
        INestedSingleRamp* GetRadiusRamp() const { return m_RadiusRamp.Pointer; }

    private:
        ComReference<INestedSingleRamp> m_RadiusRamp; // "SphereEmitter_MaxRadius", default 60.1
    };

    // Accelerates every particle along the down vector of the node.
    class CFXGravityField final : public CGenericFXObjectBase
    {
    public:
        CFXGravityField();

        Genresult DACOM_API UpdateNode(float dt) override;
        Genresult DACOM_API CloneNode(IDAComponent** out) override;
        void DACOM_API BeginField(IDAComponent* appearance) override;
        void DACOM_API ApplyFieldToVel(Vector* pos, Vector* vel, float* age) override;

    protected:
        void CreatePropertySet() override;

    private:
        CFXGravityFieldPropertySet* GravityProps() const
        {
            return static_cast<CFXGravityFieldPropertySet*>(m_PropertySet);
        }

        float m_Gravity;  // the change of the velocity in this frame
        Vector m_GravityStep;   // the down vector in the appearance's space
    };

    // Moves the velocity of every particle towards a wind along the +y axis of the node.
    class CFXAirField final : public CGenericFXObjectBase
    {
    public:
        CFXAirField();

        Genresult DACOM_API UpdateNode(float dt) override;
        Genresult DACOM_API CloneNode(IDAComponent** out) override;
        void DACOM_API BeginField(IDAComponent* appearance) override;
        void DACOM_API ApplyFieldToVel(Vector* pos, Vector* vel, float* age) override;

    protected:
        void CreatePropertySet() override;

    private:
        CFXAirFieldPropertySet* AirProps() const
        {
            return static_cast<CFXAirFieldPropertySet*>(m_PropertySet);
        }

        float m_Magnitude;
        float m_Blend;     // the share of the wind that a velocity takes over in this frame, at most 1
        Vector m_WindVelocity;    // the wind in the appearance's space
    };

    // Moves the velocity of every particle towards one that points away from the node, scaled by
    // the attenuation.
    class CFXRadialField final : public CGenericFXObjectBase
    {
    public:
        CFXRadialField();

        Genresult DACOM_API UpdateNode(float dt) override;
        Genresult DACOM_API CloneNode(IDAComponent** out) override;
        void DACOM_API BeginField(IDAComponent* appearance) override;
        void DACOM_API ApplyFieldToVel(Vector* pos, Vector* vel, float* age) override;

    protected:
        void CreatePropertySet() override;

    private:
        CFXRadialFieldPropertySet* RadialProps() const
        {
            return static_cast<CFXRadialFieldPropertySet*>(m_PropertySet);
        }

        Vector m_FieldOrigin;
        float m_Magnitude;
        float m_Blend;
        float m_DistScale;
    };

    // Moves the velocity of every particle towards a random direction, with a random part of the
    // magnitude as its speed.
    class CFXTurbulenceField final : public CGenericFXObjectBase
    {
    public:
        CFXTurbulenceField();

        Genresult DACOM_API UpdateNode(float dt) override;
        Genresult DACOM_API CloneNode(IDAComponent** out) override;
        void DACOM_API ApplyFieldToVel(Vector* pos, Vector* vel, float* age) override;

    protected:
        void CreatePropertySet() override;

    private:
        CFXTurbulenceFieldPropertySet* TurbulenceProps() const
        {
            return static_cast<CFXTurbulenceFieldPropertySet*>(m_PropertySet);
        }

        float m_Blend;     // the share of the random velocity that a velocity takes over in this frame, at most 1
        float m_Magnitude;
    };

    // Acts on particles up to COLLIDE_NORMAL_SCALE units below a plane, which goes through the
    // point (1, 0, 1) of the node and has the node's +y axis as its normal. Such a particle is
    // moved to the plane and its velocity is reflected. The plane has no borders: the width and the
    // height are not used.
    class CFXCollideField final : public CGenericFXObjectBase
    {
    public:
        CFXCollideField();

        Genresult DACOM_API UpdateNode(float dt) override;
        Genresult DACOM_API CloneNode(IDAComponent** out) override;
        void DACOM_API BeginField(IDAComponent* appearance) override;
        void DACOM_API ApplyFieldToVel(Vector* pos, Vector* vel, float* age) override;

    protected:
        void CreatePropertySet() override;

    private:
        CFXCollideFieldPropertySet* CollideProps() const
        {
            return static_cast<CFXCollideFieldPropertySet*>(m_PropertySet);
        }

        float m_Reflect;
        float m_UpdateDt; // seconds
        Vector m_Normal;         // length 1, in the appearance's space
        Vector m_Corner;         // a point of the plane, in the appearance's space
        Vector m_ScaledNormal;
    };

    // Has no effect of its own. The beam appearance looks for it by its class name.
    class CFLBeamField final : public CGenericFXObjectBase
    {
    public:
        CFLBeamField()
            : CGenericFXObjectBase(IID_IFxField, "FLBeamField")
        {
        }

        Genresult DACOM_API CloneNode(IDAComponent** out) override;
    };

    // Ends the life of particles outside a sphere around the node. Inside, it sets their age from
    // their height in the sphere, reduced near the border of the lower half. Its radius is a
    // property with the name of a sphere emitter's, SphereEmitter_MaxRadius.
    class CFLDustField final : public CGenericFXObjectBase
    {
    public:
        CFLDustField();

        Genresult DACOM_API UpdateNode(float dt) override;
        Genresult DACOM_API CloneNode(IDAComponent** out) override;
        void DACOM_API ApplyFieldToVel(Vector* pos, Vector* vel, float* age) override;

    protected:
        void CreatePropertySet() override;

    private:
        CFXDustFieldPropertySet* DustProps() const
        {
            return static_cast<CFXDustFieldPropertySet*>(m_PropertySet);
        }

        float m_Radius;
        float m_RadiusSq;
    };

} // namespace AlchemyImpl
