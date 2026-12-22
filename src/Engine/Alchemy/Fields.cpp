// The field leaves: typed property sets and the behaviour of each field on particle velocity.
// Declared in Fields.h.
//
// Retail: alchemy.dll.

#include "Fields.h"

#include "Shared.h"
#include "Ramp.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstring>
#include <new>

namespace AlchemyImpl
{
    // Types and helpers local to this file.
    namespace
    {
        // The defaults the property-set constructors key their ramps with.
        constexpr float DEFAULT_GRAVITY = 9.8f;
        constexpr float DEFAULT_AIR_APPROACH = 1.0f;
        constexpr float DEFAULT_AIR_MAGNITUDE = 1.0f;
        constexpr float DEFAULT_RADIAL_MAGNITUDE = 10.0f;
        constexpr float DEFAULT_RADIAL_APPROACH = 0.3f;
        constexpr float DEFAULT_RADIAL_RADIUS = 50.0f;
        constexpr float DEFAULT_TURBULENCE_APPROACH = 1.0f;
        constexpr float DEFAULT_TURBULENCE_MAGNITUDE = 10.0f;
        constexpr float DEFAULT_COLLIDE_REFLECT = 0.7f;
        constexpr float DEFAULT_COLLIDE_WIDTH = 10.0f;
        constexpr float DEFAULT_COLLIDE_HEIGHT = 10.0f;
        constexpr float DEFAULT_DUST_RADIUS = 60.1f;

        // The air, radial and turbulence fields move a velocity towards their target by
        // dt * approach * APPROACH_BLEND_RATE per update, at most all the way.
        constexpr float APPROACH_BLEND_RATE = 4.0f;

        // CFXRadialField::UpdateNode: the smallest radius.
        constexpr float RADIAL_MIN_RADIUS = 0.001f;

        // CFXDustField::ApplyFieldToVel: below the plane, the part of the squared radius
        // beyond which a particle fades out.
        constexpr float DUST_FADE_START = 0.8f;

        // CFXCollideField::BeginField's scale of the unit plane normal into m_ScaledNormal.
        const float COLLIDE_NORMAL_SCALE = 5.0f;

        // CFXCollideField::ApplyFieldToVel's post-impact speed gate -- below it only the
        // impact position is written, the velocity is not reflected.
        const float COLLIDE_SPEED_EPSILON = 0.001f;

        // Field property-name hashes (the names of the rows below).
        const unsigned long GRAVITY_FIELD_GRAVITY_HASH = 0xE02B8BD4;
        const unsigned long AIR_FIELD_MAGNITUDE_HASH = 0xE5E3524C;
        const unsigned long AIR_FIELD_APPROACH_HASH = 0x10423CEB;
        const unsigned long RADIAL_FIELD_RADIUS_HASH = 0xFF28F620;
        const unsigned long RADIAL_FIELD_ATTENUATION_HASH = 0x1A433168;
        const unsigned long RADIAL_FIELD_MAGNITUDE_HASH = 0x0064B3B9;
        const unsigned long RADIAL_FIELD_APPROACH_HASH = 0xF3CF5EA5;
        const unsigned long TURBULENCE_FIELD_MAGNITUDE_HASH = 0x1CEAC6D1;
        const unsigned long TURBULENCE_FIELD_APPROACH_HASH = 0x1B970B9A;
        const unsigned long COLLIDE_FIELD_REFLECTIVITY_HASH = 0xF2468210;
        const unsigned long COLLIDE_FIELD_WIDTH_HASH = 0x138BDB51;
        const unsigned long COLLIDE_FIELD_HEIGHT_HASH = 0x11336C98;
        // The second hash each collide ramp answers to in GetPropAnimatedSingleRamp; the
        // names behind them are not known.
        const unsigned long COLLIDE_FIELD_REFLECTIVITY_ALIAS_HASH = 0xE462B789;
        const unsigned long COLLIDE_FIELD_WIDTH_ALIAS_HASH = 0x061AAF28;
        const unsigned long COLLIDE_FIELD_HEIGHT_ALIAS_HASH = 0x16FF3474;
        const unsigned long SPHERE_EMITTER_MAX_RADIUS_HASH = 0x1874DE74;

