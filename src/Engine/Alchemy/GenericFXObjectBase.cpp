// The method bodies of CGenericFXObjectBase (shared COM and tree machinery) and the trivial
// FxNode leaf. The field and emitter leaves are in Fields.cpp and Emitters.cpp, the appearance
// leaves in one file each (FXBillboardAppearance.cpp and the files it names), the property sets
// in NodePropertySet.cpp and FXTextureWrapper in FXTextureWrapper.cpp.
//
// Retail: alchemy.dll, Src\ALIL\ImpFxNode.cpp and ImpFxAppearance.cpp.

#include "GenericFXObjectBase.h"
#include "AlDrawContext.h"

#include "Shared.h"
#include "X86Math/X86Math.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <new>

namespace AlchemyImpl
{
    // Constants local to this file.
    namespace
    {
        // TestParticleSpawn refuses a particle that would live shorter than this (seconds).
        constexpr float MIN_SPAWN_DURATION = 0.01f;
    } // namespace

    // Types and helpers local to this file.
    namespace
    {
        // Retail: 0x06234ab0
        void InitializeListParticle(PooledParticle& particle, CGenericFXObjectBase* owner,
                                    const ParticleSpawn* spawn, float age, float duration)
        {
            particle.Pos = spawn->Pos;
            particle.Vel = spawn->Vel;
            particle.Age = age;
            particle.Appearance = owner;
            particle.Duration = duration;
            particle.InvDuration = 1.0f / duration;
        }
    } // namespace

    // ---- CGenericFXObjectBase ----

    CGenericFXObjectBase::CGenericFXObjectBase(const char* primaryIID, const char* factoryName)
        : m_RefCount(1),
          // The node base members.
          m_NodeFlags(0), m_PrimaryIID(primaryIID), m_FactoryName(factoryName),
          m_PropertySet(nullptr),
          m_AssociatedAppearance(nullptr),
          m_AttachParent(nullptr), m_FirstChild(nullptr), m_PrevSibling(nullptr),
          m_NextSibling(nullptr), m_LiveInstanceCount(0),
          m_LODInput(1.0f), m_IsAppearanceNode(false), m_IsEmitterNode(false), m_IsFieldNode(false),
          // The appearance members.
          m_EmitterRefCount(0),
          m_InstanceListHead(nullptr), m_InstanceListTail(nullptr),
          m_Age(0.0f), m_Duration(100.0f), m_AppearanceOuterTime(0.0f),
          m_Descriptor(nullptr)
    {
        // The raw and the composed transform both start as identity.
        TransformSetIdentity(m_NodeLocalXform);
        TransformSetIdentity(m_NodeWorldXform);
        // The appearance and field tags follow the primary interface; CFXEmitterBase sets
        // m_IsEmitterNode.
        if (Iids::EqualNoNullTest(m_PrimaryIID, IID_IFxAppearance))
            m_IsAppearanceNode = true;
        if (Iids::EqualNoNullTest(m_PrimaryIID, IID_IFxField))
            m_IsFieldNode = true;
    }

    // Return particles before releasing the texture, field references and shared property set.
    // Retail: 0x06219070
    CGenericFXObjectBase::~CGenericFXObjectBase() noexcept(false)
    {
        AppearancePool* const pool = PoolForAppearanceFactory(m_FactoryName);
        PooledParticle* particle = m_InstanceListHead;
        while (particle != nullptr)
            particle = EraseListParticle(pool, particle);
        m_Texture.ReleaseHandle();
        if (m_AssociatedAppearance != nullptr)
            m_AssociatedAppearance->Release();
        m_AssociatedFields.clear();
        ReleaseDescriptorSlot(m_PropertySet);
    }

    // CFLBeamField's set creator: a base set whose QueryInterface answers
    // "1.11_IFxNodePropertySet". Every other node class overrides this.
    // Retail: 0x06244fb0
    void CGenericFXObjectBase::CreatePropertySet()
    {
        AdoptPropertySet(new CFXNodePropertySet());
    }

    // FxNode's set creator: the same base set, answering to FxNode's interfaces
    // (CFXNodeOwnPropertySet).
    // Retail: 0x0623ff00
    void CFXNode::CreatePropertySet()
    {
        AdoptPropertySet(new (std::nothrow) CFXNodeOwnPropertySet());
    }

