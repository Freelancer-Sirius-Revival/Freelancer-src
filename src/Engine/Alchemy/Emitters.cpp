// The shared emitter body and the three generic emitters (cone, cube, sphere): property
// evaluation, lifetime, and particle spawning. Declared in Emitters.h.
//
// The properties are the ramps of the emitter's property set (shared with clones).
//
// Retail: alchemy.dll.

#include "Emitters.h"

#include "Shared.h"
#include "Ramp.h"
#include "X86Math/X86Math.h"

#include <cmath>
#include <cstring>

namespace AlchemyImpl
{
    // Helpers local to this file.
    namespace
    {
        // The sphere emitter places its particles this much closer to the centre. A dust field ends
        // every particle outside its radius, and the dust effects give both the same radius.
        const float SPHERE_RADIUS_SCALE = 0.999f;

        // Emitter property hashes (see the property tables below).
        const unsigned long EMITTER_INITIAL_PARTICLES_HASH = 0x0F9A9D52;  // int
        const unsigned long EMITTER_FREQUENCY_HASH = 0x023C350C;
        const unsigned long EMITTER_MAX_PARTICLES_HASH = 0xF5042852;
        const unsigned long EMITTER_EMIT_COUNT_HASH = 0xE7221F95;         // keyed bursts
        const unsigned long EMITTER_INIT_LIFE_SPAN_HASH = 0x0A635880;
        const unsigned long EMITTER_PRESSURE_HASH = 0x0AB180C5;
        const unsigned long EMITTER_VELOCITY_APPROACH_HASH = 0x0681233E;

        // Shape properties (the per-type property sets).
        const unsigned long CONE_MIN_RADIUS_HASH = 0x1C73D16B;
        const unsigned long CONE_MAX_RADIUS_HASH = 0xF636F07F;
        const unsigned long CONE_MIN_SPREAD_HASH = 0x100E7F55;   // degrees
        const unsigned long CONE_MAX_SPREAD_HASH = 0xFA4B5E41;   // degrees
        const unsigned long CUBE_WIDTH_HASH = 0xFD22A11C;
        const unsigned long CUBE_HEIGHT_HASH = 0xEFB0F8CF;
        const unsigned long CUBE_DEPTH_HASH = 0x14B74EB2;
        const unsigned long CUBE_MIN_SPREAD_HASH = 0xE282006B;   // degrees
        const unsigned long CUBE_MAX_SPREAD_HASH = 0x08C7217F;   // degrees
        const unsigned long SPHERE_MIN_RADIUS_HASH = 0xF231FF60;
        const unsigned long SPHERE_MAX_RADIUS_HASH = 0x1874DE74;

