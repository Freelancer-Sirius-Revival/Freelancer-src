// Retail: alchemy.dll.

#include "FXParticleAppearance.h"
#include "FXBillboardAppearance.h"
#include "FXEffectObject.h"

#include "Shared.h"
#include "X86Math/X86Math.h"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <new>

namespace AlchemyImpl
{
    // Constants local to this file.
    namespace
    {
        // The CRCs of the property names.
        const unsigned long PARTICLE_USE_DYNAMIC_ROTATION_HASH = 0xE34C3C55;
        const unsigned long PARTICLE_SMOOTH_ROTATION_HASH = 0x049A6DBE;
        const unsigned long PARTICLE_LIFE_NAME_HASH = 0x0EC7A290;
        const unsigned long PARTICLE_DEATH_NAME_HASH = 0x03B76E6C;

        // With a direction this close to the y axis, the rotation is made about the x axis.
        constexpr float DYNAMIC_ROTATION_MAX_ABS_Y = 0.99f;
        // A slower particle turns back towards no rotation, faster with every update.
        constexpr float SMOOTH_ROTATION_MIN_SPEED = 0.5f;
        constexpr float SMOOTH_ROTATION_BLEND_STEP = 0.01f;
        // The turn about the z axis in that case, in radians.
        constexpr float DYNAMIC_ROTATION_TWIST = -1.5707963f;
    } // namespace

    // Helpers local to this file.
    namespace
    {
        const NodePropertyRow PARTICLE_PROPERTY_ROWS[] = {
            {"ParticleApp_LifeName", PARTICLE_LIFE_NAME_HASH, FX_PROP_NAME, 0.0f, 0.0f},
            {"ParticleApp_DeathName", PARTICLE_DEATH_NAME_HASH, FX_PROP_NAME, 0.0f, 0.0f},
            {"ParticleApp_UseDynamicRotation", PARTICLE_USE_DYNAMIC_ROTATION_HASH, FX_PROP_BOOL, 0.0f, 0.0f},
            {"ParticleApp_SmoothRotation", PARTICLE_SMOOTH_ROTATION_HASH, FX_PROP_BOOL, 0.0f, 0.0f},
            {nullptr, 0, 0, 0.0f, 1.0f},
        };
    } // namespace

    CFXParticleAppearance::CFXParticleAppearance()
        : CGenericFXObjectBase(IID_IFxAppearance, "FxParticleAppearance"), m_ParticlePropertySet(nullptr)
    {
    }

    // Retail: 0x0622f550
    void CFXParticleAppearance::CreatePropertySet()
    {
        AdoptPropertySet(new CFXParticleAppearancePropertySet());
    }

    void CFXParticleAppearance::OnPropertySetChanged()
    {
        m_ParticlePropertySet = static_cast<CFXParticleAppearancePropertySet*>(m_PropertySet);
    }

    // Retail: 0x06232170
    Genresult DACOM_API CFXParticleAppearance::GetQueuedVertCount(unsigned long* out)
    {
        *out = 0;
        return GR_OK;
    }

    // Retail: 0x06232180
    Genresult DACOM_API CFXParticleAppearance::GetQueuedIndexCount(unsigned long* out)
    {
        *out = 0;
        return GR_OK;
    }

    // Retail: 0x0622f480
    Genresult DACOM_API CFXParticleAppearance::CloneNode(IDAComponent** out)
    {
        CFXParticleAppearance* const node = new (std::nothrow) CFXParticleAppearance();
        if (node == nullptr)
            return GR_OUT_OF_MEMORY;
        node->InitAppearanceFromArchetype(this);
        node->m_ParticlePropertySet = m_ParticlePropertySet;
        *out = node;
        return GR_OK;
    }

    // Retail: 0x06231930
    Genresult DACOM_API CFXParticleAppearancePropertySet::GetPropBool(unsigned long hash,
                                                                      unsigned char* out)
    {
        if (hash == PARTICLE_USE_DYNAMIC_ROTATION_HASH)
        {
            *out = (unsigned char)(m_Flags & PARTICLE_FLAG_USE_DYNAMIC_ROTATION);
            return GR_OK;
        }
        if (hash == PARTICLE_SMOOTH_ROTATION_HASH)
        {
            *out = (unsigned char)((m_Flags & PARTICLE_FLAG_SMOOTH_ROTATION) != 0);
            return GR_OK;
        }
        return GR_ALE_CREATE_FAIL;
    }