    // The tail every creator shares: Release the old set, store the new one with AddRef,
    // Release the creation reference, cache the set.
    void CGenericFXObjectBase::AdoptPropertySet(CFXNodePropertySet* set)
    {
        if (m_PropertySet != set)
        {
            if (m_PropertySet != nullptr)
                m_PropertySet->Release();
            m_PropertySet = set;
            if (m_PropertySet != nullptr)
                m_PropertySet->AddRef();
        }
        set->Release();
        OnPropertySetChanged();
    }

    void CGenericFXObjectBase::OnPropertySetChanged()
    {
    }

    // Called by every node factory right after construction (a non-zero
    // result destroys the node). CreatePropertySet creates the set.
    // Retail: 0x0623fde0
    Genresult CGenericFXObjectBase::InitializeFromFactory(const ComponentDesc* desc)
    {
        CreatePropertySet();
        if (desc == nullptr)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s", __FILE__, __LINE__,
                  "you should set DACOMDESC for create FxNode\n");
        }
        else
        {
            m_PropertySet->AssignNodeClassName(desc->InterfaceName);
        }
        m_Duration = m_PropertySet->GetLifeSpan();
        return GR_OK;
    }

    // Every node class's QueryInterface is the same table walk (e.g. the gravity field's
    // over "1.11_IFxField", "1.11_IFxNode", "1.11_IDAComponent").
    Genresult DACOM_API CGenericFXObjectBase::QueryInterface(const char* iid, void** out)
    {
        if (Iids::EqualNoNullTest(iid, m_PrimaryIID) || Iids::EqualNoNullTest(iid, IID_IDAComponent) ||
            Iids::EqualNoNullTest(iid, IID_IFxNode))
        {
            AddRef();
            *out = static_cast<IGenericFx*>(this);
            return GR_OK;
        }
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }

    unsigned long DACOM_API CGenericFXObjectBase::Release()
    {
        // Conditional decrement, store 1 at zero, destroy, then free the storage only
        // when the destructor returns.
        if (!DacomReleaseReachesZero(m_RefCount))
            return m_RefCount;
        this->~CGenericFXObjectBase();
        ::operator delete(this);
        return 0;
    }

    // Calls the virtual TickLifetime.
    // Retail: 0x06240180
    Genresult DACOM_API CGenericFXObjectBase::UpdateNode(float dt)
    {
        TickLifetime(dt);
        return GR_OK;
    }

    // Index 0 -> world transform, 1 -> local transform.
    // Retail: 0x062400b0
    Genresult DACOM_API CGenericFXObjectBase::GetNodeTransform(unsigned long index,
                                                               Transform** outSlot)
    {
        if (index == 0)
        {
            *outSlot = &m_NodeWorldXform;
            return GR_OK;
        }
        if (index == 1)
        {
            *outSlot = &m_NodeLocalXform;
            return GR_OK;
        }
        return GR_INVALID_PARMS;
    }

    // A world override lasts one compose. A local override stays active until its flag clears.
    // Retail: 0x062400f0
    Genresult DACOM_API CGenericFXObjectBase::SetNodeTransform(unsigned long index,
                                                               const Transform* source)
    {
        if (index == 0)
        {
            m_NodeWorldXform = *source;
            m_NodeFlags |= NODE_FLAG_WORLD_XFORM_SET;
            return GR_OK;
        }
        if (index == 1)
        {
            m_NodeLocalXform = *source;
            m_NodeFlags |= NODE_FLAG_LOCAL_XFORM_SET;
            return GR_OK;
        }
        return GR_INVALID_PARMS;
    }

    // The first argument is never read; every branch takes the parent from the second.
    // anim is the property set's Node_Transform; Mul is MultiplyTransforms.
    //   NODE_FLAG_WORLD_XFORM_SET set              -> clear it, keep the world transform set
    //                                                 from outside.
    //   NODE_FLAG_LOCAL_XFORM_SET clear, skipped   -> local = identity, world = *parent.
    //   NODE_FLAG_LOCAL_XFORM_SET clear, animated  -> local = Evaluate(...),
    //                                                 world = Mul(parent, local).
    //   NODE_FLAG_LOCAL_XFORM_SET set, skipped     -> world = Mul(parent, local).
    //   NODE_FLAG_LOCAL_XFORM_SET set, animated    -> world = Mul(Mul(parent, local), Evaluate(...)).
    // Skipped means NODE_FLAG_SKIP_NODE_ANIM is set or the animation is identity; IsIdentity
    // is not called when NODE_FLAG_SKIP_NODE_ANIM is set.
    // Retail: 0x062401a0
    Genresult DACOM_API CGenericFXObjectBase::ComposeNodeTransform(void* /*deltaBits*/,
                                                                   const Transform* parent)
    {
        const unsigned long flags = m_NodeFlags;
        if ((flags & NODE_FLAG_WORLD_XFORM_SET) != 0)
        {
            m_NodeFlags = flags & ~(unsigned long)NODE_FLAG_WORLD_XFORM_SET;
            return GR_OK;
        }

        const bool skipAnim = (flags & NODE_FLAG_SKIP_NODE_ANIM) != 0 || FindNodeAnimatedTransform()->IsIdentity() != 0;

        if ((flags & NODE_FLAG_LOCAL_XFORM_SET) == 0)
        {
            if (skipAnim)
            {
                TransformSetIdentity(m_NodeLocalXform);
                m_NodeWorldXform = *parent;
                return GR_OK;
            }
            IAnimatedTransform* const anim = FindNodeAnimatedTransform();
            anim->Evaluate(m_AppearanceOuterTime, m_Age, &m_NodeLocalXform);
            m_NodeWorldXform = MultiplyTransforms(*parent, m_NodeLocalXform);
            return GR_OK;
        }

        if (skipAnim)
        {
            m_NodeWorldXform = MultiplyTransforms(*parent, m_NodeLocalXform);
            return GR_OK;
        }

        Transform local;
        IAnimatedTransform* const anim = FindNodeAnimatedTransform();
        anim->Evaluate(m_AppearanceOuterTime, m_Age, &local);
        Transform composed = MultiplyTransforms(*parent, m_NodeLocalXform);
        m_NodeWorldXform = composed;
        composed = MultiplyTransforms(m_NodeWorldXform, local);
        m_NodeWorldXform = composed;
        return GR_OK;
    }

    // *out = inverse(other's world transform) * this world transform.
    // Retail: 0x0623ffb0
    Genresult CGenericFXObjectBase::ComputeRelativeTransform(IDAComponent* other, Transform* out)
    {
        Transform* otherWorld = nullptr;
        AsFXNode(other)->GetNodeTransform(FX_TRANSFORM_WORLD, &otherWorld);
        Transform inverse;
        InvertAffineTransform(*otherWorld, inverse);
        *out = MultiplyTransforms(inverse, m_NodeWorldXform);
        return GR_OK;
    }

    // The appearance clone constructors then copy the set cache, which
    // OnPropertySetChanged does here.
    // Retail: 0x0623fc30
    void CGenericFXObjectBase::InitNodeFromArchetype(CGenericFXObjectBase* archetype)
    {
        m_Duration = archetype->m_PropertySet->GetLifeSpan();
        if (m_PropertySet != nullptr)
        {
            m_PropertySet->Release();
            m_PropertySet = nullptr;
        }
        // The archetype's reference is reloaded after the Release callback.
        m_PropertySet = archetype->m_PropertySet;
        if (m_PropertySet != nullptr)
            m_PropertySet->AddRef();
        OnPropertySetChanged();
    }

    // InitNodeFromArchetype, then the field array assigned.
    // Retail: 0x06244120
    void CGenericFXObjectBase::InitAppearanceFromArchetype(CGenericFXObjectBase* archetype)
    {
        InitNodeFromArchetype(archetype);
        m_AssociatedFields = archetype->m_AssociatedFields;
    }

    // A new FxNode initialised from this archetype.
    // Retail: 0x0623fc90
    Genresult DACOM_API CFXNode::CloneNode(IDAComponent** out)
    {
        CFXNode* const node = new CFXNode(m_PrimaryIID, m_FactoryName);
        node->InitNodeFromArchetype(this);
        *out = node;
        return GR_OK;
    }

    // The lifetime bit is set only when Age > Duration (equal skips).
    // Retail: 0x06240150
    Genresult DACOM_API CGenericFXObjectBase::TickLifetime(float dt)
    {
        m_Age += dt;
        if (m_Age > m_Duration)
        {
            m_NodeFlags |= NODE_FLAG_LIFETIME_OVER;
        }
        return GR_OK;
    }

    // Append to the instance list only when a free pool slot is available.
    Genresult DACOM_API CGenericFXObjectBase::EmitOne(const ParticleSpawn* spawn, float age,
                                                        float duration)
    {
        AppearancePool* pool = PoolForAppearanceFactory(m_FactoryName);
        if (pool == nullptr || spawn == nullptr || duration == 0.0f)
            return GR_GENERIC;
        void* poolItem = EmitOneParticle(pool, this, spawn, age, duration);
        if (poolItem == nullptr)
            return GR_GENERIC;
        // Link onto this instance's list here: EmitOneParticle (AppearancePool.cpp) only sees
        // an opaque owner.
        PooledParticle* particle = static_cast<PooledParticle*>(poolItem);
        AppendParticleNode(&m_InstanceListHead, &m_InstanceListTail, particle);
        ++m_LiveInstanceCount;
        return GR_OK;
    }

    Genresult DACOM_API CGenericFXObjectBase::GetLiveInstanceCount(unsigned long* out)
    {
        *out = ResolveLiveInstanceCount();
        return GR_OK;
    }

    // Each of the eight appearances has its own pair; these bodies are never reached.
    Genresult DACOM_API CGenericFXObjectBase::GetQueuedVertCount(unsigned long* out)
    {
        *out = 0;
        return GR_OK;
    }

    Genresult DACOM_API CGenericFXObjectBase::GetQueuedIndexCount(unsigned long* out)
    {
        *out = 0;
        return GR_OK;
    }

    Genresult DACOM_API CGenericFXObjectBase::AssociateAppearance(IDAComponent* appearance)
    {
        if (m_AssociatedAppearance == appearance)
            return GR_OK;
        if (m_AssociatedAppearance != nullptr)
            m_AssociatedAppearance->Release();
        m_AssociatedAppearance = appearance;
        if (m_AssociatedAppearance != nullptr)
            m_AssociatedAppearance->AddRef();
        return GR_OK;
    }

    // Retail: 0x062443b0
    Genresult DACOM_API CGenericFXObjectBase::AssociateField(IDAComponent* field)
    {
        m_AssociatedFields.emplace_back(AsFXNode(field));
        return GR_OK;
    }

    // Each field's BeginField with the appearance alone. (The radial blend that needs dt
    // is in CFXRadialField::UpdateNode.)
    // Retail: 0x06244580
    Genresult DACOM_API CGenericFXObjectBase::BeginFields()
    {
        for (const ComReference<IGenericFx>& field : m_AssociatedFields)
            field.Pointer->BeginField(this);
        return GR_OK;
    }

    // The emitter calls it before SpawnParticle and spawns only when it is not negative.
    // duration < MIN_SPAWN_DURATION returns GR_GENERIC. One spawn/age copy lives
    // across the whole field walk; the fields are borrowed from the array, no
    // QueryInterface. ApplyFieldToVel takes the position and the age.
    // Retail: 0x062445c0
    Genresult DACOM_API CGenericFXObjectBase::TestParticleSpawn(const ParticleSpawn* spawn, float age, float duration)
    {
        if (duration < MIN_SPAWN_DURATION)
            return GR_GENERIC;

        ParticleSpawn spawnCopy = *spawn;

        float ageCopy = age;
        for (const ComReference<IGenericFx>& field : m_AssociatedFields)
        {
            field.Pointer->ApplyFieldToVel(&spawnCopy.Pos, &spawnCopy.Vel, &ageCopy);
            if (ageCopy != age && ageCopy > duration)
                return GR_GENERIC;
        }
        return GR_OK;
    }

    // Retail: 0x06244660
    Genresult DACOM_API CGenericFXObjectBase::EndFields()
    {
        for (const ComReference<IGenericFx>& field : m_AssociatedFields)
            field.Pointer->EndField();
        return GR_OK;
    }

    // Cache the successor, unlink, decrement the item's owning node count when present,
    // and return the item to its pool.
    // Retail: 0x0620b7d0
    PooledParticle* CGenericFXObjectBase::EraseListParticle(AppearancePool* pool,
                                                            PooledParticle* particle)
    {
        PooledParticle* const next = particle->Next;
        UnlinkParticleNode(&m_InstanceListHead, &m_InstanceListTail, particle);
        CGenericFXObjectBase* const owner =
            particle->Appearance;
        if (owner != nullptr)
            --owner->m_LiveInstanceCount;
        ReleaseAppearancePoolItem(pool, particle);
        return next;
    }

    // A full pool gives up its oldest particle, whichever node it belongs to.
    PooledParticle* CGenericFXObjectBase::CreateListParticle(AppearancePool* pool, const ParticleSpawn* spawn,
                                                             float age, float duration)
    {
        // A pool of size 0 (a poolSize of 0 in the Alchemy INI) has no particle to give up or
        // to allocate.
        if (pool->Capacity == 0)
            return nullptr;
        if (pool->FreeCount == 0)
        {
            const unsigned long oldestIndex = (unsigned long)(pool->UsedHead - pool->FreeNodes);
            PooledParticle* const oldest = reinterpret_cast<PooledParticle*>(
                static_cast<unsigned char*>(pool->Items) + oldestIndex * pool->Stride);
            oldest->Appearance->EraseListParticle(pool, oldest);
        }

        PooledParticle* const particle = static_cast<PooledParticle*>(pool->AllocItem());
        if (particle == nullptr)
            return nullptr;
        InitializeListParticle(*particle, this, spawn, age, duration);
        ++m_LiveInstanceCount;
        return particle;
    }

    PooledParticle* CGenericFXObjectBase::SpawnListParticle(AppearancePool* pool, const ParticleSpawn* spawn,
                                                            float age, float duration)
    {
        PooledParticle* const particle = CreateListParticle(pool, spawn, age, duration);
        if (particle != nullptr)
            AppendParticleNode(&m_InstanceListHead, &m_InstanceListTail, particle);
        return particle;
    }

    // The first associated field, borrowed (no AddRef); separate from GetAssociatedFieldAt.
    IDAComponent* DACOM_API CGenericFXObjectBase::GetAssociatedField()
    {
        return m_AssociatedFields.empty() ? nullptr : m_AssociatedFields.front().Pointer;
    }

    // The error branch does not write out; the valid branch writes before AddRef and has no null-field guard.
    // Retail: 0x06244510
    Genresult DACOM_API CGenericFXObjectBase::GetAssociatedFieldAt(unsigned long index,
                                                                IDAComponent** out)
    {
        if (index >= m_AssociatedFields.size())
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s",
                  __FILE__, __LINE__, "Index range over.\n");
            return GR_GENERIC;
        }
        *out = m_AssociatedFields[index].Pointer;
        (*out)->AddRef();
        return GR_OK;
    }

    // Retail: 0x06244430
    Genresult DACOM_API CGenericFXObjectBase::RemoveField(IDAComponent* field)
    {
        const auto found = std::find_if(m_AssociatedFields.begin(), m_AssociatedFields.end(),
                                        [field](const ComReference<IGenericFx>& associated)
                                        { return associated.Pointer == field; });
        if (found != m_AssociatedFields.end())
            m_AssociatedFields.erase(found);
        return GR_OK;
    }

    // Retail: 0x06226600
    void CGenericFXObjectBase::RemoveDeadFields()
    {
        const auto isDead = [](const ComReference<IGenericFx>& field)
        { return (unsigned char)field.Pointer->IsNodeDead() != 0; };
        m_AssociatedFields.erase(std::remove_if(m_AssociatedFields.begin(), m_AssociatedFields.end(), isDead),
                                 m_AssociatedFields.end());
    }

    unsigned long CGenericFXObjectBase::ResolveLiveInstanceCount() const
    {
        // The per-instance count, not a pool-wide one. The appearances read it raw for
        // the count and multiply it by 4 and 6 for their queued vertex and index counts.
        return m_LiveInstanceCount;
    }

} // namespace AlchemyImpl