        // The field sets' property tables, each enumerated after the base rows.
        const NodePropertyRow GRAVITY_PROPERTY_ROWS[] = {
            {"GravityField_Gravity", GRAVITY_FIELD_GRAVITY_HASH, FX_PROP_ANIMATED_SINGLE_RAMP, 0.0f, NODE_PROPERTY_ROW_MAX},
            {nullptr, 0, 0, 0.0f, 1.0f},
        };
        const NodePropertyRow AIR_PROPERTY_ROWS[] = {
            {"AirField_Magnitude", AIR_FIELD_MAGNITUDE_HASH, FX_PROP_ANIMATED_SINGLE_RAMP, -NODE_PROPERTY_ROW_MAX, NODE_PROPERTY_ROW_MAX},
            {"AirField_Approach", AIR_FIELD_APPROACH_HASH, FX_PROP_ANIMATED_SINGLE_RAMP, 0.0f, 2.0f},
            {nullptr, 0, 0, 0.0f, 1.0f},
        };
        const NodePropertyRow RADIAL_PROPERTY_ROWS[] = {
            {"RadialField_Radius", RADIAL_FIELD_RADIUS_HASH, FX_PROP_ANIMATED_SINGLE_RAMP, 0.0f, NODE_PROPERTY_ROW_MAX},
            {"RadialField_Attenuation", RADIAL_FIELD_ATTENUATION_HASH, FX_PROP_SINGLE_RAMP_RAMP, -1.0f, 1.0f},
            {"RadialField_Magnitude", RADIAL_FIELD_MAGNITUDE_HASH, FX_PROP_ANIMATED_SINGLE_RAMP, -NODE_PROPERTY_ROW_MAX, NODE_PROPERTY_ROW_MAX},
            {"RadialField_Approach", RADIAL_FIELD_APPROACH_HASH, FX_PROP_ANIMATED_SINGLE_RAMP, 0.0f, 10.0f},
            {nullptr, 0, 0, 0.0f, 1.0f},
        };
        const NodePropertyRow TURBULENCE_PROPERTY_ROWS[] = {
            {"TurbulenceField_Magnitude", TURBULENCE_FIELD_MAGNITUDE_HASH, FX_PROP_ANIMATED_SINGLE_RAMP, -NODE_PROPERTY_ROW_MAX, NODE_PROPERTY_ROW_MAX},
            {"TurbulenceField_Approach", TURBULENCE_FIELD_APPROACH_HASH, FX_PROP_ANIMATED_SINGLE_RAMP, 0.0f, 2.0f},
            {nullptr, 0, 0, 0.0f, 1.0f},
        };
        const NodePropertyRow COLLIDE_PROPERTY_ROWS[] = {
            {"CollideField_Reflectivity", COLLIDE_FIELD_REFLECTIVITY_HASH, FX_PROP_ANIMATED_SINGLE_RAMP, 0.0f, 1.0f},
            {"CollideField_Width", COLLIDE_FIELD_WIDTH_HASH, FX_PROP_ANIMATED_SINGLE_RAMP, 0.0f, NODE_PROPERTY_ROW_MAX},
            {"CollideField_Height", COLLIDE_FIELD_HEIGHT_HASH, FX_PROP_ANIMATED_SINGLE_RAMP, 0.0f, NODE_PROPERTY_ROW_MAX},
            {nullptr, 0, 0, 0.0f, 1.0f},
        };
        const NodePropertyRow DUST_FIELD_PROPERTY_ROWS[] = {
            {"SphereEmitter_MaxRadius", SPHERE_EMITTER_MAX_RADIUS_HASH, FX_PROP_ANIMATED_SINGLE_RAMP, 60.1f, NODE_PROPERTY_ROW_MAX},
            {nullptr, 0, 0, 0.0f, 1.0f},
        };

        // A ramp getter's hit: *out = the ramp, AddRef'd, GR_OK.
        Genresult HandOutFieldRamp(INestedSingleRamp* ramp, INestedSingleRamp** out)
        {
            *out = ramp;
            ramp->AddRef();
            return GR_OK;
        }

        // Releases the first Remaining ramp slots in reverse construction order: the set
        // constructors' unwind guard, and the release loop of two set destructors.
        struct FieldRampCleanup
        {
            INestedSingleRamp** Slots[4];
            unsigned long Remaining;

            ~FieldRampCleanup() noexcept(false) { ReleaseRemaining(); }

            void ReleaseRemaining()
            {
                while (Remaining != 0)
                {
                    --Remaining;
                    ReleaseDescriptorSlot(*Slots[Remaining]);
                }
            }
        };
    } // namespace

    // ---- Field property sets ------------------------------------------------

    // A one-key CAnimatedSingleRamp of 9.8.
    CFXGravityFieldPropertySet::CFXGravityFieldPropertySet() : m_GravityRamp(nullptr)
    {
        FieldRampCleanup cleanup = {{&m_GravityRamp, nullptr, nullptr, nullptr}, 1};
        MakeAnimatedSingleRamp(DEFAULT_GRAVITY, &m_GravityRamp);
        cleanup.Remaining = 0;
    }

    CFXGravityFieldPropertySet::~CFXGravityFieldPropertySet()
    {
        ReleaseDescriptorSlot(m_GravityRamp);
    }