        // The property tables the sets enumerate ({name, hash, kind, min, max}).
        const NodePropertyRow EMITTER_PROPERTY_ROWS[] = {
            {"Emitter_LODCurve", EMITTER_LOD_CURVE_HASH, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, 1.0f},
            {"Emitter_InitialParticles", EMITTER_INITIAL_PARTICLES_HASH, FX_PROP_INT, 0.0f, 1000.0f},
            {"Emitter_Frequency", EMITTER_FREQUENCY_HASH, FX_PROP_ANIMATED_SINGLE_RAMP, 0.0f, NODE_PROPERTY_ROW_MAX},
            {"Emitter_MaxParticles", EMITTER_MAX_PARTICLES_HASH, FX_PROP_ANIMATED_SINGLE_RAMP, 0.0f,
             NODE_PROPERTY_ROW_MAX},
            {"Emitter_EmitCount", EMITTER_EMIT_COUNT_HASH, FX_PROP_ANIMATED_SINGLE_RAMP, 0.0f, 5000.0f},
            {"Emitter_InitLifeSpan", EMITTER_INIT_LIFE_SPAN_HASH, FX_PROP_ANIMATED_SINGLE_RAMP, 0.0f,
             NODE_PROPERTY_ROW_MAX},
            {"Emitter_Pressure", EMITTER_PRESSURE_HASH, FX_PROP_ANIMATED_SINGLE_RAMP, -NODE_PROPERTY_ROW_MAX,
             NODE_PROPERTY_ROW_MAX},
            {"Emitter_VelocityApproach", EMITTER_VELOCITY_APPROACH_HASH, FX_PROP_ANIMATED_SINGLE_RAMP, 0.0f, 1.0f},
            {nullptr, 0, 0, 0.0f, 1.0f},
        };
        const NodePropertyRow CONE_PROPERTY_ROWS[] = {
            {"ConeEmitter_MinRadius", CONE_MIN_RADIUS_HASH, FX_PROP_ANIMATED_SINGLE_RAMP, 0.0f, NODE_PROPERTY_ROW_MAX},
            {"ConeEmitter_MaxRadius", CONE_MAX_RADIUS_HASH, FX_PROP_ANIMATED_SINGLE_RAMP, 0.0f, NODE_PROPERTY_ROW_MAX},
            {"ConeEmitter_MinSpread", CONE_MIN_SPREAD_HASH, FX_PROP_ANIMATED_SINGLE_RAMP, 0.0f, 90.0f},
            {"ConeEmitter_MaxSpread", CONE_MAX_SPREAD_HASH, FX_PROP_ANIMATED_SINGLE_RAMP, 0.0f, 90.0f},
            {nullptr, 0, 0, 0.0f, 1.0f},
        };
        const NodePropertyRow CUBE_PROPERTY_ROWS[] = {
            {"CubeEmitter_Width", CUBE_WIDTH_HASH, FX_PROP_ANIMATED_SINGLE_RAMP, 0.0f, NODE_PROPERTY_ROW_MAX},
            {"CubeEmitter_Height", CUBE_HEIGHT_HASH, FX_PROP_ANIMATED_SINGLE_RAMP, 0.0f, NODE_PROPERTY_ROW_MAX},
            {"CubeEmitter_Depth", CUBE_DEPTH_HASH, FX_PROP_ANIMATED_SINGLE_RAMP, 0.0f, NODE_PROPERTY_ROW_MAX},
            {"CubeEmitter_MinSpread", CUBE_MIN_SPREAD_HASH, FX_PROP_ANIMATED_SINGLE_RAMP, 0.0f, 90.0f},
            {"CubeEmitter_MaxSpread", CUBE_MAX_SPREAD_HASH, FX_PROP_ANIMATED_SINGLE_RAMP, 0.0f, 90.0f},
            {nullptr, 0, 0, 0.0f, 1.0f},
        };
        const NodePropertyRow SPHERE_PROPERTY_ROWS[] = {
            {"SphereEmitter_MinRadius", SPHERE_MIN_RADIUS_HASH, FX_PROP_ANIMATED_SINGLE_RAMP, 0.0f,
             NODE_PROPERTY_ROW_MAX},
            {"SphereEmitter_MaxRadius", SPHERE_MAX_RADIUS_HASH, FX_PROP_ANIMATED_SINGLE_RAMP, 0.0f,
             NODE_PROPERTY_ROW_MAX},
            {nullptr, 0, 0, 0.0f, 1.0f},
        };

        // Return a reference to the shared ramp.
        Genresult HandOutRamp(INestedSingleRamp* ramp, INestedSingleRamp** out)
        {
            *out = ramp;
            ramp->AddRef();
            return GR_OK;
        }

        // The direction spread radians off the y axis, turned about it by azimuth.
        Vector SpreadDirection(float azimuth, float spread)
        {
            const float sine = std::sin(spread);
            return {std::cos(azimuth) * sine, std::cos(spread), -std::sin(azimuth) * sine};
        }
    } // namespace

    // ---- Emitter property sets ------------------------------------------------

    // After the base set: six one-key FxAnimatedSingleRamps, InitialParticles = 0, and a
    // one-key FxRampSingleRamp for the LOD curve.
    // Retail: 0x062455b0
    CFXEmitterPropertySet::CFXEmitterPropertySet()
        : FrequencyRamp(nullptr), MaxParticlesRamp(nullptr), InitLifeSpanRamp(nullptr),
          PressureRamp(nullptr), EmitCountRamp(nullptr), VelocityApproachRamp(nullptr),
          InitialParticles(0), LODCurveRamp(nullptr)
    {
        MakeAnimatedSingleRamp(100.0f, &FrequencyRamp);
        MakeAnimatedSingleRamp(10000.0f, &MaxParticlesRamp);
        MakeAnimatedSingleRamp(2.0f, &InitLifeSpanRamp);
        MakeAnimatedSingleRamp(10.0f, &PressureRamp);
        MakeAnimatedSingleRamp(0.0f, &EmitCountRamp);
        MakeAnimatedSingleRamp(0.0f, &VelocityApproachRamp);
        MakeRampSingleRamp(1.0f, &LODCurveRamp);
    }

