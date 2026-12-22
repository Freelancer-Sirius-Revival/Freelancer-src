// CFXParticleAppearance and its property set: each particle record owns a life and a death
// effect, created through the effect library and posed by the node.
// Declared in FXParticleAppearance.h.
//
// Retail: alchemy.dll.

#include "FXParticleAppearance.h"
#include "FXBillboardAppearance.h"
#include "FXEffectObject.h"

#include "Shared.h"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <new>

namespace AlchemyImpl
{
    // Constants local to this file.
    namespace
    {
        // The hashes of the bool and name properties.
        const unsigned long PARTICLE_USE_DYNAMIC_ROTATION_HASH = 0xE34C3C55;
        const unsigned long PARTICLE_SMOOTH_ROTATION_HASH = 0x049A6DBE;
        const unsigned long PARTICLE_LIFE_NAME_HASH = 0x0EC7A290;
        const unsigned long PARTICLE_DEATH_NAME_HASH = 0x03B76E6C;

        // UseDynamicRotation: from this |N.y| on, the direction is too close to the y axis
        // to turn about it, and the rotation is built about the x axis instead.
        constexpr float DYNAMIC_ROTATION_MAX_ABS_Y = 0.99f;
        // SmoothRotation: below this speed the record turns back towards identity, the
        // blend growing by dt plus SMOOTH_ROTATION_BLEND_STEP each update.
        constexpr float SMOOTH_ROTATION_MIN_SPEED = 0.5f;
        constexpr float SMOOTH_ROTATION_BLEND_STEP = 0.01f;
        // UseDynamicRotation's further turn about z in that case: -pi/2.
        constexpr float DYNAMIC_ROTATION_TWIST = -1.5707963f;
    } // namespace

    // Helpers local to this file.
    namespace
    {
        // The class table, walked after the base table.
        const NodePropertyRow PARTICLE_PROPERTY_ROWS[] = {
            {"ParticleApp_LifeName", PARTICLE_LIFE_NAME_HASH, FX_PROP_NAME, 0.0f, 0.0f},
            {"ParticleApp_DeathName", PARTICLE_DEATH_NAME_HASH, FX_PROP_NAME, 0.0f, 0.0f},
            {"ParticleApp_UseDynamicRotation", PARTICLE_USE_DYNAMIC_ROTATION_HASH, FX_PROP_BOOL, 0.0f, 0.0f},
            {"ParticleApp_SmoothRotation", PARTICLE_SMOOTH_ROTATION_HASH, FX_PROP_BOOL, 0.0f, 0.0f},
            {nullptr, 0, 0, 0.0f, 1.0f},
        };
    } // namespace

    CFXParticleAppearance::CFXParticleAppearance(const char* primaryIID, const char* factoryName)
        : CGenericFXObjectBase(primaryIID, factoryName), m_ParticlePropertySet(nullptr)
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

    // The records draw through their child effects; nothing goes into a
    // batched buffer.
    // Retail: 0x06232170
    Genresult DACOM_API CFXParticleAppearance::GetQueuedVertCount(unsigned long* out)
    {
        *out = 0;
        return GR_OK;
    }

    // 0, as the vertex count.
    // Retail: 0x06232180
    Genresult DACOM_API CFXParticleAppearance::GetQueuedIndexCount(unsigned long* out)
    {
        *out = 0;
        return GR_OK;
    }

    // Cache the prototype's shared particle properties after initialising the clone.
    // Retail: 0x0622f480
    Genresult DACOM_API CFXParticleAppearance::CloneNode(IDAComponent** out)
    {
        CFXParticleAppearance* const node = new (std::nothrow) CFXParticleAppearance(m_PrimaryIID, m_FactoryName);
        // The allocation fails when memory is exhausted.
        if (node == nullptr)
            return GR_OUT_OF_MEMORY;
        node->InitAppearanceFromArchetype(this);
        node->m_ParticlePropertySet = m_ParticlePropertySet;
        *out = node;
        return GR_OK;
    }

    // UseDynamicRotation bit 0, SmoothRotation bit 1 of m_Flags.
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

    // m_LifeName and m_DeathName, else the base getter.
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

    // m_LifeName and m_DeathName, else the base setter.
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

    // GetPropSingleRampRamp is inherited from CFXAppearancePropertySet.

    // The base table, then the class table unless it returned non-zero.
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
    //
    // m_ParticlePropertySet is the class's own property set (built by CreatePropertySet and
    // copied into every clone): m_LifeName (ParticleApp_LifeName), m_DeathName
    // (ParticleApp_DeathName) and the UseDynamicRotation / SmoothRotation bits. The spawn
    // hashes the name through IAlchemy::HashNodeName and hands the hash to
    // IFxEffectLibrary::CreateEffect.
    // Types and helpers local to this file.
    namespace
    {
        ParticleAppRecord* AsParticleRecord(PooledParticle* record)
        {
            return static_cast<ParticleAppRecord*>(record);
        }