    // Two one-key CAnimatedSingleRamps.
    CFXAirFieldPropertySet::CFXAirFieldPropertySet() : m_ApproachRamp(nullptr), m_MagnitudeRamp(nullptr)
    {
        FieldRampCleanup cleanup = {{&m_ApproachRamp, &m_MagnitudeRamp, nullptr, nullptr}, 2};
        MakeAnimatedSingleRamp(DEFAULT_AIR_APPROACH, &m_ApproachRamp);
        MakeAnimatedSingleRamp(DEFAULT_AIR_MAGNITUDE, &m_MagnitudeRamp);
        cleanup.Remaining = 0;
    }

    CFXAirFieldPropertySet::~CFXAirFieldPropertySet()
    {
        ReleaseDescriptorSlot(m_ApproachRamp);
        ReleaseDescriptorSlot(m_MagnitudeRamp);
    }

    // Three one-key CAnimatedSingleRamps, then a CRampSingleRamp whose child ramp runs
    // 1.0 -> 0.001 in mode 3 (ease-out).
    // Retail: 0x06235f50
    CFXRadialFieldPropertySet::CFXRadialFieldPropertySet()
        : MagnitudeRamp(nullptr), ApproachRamp(nullptr), RadiusRamp(nullptr), FalloffRamp(nullptr)
    {
        FieldRampCleanup cleanup = {{&MagnitudeRamp, &ApproachRamp, &RadiusRamp, &FalloffRamp}, 4};
        MakeAnimatedSingleRamp(DEFAULT_RADIAL_MAGNITUDE, &MagnitudeRamp);
        MakeAnimatedSingleRamp(DEFAULT_RADIAL_APPROACH, &ApproachRamp);
        MakeAnimatedSingleRamp(DEFAULT_RADIAL_RADIUS, &RadiusRamp);
        struct ChildReference
        {
            IDAComponent* Child;
            ~ChildReference() noexcept(false)
            {
                if (Child != nullptr)
                    Child->Release();
            }
        };
        {
            CRampSingleRamp* const ramp = new CRampSingleRamp();
            ChildReference childReference = {nullptr};
            IRampSingle* child = nullptr;
            MakeRampSingle(1.0f, &child);
            childReference.Child = child;
            ramp->AddKey(0.0f, child);
            FalloffRamp = ramp;
        }
        {
            ChildReference childReference = {nullptr};
            FalloffRamp->GetKeyValue(0, &childReference.Child);
            IRampSingle* const child = static_cast<IRampSingle*>(childReference.Child);
            const float endValue = 0.001f;
            child->AddKey(1.0f, &endValue);
            child->SetMode(RAMP_MODE_EASE_OUT);
        }
        cleanup.Remaining = 0;
    }

    // Retail: 0x062373c0
    CFXRadialFieldPropertySet::~CFXRadialFieldPropertySet()
    {
        ReleaseDescriptorSlot(MagnitudeRamp);
        ReleaseDescriptorSlot(ApproachRamp);
        ReleaseDescriptorSlot(RadiusRamp);
        ReleaseDescriptorSlot(FalloffRamp);
    }

    // Two one-key CAnimatedSingleRamps.
    CFXTurbulenceFieldPropertySet::CFXTurbulenceFieldPropertySet()
        : m_ApproachRamp(nullptr), m_MagnitudeRamp(nullptr)
    {
        FieldRampCleanup cleanup = {{&m_ApproachRamp, &m_MagnitudeRamp, nullptr}, 2};
        MakeAnimatedSingleRamp(DEFAULT_TURBULENCE_APPROACH, &m_ApproachRamp);
        MakeAnimatedSingleRamp(DEFAULT_TURBULENCE_MAGNITUDE, &m_MagnitudeRamp);
        cleanup.Remaining = 0;
    }

    CFXTurbulenceFieldPropertySet::~CFXTurbulenceFieldPropertySet() noexcept(false)
    {
        FieldRampCleanup cleanup = {{&m_ApproachRamp, &m_MagnitudeRamp, nullptr}, 2};
        cleanup.ReleaseRemaining();
    }

    // Three one-key CAnimatedSingleRamps.
    // Retail: 0x06219a30
    CFXCollideFieldPropertySet::CFXCollideFieldPropertySet()
        : m_ReflectRamp(nullptr), m_WidthRamp(nullptr), m_HeightRamp(nullptr)
    {
        FieldRampCleanup cleanup = {{&m_ReflectRamp, &m_WidthRamp, &m_HeightRamp}, 3};
        MakeAnimatedSingleRamp(DEFAULT_COLLIDE_REFLECT, &m_ReflectRamp);
        MakeAnimatedSingleRamp(DEFAULT_COLLIDE_WIDTH, &m_WidthRamp);
        MakeAnimatedSingleRamp(DEFAULT_COLLIDE_HEIGHT, &m_HeightRamp);
        cleanup.Remaining = 0;
    }

    CFXCollideFieldPropertySet::~CFXCollideFieldPropertySet() noexcept(false)
    {
        FieldRampCleanup cleanup = {{&m_ReflectRamp, &m_WidthRamp, &m_HeightRamp}, 3};
        cleanup.ReleaseRemaining();
    }