    CFXEmitterPropertySet::~CFXEmitterPropertySet()
    {
        ReleaseDescriptorSlot(FrequencyRamp);
        ReleaseDescriptorSlot(MaxParticlesRamp);
        ReleaseDescriptorSlot(InitLifeSpanRamp);
        ReleaseDescriptorSlot(PressureRamp);
        ReleaseDescriptorSlot(EmitCountRamp);
        ReleaseDescriptorSlot(VelocityApproachRamp);
        ReleaseDescriptorSlot(LODCurveRamp);
    }

    // Four FxAnimatedSingleRamps keyed 0, 1, 0, 0.
    // Retail: 0x0621b490
    CFXConeEmitterPropertySet::CFXConeEmitterPropertySet()
        : MinRadiusRamp(nullptr), MaxRadiusRamp(nullptr), MinSpreadRamp(nullptr),
          MaxSpreadRamp(nullptr)
    {
        MakeAnimatedSingleRamp(0.0f, &MinRadiusRamp);
        MakeAnimatedSingleRamp(1.0f, &MaxRadiusRamp);
        MakeAnimatedSingleRamp(0.0f, &MinSpreadRamp);
        MakeAnimatedSingleRamp(0.0f, &MaxSpreadRamp);
    }

    CFXConeEmitterPropertySet::~CFXConeEmitterPropertySet()
    {
        ReleaseDescriptorSlot(MinRadiusRamp);
        ReleaseDescriptorSlot(MaxRadiusRamp);
        ReleaseDescriptorSlot(MinSpreadRamp);
        ReleaseDescriptorSlot(MaxSpreadRamp);
    }

    // Five FxAnimatedSingleRamps keyed 5, 5, 5, 0, 15.
    // Retail: 0x0621cdd0
    CFXCubeEmitterPropertySet::CFXCubeEmitterPropertySet()
        : WidthRamp(nullptr), HeightRamp(nullptr), DepthRamp(nullptr), MinSpreadRamp(nullptr),
          MaxSpreadRamp(nullptr)
    {
        MakeAnimatedSingleRamp(5.0f, &WidthRamp);
        MakeAnimatedSingleRamp(5.0f, &HeightRamp);
        MakeAnimatedSingleRamp(5.0f, &DepthRamp);
        MakeAnimatedSingleRamp(0.0f, &MinSpreadRamp);
        MakeAnimatedSingleRamp(15.0f, &MaxSpreadRamp);
    }

    CFXCubeEmitterPropertySet::~CFXCubeEmitterPropertySet()
    {
        ReleaseDescriptorSlot(WidthRamp);
        ReleaseDescriptorSlot(HeightRamp);
        ReleaseDescriptorSlot(DepthRamp);
        ReleaseDescriptorSlot(MinSpreadRamp);
        ReleaseDescriptorSlot(MaxSpreadRamp);
    }

    // The minimum radius keyed 0, the maximum keyed 1.
    CFXSphereEmitterPropertySet::CFXSphereEmitterPropertySet()
        : m_MinRadiusRamp(nullptr), m_MaxRadiusRamp(nullptr)
    {
        MakeAnimatedSingleRamp(0.0f, &m_MinRadiusRamp);
        MakeAnimatedSingleRamp(1.0f, &m_MaxRadiusRamp);
    }

    CFXSphereEmitterPropertySet::~CFXSphereEmitterPropertySet()
    {
        ReleaseDescriptorSlot(m_MinRadiusRamp);
        ReleaseDescriptorSlot(m_MaxRadiusRamp);
    }

    // ---- CFXEmitterBase ------------------------------------------------------

    CFXEmitterBase::CFXEmitterBase(const char* primaryIID, const char* factoryName)
        : CGenericFXObjectBase(primaryIID, factoryName),
          m_LastEmitTime(0.0f),
          m_Pressure(0.0f),
          m_InitLifeSpan(0.0f),
          m_ResetEmitHistory(true),
          m_EmitFraction(0.0f)
    {
        m_PrevNodePos = {0.0f, 0.0f, 0.0f};
        // Identity rotation, zero translation.
        FillIdentity3X3(&m_EmitterXform.rotation);
        m_EmitterXform.translation = {0.0f, 0.0f, 0.0f};
        m_IsEmitterNode = true;
    }

