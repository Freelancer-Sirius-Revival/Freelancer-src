// CGenericFXObjectBase, the base of every effect node (FxNode, emitters, fields and appearances):
// reference count, node tree, transforms and property set.
//
// Retail: alchemy.dll, Src\ALIL\ImpFxNode.cpp.

#pragma once

#include "AlchemyInternal.h"
#include "AppearancePool.h"
#include "Shared.h"
#include "DACOM/CountedComponent.h"

#include <cstring>
#include <vector>

namespace AlchemyImpl
{
    // The texture of a billboard appearance, resolved by the CRC of its name.
    // Retail: alchemy.dll, class ImpFxTexInfo.
    struct FXTextureWrapper
    {
        static constexpr int NO_HANDLE = -1;

        FXTextureWrapper();
        void ReleaseHandle();
        void SetTexture(const NameKey* key);
        void Resolve();
        void Advance(float dt);
        void LookupFrame(int frameIndex, TextureFrame* out);

    public:
        int GetHandle() const { return m_Handle; }
        const TextureFrame& GetFrame() const { return m_Frame; }
        int GetFrameCount() const { return m_FrameCount; }
        // Writes frame `frame` of the texture into m_Frame.
        void FetchFrame(ITextureLibrary2* library, int frame)
        {
            library->GetFrame(m_Handle, frame, &m_Frame);
        }

    private:
        unsigned long m_TexCRC;
        int m_Handle;               // the texture library's playback id, or NO_HANDLE
        TextureFrame m_Frame;
        int m_FrameCount;
    };

    // A bool property of a billboard set and its bit in Flags. A property with mask 0 is accepted
    // and ignored.
    struct DescriptorFlagBit
    {
        unsigned long Hash;
        unsigned long Mask;
    };

    class CGenericFXObjectBase : public CCountedComponent<CGenericFXObjectBase, IGenericFx>
    {
        friend void IntegratePool(CGenericFXObjectBase* owner, AppearancePool* pool, float dt);
        friend void ApplyFieldsToPool(CGenericFXObjectBase* owner, bool liveItemsOnly);

    public:
        CGenericFXObjectBase(const char* primaryIID, const char* factoryName);
        CGenericFXObjectBase(const CGenericFXObjectBase&) = delete;
        CGenericFXObjectBase& operator=(const CGenericFXObjectBase&) = delete;
        virtual ~CGenericFXObjectBase() noexcept(false);

        IDAComponent* FindInterface(const char* iid);

        Genresult DACOM_API ComposeNodeTransform(float dt, const Transform* parent) override;
        Genresult DACOM_API UpdateNode(float dt) override;
        Genresult DACOM_API DrawOrEnqueue() override { return GR_OK; }
        Genresult DACOM_API IsNodeDead() const override
        {
            return (Genresult)((m_NodeFlags & NODE_FLAG_DEAD) != 0);
        }
        Genresult DACOM_API GetNodeFlags(unsigned long* out) override
        {
            *out = m_NodeFlags;
            return GR_OK;
        }
        Genresult DACOM_API SetNodeFlags(unsigned long flags) override
        {
            m_NodeFlags = flags;
            return GR_OK;
        }
        IDAComponent* DACOM_API GetAttachParent() const override { return m_AttachParent; }
        IDAComponent* DACOM_API GetFirstChild() const override { return m_FirstChild; }
        IDAComponent* DACOM_API GetPrevSibling() const override { return m_PrevSibling; }
        IDAComponent* DACOM_API GetNextSibling() override { return m_NextSibling; }
        // LinkNodeTree orders siblings by this key.
        enum SortKey : int
        {
            SORT_KEY_APPEARANCE = 0x64,
            SORT_KEY_FIELD = 0xc8,
            SORT_KEY_EMITTER = 0x12c,
            SORT_KEY_FX_NODE = 0x190,
        };
        int DACOM_API GetSortKey() const override
        {
            if (m_IsAppearanceNode)
                return SORT_KEY_APPEARANCE;
            if (m_IsFieldNode)
                return SORT_KEY_FIELD;
            if (m_IsEmitterNode)
                return SORT_KEY_EMITTER;
            return SORT_KEY_FX_NODE;
        }
        Genresult DACOM_API SetNodeTransform(unsigned long index, const Transform* source) override;
        Genresult DACOM_API GetNodeTransform(unsigned long index, Transform** outSlot) override;
        Genresult DACOM_API TickLifetime(float dt) override;
        Genresult DACOM_API SetParent(IDAComponent* parent) override
        {
            m_AttachParent = parent;
            return GR_OK;
        }
        Genresult DACOM_API SetFirstChild(IDAComponent* child) override
        {
            m_FirstChild = child;
            return GR_OK;
        }
        Genresult DACOM_API SetPrevSibling(IDAComponent* prev) override
        {
            m_PrevSibling = prev;
            return GR_OK;
        }
        Genresult DACOM_API SetNextSibling(IDAComponent* next) override
        {
            m_NextSibling = next;
            return GR_OK;
        }
        Genresult DACOM_API GetNodeOuterTime(float* out) override
        {
            *out = m_AppearanceOuterTime;
            return GR_OK;
        }
        Genresult DACOM_API SetNodeOuterTime(float outerTime) override
        {
            m_AppearanceOuterTime = outerTime;
            return GR_OK;
        }
        Genresult DACOM_API GetNodeAge(float* out) override
        {
            *out = m_Age;
            return GR_OK;
        }
        Genresult DACOM_API SetNodeAge(float age) override
        {
            m_Age = age;
            return GR_OK;
        }