    // A one-key CAnimatedSingleRamp of DEFAULT_DUST_RADIUS.
    // Retail: 0x06212810
    CFXDustFieldPropertySet::CFXDustFieldPropertySet() : m_RadiusRamp(nullptr)
    {
        FieldRampCleanup cleanup = {{&m_RadiusRamp, nullptr, nullptr}, 1};
        MakeAnimatedSingleRamp(DEFAULT_DUST_RADIUS, &m_RadiusRamp);
        cleanup.Remaining = 0;
    }

    CFXDustFieldPropertySet::~CFXDustFieldPropertySet()
    {
        ReleaseDescriptorSlot(m_RadiusRamp);
    }

    // ---- CFXGravityField -------------------------------------------------

    CFXGravityField::CFXGravityField(const char* primaryIID, const char* factoryName)
        : CGenericFXObjectBase(primaryIID, factoryName), m_GravityPropertySet(nullptr), m_Gravity(0.0f)
    {
        m_GravityStep.x = 0.0f;
        m_GravityStep.y = 0.0f;
        m_GravityStep.z = 0.0f;
    }

    // Retail: 0x06223340
    void CFXGravityField::CreatePropertySet()
    {
        CFXGravityFieldPropertySet* const set = new CFXGravityFieldPropertySet();
        m_GravityPropertySet = set;
        AdoptPropertySet(set);
    }

    // The base state comes from InitNodeFromArchetype; the borrowed set cache is copied
    // after it.
    // Retail: 0x062234e0
    Genresult DACOM_API CFXGravityField::CloneNode(IDAComponent** out)
    {
        CFXGravityField* const node = new CFXGravityField(m_PrimaryIID, m_FactoryName);
        node->InitNodeFromArchetype(this);
        node->m_GravityPropertySet = m_GravityPropertySet;
        *out = node;
        return GR_OK;
    }

    // Retail: 0x06223310
    Genresult DACOM_API CFXGravityFieldPropertySet::GetPropAnimatedSingleRamp(
        unsigned long hash, INestedSingleRamp** out)
    {
        if (hash != GRAVITY_FIELD_GRAVITY_HASH)
            return GR_ALE_CREATE_FAIL;
        return HandOutFieldRamp(m_GravityRamp, out);
    }

    // The base rows, then the gravity rows.
    // Retail: 0x06223d70
    int DACOM_API CFXGravityFieldPropertySet::EnumerateProps(NodePropertyRowCallback callback,
                                                             void* context)
    {
        const int result = CFXNodePropertySet::EnumerateProps(callback, context);
        if (result != 0)
            return result;
        return WalkPropertyRows(GRAVITY_PROPERTY_ROWS, callback, context);
    }

    // m_Gravity = Gravity * dt.
    // Retail: 0x06223dd0
    Genresult DACOM_API CFXGravityField::UpdateNode(float dt)
    {
        TickLifetime(dt);
        m_Gravity = (float)(
            GravityProps()->GetGravityRamp()->Eval(m_AppearanceOuterTime, m_Age) * dt);
        return GR_OK;
    }

    // The down vector in the appearance's space, cached in m_GravityStep.
    // Retail: 0x062241a0
    void DACOM_API CFXGravityField::BeginField(IDAComponent* appearance)
    {
        Transform xform;
        ComputeRelativeTransform(appearance, &xform);
        Shared3DMath()->Rotate(m_GravityStep, xform, Vector{0.0f, -m_Gravity, 0.0f});
    }

    // Retail: 0x06224160
    void DACOM_API CFXGravityField::ApplyFieldToVel(Vector* /*pos*/, Vector* vel, float* /*age*/)
    {
        *vel += m_GravityStep;
    }

    // ---- CFXAirField -------------------------------------------------------

    CFXAirField::CFXAirField(const char* primaryIID, const char* factoryName)
        : CGenericFXObjectBase(primaryIID, factoryName), m_AirPropertySet(nullptr),
          m_Magnitude(0.0f), m_Blend(0.0f)
    {
        m_WindVelocity.x = 0.0f;
        m_WindVelocity.y = 0.0f;
        m_WindVelocity.z = 0.0f;
    }

    // Retail: 0x06214010
    void CFXAirField::CreatePropertySet()
    {
        CFXAirFieldPropertySet* const set = new CFXAirFieldPropertySet();
        m_AirPropertySet = set;
        AdoptPropertySet(set);
    }

    // As gravity's, plus -- the only clone that copies node state -- the
    // BeginField-time m_WindVelocity.
    // Retail: 0x062141c0
    Genresult DACOM_API CFXAirField::CloneNode(IDAComponent** out)
    {
        CFXAirField* const node = new CFXAirField(m_PrimaryIID, m_FactoryName);
        node->InitNodeFromArchetype(this);
        node->m_AirPropertySet = m_AirPropertySet;
        node->m_WindVelocity = m_WindVelocity;
        *out = node;
        return GR_OK;
    }