    // Retail: 0x06245ad0
    Genresult DACOM_API CFXEmitterPropertySet::GetPropInt(unsigned long hash, unsigned long* out)
    {
        if (hash != EMITTER_INITIAL_PARTICLES_HASH)
            return GR_ALE_CREATE_FAIL;
        *out = InitialParticles;
        return GR_OK;
    }

    // Retail: 0x06245b00
    Genresult DACOM_API CFXEmitterPropertySet::SetPropInt(unsigned long hash, unsigned long value)
    {
        if (hash != EMITTER_INITIAL_PARTICLES_HASH)
            return GR_ALE_CREATE_FAIL;
        InitialParticles = value;
        return GR_OK;
    }

    // Retail: 0x06245aa0
    Genresult DACOM_API CFXEmitterPropertySet::GetPropSingleRampRamp(unsigned long hash,
                                                                     INestedSingleRamp** out)
    {
        if (hash != EMITTER_LOD_CURVE_HASH)
            return GR_ALE_CREATE_FAIL;
        return HandOutRamp(LODCurveRamp, out);
    }

    // Retail: 0x06245a20
    Genresult DACOM_API CFXEmitterPropertySet::GetPropAnimatedSingleRamp(unsigned long hash,
                                                                         INestedSingleRamp** out)
    {
        if (hash == EMITTER_FREQUENCY_HASH)
            return HandOutRamp(FrequencyRamp, out);
        if (hash == EMITTER_MAX_PARTICLES_HASH)
            return HandOutRamp(MaxParticlesRamp, out);
        if (hash == EMITTER_EMIT_COUNT_HASH)
            return HandOutRamp(EmitCountRamp, out);
        if (hash == EMITTER_PRESSURE_HASH)
            return HandOutRamp(PressureRamp, out);
        if (hash == EMITTER_INIT_LIFE_SPAN_HASH)
            return HandOutRamp(InitLifeSpanRamp, out);
        if (hash == EMITTER_VELOCITY_APPROACH_HASH)
            return HandOutRamp(VelocityApproachRamp, out);
        return GR_ALE_CREATE_FAIL;
    }

    // The base rows; a non-zero result is returned, else the emitter rows.
    // Retail: 0x062458f0
    int DACOM_API CFXEmitterPropertySet::EnumerateProps(NodePropertyRowCallback callback,
                                                        void* context)
    {
        const int result = CFXNodePropertySet::EnumerateProps(callback, context);
        if (result != 0)
            return result;
        return WalkPropertyRows(EMITTER_PROPERTY_ROWS, callback, context);
    }

    // Even rebinding the same appearance resets emission history and adds an emitter reference.
    // Retail: 0x06245b50
    Genresult DACOM_API CFXEmitterBase::AssociateAppearance(IDAComponent* appearance)
    {
        if (m_AssociatedAppearance != appearance)
        {
            if (m_AssociatedAppearance != nullptr)
            {
                m_AssociatedAppearance->Release();
                m_AssociatedAppearance = nullptr;
            }
            m_AssociatedAppearance = appearance;
            if (appearance != nullptr)
                appearance->AddRef();
        }
        m_ResetEmitHistory = true;
        if (m_AssociatedAppearance != nullptr)
            AsFXNode(m_AssociatedAppearance)->AddEmitterRef();
        return GR_OK;
    }

    // Drop the appearance's emitter count before marking the emitter dead.
    // Retail: 0x06245bb0
    Genresult DACOM_API CFXEmitterBase::SetNodeFlags(unsigned long flags)
    {
        if (m_AssociatedAppearance != nullptr && (long)flags < 0)
            AsFXNode(m_AssociatedAppearance)->ReleaseEmitterRef();
        m_NodeFlags = flags;
        return GR_OK;
    }

