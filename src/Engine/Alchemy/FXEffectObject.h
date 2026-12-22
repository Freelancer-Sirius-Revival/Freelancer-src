// CFXEffectObject, a running effect (IFxEffect): the node tree instantiated from an effect
// archetype, with its age, time and LOD inputs, and the node-class mask that selects emitters,
// fields or appearances for queries.
//
// Retail: alchemy.dll, Src\Alchemy\FxEffect.cpp.

#pragma once

#include "AlchemyInternal.h"

#include <vector>

namespace AlchemyImpl
{
    class CFXEffectObject final : public IFxEffect
    {
    public:
        CFXEffectObject()
            : m_RefCount(1), m_Archetype(nullptr), m_TransformNode(nullptr), m_RootNodeCount(0)
        {
        }
        CFXEffectObject(const CFXEffectObject&) = delete;
        CFXEffectObject& operator=(const CFXEffectObject&) = delete;

        ~CFXEffectObject() noexcept(false);

        Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
        unsigned long DACOM_API AddRef() override { return ++m_RefCount; }
        unsigned long DACOM_API Release() override;

        // slot is FX_TRANSFORM_WORLD or FX_TRANSFORM_LOCAL. The effect's transform node takes the
        // transform and its result is returned. Without a transform node every root node that is
        // not dead takes it, and the result is GR_OK.
        Genresult DACOM_API SetTransform(unsigned long slot, const Transform* xform) override;
        // The transform node's transform, else that of the first node. GR_GENERIC when the effect
        // has no nodes.
        Genresult DACOM_API GetTransform(unsigned long slot, Transform** out) override;
        Genresult DACOM_API SetAge(float age) override;
        Genresult DACOM_API SetOuterTime(float outerTime) override;
        Genresult DACOM_API ComposeTransforms(void* deltaBits) override;
        Genresult DACOM_API Update(void* deltaBits) override;
        Genresult DACOM_API Draw(void* cookie) override;
        // Finds the record with ID == id and sets *out to its node; a miss returns
        // GR_GENERIC.
        Genresult DACOM_API FindNodeByID(void* idRaw, void** out) override;
        Genresult DACOM_API IsFinished(unsigned long nodeClasses) override;
        // Per-node {Id,Node} enumeration callback. See WalkNodesEnumerate.
        Genresult DACOM_API EnumerateNodes(void* callback, void* context) override;
        Genresult DACOM_API DestroyNodes(unsigned long nodeClasses) override;
        // SetNodeLODInput on every node. See WalkNodes.
        Genresult DACOM_API SetLODInput(float lodInput) override;
        // Combined bounding-sphere merge over the nodes' GetBoundingSphere spheres (Ritter
        // two-sphere merge). See MergeNodeBoundsSphere.
        Genresult DACOM_API GetBoundingSphere(BoundingSphere* outSphere) override;
        Genresult DACOM_API GetBoundComponent(void** out) override;
        // desc is an FXEffectCreateDesc, although its Size is that of a ComponentDesc.
        Genresult DACOM_API Initialize(ComponentDesc* desc) override;
        Genresult InitializeFromDescriptor(ComponentDesc* desc) { return Initialize(desc); }

        void BindArchetype(IFxEffectArchetype* archetype);

    private:
        // WalkNodes: an empty list returns GR_OK, else every node's method gets the value
        // (SetNodeAge, SetNodeOuterTime or SetNodeLODInput). WalkNodesAlchemy: every root
        // node that is not dead goes to the IAlchemy method with value (ComposeNodeTransforms,
        // UpdateNodes or DrawNodes); none of these walks also calls SetNodeAge.
        Genresult WalkNodes(Genresult (DACOM_API IGenericFx::*method)(float), float value);
        Genresult WalkNodesAlchemy(Genresult (DACOM_API IAlchemy::*method)(void*, IDAComponent*),
                                   void* value);

        static bool MatchesNodeClass(IDAComponent* node, unsigned long nodeClasses);

        // For each node build a {Id, Node} pair and invoke the
        // caller-supplied callback(&pair, context) until it returns
        // nonzero or the list is exhausted. Always returns GR_OK.
        Genresult WalkNodesEnumerate(void* callback, void* context);

        // Merge the captured node range's spheres.
        // GR_GENERIC when no node has one.
        Genresult MergeNodeBoundsSphere(BoundingSphere* sphere);

        // Recursive max-duration walk over a sibling chain.
        // Per sibling: read its own duration (GetSubtreeDuration), recurse into its first
        // child for the subtree below it, and continue to the next sibling. Returns the max
        // duration seen anywhere in the chain/subtree.
        float ComputeMaxSubtreeDuration(IDAComponent* firstSibling);

        // The per-node class query of IsFinished and DestroyNodes: calls the query with the
        // out flag zeroed first and returns whatever the callee set. The call's own
        // Genresult is ignored.
        static bool CallNodeFlagSlot(
            IDAComponent* node, Genresult (DACOM_API IGenericFx::*query)(unsigned char*));

        // The enumeration record built per node for EnumerateNodes' callback.
        struct NodeIDPair
        {
            unsigned long ID;
            IDAComponent* Node;
        };

        // A node of the effect with its data from the archetype (ALERec16).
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
        // Null when the effect has no node with the ID.
        IGenericFx* FindNodeByID(unsigned long id) const;

        // Attaches the root nodes to the descriptor's RootParent and every other node to its parent.
        // The archetype names the effect in the log line of a node whose parent the effect does
        // not have.
        void AttachAlchemyTree(const FXEffectCreateDesc* desc, IFxEffectArchetype* archetype);

        // For an emitter SourceID, pass the appearance at TargetID to AssociateAppearance
        // and release both temporary interfaces.
        // When the source is an appearance, TargetID names a field for
        // AssociateField(field), releasing both. Else FDUMP "Unknown associate
        // combination".
        void BindRec8Associates(IFxEffectArchetype* initialArchetype);

        void ClearNodes();

        unsigned long m_RefCount;
        IFxEffectArchetype* m_Archetype;
        // One of the nodes, or null (see BindTransformNode).
        IGenericFx* m_TransformNode;
        // The first m_RootNodeCount records are the root nodes, ordered by their sort key.
        std::vector<NodeRecord> m_Nodes;
        long m_RootNodeCount;
    };

} // namespace AlchemyImpl