    // Retail: 0x06213fd0
    Genresult DACOM_API CFXAirFieldPropertySet::GetPropAnimatedSingleRamp(unsigned long hash,
                                                                          INestedSingleRamp** out)
    {
        if (hash == AIR_FIELD_APPROACH_HASH)
            return HandOutFieldRamp(m_ApproachRamp, out);
        if (hash == AIR_FIELD_MAGNITUDE_HASH)
            return HandOutFieldRamp(m_MagnitudeRamp, out);
        return GR_ALE_CREATE_FAIL;
    }

    // The base rows, then the air rows.
    // Retail: 0x06214750
    int DACOM_API CFXAirFieldPropertySet::EnumerateProps(NodePropertyRowCallback callback,
                                                         void* context)
    {
        const int result = CFXNodePropertySet::EnumerateProps(callback, context);
        if (result != 0)
            return result;
        return WalkPropertyRows(AIR_PROPERTY_ROWS, callback, context);
    }

    // Retail: 0x062147b0
    Genresult DACOM_API CFXAirField::UpdateNode(float dt)
    {
        TickLifetime(dt);
        CFXAirFieldPropertySet* const set = AirProps();
        const float approach = (float)set->GetApproachRamp()->Eval(m_AppearanceOuterTime, m_Age);
        m_Magnitude = (float)set->GetMagnitudeRamp()->Eval(m_AppearanceOuterTime, m_Age);
        m_Blend = std::min<float>(dt * approach * APPROACH_BLEND_RATE, 1.0f);
        return GR_OK;
    }

    // As gravity's, with (0, m_Magnitude, 0) cached in m_WindVelocity.
    // Retail: 0x06214bf0
    void DACOM_API CFXAirField::BeginField(IDAComponent* appearance)
    {
        Transform xform;
        ComputeRelativeTransform(appearance, &xform);
        Shared3DMath()->Rotate(m_WindVelocity, xform, Vector{0.0f, m_Magnitude, 0.0f});
    }

    // Retail: 0x06214b80
    void DACOM_API CFXAirField::ApplyFieldToVel(Vector* /*pos*/, Vector* vel, float* /*age*/)
    {
        *vel += (m_WindVelocity - *vel) * m_Blend;
    }

    // ---- CFXRadialField ------------------------------------------------------

    CFXRadialField::CFXRadialField(const char* primaryIID, const char* factoryName)
        : CGenericFXObjectBase(primaryIID, factoryName), m_RadialPropertySet(nullptr),
          m_Magnitude(0.0f), m_Blend(0.0f), m_DistScale(0.0f)
    {
        m_FieldOrigin.x = 0.0f;
        m_FieldOrigin.y = 0.0f;
        m_FieldOrigin.z = 0.0f;
    }

    // Retail: 0x06236280
    void CFXRadialField::CreatePropertySet()
    {
        CFXRadialFieldPropertySet* const set = new CFXRadialFieldPropertySet();
        AdoptPropertySet(set);
        m_RadialPropertySet = set;
    }

    // Cache the shared property set after the base node takes its reference.
    // Retail: 0x06236360
    Genresult DACOM_API CFXRadialField::CloneNode(IDAComponent** out)
    {
        CFXRadialField* const node = new CFXRadialField(m_PrimaryIID, m_FactoryName);
        node->InitNodeFromArchetype(this);
        node->m_RadialPropertySet = m_RadialPropertySet;
        *out = node;
        return GR_OK;
    }

    // Retail: 0x06236250
    Genresult DACOM_API CFXRadialFieldPropertySet::GetPropSingleRampRamp(unsigned long hash,
                                                                         INestedSingleRamp** out)
    {
        if (hash != RADIAL_FIELD_ATTENUATION_HASH)
            return GR_ALE_CREATE_FAIL;
        return HandOutFieldRamp(FalloffRamp, out);
    }

    // Retail: 0x06236200
    Genresult DACOM_API CFXRadialFieldPropertySet::GetPropAnimatedSingleRamp(
        unsigned long hash, INestedSingleRamp** out)
    {
        if (hash == RADIAL_FIELD_RADIUS_HASH)
            return HandOutFieldRamp(RadiusRamp, out);
        if (hash == RADIAL_FIELD_MAGNITUDE_HASH)
            return HandOutFieldRamp(MagnitudeRamp, out);
        if (hash == RADIAL_FIELD_APPROACH_HASH)
            return HandOutFieldRamp(ApproachRamp, out);
        return GR_ALE_CREATE_FAIL;
    }

    // The base rows, then the radial rows.
    // Retail: 0x062369d0
    int DACOM_API CFXRadialFieldPropertySet::EnumerateProps(NodePropertyRowCallback callback,
                                                            void* context)
    {
        const int result = CFXNodePropertySet::EnumerateProps(callback, context);
        if (result != 0)
            return result;
        return WalkPropertyRows(RADIAL_PROPERTY_ROWS, callback, context);
    }