    // Keyed bursts (EmitCountRamp): every key with m_LastEmitTime <= time <= m_Age adds its count.
    long CFXEmitterBase::AddKeyedBursts(CFXEmitterPropertySet* set, long emitCount) const
    {
        IDAComponent* keyObject = nullptr;
        set->EmitCountRamp->GetKeyValue(0, &keyObject);
        IFxAnimatedSingle* keys = static_cast<IFxAnimatedSingle*>(keyObject);
        const long keyCount = (long)keys->GetKeyCount();
        for (long keyIndex = 0; keyIndex < keyCount; ++keyIndex)
        {
            float keyTime = 0.0f;
            if (keys->GetKeyTime((int)keyIndex, &keyTime) != GR_OK)
                continue;
            if (keyTime < m_LastEmitTime)
                continue;
            if (keyTime > m_Age)
                break;
            float value[3] = { 0.0f, 0.0f, 0.0f };
            if (keys->GetKeyValue((int)keyIndex, value) != GR_OK)
                continue;
            // The sum stays in double before the truncation.
            emitCount = (long)((double)emitCount + value[0]);
        }
        keys->Release();
        return emitCount;
    }

    // Combine continuous emission and keyed bursts, then carry fractional particles across updates.
    // Retail: 0x06245bf0
    Genresult CFXEmitterBase::UpdateEmitter(float dt)
    {
        TickLifetime(dt);

        // A dead appearance or a dead emitter drops the association.
        if (m_AssociatedAppearance == nullptr)
            return GR_OK;
        IGenericFx* const appearance = AsFXNode(m_AssociatedAppearance);
        if ((unsigned char)appearance->IsNodeDead() != 0 ||
            (long)m_NodeFlags < 0)
        {
            m_AssociatedAppearance->Release();
            m_AssociatedAppearance = nullptr;
            return GR_OK;
        }

        ComputeRelativeTransform(m_AssociatedAppearance, &m_EmitterXform);

        CFXEmitterPropertySet* const set = EmitterProps();
        m_Pressure = (float)set->PressureRamp->Eval(m_AppearanceOuterTime, m_Age);
        m_InitLifeSpan =
            (float)set->InitLifeSpanRamp->Eval(m_AppearanceOuterTime, m_Age);
        const float frequency =
            (float)set->FrequencyRamp->Eval(m_AppearanceOuterTime, m_Age);

        const double elapsedExact = (double)m_Age - m_LastEmitTime;
        const float elapsed = (float)elapsedExact;
        long emitCount = (long)(elapsedExact * frequency);

        // First frame after construction / re-association: InitialParticles is
        // added (unsigned) and the previous position reset to the current translation.
        if (m_ResetEmitHistory)
        {
            m_ResetEmitHistory = false;
            emitCount =
                (long)((unsigned long)emitCount + set->InitialParticles);
            m_PrevNodePos = m_NodeWorldXform.translation;
        }

        emitCount = AddKeyedBursts(set, emitCount);

        // The level of detail scales the number of particles; the fraction left over waits
        // for the next frame.
        const double fractionExact =
            set->LODCurveRamp->Eval(m_AppearanceOuterTime, m_LODInput) * emitCount + m_EmitFraction;
        m_EmitFraction = (float)fractionExact;
        long emitNow = (long)fractionExact;
        const float emitNowF = (float)emitNow;
        m_EmitFraction = m_EmitFraction - emitNowF;

        // Nothing to emit; a frequency of exactly 0 settles the history at m_Age.
        if (emitNow == 0)
        {
            if (frequency == 0.0f)
                m_LastEmitTime = m_Age;
            return GR_OK;
        }

        // How far the emitter moved since the last emit, in this frame's local space.
        Vector posOffset = InverseTransformPoint(m_NodeWorldXform, m_PrevNodePos);
        m_PrevNodePos = m_NodeWorldXform.translation;

        // The particles inherit the share of the emitter's velocity VelocityApproach gives.
        Vector inheritedVelocity = {0.0f, 0.0f, 0.0f};
        if (elapsed > 0.0f)
        {
            const float approach = (float)set->VelocityApproachRamp->Eval(m_AppearanceOuterTime, m_Age);
            inheritedVelocity = posOffset * (-approach / elapsed);
        }

        // No motion compensation when the appearance shares this emitter's parent.
        if (appearance->GetAttachParent() == m_AttachParent)
            posOffset = {0.0f, 0.0f, 0.0f};

        // The particles are spread evenly over the elapsed time and the emitter's way.
        const float share = 1.0f / emitNowF;
        const Vector posStep = posOffset * share;
        const float timeStep = elapsed * share;
        float ageOffset = elapsed;

        // At most MaxParticles live particles.
        const float maxParticles =
            (float)set->MaxParticlesRamp->Eval(m_AppearanceOuterTime, m_Age);
        unsigned long liveCount = 0;
        appearance->GetLiveInstanceCount(&liveCount);
        const double room = (double)maxParticles - (double)(long)liveCount;
        if (room < emitNowF)
            emitNow = (long)room;

        appearance->BeginFields();
        for (; emitNow > 0; --emitNow)
        {
            ageOffset -= timeStep;
            posOffset -= posStep;
            EmitParticle(ageOffset, posOffset, inheritedVelocity);
        }
        appearance->EndFields();

        m_LastEmitTime += elapsed;
        return GR_OK;
    }