    // Retail: 0x06231980
    Genresult DACOM_API CFXParticleAppearancePropertySet::SetPropBool(unsigned long hash,
                                                                      unsigned char value)
    {
        unsigned long mask = 0;
        if (hash == PARTICLE_USE_DYNAMIC_ROTATION_HASH)
            mask = PARTICLE_FLAG_USE_DYNAMIC_ROTATION;
        else if (hash == PARTICLE_SMOOTH_ROTATION_HASH)
            mask = PARTICLE_FLAG_SMOOTH_ROTATION;
        else
            return GR_ALE_CREATE_FAIL;
        if (value != 0)
            m_Flags |= mask;
        else
            m_Flags &= ~mask;
        return GR_OK;
    }

    // Retail: 0x06231ad0
    Genresult DACOM_API CFXParticleAppearancePropertySet::GetPropName(unsigned long hash,
                                                                      const char** out)
    {
        if (hash == PARTICLE_LIFE_NAME_HASH)
        {
            *out = m_LifeName.Buffer;
            return GR_OK;
        }
        if (hash == PARTICLE_DEATH_NAME_HASH)
        {
            *out = m_DeathName.Buffer;
            return GR_OK;
        }
        return CFXNodePropertySet::GetPropName(hash, out);
    }

    // Retail: 0x06231b20
    Genresult DACOM_API CFXParticleAppearancePropertySet::SetPropName(unsigned long hash,
                                                                      const char* text)
    {
        if (hash == PARTICLE_LIFE_NAME_HASH)
        {
            m_LifeName.Assign(text);
            return GR_OK;
        }
        if (hash == PARTICLE_DEATH_NAME_HASH)
        {
            m_DeathName.Assign(text);
            return GR_OK;
        }
        return CFXNodePropertySet::SetPropName(hash, text);
    }

    // Retail: 0x06231cf0
    int DACOM_API CFXParticleAppearancePropertySet::EnumerateProps(
        NodePropertyRowCallback callback, void* context)
    {
        const int result = CFXNodePropertySet::EnumerateProps(callback, context);
        if (result != 0)
            return result;
        return WalkPropertyRows(PARTICLE_PROPERTY_ROWS, callback, context);
    }

    // ---- CFXParticleAppearance ----
    // Types and helpers local to this file.
    namespace
    {
        ParticleAppRecord* AsParticleRecord(PooledParticle* record)
        {
            return static_cast<ParticleAppRecord*>(record);
        }

        // No rotation for an axis of length 0.
        Quaternion RotationAboutAxis(const Vector& axis, float angle)
        {
            const Vector v = Normalize(axis) * std::sin(angle * 0.5f);
            return {std::cos(angle * 0.5f), v.x, v.y, v.z};
        }
    } // namespace

    // Moves the particle and sets the transform of its life effect. With
    // ParticleApp_UseDynamicRotation the y axis of the effect points along the flight. With
    // ParticleApp_SmoothRotation it follows this direction by the share speed * dt.
    // Retail: 0x0622ff00
    void CFXParticleAppearance::IntegrateRecord(PooledParticle* record, float dt)
    {
        ParticleAppRecord* const r = AsParticleRecord(record);
        record->Pos += record->Vel * dt;

        Transform m;
        FillIdentity3X3(&m.rotation);
        m.translation = record->Pos;

        const unsigned long flags = ParticleProps()->GetFlags();
        if ((flags & PARTICLE_FLAG_USE_DYNAMIC_ROTATION) != 0)
        {
            const Vector n = Normalize(record->Vel);
            if (std::fabs(n.y) < DYNAMIC_ROTATION_MAX_ABS_Y)
            {
                r->VelQuat = RotationAboutAxis({n.z, 0.0f, -n.x}, std::acos(n.y));
            }
            else
            {
                const Quaternion turn = RotationAboutAxis({0.0f, -n.z, n.y}, std::acos(n.x));
                const Quaternion twist = RotationAboutAxis({0.0f, 0.0f, 1.0f}, DYNAMIC_ROTATION_TWIST);
                r->VelQuat = MultiplyQuaternions(turn, twist);
            }
            r->Blend = 0.0f;

            if ((flags & PARTICLE_FLAG_SMOOTH_ROTATION) != 0)
            {
                const float speed = Length(record->Vel);
                if (speed < SMOOTH_ROTATION_MIN_SPEED)
                {
                    r->VelQuat = {1.0f, 0.0f, 0.0f, 0.0f};
                    r->Blend = dt + SMOOTH_ROTATION_BLEND_STEP;
                }
                else
                {
                    r->Blend = speed * dt;
                }
                if (r->Blend > 1.0f)
                    r->Blend = 1.0f;
                r->BlendQuat = BlendQuaternions(r->BlendQuat, r->VelQuat, r->Blend);
                m.rotation = QuaternionToMatrix(r->BlendQuat);
            }
            else
            {
                m.rotation = QuaternionToMatrix(r->VelQuat);
            }
        }

        r->LifeEffect->SetTransform(FX_TRANSFORM_LOCAL, &m);
    }

