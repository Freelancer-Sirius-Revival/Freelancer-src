// CFXEffectObject, a running effect (IFxEffect): the nodes made from an effect archetype.
//
// Retail: alchemy.dll, Src\Alchemy\FxEffect.cpp.

#pragma once

#include "AlchemyInternal.h"
#include "DACOM/CountedComponent.h"

#include <vector>

namespace AlchemyImpl
{
    class CFXEffectObject final : public CCountedComponent<CFXEffectObject, IFxEffect>
    {
    public:
        CFXEffectObject()
            : m_Archetype(nullptr), m_TransformNode(nullptr), m_RootNodeCount(0)
        {
        }
        CFXEffectObject(const CFXEffectObject&) = delete;
        CFXEffectObject& operator=(const CFXEffectObject&) = delete;

        ~CFXEffectObject() noexcept(false);

        IDAComponent* FindInterface(const char* iid);

        // slot is FX_TRANSFORM_WORLD or FX_TRANSFORM_LOCAL. The effect's transform node takes the
        // transform. Without one, every root node that is not dead takes it.
        Genresult DACOM_API SetTransform(unsigned long slot, const Transform* xform) override;
        // The transform of the transform node, else of the first node. GR_GENERIC when the effect
        // has no nodes.
        Genresult DACOM_API GetTransform(unsigned long slot, Transform** out) override;
        Genresult DACOM_API SetAge(float age) override;
        Genresult DACOM_API SetOuterTime(float outerTime) override;
        Genresult DACOM_API ComposeTransforms(void* deltaBits) override;
        Genresult DACOM_API Update(void* deltaBits) override;
        Genresult DACOM_API Draw(void* cookie) override;
        // *out is null and the result GR_GENERIC when no node has the ID.
        Genresult DACOM_API FindNodeByID(void* idRaw, void** out) override;
        Genresult DACOM_API IsFinished(unsigned long nodeClasses) override;
        // Calls callback(NodeIDPair*, context) for every node until it returns something else than
        // 0.
        Genresult DACOM_API EnumerateNodes(void* callback, void* context) override;
        Genresult DACOM_API DestroyNodes(unsigned long nodeClasses) override;
        Genresult DACOM_API SetLODInput(float lodInput) override;
        // The sphere around the spheres of all nodes. GR_GENERIC when no node has one.
        Genresult DACOM_API GetBoundingSphere(BoundingSphere* outSphere) override;
        Genresult DACOM_API GetBoundComponent(void** out) override;
        // desc is an FXEffectCreateDesc, although its Size is that of a ComponentDesc.
        Genresult DACOM_API Initialize(ComponentDesc* desc) override;
        Genresult InitializeFromDescriptor(ComponentDesc* desc) { return Initialize(desc); }

        void BindArchetype(IFxEffectArchetype* archetype);

    private:
        // WalkNodes calls the method on every node, WalkNodesAlchemy on every root node that is not
        // dead.
        Genresult WalkNodes(Genresult (DACOM_API IGenericFx::*method)(float), float value);
        Genresult WalkNodesAlchemy(Genresult (DACOM_API IAlchemy::*method)(void*, IDAComponent*),
                                   void* value);

        static bool MatchesNodeClass(IDAComponent* node, unsigned long nodeClasses);

        Genresult WalkNodesEnumerate(void* callback, void* context);

        Genresult MergeNodeBoundsSphere(BoundingSphere* sphere);

        // The longest duration of firstSibling, its siblings and everything below them.
        float ComputeMaxSubtreeDuration(IDAComponent* firstSibling);

        // The query's own result is ignored; false when it writes nothing.
        static bool CallNodeFlagSlot(
            IDAComponent* node, Genresult (DACOM_API IGenericFx::*query)(unsigned char*));

        struct NodeIDPair
        {
            unsigned long ID;
            IDAComponent* Node;
        };

        struct NodeRecord
        {
            ComReference<IGenericFx> Node;
            unsigned long Kind;
            unsigned long ID;
            unsigned long Parent;
        };

        Genresult InstantiateNodesFromArchetype(IFxEffectArchetype* initialArchetype,
                                               const FXEffectCreateDesc* desc);
        void BindTransformNode(IFxEffectArchetype* initialArchetype, unsigned long overrideID);
        void SetGroupDurations();
        IGenericFx* FindNodeByID(unsigned long id) const;

        // Attaches the root nodes to the parent in desc and every other node to its parent node.
        // archetype gives the name for the log.
        void AttachAlchemyTree(const FXEffectCreateDesc* desc, IFxEffectArchetype* archetype);

        // Associates emitters with appearances and appearances with fields, by the pairs of the
        // archetype.
        void BindRec8Associates(IFxEffectArchetype* initialArchetype);

        void ClearNodes();

        IFxEffectArchetype* m_Archetype;
        // One of the nodes, or null.
        IGenericFx* m_TransformNode;
        // The first m_RootNodeCount nodes are the root nodes, ordered by their sort key.
        std::vector<NodeRecord> m_Nodes;
        long m_RootNodeCount;
    };

} // namespace AlchemyImpl