    void CFXEmitterBase::SubmitParticle(const Vector& pos, const Vector& velocity, float ageOffset,
                                        const Vector& posOffset, const Vector& inheritedVelocity)
    {
        ParticleSpawn spawn;
        spawn.Vel = RotateVector(m_EmitterXform.rotation, velocity + inheritedVelocity);
        spawn.Pos = TransformPoint(m_EmitterXform, pos + velocity * ageOffset + posOffset);

        IGenericFx* const appearance = AsFXNode(m_AssociatedAppearance);
        if (appearance->TestParticleSpawn(&spawn, ageOffset, m_InitLifeSpan) >= 0)
            appearance->SpawnParticle(&spawn, ageOffset, m_InitLifeSpan);
    }

    // ---- CFXConeEmitter -------------------------------------------------------

    CFXConeEmitter::CFXConeEmitter(const char* primaryIID, const char* factoryName)
        : CFXEmitterBase(primaryIID, factoryName),
          m_MinSpreadRad(0.0f),
          m_SpreadRangeRad(0.0f),
          m_MinRadius(0.0f),
          m_RadiusRange(0.0f)
    {
    }

    // Retail: 0x0621b7b0
    void CFXConeEmitter::CreatePropertySet()
    {
        AdoptPropertySet(new CFXConeEmitterPropertySet());
    }

    // A new cone emitter set up from this one by InitNodeFromArchetype.
    // Retail: 0x0621b890
    Genresult DACOM_API CFXConeEmitter::CloneNode(IDAComponent** out)
    {
        CFXConeEmitter* const node = new CFXConeEmitter(m_PrimaryIID, m_FactoryName);
        node->InitNodeFromArchetype(this);
        *out = node;
        return GR_OK;
    }

    // The shape ramps; otherwise the emitter set's.
    // Retail: 0x0621c030
    Genresult DACOM_API CFXConeEmitterPropertySet::GetPropAnimatedSingleRamp(
        unsigned long hash, INestedSingleRamp** out)
    {
        if (hash == CONE_MIN_RADIUS_HASH)
            return HandOutRamp(MinRadiusRamp, out);
        if (hash == CONE_MAX_RADIUS_HASH)
            return HandOutRamp(MaxRadiusRamp, out);
        if (hash == CONE_MIN_SPREAD_HASH)
            return HandOutRamp(MinSpreadRamp, out);
        if (hash == CONE_MAX_SPREAD_HASH)
            return HandOutRamp(MaxSpreadRamp, out);
        return CFXEmitterPropertySet::GetPropAnimatedSingleRamp(hash, out);
    }

    // The emitter rows, then the cone rows.
    // Retail: 0x0621c0e0
    int DACOM_API CFXConeEmitterPropertySet::EnumerateProps(NodePropertyRowCallback callback,
                                                            void* context)
    {
        const int result = CFXEmitterPropertySet::EnumerateProps(callback, context);
        if (result != 0)
            return result;
        return WalkPropertyRows(CONE_PROPERTY_ROWS, callback, context);
    }

    // The shape values are sampled at age + dt (float), then UpdateEmitter.
    // Retail: 0x0621b9d0
    Genresult DACOM_API CFXConeEmitter::UpdateNode(float dt)
    {
        CFXConeEmitterPropertySet* const set = ConeProps();
        const float time = dt + m_Age;
        m_MinRadius = (float)set->MinRadiusRamp->Eval(m_AppearanceOuterTime, time);
        m_RadiusRange = (float)(set->MaxRadiusRamp->Eval(m_AppearanceOuterTime, time) -
                                          m_MinRadius);
        m_MinSpreadRad = (float)(set->MinSpreadRamp->Eval(m_AppearanceOuterTime, time) *
                                           DEGREES_TO_RADIANS_FLOAT);
        m_SpreadRangeRad = (float)(
            set->MaxSpreadRamp->Eval(m_AppearanceOuterTime, time) * DEGREES_TO_RADIANS_FLOAT -
            m_MinSpreadRad);
        return UpdateEmitter(dt);
    }