    // Retail: 0x062306e0
    PooledParticle* CFXParticleAppearance::EraseRecord(PooledParticle* record)
    {
        PooledParticle* const next = record->Next;
        UnlinkParticleNode(&m_InstanceListHead, &m_InstanceListTail, record);
        ReleaseAppearancePoolItem(&g_PoolParticle, record);
        return next;
    }

    // Without a life name nothing is spawned. The oldest particle makes room when the pool is full.
    // Retail: 0x0622f6a0
    Genresult DACOM_API CFXParticleAppearance::SpawnParticle(const ParticleSpawn* spawn, float age, float duration)
    {
        // The poolSize in the INI file can be 0.
        if (g_PoolParticle.Capacity == 0)
            return GR_OK;
        if (g_PoolParticle.FreeCount == 0)
        {
            PooledParticle* const oldest =
                ParticleFromUsedLink(&g_PoolParticle, g_PoolParticle.UsedHead);
            CFXParticleAppearance* const owner = static_cast<CFXParticleAppearance*>(
                oldest->Appearance);
            owner->EraseRecord(oldest);
        }

        const FXHashedName& lifeNameString = ParticleProps()->GetLifeName();
        if (lifeNameString.Length == 0)
            return GR_OK;
        const char* const lifeName = lifeNameString.Buffer;

        if (g_RuntimeAlchemy == nullptr)
            return GR_OK;

        IAlchemy* const alchemy = g_RuntimeAlchemy;
        IFxEffectLibrary* const library = g_RuntimeEffectLibrary;
        const unsigned long key = alchemy->HashNodeName(lifeName);
        ComReference<IFxEffect> child;
        if (library->CreateEffect(static_cast<IGenericFx*>(this),
                                  reinterpret_cast<void*>((std::uintptr_t)key),
                                  &child.Pointer) == GR_OK)
        {
            const ParticleSpawn captured = *spawn;

            ParticleAppRecord* const record =
                static_cast<ParticleAppRecord*>(g_PoolParticle.AllocItem());
            if (record == nullptr)
                return GR_OK;
            record->Appearance = this;
            record->Pos = captured.Pos;
            record->Vel = captured.Vel;
            record->Duration = duration;
            record->Age = age;
            record->LifeEffect = child.Pointer;
            child.Pointer->AddRef();
            record->DeathEffect = nullptr;
            record->InvDuration = 1.0f / duration;
            AppendParticleNode(&m_InstanceListHead, &m_InstanceListTail, record);

            ParticleAppRecord* const tail = AsParticleRecord(m_InstanceListTail);
            tail->BlendQuat.w = 1.0f;
            tail->BlendQuat.z = 0.0f;
            tail->BlendQuat.y = 0.0f;
            tail->BlendQuat.x = 0.0f;
            tail->VelQuat.w = 1.0f;
            tail->VelQuat.z = 0.0f;
            tail->VelQuat.y = 0.0f;
            tail->VelQuat.x = 0.0f;
            tail->Blend = 0.0f;
            IntegrateRecord(m_InstanceListTail, 0.0f);

            if (m_AppearanceOuterTime != 0.0f)
                child.Pointer->SetOuterTime(m_AppearanceOuterTime);
            if (m_LODInput != 1.0f)
                child.Pointer->SetLODInput(m_LODInput);
        }
        return GR_OK;
    }
    // The fields act only on particles whose life is not over. When it ends, the emitters of the
    // life effect stop. The particle stays until both effects are finished.
    // Retail: 0x06230370
    Genresult DACOM_API CFXParticleAppearance::UpdateNode(float dt)
    {
        m_Age += dt;
        if (m_EmitterRefCount == 0 && m_InstanceListHead == nullptr)
            m_NodeFlags |= NODE_FLAG_LIFETIME_OVER;
        ApplyFieldsToPool(this, true);

        PooledParticle* record = m_InstanceListHead;
        while (record != nullptr)
        {
            ParticleAppRecord* const r = AsParticleRecord(record);
            if (record->Age <= record->Duration)
            {
                record->Age += dt;
                if (record->Age <= record->Duration)
                    IntegrateRecord(record, dt);
                else if (r->LifeEffect->IsFinished(FX_NODE_CLASS_ALL) == 0)
                    r->LifeEffect->DestroyNodes(FX_NODE_CLASS_EMITTER);
                record = record->Next;
                continue;
            }
            if (r->LifeEffect->IsFinished(FX_NODE_CLASS_ALL) == 0)
            {
                record = record->Next;
                continue;
            }
            if (r->DeathEffect != nullptr && r->DeathEffect->IsFinished(FX_NODE_CLASS_ALL) == 0)
            {
                record = record->Next;
                continue;
            }
            record = EraseRecord(record);
        }
        return GR_OK;
    }

