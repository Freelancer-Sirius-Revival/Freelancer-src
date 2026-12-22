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
        ~CFXGravityFieldPropertySet() override;
        Genresult DACOM_API GetPropAnimatedSingleRamp(unsigned long hash,
                                                      INestedSingleRamp** out) override;
        int DACOM_API EnumerateProps(NodePropertyRowCallback callback, void* context) override;
        INestedSingleRamp* GetGravityRamp() const { return m_GravityRamp; }

    private:
        INestedSingleRamp* m_GravityRamp; // GravityField_Gravity, default 9.8
    };

    class CFXAirFieldPropertySet final : public CFXNodePropertySet
    {
    public:
        CFXAirFieldPropertySet();
        ~CFXAirFieldPropertySet() override;
        Genresult DACOM_API GetPropAnimatedSingleRamp(unsigned long hash,
                                                      INestedSingleRamp** out) override;
        int DACOM_API EnumerateProps(NodePropertyRowCallback callback, void* context) override;
        INestedSingleRamp* GetApproachRamp() const { return m_ApproachRamp; }
        INestedSingleRamp* GetMagnitudeRamp() const { return m_MagnitudeRamp; }

    private:
        INestedSingleRamp* m_ApproachRamp;  // AirField_Approach, default 1.0
        INestedSingleRamp* m_MagnitudeRamp; // AirField_Magnitude, default 1.0
    };

    class CFXRadialFieldPropertySet final : public CFXNodePropertySet
    {
    public:
        CFXRadialFieldPropertySet();
        ~CFXRadialFieldPropertySet() override;
        Genresult DACOM_API GetPropSingleRampRamp(unsigned long hash,
                                                  INestedSingleRamp** out) override;
        Genresult DACOM_API GetPropAnimatedSingleRamp(unsigned long hash,
                                                      INestedSingleRamp** out) override;
        int DACOM_API EnumerateProps(NodePropertyRowCallback callback, void* context) override;

        INestedSingleRamp* MagnitudeRamp; // RadialField_Magnitude, default 10
        INestedSingleRamp* ApproachRamp;  // RadialField_Approach, default 0.3
        INestedSingleRamp* RadiusRamp;    // RadialField_Radius, default 50
        INestedSingleRamp* FalloffRamp;   // RadialField_Attenuation, over the distance divided by the radius
    };

    class CFXTurbulenceFieldPropertySet final : public CFXNodePropertySet
    {
    public:
        CFXTurbulenceFieldPropertySet();
        ~CFXTurbulenceFieldPropertySet() override;
        Genresult DACOM_API GetPropAnimatedSingleRamp(unsigned long hash,
                                                      INestedSingleRamp** out) override;
        int DACOM_API EnumerateProps(NodePropertyRowCallback callback, void* context) override;
        INestedSingleRamp* GetApproachRamp() const { return m_ApproachRamp; }
        INestedSingleRamp* GetMagnitudeRamp() const { return m_MagnitudeRamp; }

    private:
        INestedSingleRamp* m_ApproachRamp;  // TurbulenceField_Approach, default 1
        INestedSingleRamp* m_MagnitudeRamp; // TurbulenceField_Magnitude, default 10
    };

    class CFXCollideFieldPropertySet final : public CFXNodePropertySet
    {
    public:
        CFXCollideFieldPropertySet();
        ~CFXCollideFieldPropertySet() override;
        Genresult DACOM_API GetPropAnimatedSingleRamp(unsigned long hash,
                                                      INestedSingleRamp** out) override;
        int DACOM_API EnumerateProps(NodePropertyRowCallback callback, void* context) override;
        INestedSingleRamp* GetReflectRamp() const { return m_ReflectRamp; }

    private:
        INestedSingleRamp* m_ReflectRamp; // CollideField_Reflectivity, default 0.7
        INestedSingleRamp* m_WidthRamp;   // CollideField_Width, default 10
        INestedSingleRamp* m_HeightRamp;  // CollideField_Height, default 10
    };

    class CFXDustFieldPropertySet final : public CFXNodePropertySet
    {
    public:
        CFXDustFieldPropertySet();
        ~CFXDustFieldPropertySet() override;
        Genresult DACOM_API GetPropAnimatedSingleRamp(unsigned long hash,
                                                      INestedSingleRamp** out) override;
        int DACOM_API EnumerateProps(NodePropertyRowCallback callback, void* context) override;
        INestedSingleRamp* GetRadiusRamp() const { return m_RadiusRamp; }

    private:
        INestedSingleRamp* m_RadiusRamp; // "SphereEmitter_MaxRadius", default 60.1
    };

    // Accelerates every particle along the down vector of the node.
    class CFXGravityField final : public CGenericFXObjectBase
    {
    public:
        CFXGravityField();

        const char* DACOM_API GetFXFactoryName() override
        {
            return m_GravityPropertySet->GetNodeClassName().Buffer;
        }

        Genresult DACOM_API UpdateNode(float dt) override;
        Genresult DACOM_API CloneNode(IDAComponent** out) override;
        void DACOM_API BeginField(IDAComponent* appearance) override;
        void DACOM_API ApplyFieldToVel(Vector* pos, Vector* vel, float* age) override;

    protected:
        IAnimatedTransform* FindNodeAnimatedTransform() const override
        {
            return m_GravityPropertySet->GetTransform();
        }
        void CreatePropertySet() override;

    private:
        CFXGravityFieldPropertySet* GravityProps() const
        {
            return m_GravityPropertySet;
        }

        CFXGravityFieldPropertySet* m_GravityPropertySet; // m_PropertySet by its own type
        float m_Gravity;  // the change of the velocity in this frame
        Vector m_GravityStep;   // the down vector in the appearance's space
    };

    // Moves the velocity of every particle towards a wind along the +y axis of the node.
    class CFXAirField final : public CGenericFXObjectBase
    {
    public:
        CFXAirField();

        const char* DACOM_API GetFXFactoryName() override
        {
            return m_AirPropertySet->GetNodeClassName().Buffer;
        }

        Genresult DACOM_API UpdateNode(float dt) override;
        Genresult DACOM_API CloneNode(IDAComponent** out) override;
        void DACOM_API BeginField(IDAComponent* appearance) override;
        void DACOM_API ApplyFieldToVel(Vector* pos, Vector* vel, float* age) override;

    protected:
        IAnimatedTransform* FindNodeAnimatedTransform() const override
        {
            return m_AirPropertySet->GetTransform();
        }
        void CreatePropertySet() override;

    private:
        CFXAirFieldPropertySet* AirProps() const
        {
            return m_AirPropertySet;
        }

        CFXAirFieldPropertySet* m_AirPropertySet; // m_PropertySet by its own type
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

        const char* DACOM_API GetFXFactoryName() override
        {
            return m_RadialPropertySet->GetNodeClassName().Buffer;
        }

        Genresult DACOM_API UpdateNode(float dt) override;
        Genresult DACOM_API CloneNode(IDAComponent** out) override;
        void DACOM_API BeginField(IDAComponent* appearance) override;
        void DACOM_API ApplyFieldToVel(Vector* pos, Vector* vel, float* age) override;

    protected:
        IAnimatedTransform* FindNodeAnimatedTransform() const override
        {
            return m_RadialPropertySet->GetTransform();
        }
        void CreatePropertySet() override;

    private:
        CFXRadialFieldPropertySet* RadialProps() const
        {
            return m_RadialPropertySet;
        }

        CFXRadialFieldPropertySet* m_RadialPropertySet; // m_PropertySet by its own type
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

        const char* DACOM_API GetFXFactoryName() override
        {
            return m_TurbulencePropertySet->GetNodeClassName().Buffer;
        }

        Genresult DACOM_API UpdateNode(float dt) override;
        Genresult DACOM_API CloneNode(IDAComponent** out) override;
        void DACOM_API ApplyFieldToVel(Vector* pos, Vector* vel, float* age) override;

    protected:
        IAnimatedTransform* FindNodeAnimatedTransform() const override
        {
            return m_TurbulencePropertySet->GetTransform();
        }
        void CreatePropertySet() override;

    private:
        CFXTurbulenceFieldPropertySet* TurbulenceProps() const
        {
            return m_TurbulencePropertySet;
        }

        CFXTurbulenceFieldPropertySet* m_TurbulencePropertySet; // m_PropertySet by its own type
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

        // CreatePropertySet stores m_CollidePropertySet before the base class has the set.
        const char* DACOM_API GetFXFactoryName() override
        {
            return m_CollidePropertySet->GetNodeClassName().Buffer;
        }

        Genresult DACOM_API UpdateNode(float dt) override;
        Genresult DACOM_API CloneNode(IDAComponent** out) override;
        void DACOM_API BeginField(IDAComponent* appearance) override;
        void DACOM_API ApplyFieldToVel(Vector* pos, Vector* vel, float* age) override;

    protected:
        IAnimatedTransform* FindNodeAnimatedTransform() const override
        {
            return m_CollidePropertySet->GetTransform();
        }
        void CreatePropertySet() override;

    private:
        CFXCollideFieldPropertySet* CollideProps() const
        {
            return m_CollidePropertySet;
        }

        CFXCollideFieldPropertySet* m_CollidePropertySet; // m_PropertySet by its own type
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

        // CreatePropertySet stores m_DustPropertySet before the base class has the set.
        const char* DACOM_API GetFXFactoryName() override
        {
            return m_DustPropertySet->GetNodeClassName().Buffer;
        }

        Genresult DACOM_API UpdateNode(float dt) override;
        Genresult DACOM_API CloneNode(IDAComponent** out) override;
        void DACOM_API ApplyFieldToVel(Vector* pos, Vector* vel, float* age) override;

    protected:
        IAnimatedTransform* FindNodeAnimatedTransform() const override
        {
            return m_DustPropertySet->GetTransform();
        }
        void CreatePropertySet() override;

    private:
        CFXDustFieldPropertySet* DustProps() const
        {
            return m_DustPropertySet;
        }

        CFXDustFieldPropertySet* m_DustPropertySet; // m_PropertySet by its own type
        float m_Radius;
        float m_RadiusSq;
    };

} // namespace AlchemyImpl