    // Retail: 0x0621ba90
    void CFXConeEmitter::EmitParticle(float ageOffset, const Vector& posOffset, const Vector& inheritedVelocity)
    {
        const float azimuth = (float)(AlchemyRand01() * TWO_PI_FLOAT);
        const float spread = (float)(AlchemyRand01() * m_SpreadRangeRad + m_MinSpreadRad);
        const Vector direction = SpreadDirection(azimuth, spread);
        const float radius = (float)(AlchemyRand01() * m_RadiusRange + m_MinRadius);
        SubmitParticle(direction * radius, direction * m_Pressure, ageOffset, posOffset, inheritedVelocity);
    }

    // ---- CFXCubeEmitter -------------------------------------------------------

    CFXCubeEmitter::CFXCubeEmitter(const char* primaryIID, const char* factoryName)
        : CFXEmitterBase(primaryIID, factoryName),
          m_MinSpreadRad(0.0f),
          m_SpreadRangeRad(0.0f),
          m_Width(0.0f),
          m_Height(0.0f),
          m_Depth(0.0f)
    {
    }

    // Retail: 0x0621d140
    void CFXCubeEmitter::CreatePropertySet()
    {
        AdoptPropertySet(new CFXCubeEmitterPropertySet());
    }

    // The clone shares the prototype's property set.
    // Retail: 0x0621d220
    Genresult DACOM_API CFXCubeEmitter::CloneNode(IDAComponent** out)
    {
        CFXCubeEmitter* const node = new CFXCubeEmitter(m_PrimaryIID, m_FactoryName);
        node->InitNodeFromArchetype(this);
        *out = node;
        return GR_OK;
    }

    // The shape ramps; otherwise the emitter set's.
    // Retail: 0x0621d080
    Genresult DACOM_API CFXCubeEmitterPropertySet::GetPropAnimatedSingleRamp(
        unsigned long hash, INestedSingleRamp** out)
    {
        if (hash == CUBE_WIDTH_HASH)
            return HandOutRamp(WidthRamp, out);
        if (hash == CUBE_HEIGHT_HASH)
            return HandOutRamp(HeightRamp, out);
        if (hash == CUBE_DEPTH_HASH)
            return HandOutRamp(DepthRamp, out);
        if (hash == CUBE_MIN_SPREAD_HASH)
            return HandOutRamp(MinSpreadRamp, out);
        if (hash == CUBE_MAX_SPREAD_HASH)
            return HandOutRamp(MaxSpreadRamp, out);
        return CFXEmitterPropertySet::GetPropAnimatedSingleRamp(hash, out);
    }

    // The emitter rows, then the cube rows.
    // Retail: 0x0621d8c0
    int DACOM_API CFXCubeEmitterPropertySet::EnumerateProps(NodePropertyRowCallback callback,
                                                            void* context)
    {
        const int result = CFXEmitterPropertySet::EnumerateProps(callback, context);
        if (result != 0)
            return result;
        return WalkPropertyRows(CUBE_PROPERTY_ROWS, callback, context);
    }

    // Sample the shape at age + dt before advancing the emitter.
    // Retail: 0x0621d360
    Genresult DACOM_API CFXCubeEmitter::UpdateNode(float dt)
    {
        CFXCubeEmitterPropertySet* const set = CubeProps();
        const float time = dt + m_Age;
        m_Width = (float)set->WidthRamp->Eval(m_AppearanceOuterTime, time);
        m_Height = (float)set->HeightRamp->Eval(m_AppearanceOuterTime, time);
        m_Depth = (float)set->DepthRamp->Eval(m_AppearanceOuterTime, time);
        m_MinSpreadRad = (float)(set->MinSpreadRamp->Eval(m_AppearanceOuterTime, time) *
                                           DEGREES_TO_RADIANS_FLOAT);
        m_SpreadRangeRad = (float)(
            set->MaxSpreadRamp->Eval(m_AppearanceOuterTime, time) * DEGREES_TO_RADIANS_FLOAT -
            m_MinSpreadRad);
        return UpdateEmitter(dt);
    }