        Genresult DACOM_API EmitOne(const ParticleSpawn* spawn, float age,
                                    float duration) override;
        Genresult DACOM_API GetSubtreeDuration(float* outSeconds) override
        {
            *outSeconds = m_Duration;
            return GR_OK;
        }
        Genresult DACOM_API SetNodeDuration(float value) override
        {
            m_Duration = value;
            return GR_OK;
        }
        const char* DACOM_API GetFXFactoryName() const override { return m_PropertySet->GetNodeClassName().Buffer; }
        // The name belongs to the shared property set, so a clone renames its archetype too.
        Genresult DACOM_API GetInstanceNameHash(unsigned long* out) override
        {
            return m_PropertySet->GetInstanceNameHash(out);
        }
        Genresult DACOM_API GetInstanceName(const char** out) const override
        {
            return m_PropertySet->GetInstanceName(out);
        }
        Genresult DACOM_API SetInstanceName(const char* name) override
        {
            return m_PropertySet->SetInstanceName(name);
        }
        Genresult DACOM_API GetPropertySet(IFxNodePropertySet** out) const override
        {
            *out = m_PropertySet;
            m_PropertySet->AddRef();
            return GR_OK;
        }
        Genresult DACOM_API GetNodeLODInput(float* out) override
        {
            *out = m_LODInput;
            return GR_OK;
        }
        Genresult DACOM_API SetNodeLODInput(float lodInput) override
        {
            m_LODInput = lodInput;
            return GR_OK;
        }
        Genresult DACOM_API GetBoundingSphere(BoundingSphere* /*outSphere*/) override
        {
            return GR_NOT_IMPLEMENTED;
        }
        Genresult DACOM_API GetIsAppearance(unsigned char* out) override
        {
            *out = m_IsAppearanceNode;
            return GR_OK;
        }
        Genresult DACOM_API GetIsEmitter(unsigned char* out) override
        {
            *out = m_IsEmitterNode;
            return GR_OK;
        }
        Genresult DACOM_API GetIsField(unsigned char* out) override
        {
            *out = m_IsFieldNode;
            return GR_OK;
        }
        Genresult DACOM_API EndField() override { return GR_OK; }
        Genresult DACOM_API FillBatchedGeometry() override { return GR_OK; }
        Genresult DACOM_API BeginBatchedDraw(unsigned long /*Verts*/,
                                             unsigned long /*Indices*/) override
        {
            return GR_OK;
        }
        Genresult DACOM_API EndBatchedDraw() override { return GR_OK; }
        Genresult DACOM_API RemoveField(const IDAComponent* field) override;
        Genresult DACOM_API BeginFields() override;
        Genresult DACOM_API TestParticleSpawn(const ParticleSpawn* spawn, float age, float duration) override;
        Genresult DACOM_API SpawnParticle(const ParticleSpawn* /*Spawn*/, float /*Age*/,
                                          float /*Duration*/) override
        {
            return GR_OK;
        }
        Genresult DACOM_API EndFields() override;
        Genresult DACOM_API AddEmitterRef() override
        {
            ++m_EmitterRefCount;
            return GR_OK;
        }
        Genresult DACOM_API ReleaseEmitterRef() override
        {
            --m_EmitterRefCount;
            return GR_OK;
        }

        Genresult DACOM_API GetLiveInstanceCount(unsigned long* out) override;
        Genresult DACOM_API GetQueuedVertCount(unsigned long* out) override;
        Genresult DACOM_API GetQueuedIndexCount(unsigned long* out) override;

        Genresult DACOM_API SetLiveInstanceCount(unsigned long count) override
        {
            m_LiveInstanceCount = count;
            return GR_OK;
        }

        // Never null after InitializeFromDescriptor or InitNodeFromArchetype.
        CFXNodePropertySet* NodePropertySet() const { return m_PropertySet; }