    // ApplyFieldToVel negates the magnitude at its one use.
    // Retail: 0x06236450
    Genresult DACOM_API CFXRadialField::UpdateNode(float dt)
    {
        TickLifetime(dt);
        CFXRadialFieldPropertySet* const set = RadialProps();
        const float radius = (float)set->RadiusRamp->Eval(m_AppearanceOuterTime, m_Age);
        m_DistScale = 1.0f / std::max<float>(radius, RADIAL_MIN_RADIUS);
        const float approach = (float)set->ApproachRamp->Eval(m_AppearanceOuterTime, m_Age);
        m_Magnitude = (float)set->MagnitudeRamp->Eval(m_AppearanceOuterTime, m_Age);
        m_Blend = std::min<float>(dt * approach * APPROACH_BLEND_RATE, 1.0f);
        return GR_OK;
    }

    // The field origin in the appearance's space, cached in m_FieldOrigin.
    // Retail: 0x06236ea0
    void DACOM_API CFXRadialField::BeginField(IDAComponent* appearance)
    {
        Transform xform;
        ComputeRelativeTransform(appearance, &xform);
        Shared3DMath()->TransformXform(m_FieldOrigin, xform, Vector{0.0f, 0.0f, 0.0f});
    }

    // Blend toward a radial velocity. The attenuation ramp takes the distance in units of radius.
    // Retail: 0x06236d90
    void DACOM_API CFXRadialField::ApplyFieldToVel(Vector* pos, Vector* vel, float* /*age*/)
    {
        const Vector offset = m_FieldOrigin - *pos;
        const float distance = std::min<float>(Length(offset) * m_DistScale, 1.0f);
        const float scale =
            (float)(RadialProps()->FalloffRamp->Eval(m_AppearanceOuterTime, distance) * -m_Magnitude);
        *vel += (offset * scale - *vel) * m_Blend;
    }

    // ---- CFXTurbulenceField --------------------------------------------------

    CFXTurbulenceField::CFXTurbulenceField(const char* primaryIID, const char* factoryName)
        : CGenericFXObjectBase(primaryIID, factoryName), m_TurbulencePropertySet(nullptr),
          m_Blend(0.0f), m_Magnitude(0.0f)
    {
    }

    // Retail: 0x0623d4b0
    void CFXTurbulenceField::CreatePropertySet()
    {
        CFXTurbulenceFieldPropertySet* const set = new CFXTurbulenceFieldPropertySet();
        m_TurbulencePropertySet = set;
        AdoptPropertySet(set);
    }

    // Cache the shared property set after the base node takes its reference.
    // Retail: 0x0623d640
    Genresult DACOM_API CFXTurbulenceField::CloneNode(IDAComponent** out)
    {
        CFXTurbulenceField* const node = new CFXTurbulenceField(m_PrimaryIID, m_FactoryName);
        node->InitNodeFromArchetype(this);
        node->m_TurbulencePropertySet = m_TurbulencePropertySet;
        *out = node;
        return GR_OK;
    }

    // Retail: 0x0623d470
    Genresult DACOM_API CFXTurbulenceFieldPropertySet::GetPropAnimatedSingleRamp(
        unsigned long hash, INestedSingleRamp** out)
    {
        if (hash == TURBULENCE_FIELD_APPROACH_HASH)
            return HandOutFieldRamp(m_ApproachRamp, out);
        if (hash == TURBULENCE_FIELD_MAGNITUDE_HASH)
            return HandOutFieldRamp(m_MagnitudeRamp, out);
        return GR_ALE_CREATE_FAIL;
    }

    // The base rows, then the turbulence rows.
    // Retail: 0x0623df40
    int DACOM_API CFXTurbulenceFieldPropertySet::EnumerateProps(NodePropertyRowCallback callback,
                                                                void* context)
    {
        const int result = CFXNodePropertySet::EnumerateProps(callback, context);
        if (result != 0)
            return result;
        return WalkPropertyRows(TURBULENCE_PROPERTY_ROWS, callback, context);
    }

    // Retail: 0x0623dfa0
    Genresult DACOM_API CFXTurbulenceField::UpdateNode(float dt)
    {
        TickLifetime(dt);
        CFXTurbulenceFieldPropertySet* const set = TurbulenceProps();
        const float approach = (float)set->GetApproachRamp()->Eval(m_AppearanceOuterTime, m_Age);
        m_Magnitude = (float)set->GetMagnitudeRamp()->Eval(m_AppearanceOuterTime, m_Age);
        m_Blend = std::min<float>(dt * approach * APPROACH_BLEND_RATE, 1.0f);
        return GR_OK;
    }