    // Direction as the cone; the three extent draws come in the
    // order height (y), width (x), depth (z).
    // Retail: 0x0621d430
    void CFXCubeEmitter::EmitParticle(float ageOffset, const Vector& posOffset, const Vector& inheritedVelocity)
    {
        const float azimuth = (float)(AlchemyRand01() * TWO_PI_FLOAT);
        const float spread = (float)(AlchemyRand01() * m_SpreadRangeRad + m_MinSpreadRad);
        const Vector direction = SpreadDirection(azimuth, spread);
        Vector pos;
        pos.y = (float)((AlchemyRand01() - 0.5) * m_Height * 2.0);
        pos.x = (float)((AlchemyRand01() - 0.5) * m_Width * 2.0);
        pos.z = (float)((AlchemyRand01() - 0.5) * m_Depth * 2.0);
        SubmitParticle(pos, direction * m_Pressure, ageOffset, posOffset, inheritedVelocity);
    }

    // ---- CFXSphereEmitter -----------------------------------------------------

    CFXSphereEmitter::CFXSphereEmitter(const char* primaryIID, const char* factoryName)
        : CFXEmitterBase(primaryIID, factoryName), m_MinRadius(0.0f), m_RadiusRange(0.0f)
    {
    }

    // Retail: 0x0623bb80
    void CFXSphereEmitter::CreatePropertySet()
    {
        AdoptPropertySet(new CFXSphereEmitterPropertySet());
    }

    // The clone shares the prototype's property set.
    // Retail: 0x0623ba50
    Genresult DACOM_API CFXSphereEmitter::CloneNode(IDAComponent** out)
    {
        CFXSphereEmitter* const node = new CFXSphereEmitter(m_PrimaryIID, m_FactoryName);
        node->InitNodeFromArchetype(this);
        *out = node;
        return GR_OK;
    }

    // The shape ramps; otherwise the emitter set's.
    // Retail: 0x0623c210
    Genresult DACOM_API CFXSphereEmitterPropertySet::GetPropAnimatedSingleRamp(
        unsigned long hash, INestedSingleRamp** out)
    {
        if (hash == SPHERE_MIN_RADIUS_HASH)
            return HandOutRamp(m_MinRadiusRamp, out);
        if (hash == SPHERE_MAX_RADIUS_HASH)
            return HandOutRamp(m_MaxRadiusRamp, out);
        return CFXEmitterPropertySet::GetPropAnimatedSingleRamp(hash, out);
    }

    // The emitter rows, then the sphere rows.
    // Retail: 0x0623c290
    int DACOM_API CFXSphereEmitterPropertySet::EnumerateProps(NodePropertyRowCallback callback,
                                                              void* context)
    {
        const int result = CFXEmitterPropertySet::EnumerateProps(callback, context);
        if (result != 0)
            return result;
        return WalkPropertyRows(SPHERE_PROPERTY_ROWS, callback, context);
    }

    // Sample the shape at age + dt before advancing the emitter.
    // Retail: 0x0623bcf0
    Genresult DACOM_API CFXSphereEmitter::UpdateNode(float dt)
    {
        CFXSphereEmitterPropertySet* const set = SphereProps();
        const float time = dt + m_Age;
        m_MinRadius = (float)set->GetMinRadiusRamp()->Eval(m_AppearanceOuterTime, time);
        m_RadiusRange = (float)(set->GetMaxRadiusRamp()->Eval(m_AppearanceOuterTime, time) -
                                          m_MinRadius);
        return UpdateEmitter(dt);
    }

    // The three direction draws come in the order y, x, z.
    // Retail: 0x0623bd60
    void CFXSphereEmitter::EmitParticle(float ageOffset, const Vector& posOffset, const Vector& inheritedVelocity)
    {
        Vector direction;
        direction.y = (float)((AlchemyRand01() - 0.5) * 2.0);
        direction.x = (float)((AlchemyRand01() - 0.5) * 2.0);
        direction.z = (float)((AlchemyRand01() - 0.5) * 2.0);
        direction = Normalize(direction);
        const float radius = (float)(AlchemyRand01() * m_RadiusRange + m_MinRadius);
        SubmitParticle(direction * (radius * SPHERE_RADIUS_SCALE), direction * m_Pressure, ageOffset, posOffset,
                       inheritedVelocity);
    }

} // namespace AlchemyImpl