        // Creates the property set and gives it the class name from the descriptor. Without a
        // descriptor the set has no class name and a warning is logged.
        Genresult InitializeFromDescriptor(const ComponentDesc* desc);

        // Replaces the appearance that was associated before.
        Genresult DACOM_API AssociateAppearance(IDAComponent* appearance) override;

        // Takes a reference. field must not be null.
        Genresult DACOM_API AssociateField(IDAComponent* field) override;

        IDAComponent* DACOM_API GetAssociatedField() const override;
        Genresult DACOM_API GetAssociatedFieldCount(unsigned long* out) override
        {
            *out = (unsigned long)m_AssociatedFields.size();
            return GR_OK;
        }
        Genresult DACOM_API GetAssociatedFieldAt(unsigned long index, IDAComponent** out) const override;
        void RemoveDeadFields();
        const CAppearanceRampDescriptor* DACOM_API GetAppearanceRampDescriptor() const override
        {
            return m_Descriptor;
        }

        float DACOM_API GetAppearanceOuterTime() const override { return m_AppearanceOuterTime; }
        Genresult DACOM_API SetAppearanceOuterTime(float time) override
        {
            m_AppearanceOuterTime = time;
            return GR_OK;
        }

        void DACOM_API BeginField(IDAComponent* /*Appearance*/) override {}
        void DACOM_API ApplyFieldToVel(Vector* /*pos*/, Vector* /*vel*/, float* /*age*/) override {}

        const PooledParticle* GetFirstInstanceParticle() const { return m_InstanceListHead; }

        // Takes over the property set of the archetype, with a reference, and its life span.
        void InitNodeFromArchetype(const CGenericFXObjectBase* archetype);

        // Also takes over the associated fields.
        void InitAppearanceFromArchetype(const CGenericFXObjectBase* archetype);

        // The transform of this node in the space of other.
        Genresult ComputeRelativeTransform(IDAComponent* other, Transform* out);

        // Adds no reference.
        virtual IAnimatedTransform* FindNodeAnimatedTransform() const { return m_PropertySet->GetTransform(); }

    protected:
        // The base creates the set of CFLBeamField.
        virtual void CreatePropertySet();
        // Takes over the creation reference of set and releases the set the node had.
        void AdoptPropertySet(CFXNodePropertySet* set);
        // For a node class that keeps a pointer to its property set by its own type.
        virtual void OnPropertySetChanged();

        // A new particle that is in no list yet; null when the pool has no place for it.
        PooledParticle* CreateListParticle(AppearancePool* pool, const ParticleSpawn* spawn, float age,
                                           float duration);
        // The same, appended to the node's list.
        PooledParticle* SpawnListParticle(AppearancePool* pool, const ParticleSpawn* spawn, float age,
                                          float duration);
        // Returns the next particle.
        PooledParticle* EraseListParticle(AppearancePool* pool, PooledParticle* particle);

        unsigned long ResolveLiveInstanceCount() const;

        // FXNodeFlag bits.
        unsigned long m_NodeFlags;

        const char* m_PrimaryIID;
        const char* m_FactoryName;
        // Holds a reference. Clones share it.
        CFXNodePropertySet* m_PropertySet;
        IDAComponent* m_AssociatedAppearance;
        std::vector<ComReference<IGenericFx>> m_AssociatedFields;
        IDAComponent* m_AttachParent;
        IDAComponent* m_FirstChild;
        IDAComponent* m_PrevSibling;
        IDAComponent* m_NextSibling;
        unsigned long m_LiveInstanceCount;

        Transform m_NodeLocalXform;
        Transform m_NodeWorldXform;

        float m_LODInput;
        bool m_IsAppearanceNode;
        bool m_IsEmitterNode;
        bool m_IsFieldNode;
        // The living emitters that feed this appearance.
        long m_EmitterRefCount;

        // The particles of this node. The pool links them separately.
        PooledParticle* m_InstanceListHead;
        PooledParticle* m_InstanceListTail;

        // In seconds.
        float m_Age;
        float m_Duration;

        // The first argument of every ramp of ramps.
        float m_AppearanceOuterTime;

        FXTextureWrapper m_Texture;

        // m_PropertySet by its own type in the six billboard appearances, null in the other nodes.
        CAppearanceRampDescriptor* m_Descriptor;
    };

    // A group: only a place in the node tree.
    class CFXNode final : public CGenericFXObjectBase
    {
    public:
        CFXNode()
            : CGenericFXObjectBase(IID_IFxNode, FX_NODE_FACTORY)
        {
        }

        Genresult DACOM_API CloneNode(IDAComponent** out) override;

    protected:
        void CreatePropertySet() override;
    };

} // namespace AlchemyImpl