    // Blends the velocity towards a random direction with a random speed up to m_Magnitude. The
    // first draw is y, the second x.
    // Retail: 0x0623e370
    void DACOM_API CFXTurbulenceField::ApplyFieldToVel(Vector* /*pos*/, Vector* vel, float* /*age*/)
    {
        Vector direction;
        direction.y = (float)((AlchemyRand01() - 0.5) * 2.0);
        direction.x = (float)((AlchemyRand01() - 0.5) * 2.0);
        direction.z = (float)((AlchemyRand01() - 0.5) * 2.0);
        const float speed = (float)(AlchemyRand01() * m_Magnitude);
        *vel += (Normalize(direction) * speed - *vel) * m_Blend;
    }

    // ---- CFXCollideField -----------------------------------------------------

    CFXCollideField::CFXCollideField(const char* primaryIID, const char* factoryName)
        : CGenericFXObjectBase(primaryIID, factoryName), m_CollidePropertySet(nullptr),
          m_Reflect(0.0f), m_UpdateDt(0.0f)
    {
        m_Normal = {0.0f, 0.0f, 0.0f};
        m_Corner = {0.0f, 0.0f, 0.0f};
        m_ScaledNormal = {0.0f, 0.0f, 0.0f};
    }

    // Retail: 0x06219d30
    void CFXCollideField::CreatePropertySet()
    {
        CFXCollideFieldPropertySet* const set = new CFXCollideFieldPropertySet();
        m_CollidePropertySet = set;
        AdoptPropertySet(set);
    }

    // Cache the shared property set after the base node takes its reference.
    // Retail: 0x06219e10
    Genresult DACOM_API CFXCollideField::CloneNode(IDAComponent** out)
    {
        CFXCollideField* const node = new CFXCollideField(m_PrimaryIID, m_FactoryName);
        node->InitNodeFromArchetype(this);
        // The source's non-owning cache is reloaded after the helper returns.
        node->m_CollidePropertySet = m_CollidePropertySet;
        *out = node;
        return GR_OK;
    }

    // The constructor and InitNodeFromArchetype, nothing else.
    // Retail: 0x0620e510
    Genresult DACOM_API CFLBeamField::CloneNode(IDAComponent** out)
    {
        CFLBeamField* const node = new (std::nothrow) CFLBeamField(m_PrimaryIID, m_FactoryName);
        // The allocation fails when memory is exhausted.
        if (node == nullptr)
            return GR_OUT_OF_MEMORY;
        node->InitNodeFromArchetype(this);
        *out = node;
        return GR_OK;
    }

    // Each ramp answers to its table hash and to one alias hash.
    // Retail: 0x06219cb0
    Genresult DACOM_API CFXCollideFieldPropertySet::GetPropAnimatedSingleRamp(
        unsigned long hash, INestedSingleRamp** out)
    {
        if (hash == COLLIDE_FIELD_REFLECTIVITY_HASH || hash == COLLIDE_FIELD_REFLECTIVITY_ALIAS_HASH)
            return HandOutFieldRamp(m_ReflectRamp, out);
        if (hash == COLLIDE_FIELD_WIDTH_HASH || hash == COLLIDE_FIELD_WIDTH_ALIAS_HASH)
            return HandOutFieldRamp(m_WidthRamp, out);
        if (hash == COLLIDE_FIELD_HEIGHT_HASH || hash == COLLIDE_FIELD_HEIGHT_ALIAS_HASH)
            return HandOutFieldRamp(m_HeightRamp, out);
        return GR_ALE_CREATE_FAIL;
    }

    // The base rows, then the collide rows.
    // Retail: 0x0621a720
    int DACOM_API CFXCollideFieldPropertySet::EnumerateProps(NodePropertyRowCallback callback,
                                                             void* context)
    {
        const int result = CFXNodePropertySet::EnumerateProps(callback, context);
        if (result != 0)
            return result;
        return WalkPropertyRows(COLLIDE_PROPERTY_ROWS, callback, context);
    }

    // m_Reflect = Eval(CollideField_Reflectivity), m_UpdateDt = dt.
    // Retail: 0x0621a780
    Genresult DACOM_API CFXCollideField::UpdateNode(float dt)
    {
        TickLifetime(dt);
        m_Reflect = (float)CollideProps()->GetReflectRamp()->Eval(m_AppearanceOuterTime, m_Age);
        m_UpdateDt = dt;
        return GR_OK;
    }

    // The field in the appearance's space; the plane normal, corner and scaled normal follow.
    // Retail: 0x0621ab20
    void DACOM_API CFXCollideField::BeginField(IDAComponent* appearance)
    {
        Transform xform;
        ComputeRelativeTransform(appearance, &xform);
        Vector normal;
        Shared3DMath()->Rotate(normal, xform, Vector{0.0f, 1.0f, 0.0f});
        m_Normal = Normalize(normal);
        Shared3DMath()->TransformXform(m_Corner, xform, Vector{1.0f, 0.0f, 1.0f});
        m_ScaledNormal = m_Normal * COLLIDE_NORMAL_SCALE;
    }

