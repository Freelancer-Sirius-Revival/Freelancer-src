// The base of the effect nodes, and FxNode.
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
        // Seconds. A particle with a shorter life is not spawned.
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
        :
          m_NodeFlags(0), m_PrimaryIID(primaryIID), m_FactoryName(factoryName),
          m_PropertySet(nullptr),
          m_AssociatedAppearance(nullptr),
          m_AttachParent(nullptr), m_FirstChild(nullptr), m_PrevSibling(nullptr),
          m_NextSibling(nullptr), m_LiveInstanceCount(0),
          m_LODInput(1.0f), m_IsAppearanceNode(false), m_IsEmitterNode(false), m_IsFieldNode(false),
          m_EmitterRefCount(0),
          m_InstanceListHead(nullptr), m_InstanceListTail(nullptr),
          m_Age(0.0f), m_Duration(100.0f), m_AppearanceOuterTime(0.0f),
          m_Descriptor(nullptr)
    {
        TransformSetIdentity(m_NodeLocalXform);
        TransformSetIdentity(m_NodeWorldXform);
        if (Iids::EqualNoNullTest(m_PrimaryIID, IID_IFxAppearance))
            m_IsAppearanceNode = true;
        if (Iids::EqualNoNullTest(m_PrimaryIID, IID_IFxField))
            m_IsFieldNode = true;
    }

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

    // The set of CFLBeamField.
    // Retail: 0x06244fb0
    void CGenericFXObjectBase::CreatePropertySet()
    {
        AdoptPropertySet(new CFXNodePropertySet());
    }

    // Retail: 0x0623ff00
    void CFXNode::CreatePropertySet()
    {
        AdoptPropertySet(new (std::nothrow) CFXNodeOwnPropertySet());
    }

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

    // Retail: 0x0623fde0
    Genresult CGenericFXObjectBase::InitializeFromDescriptor(const ComponentDesc* desc)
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

    IDAComponent* CGenericFXObjectBase::FindInterface(const char* iid)
    {
        if (Iids::EqualNoNullTest(iid, m_PrimaryIID) ||
            Iids::EqualNoNullTest(iid, IID_IDAComponent) ||
            Iids::EqualNoNullTest(iid, IID_IFxNode))
            return this;
        return nullptr;
    }

    // Retail: 0x06240180
    Genresult DACOM_API CGenericFXObjectBase::UpdateNode(float dt)
    {
        TickLifetime(dt);
        return GR_OK;
    }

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

    // The world transform is kept for one compose, the local transform until its flag is cleared.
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

    // With m_NodeLocalXform set from outside, the animation is applied after it; otherwise the
    // animation is the local transform. A world transform set from outside is kept once.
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

    // Retail: 0x0623fc30
    void CGenericFXObjectBase::InitNodeFromArchetype(CGenericFXObjectBase* archetype)
    {
        m_Duration = archetype->m_PropertySet->GetLifeSpan();
        if (m_PropertySet != nullptr)
        {
            m_PropertySet->Release();
            m_PropertySet = nullptr;
        }
        m_PropertySet = archetype->m_PropertySet;
        if (m_PropertySet != nullptr)
            m_PropertySet->AddRef();
        OnPropertySetChanged();
    }

    // Retail: 0x06244120
    void CGenericFXObjectBase::InitAppearanceFromArchetype(CGenericFXObjectBase* archetype)
    {
        InitNodeFromArchetype(archetype);
        m_AssociatedFields = archetype->m_AssociatedFields;
    }

    // Retail: 0x0623fc90
    Genresult DACOM_API CFXNode::CloneNode(IDAComponent** out)
    {
        CFXNode* const node = new CFXNode();
        node->InitNodeFromArchetype(this);
        *out = node;
        return GR_OK;
    }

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

    // Does nothing when the pool is full.
    Genresult DACOM_API CGenericFXObjectBase::EmitOne(const ParticleSpawn* spawn, float age,
                                                        float duration)
    {
        AppearancePool* pool = PoolForAppearanceFactory(m_FactoryName);
        if (pool == nullptr || spawn == nullptr || duration == 0.0f)
            return GR_GENERIC;
        void* poolItem = EmitOneParticle(pool, this, spawn, age, duration);
        if (poolItem == nullptr)
            return GR_GENERIC;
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

    // Retail: 0x06244580
    Genresult DACOM_API CGenericFXObjectBase::BeginFields()
    {
        for (const ComReference<IGenericFx>& field : m_AssociatedFields)
            field.Pointer->BeginField(this);
        return GR_OK;
    }

    // Lets the fields act on a copy of the particle. Negative when the age is then above the
    // duration, or when the duration is below MIN_SPAWN_DURATION.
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

    // Returns the next particle.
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
        // The poolSize in the INI file can be 0.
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

    // Adds no reference.
    IDAComponent* DACOM_API CGenericFXObjectBase::GetAssociatedField()
    {
        return m_AssociatedFields.empty() ? nullptr : m_AssociatedFields.front().Pointer;
    }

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
        return m_LiveInstanceCount;
    }

} // namespace AlchemyImpl