    // Starts the death effect of every particle whose life is over.
    // Retail: 0x0622fcf0
    Genresult DACOM_API CFXParticleAppearance::ComposeNodeTransform(void* deltaBits,
                                                                   const Transform* parent)
    {
        if (ParticleProps()->GetDeathName().Length != 0)
        {
            PooledParticle* record = m_InstanceListHead;
            while (record != nullptr)
            {
                ParticleAppRecord* const r = AsParticleRecord(record);
                if (r->DeathEffect == nullptr && record->Age > record->Duration &&
                    g_RuntimeEffectLibrary != nullptr && g_RuntimeAlchemy != nullptr)
                {
                    IAlchemy* const alchemy = g_RuntimeAlchemy;
                    IFxEffectLibrary* const library =
                        g_RuntimeEffectLibrary;
                    const unsigned long key = alchemy->HashNodeName(ParticleProps()->GetDeathName().Buffer);
                    if (library->CreateEffect(
                            static_cast<IGenericFx*>(this),
                            reinterpret_cast<void*>((std::uintptr_t)key),
                            &r->DeathEffect) == GR_OK)
                    {
                        Transform m;
                        TransformSetIdentity(m);
                        m.translation = record->Pos;
                        r->DeathEffect->SetTransform(FX_TRANSFORM_LOCAL, &m);
                        if (m_AppearanceOuterTime != 0.0f)
                            r->DeathEffect->SetOuterTime(m_AppearanceOuterTime);
                        if (m_LODInput != 1.0f)
                            r->DeathEffect->SetLODInput(m_LODInput);
                    }
                }
                record = record->Next;
            }
        }
        return CGenericFXObjectBase::ComposeNodeTransform(deltaBits, parent);
    }
    void CFXParticleAppearance::SetChildValue(Genresult (DACOM_API IFxEffect::*method)(float), float value)
    {
        for (PooledParticle* record = m_InstanceListHead; record != nullptr; record = record->Next)
        {
            ParticleAppRecord* const r = AsParticleRecord(record);
            if (r->LifeEffect != nullptr)
                (r->LifeEffect->*method)(value);
            if (r->DeathEffect != nullptr)
                (r->DeathEffect->*method)(value);
        }
    }

    // Retail: 0x0622f8b0
    Genresult DACOM_API CFXParticleAppearance::SetNodeOuterTime(float outerTime)
    {
        m_AppearanceOuterTime = outerTime;
        SetChildValue(&IFxEffect::SetOuterTime, outerTime);
        return GR_OK;
    }

    // Retail: 0x0622f960
    Genresult DACOM_API CFXParticleAppearance::SetNodeLODInput(float lodInput)
    {
        m_LODInput = lodInput;
        SetChildValue(&IFxEffect::SetLODInput, lodInput);
        return GR_OK;
    }

    // Retail: 0x0622fa10
    Genresult DACOM_API CFXParticleAppearance::GetBoundingSphere(BoundingSphere* outSphere)
    {
        bool found = false;
        for (PooledParticle* record = m_InstanceListHead; record != nullptr; record = record->Next)
        {
            ParticleAppRecord* const r = AsParticleRecord(record);
            for (IFxEffect* const effect : {r->LifeEffect, r->DeathEffect})
            {
                BoundingSphere child;
                if (effect == nullptr || effect->GetBoundingSphere(&child) != GR_OK)
                    continue;
                if (found)
                    MergeBoundingSphere(*outSphere, child);
                else
                    *outSphere = child;
                found = true;
            }
        }
        return found ? GR_OK : GR_GENERIC;
    }

} // namespace AlchemyImpl
