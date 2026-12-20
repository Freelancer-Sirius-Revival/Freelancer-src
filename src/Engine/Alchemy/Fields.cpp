// The field leaves: typed property sets and the behaviour of each field on particle velocity.
// Declared in Fields.h.
//
// Retail: alchemy.dll.

#include "Fields.h"

#include "Shared.h"
#include "MathKernels.h"
#include "Ramp.h"
#include "Decomp/BitCast.h"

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

        // CFXRadialField::UpdateNode: a radius below RADIAL_MIN_RADIUS_TEST (compared in
        // double) is replaced by RADIAL_MIN_RADIUS, the same value rounded to float.
        constexpr double RADIAL_MIN_RADIUS_TEST = 0.001;
        constexpr float RADIAL_MIN_RADIUS = 0.001f;

        // CFXDustField::ApplyFieldToVel: below the plane, the part of the squared radius
        // beyond which a particle fades out.
        constexpr float DUST_FADE_START = 0.8f;

        // CFXCollideField::BeginField's scale of the unit plane normal into m_ScaledNormal.
        const float COLLIDE_NORMAL_SCALE = 5.0f;

        // CFXCollideField::ApplyFieldToVel's post-impact speed gate -- below it only the
        // impact position is written, the velocity is not reflected.
        const double COLLIDE_SPEED_EPSILON = 0.001;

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

    CFXGravityField::~CFXGravityField()
    {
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
        const Vector source = { 0.0f, -m_Gravity, 0.0f };
        CI3DMathEngine* math = Shared3DMath();
        Vector result;
        math->Rotate(result, xform, source);
        m_GravityStep = result;
    }

    // Retail: 0x06224160
    void DACOM_API CFXGravityField::ApplyFieldToVel(float* posVel6, float* /*Age*/)
    {
        float* vel = posVel6 + 3;
        vel[0] += m_GravityStep.x;
        vel[1] += m_GravityStep.y;
        vel[2] += m_GravityStep.z;
    }

    // ---- CFXAirField -------------------------------------------------------

    CFXAirField::CFXAirField(const char* primaryIID, const char* factoryName)
        : CGenericFXObjectBase(primaryIID, factoryName), m_AirPropertySet(nullptr),
          m_Approach(0.0f), m_Magnitude(0.0f),
          m_Blend(0.0f)
    {
        m_WindVelocity.x = 0.0f;
        m_WindVelocity.y = 0.0f;
        m_WindVelocity.z = 0.0f;
    }

    CFXAirField::~CFXAirField()
    {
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

    // m_Blend is kept when <= 1 or unordered.
    // Retail: 0x062147b0
    Genresult DACOM_API CFXAirField::UpdateNode(float dt)
    {
        TickLifetime(dt);
        CFXAirFieldPropertySet* const set = AirProps();
        m_Approach = (float)set->GetApproachRamp()->Eval(m_AppearanceOuterTime, m_Age);
        m_Magnitude = (float)set->GetMagnitudeRamp()->Eval(m_AppearanceOuterTime, m_Age);
        m_Blend = dt * m_Approach * APPROACH_BLEND_RATE;
        if (m_Blend > 1.0f)
            m_Blend = 1.0f;
        return GR_OK;
    }

    // As gravity's, with (0, m_Magnitude, 0) cached in m_WindVelocity.
    // Retail: 0x06214bf0
    void DACOM_API CFXAirField::BeginField(IDAComponent* appearance)
    {
        Transform xform;
        ComputeRelativeTransform(appearance, &xform);
        const Vector source = { 0.0f, m_Magnitude, 0.0f };
        CI3DMathEngine* math = Shared3DMath();
        Vector result;
        math->Rotate(result, xform, source);
        m_WindVelocity = result;
    }

    // Retail: 0x06214b80
    void DACOM_API CFXAirField::ApplyFieldToVel(float* posVel6, float* /*Age*/)
    {
        float* vel = posVel6 + 3;
        LerpVel3(vel, m_WindVelocity, m_Blend);
    }

    // ---- CFXRadialField ------------------------------------------------------

    CFXRadialField::CFXRadialField(const char* primaryIID, const char* factoryName)
        : CGenericFXObjectBase(primaryIID, factoryName), m_RadialPropertySet(nullptr),
          m_Magnitude(0.0f), m_Approach(0.0f),
          m_Blend(0.0f), m_DistScale(0.0f)
    {
        m_FieldOrigin.x = 0.0f;
        m_FieldOrigin.y = 0.0f;
        m_FieldOrigin.z = 0.0f;
    }

    CFXRadialField::~CFXRadialField()
    {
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

    // An ordered radius < RADIAL_MIN_RADIUS_TEST becomes RADIAL_MIN_RADIUS before 1 / R.
    // ApplyFieldToVel negates the magnitude at its one use.
    // Retail: 0x06236450
    Genresult DACOM_API CFXRadialField::UpdateNode(float dt)
    {
        TickLifetime(dt);
        CFXRadialFieldPropertySet* const set = RadialProps();
        const double radius = set->RadiusRamp->Eval(m_AppearanceOuterTime, m_Age);
        if (radius < RADIAL_MIN_RADIUS_TEST)
            m_DistScale = (float)(1.0 / (double)RADIAL_MIN_RADIUS);
        else
            m_DistScale = (float)(1.0 / radius);
        m_Approach = (float)set->ApproachRamp->Eval(m_AppearanceOuterTime, m_Age);
        m_Magnitude = (float)set->MagnitudeRamp->Eval(m_AppearanceOuterTime, m_Age);
        m_Blend = dt * m_Approach * APPROACH_BLEND_RATE;
        if (m_Blend > 1.0f)
            m_Blend = 1.0f;
        return GR_OK;
    }

    // The field origin in the appearance's space, cached in m_FieldOrigin.
    // Retail: 0x06236ea0
    void DACOM_API CFXRadialField::BeginField(IDAComponent* appearance)
    {
        Transform xform;
        TransformSetIdentity(xform);
        ComputeRelativeTransform(appearance, &xform);
        const Vector origin = { 0.0f, 0.0f, 0.0f };
        CI3DMathEngine* math = Shared3DMath();
        Vector transformedOrigin;
        math->TransformXform(transformedOrigin,
            xform, origin);
        m_FieldOrigin = transformedOrigin;
    }

    // Blend toward a radial velocity. The attenuation ramp takes the distance in units of radius.
    // Retail: 0x06236d90
    void DACOM_API CFXRadialField::ApplyFieldToVel(float* posVel6, float* /*Age*/)
    {
        float* vel = posVel6 + 3;
        // dx, dy are stored as float; dz is stored too, but the unrounded difference stays
        // in double and multiplies the stored float.
        const float dx = m_FieldOrigin.x - posVel6[0];
        const float dy = m_FieldOrigin.y - posVel6[1];
        const double dzExt = (double)m_FieldOrigin.z - posVel6[2];
        const float dz = (float)dzExt;
        // Summed in the order z, x, y, all in the FPU.
        const double distExt =
            std::sqrt(dzExt * dz + (double)dx * dx + (double)dy * dy) *
            m_DistScale;
        // Kept when <= 1 or unordered.
        float dist = (float)distExt;
        if (distExt > 1.0)
            dist = 1.0f;
        // The falloff ramp is not null-checked.
        const double scale =
            RadialProps()->FalloffRamp->Eval(m_AppearanceOuterTime, dist) * -m_Magnitude;
        // targetX stays in double; targetY and targetZ are stored as float.
        const double targetX = (double)dx * scale;
        const float targetY = (float)((double)dy * scale);
        const float targetZ = (float)((double)dz * scale);
        // m_Blend: min(dt * approach * APPROACH_BLEND_RATE, 1.0f) from UpdateNode.
        LerpVel3(vel, targetX, targetY, targetZ, m_Blend);
    }

    // ---- CFXTurbulenceField --------------------------------------------------

    CFXTurbulenceField::CFXTurbulenceField(const char* primaryIID, const char* factoryName)
        : CGenericFXObjectBase(primaryIID, factoryName), m_TurbulencePropertySet(nullptr),
          m_Approach(0.0f), m_Blend(0.0f),
          m_Magnitude(0.0f)
    {
    }

    CFXTurbulenceField::~CFXTurbulenceField()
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

    // m_Blend is computed in double and kept when <= 1 or unordered.
    // Retail: 0x0623dfa0
    Genresult DACOM_API CFXTurbulenceField::UpdateNode(float dt)
    {
        TickLifetime(dt);
        CFXTurbulenceFieldPropertySet* const set = TurbulenceProps();
        const double approach = set->GetApproachRamp()->Eval(m_AppearanceOuterTime, m_Age);
        CFXTurbulenceFieldPropertySet* const magnitudeSet = TurbulenceProps();
        m_Approach = (float)approach;
        m_Magnitude = (float)magnitudeSet->GetMagnitudeRamp()->Eval(m_AppearanceOuterTime, m_Age);
        const double blend = (double)dt * m_Approach * (double)APPROACH_BLEND_RATE;
        m_Blend = (float)blend;
        if (blend > 1.0)
            m_Blend = 1.0f;
        return GR_OK;
    }

    // No-op.
    // Retail: 0x0623e4a0
    void DACOM_API CFXTurbulenceField::BeginField(IDAComponent* /*Appearance*/)
    {
    }

    // A random unit direction (fast inverse square root) -- the second draw is x, the
    // first is y -- scaled by rand * m_Magnitude and blended into the velocity. No
    // zero-length guard.
    // Retail: 0x0623e370
    void DACOM_API CFXTurbulenceField::ApplyFieldToVel(float* posVel6, float* /*Age*/)
    {
        float* vel = posVel6 + 3;
        // Each draw stays in double; r1 and r2 are stored as float, r3 stays in double.
        const float r1 = (float)((AlchemyRand01() - 0.5) * 2.0);
        const float r2 = (float)((AlchemyRand01() - 0.5) * 2.0);
        const double r3 = (AlchemyRand01() - 0.5) * 2.0;
        const float lengthSq = (float)(r3 * r3 + (double)r2 * r2 +
                                                  (double)r1 * r1);
        const long bits = BitCast<long>(lengthSq);
        const long guessBits = INV_SQRT_SEED - (bits >> 1);
        const float guess = BitCast<float>(guessBits);
        const double scale =
            (1.5 - (double)guess * guess * lengthSq * 0.5) * guess;
        float dir[3];
        dir[0] = (float)(r2 * scale);
        dir[1] = (float)(r1 * scale);
        dir[2] = (float)(r3 * scale);
        // The push and the x product stay in the FPU; y and z are stored as float.
        const double push = AlchemyRand01() * m_Magnitude;
        const double targetX = (double)dir[0] * push;
        const float targetY = (float)((double)dir[1] * push);
        const float targetZ = (float)((double)dir[2] * push);
        LerpVel3(vel, targetX, targetY, targetZ, m_Blend);
    }

    // ---- CFXCollideField -----------------------------------------------------

    CFXCollideField::CFXCollideField(const char* primaryIID, const char* factoryName)
        : CGenericFXObjectBase(primaryIID, factoryName), m_CollidePropertySet(nullptr),
          m_Reflect(0.0f), m_UpdateDt(0.0f)
    {
        m_Normal = {0.0f, 0.0f, 0.0f};
        m_Corner = {0.0f, 0.0f, 0.0f};
        m_ScaledNormal = {0.0f, 0.0f, 0.0f};
        TransformSetIdentity(m_BeginXform);
    }

    CFXCollideField::~CFXCollideField()
    {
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

    // The field in the appearance's space (m_BeginXform); the plane normal, corner and
    // scaled normal follow.
    // Retail: 0x0621ab20
    void DACOM_API CFXCollideField::BeginField(IDAComponent* appearance)
    {
        ComputeRelativeTransform(appearance, &m_BeginXform);
        const Vector normalSource = { 0.0f, 1.0f, 0.0f };
        CI3DMathEngine* math = Shared3DMath();
        Vector rotatedNormal;
        math->Rotate(rotatedNormal, m_BeginXform,
                     normalSource);
        m_Normal = rotatedNormal;
        // The length stays in the FPU. No zero-length guard.
        const double lengthSq = (double)m_Normal.x * m_Normal.x +
                                (double)m_Normal.y * m_Normal.y +
                                (double)m_Normal.z * m_Normal.z;
        const double invLength = 1.0 / ComputeAlchemyFpuSquareRoot(lengthSq);
        StoreAlchemyFpuFloat(m_Normal.x, invLength * m_Normal.x);
        StoreAlchemyFpuFloat(m_Normal.y, invLength * m_Normal.y);
        StoreAlchemyFpuFloat(m_Normal.z, invLength * m_Normal.z);
        const Vector cornerSource = { 1.0f, 0.0f, 1.0f };
        math = Shared3DMath();
        Vector transformedCorner;
        math->TransformXform(transformedCorner, m_BeginXform,
                             cornerSource);
        m_Corner = transformedCorner;
        m_ScaledNormal.x = m_Normal.x * COLLIDE_NORMAL_SCALE;
        m_ScaledNormal.y = m_Normal.y * COLLIDE_NORMAL_SCALE;
        m_ScaledNormal.z = m_Normal.z * COLLIDE_NORMAL_SCALE;
    }

    // Sweep from a point five units along the normal to the particle's predicted position.
    // On impact move to the plane before testing whether to reflect the velocity.
    // Retail: 0x0621a0e0
    void DACOM_API CFXCollideField::ApplyFieldToVel(float* posVel6, float* /*Age*/)
    {
        // Every 3-vector temporary is stored as float per component; dot products and
        // scalars stay in double and are summed in z, y, x order.
        float* pos = posVel6;
        float* vel = posVel6 + 3;
        const Vector& n = m_Normal;

        const float start[3] = { pos[0] + m_ScaledNormal.x, pos[1] + m_ScaledNormal.y,
                                 pos[2] + m_ScaledNormal.z };
        const float startOffset[3] = { start[0] - m_Corner.x, start[1] - m_Corner.y,
                                       start[2] - m_Corner.z };
        // An ordered startDistance < 0 exits; equal and unordered go on.
        const double startDistance = ((double)startOffset[2] * n.z + (double)startOffset[1] * n.y) +
                                     (double)startOffset[0] * n.x;
        if (startDistance < 0.0)
            return;
        const float roundedStart = (float)startDistance;

        const float dt = m_UpdateDt;
        const float step[3] = { dt * vel[0], dt * vel[1], dt * vel[2] };
        const double normalStep = ((double)step[2] * n.z + (double)step[1] * n.y) +
                                  (double)step[0] * n.x;
        if (normalStep < 0.0)
            return;

        const float sweep[3] = { step[0] - m_ScaledNormal.x, step[1] - m_ScaledNormal.y,
                                 step[2] - m_ScaledNormal.z };
        const float end[3] = { sweep[0] + start[0], sweep[1] + start[1], sweep[2] + start[2] };
        const float endOffset[3] = { end[0] - m_Corner.x, end[1] - m_Corner.y,
                                     end[2] - m_Corner.z };
        // <= 0 or unordered goes on.
        const double endDistance = ((double)endOffset[2] * n.z + (double)endOffset[1] * n.y) +
                                   (double)endOffset[0] * n.x;
        if (endDistance > 0.0)
            return;

        // Uses the float-stored startDistance.
        const float t = (float)((double)roundedStart /
                               ((double)roundedStart - endDistance));
        const float toImpact[3] = { sweep[0] * t, sweep[1] * t, sweep[2] * t };
        pos[0] = toImpact[0] + start[0];
        pos[1] = toImpact[1] + start[1];
        pos[2] = toImpact[2] + start[2];

        // Speed <= 0.001 or unordered returns with the position already written.
        const float speed = (float)(
            std::sqrt((double)vel[0] * vel[0] + (double)vel[1] * vel[1] +
                      (double)vel[2] * vel[2]));
        if (!((double)speed > COLLIDE_SPEED_EPSILON))
            return;

        const double invSpeed = 1.0 / (double)speed;
        const float dir[3] = { (float)(invSpeed * vel[0]),
                               (float)(invSpeed * vel[1]),
                               (float)(invSpeed * vel[2]) };
        // Reflection: a copy of n scaled by k, minus dir.
        const double dotDirN =
            ((double)dir[2] * n.z + (double)dir[1] * n.y) +
            (double)dir[0] * n.x;
        const float k = (float)(dotDirN + dotDirN);
        float reflected[3] = { k * n.x, k * n.y, k * n.z };
        reflected[0] = reflected[0] - dir[0];
        reflected[1] = reflected[1] - dir[1];
        reflected[2] = reflected[2] - dir[2];
        const double velScale = -((double)speed * m_Reflect);
        vel[0] = (float)(velScale * reflected[0]);
        vel[1] = (float)(velScale * reflected[1]);
        vel[2] = (float)(velScale * reflected[2]);

        // Back up along the reflected velocity for the remaining fraction of the step.
        const double residual = (1.0 - (double)t) * dt;
        const float remainingStep[3] = { (float)(residual * vel[0]),
                                         (float)(residual * vel[1]),
                                         (float)(residual * vel[2]) };
        pos[0] = pos[0] - remainingStep[0];
        pos[1] = pos[1] - remainingStep[1];
        pos[2] = pos[2] - remainingStep[2];
    }

    // ---- CFLBeamField --------------------------------------------------------
    // No overrides: BeginField and ApplyFieldToVel are no-ops, as the inherited ones are.

    // ---- CFLDustField --------------------------------------------------------

    CFLDustField::CFLDustField(const char* primaryIID, const char* factoryName)
        : CGenericFXObjectBase(primaryIID, factoryName), m_DustPropertySet(nullptr),
          m_Radius(0.0f), m_RadiusSq(0.0f), m_UpdateDt(0.0f)
    {
        TransformSetIdentity(m_BeginXform);
    }

    CFLDustField::~CFLDustField()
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

    // m_UpdateDt is stored before TickLifetime; m_RadiusSq uses the unrounded radius.
    // Retail: 0x06212c20
    Genresult DACOM_API CFLDustField::UpdateNode(float dt)
    {
        m_UpdateDt = dt;
        TickLifetime(dt);
        const double radius = DustProps()->GetRadiusRamp()->Eval(m_AppearanceOuterTime, m_Age);
        m_Radius = (float)radius;
        m_RadiusSq = (float)(radius * radius);
        return GR_OK;
    }

    // The relative transform into m_BeginXform. ApplyFieldToVel does not read it.
    // Retail: 0x06212c70
    void DACOM_API CFLDustField::BeginField(IDAComponent* appearance)
    {
        ComputeRelativeTransform(appearance, &m_BeginXform);
    }

    // The particle position in the field's space; outside the radius the age becomes
    // FLT_MAX and the function returns (<= or unordered goes on). Otherwise the age is
    // rewritten from the height and a bottom fade band.
    // Retail: 0x06212c90
    void DACOM_API CFLDustField::ApplyFieldToVel(float* posVel6, float* age)
    {
        CI3DMathEngine* math = Shared3DMath();
        Vector local = { 0.0f, 0.0f, 0.0f };
        math->InverseTransform(local,
                                          m_NodeWorldXform,
                                          *reinterpret_cast<const Vector*>(posVel6));
        const double distSqExt = ((double)local.y * local.y +
                                  (double)local.x * local.x) +
                                 (double)local.z * local.z;
        float distSq;
        StoreAlchemyFpuFloat(distSq, distSqExt);
        if (distSqExt > m_RadiusSq)
        {
            *age = FLT_MAX;
            return;
        }
        const double height =
            1.0 - ((double)m_Radius - local.z) /
                      ((double)m_Radius + (double)m_Radius);
        double fade = 1.0;
        if (local.z < 0.0f)
        {
            const float band = m_RadiusSq * DUST_FADE_START;
            if (distSq > band)
                fade = 1.0 - ((double)distSq - band) /
                                 ((double)m_RadiusSq - band);
        }
        const double newAge = height * fade * 10.0f;
        *age = (float)newAge;
    }

} // namespace AlchemyImpl