        // Used by SpawnParticle's child and held unwind scopes.
        struct ParticleEffectReference
        {
            ParticleEffectReference() : Value(nullptr), ReleaseOnDestruction(true) {}
            explicit ParticleEffectReference(IFxEffect* effect)
                : Value(effect), ReleaseOnDestruction(true)
            {
                if (Value != nullptr)
                    Value->AddRef();
            }
            ~ParticleEffectReference() noexcept(false)
            {
                if (ReleaseOnDestruction)
                    Reset();
            }
            ParticleEffectReference(const ParticleEffectReference&) = delete;
            ParticleEffectReference& operator=(const ParticleEffectReference&) = delete;

            void Reset()
            {
                // SpawnParticle disarms its unwind state before the normal Release call.
                ReleaseOnDestruction = false;
                if (Value != nullptr)
                {
                    Value->Release();
                    Value = nullptr;
                }
            }

            IFxEffect* Value;
            bool ReleaseOnDestruction;
        };

        // The rotation by angle about axis; the identity for a zero axis.
        Quaternion RotationAboutAxis(const Vector& axis, float angle)
        {
            const Vector v = Normalize(axis) * std::sin(angle * 0.5f);
            return {std::cos(angle * 0.5f), v.x, v.y, v.z};
        }
    } // namespace

    // Moves the record and poses its life effect (SetTransform).
    //   UseDynamicRotation: turns the effect's y axis into the flight direction.
    //   SmoothRotation: follows that rotation by speed * dt of the way, and turns back
    //     towards identity below SMOOTH_ROTATION_MIN_SPEED.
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
                Shared3DMath()->MulQuat(r->VelQuat, turn, twist);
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
                Quaternion slerped;
                Shared3DMath()->QuatSlerp(slerped, r->BlendQuat, r->VelQuat, r->Blend);
                r->BlendQuat = slerped;
                Shared3DMath()->QuaternionToMatrix(m.rotation, r->BlendQuat);
            }
            else
            {
                Shared3DMath()->QuaternionToMatrix(m.rotation, r->VelQuat);
            }
        }

        r->LifeEffect->SetTransform(FX_TRANSFORM_LOCAL, &m);
    }

    // Unlinks the record and yields the next one; ReleaseAppearancePoolItem's particle
    // branch tears down LifeEffect and DeathEffect and returns the record to g_PoolParticle.
    // Retail: 0x062306e0
    PooledParticle* CFXParticleAppearance::EraseRecord(PooledParticle* record)
    {
        PooledParticle* const next = record->Next;
        UnlinkParticleNode(&m_InstanceListHead, &m_InstanceListTail, record);
        ReleaseAppearancePoolItem(&g_PoolParticle, record);
        return next;
    }

    // Always returns GR_OK. A full pool evicts the oldest record through its owner. An
    // empty m_LifeName or no g_RuntimeAlchemy spawns nothing; g_RuntimeEffectLibrary is not
    // tested. The child gets SetOuterTime / SetLODInput only when m_AppearanceOuterTime != 0
    // / m_LODInput != 1.
    // Retail: 0x0622f6a0
    Genresult DACOM_API CFXParticleAppearance::SpawnParticle(const ParticleSpawn* spawn, float age, float duration)
    {
        // A pool of size 0 (FxParticleAppearance.poolSize = 0 in the Alchemy INI) has no
        // record to evict or allocate; the spawn is dropped.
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

        ParticleEffectReference child;
        if (g_RuntimeAlchemy == nullptr)
            return GR_OK;

        IAlchemy* const alchemy = g_RuntimeAlchemy;
        IFxEffectLibrary* const library = g_RuntimeEffectLibrary;
        const unsigned long key = alchemy->HashNodeName(lifeName);
        if (library->CreateEffect(static_cast<IGenericFx*>(this),
                                  reinterpret_cast<void*>((std::uintptr_t)key),
                                  &child.Value) == GR_OK)
        {
            ParticleEffectReference held(child.Value);
            const ParticleSpawn captured = *spawn;

            ParticleAppRecord* const record =
                static_cast<ParticleAppRecord*>(g_PoolParticle.AllocItem());
            // A failed allocation spawns nothing; both references release the child.
            if (record == nullptr)
                return GR_OK;
            record->Appearance = this;
            record->Pos = captured.Pos;
            record->Vel = captured.Vel;
            record->Duration = duration;
            record->Age = age;
            record->LifeEffect = held.Value;
            if (held.Value != nullptr)
                held.Value->AddRef();
            record->DeathEffect = nullptr;
            record->InvDuration = 1.0f / duration;
            AppendParticleNode(&m_InstanceListHead, &m_InstanceListTail, record);
            held.Reset();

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
                child.Value->SetOuterTime(m_AppearanceOuterTime);
            if (m_LODInput != 1.0f)
                child.Value->SetLODInput(m_LODInput);
        }
        return GR_OK;
    }
    // Always returns GR_OK. Fields apply only to records with Age < Duration. A record that
    // just ran out stops its life effect's emitters unless IsFinished already reports it
    // finished; an expired record is erased only once both its life and death effects
    // report finished.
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

    // Spawns the death effect of each record strictly past its Duration (ordered) that has
    // none yet, when m_DeathName is set and both g_RuntimeEffectLibrary and
    // g_RuntimeAlchemy are bound; then the shared compose.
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
    // Calls method with value on every life and death effect.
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

    // The sphere around the spheres of all life and death effects.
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