    // Sweep from a point five units along the normal to the particle's predicted position.
    // On impact move to the plane before testing whether to reflect the velocity.
    // Retail: 0x0621a0e0
    void DACOM_API CFXCollideField::ApplyFieldToVel(Vector* pos, Vector* vel, float* /*age*/)
    {
        const Vector start = *pos + m_ScaledNormal;
        const float startDistance = Dot(start - m_Corner, m_Normal);
        if (startDistance < 0.0f)
            return;

        const Vector step = *vel * m_UpdateDt;
        if (Dot(step, m_Normal) < 0.0f)
            return;

        const Vector sweep = step - m_ScaledNormal;
        const float endDistance = Dot(start + sweep - m_Corner, m_Normal);
        if (endDistance > 0.0f)
            return;

        const float hitTime = startDistance / (startDistance - endDistance);
        *pos = start + sweep * hitTime;

        const float speed = Length(*vel);
        if (speed <= COLLIDE_SPEED_EPSILON)
            return;

        const Vector direction = *vel * (1.0f / speed);
        const Vector reflected = m_Normal * (2.0f * Dot(direction, m_Normal)) - direction;
        *vel = reflected * -(speed * m_Reflect);

        // Back up along the reflected velocity for the remaining fraction of the step.
        *pos -= *vel * ((1.0f - hitTime) * m_UpdateDt);
    }

    // ---- CFLBeamField --------------------------------------------------------
    // No overrides: BeginField and ApplyFieldToVel are no-ops, as the inherited ones are.

    // ---- CFLDustField --------------------------------------------------------

    CFLDustField::CFLDustField(const char* primaryIID, const char* factoryName)
        : CGenericFXObjectBase(primaryIID, factoryName), m_DustPropertySet(nullptr),
          m_Radius(0.0f), m_RadiusSq(0.0f)
    {
    }

    // Retail: 0x06212960
    void CFLDustField::CreatePropertySet()
    {
        CFXDustFieldPropertySet* const set = new CFXDustFieldPropertySet();
        m_DustPropertySet = set;
        AdoptPropertySet(set);
    }

    // Cache the shared property set after the base node takes its reference.
    // Retail: 0x06212b00
    Genresult DACOM_API CFLDustField::CloneNode(IDAComponent** out)
    {
        CFLDustField* const node = new CFLDustField(m_PrimaryIID, m_FactoryName);
        node->InitNodeFromArchetype(this);
        node->m_DustPropertySet = m_DustPropertySet;
        *out = node;
        return GR_OK;
    }

    // Retail: 0x06212930
    Genresult DACOM_API CFXDustFieldPropertySet::GetPropAnimatedSingleRamp(unsigned long hash,
                                                                           INestedSingleRamp** out)
    {
        if (hash != SPHERE_EMITTER_MAX_RADIUS_HASH)
            return GR_ALE_CREATE_FAIL;
        return HandOutFieldRamp(m_RadiusRamp, out);
    }

    // The base rows, then the dust rows.
    // Retail: 0x062136f0
    int DACOM_API CFXDustFieldPropertySet::EnumerateProps(NodePropertyRowCallback callback,
                                                          void* context)
    {
        const int result = CFXNodePropertySet::EnumerateProps(callback, context);
        if (result != 0)
            return result;
        return WalkPropertyRows(DUST_FIELD_PROPERTY_ROWS, callback, context);
    }

    // Retail: 0x06212c20
    Genresult DACOM_API CFLDustField::UpdateNode(float dt)
    {
        TickLifetime(dt);
        m_Radius = (float)DustProps()->GetRadiusRamp()->Eval(m_AppearanceOuterTime, m_Age);
        m_RadiusSq = m_Radius * m_Radius;
        return GR_OK;
    }

    // Outside the radius a particle's age becomes FLT_MAX, which ends it. Inside, its age follows
    // its height in the field and fades towards the edge of the lower half.
    // Retail: 0x06212c90
    void DACOM_API CFLDustField::ApplyFieldToVel(Vector* pos, Vector* /*vel*/, float* age)
    {
        Vector local;
        Shared3DMath()->InverseTransform(local, m_NodeWorldXform, *pos);
        const float distanceSquared = Dot(local, local);
        if (distanceSquared > m_RadiusSq)
        {
            *age = FLT_MAX;
            return;
        }
        const float height = 1.0f - (m_Radius - local.z) / (m_Radius * 2.0f);
        float fade = 1.0f;
        const float fadeStart = m_RadiusSq * DUST_FADE_START;
        if (local.z < 0.0f && distanceSquared > fadeStart)
            fade = 1.0f - (distanceSquared - fadeStart) / (m_RadiusSq - fadeStart);
        *age = height * fade * 10.0f;
    }

} // namespace AlchemyImpl
