// The method bodies of CFXEffectObject: node transforms, update and draw, node lookup and
// enumeration, destroying nodes, the finished test, and binding to the archetype. Declared in
// FXEffectObject.h.
//
// Retail: alchemy.dll, Src\Alchemy\FxEffect.cpp.

#include "FXEffectObject.h"

#include "Shared.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <set>
#include <string>
#include <utility>

namespace AlchemyImpl
{
    // The parent index of a root node in the effect's node records.
    constexpr unsigned long NODE_PARENT_ROOT = 0x8000;

    // The node-name hash of the folder record whose node becomes the effect's transform node
    // (m_TransformNode); the name behind it is not known.
    constexpr unsigned long TRANSFORM_FOLDER_NAME_HASH = 0xEE223B51;

    // ALERec16::Kind: a node made from a node-library prototype, or an FxNode group.
    constexpr unsigned long ALE_REC_KIND_PROTOTYPE = 0;
    constexpr unsigned long ALE_REC_KIND_GROUP = 1;

    // Every instance of an effect meets the same faults of its archetype; each is reported
    // once per effect and node ids.
    static bool IsFirstReport(IFxEffectArchetype* archetype, unsigned long firstID,
                              unsigned long secondID)
    {
        static std::set<std::string> s_Reported;
        char key[ALE_NAME_MAX + 24];
        std::snprintf(key, sizeof(key), "%s/%08lx/%08lx", archetype->GetName(), firstID, secondID);
        return s_Reported.insert(key).second;
    }

    // Reports one of the effect's node pairs (emitter to appearance, appearance to field)
    // that cannot be bound.
    static void ReportBadNodePair(IFxEffectArchetype* archetype, const ALERec8& pair,
                                  const char* problem)
    {
        if (!IsFirstReport(archetype, pair.SourceID, pair.TargetID))
            return;
        g_Fdump(FDUMP_ERROR,
                "%s(%d) : *** ERROR: Effect %s pairs node 0x%08lx with node 0x%08lx, %s; the "
                "pair is left out\n",
                __FILE__, __LINE__, archetype->GetName(), pair.SourceID, pair.TargetID, problem);
    }

    // Every node this object holds is an IGenericFx, so this is a cast, not a QueryInterface.
    static IGenericFx* AsFX(IDAComponent* node)
    {
        return static_cast<IGenericFx*>(node);
    }

    CFXEffectObject::~CFXEffectObject() noexcept(false)
    {
        if (m_Archetype != nullptr)
            m_Archetype->Release();
    }

    Genresult DACOM_API CFXEffectObject::QueryInterface(const char* iid, void** out)
    {
        if (Iids::EqualNoNullTest(iid, IID_IFxEffect) || Iids::EqualNoNullTest(iid, IID_IDAComponent))
        {
            AddRef();
            *out = static_cast<IFxEffect*>(this);
            return GR_OK;
        }
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }

    // Retail: 0x06222810
    unsigned long DACOM_API CFXEffectObject::Release()
    {
        // The decrement saturates at 0.
        if (!DacomReleaseReachesZero(m_RefCount))
            return m_RefCount;
        this->~CFXEffectObject();
        ::operator delete(this);
        return 0;
    }

    // Retail: 0x0621f610
    Genresult DACOM_API CFXEffectObject::SetTransform(unsigned long slot, const Transform* xform)
    {
        if (m_TransformNode != nullptr)
            return m_TransformNode->SetNodeTransform(slot, xform);

        for (long index = 0; index < m_RootNodeCount; ++index)
        {
            IGenericFx* const node = m_Nodes[index].Node.Pointer;
            if ((unsigned char)node->IsNodeDead() != 0)
                continue;
            if (node->SetNodeTransform(slot, xform) == GR_OK)
                continue;
            g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s",
                  __FILE__, __LINE__, "Failed to set node transform. Continuing.");
        }
        return GR_OK;
    }

    // Retail: 0x0621f6a0
    Genresult DACOM_API CFXEffectObject::GetTransform(unsigned long slot, Transform** out)
    {
        if (m_TransformNode != nullptr)
            return m_TransformNode->GetNodeTransform(slot, out);
        if (m_Nodes.empty())
            return GR_GENERIC;
        return m_Nodes[0].Node.Pointer->GetNodeTransform(slot, out);
    }

    // Retail: 0x0621f6d0
    Genresult DACOM_API CFXEffectObject::ComposeTransforms(void* deltaBits)
    {
        // The ComposeNodeTransforms walk only (no SetNodeAge call).
        return WalkNodesAlchemy(&IAlchemy::ComposeNodeTransforms, deltaBits);
    }

    // Retail: 0x0621f730
    Genresult DACOM_API CFXEffectObject::Update(void* deltaBits)
    {
        // The UpdateNodes walk only.
        return WalkNodesAlchemy(&IAlchemy::UpdateNodes, deltaBits);
    }

    // Retail: 0x0621f790
    Genresult DACOM_API CFXEffectObject::Draw(void* cookie)
    {
        // The DrawNodes walk only.
        return WalkNodesAlchemy(&IAlchemy::DrawNodes, cookie);
    }

    // Retail: 0x0621fa40
    Genresult DACOM_API CFXEffectObject::FindNodeByID(void* idRaw, void** out)
    {
        IGenericFx* const node = FindNodeByID((unsigned long)reinterpret_cast<unsigned int>(idRaw));
        if (node == nullptr)
            return GR_GENERIC;
        *out = static_cast<IDAComponent*>(node);
        return GR_OK;
    }

    // Retail: 0x0621fb50
    Genresult DACOM_API CFXEffectObject::EnumerateNodes(void* callback, void* context)
    {
        return WalkNodesEnumerate(callback, context);
    }

    // Retail: 0x0621f7f0
    Genresult DACOM_API CFXEffectObject::SetAge(float age)
    {
        return WalkNodes(&IGenericFx::SetNodeAge, age);
    }

    // Retail: 0x0621f820
    Genresult DACOM_API CFXEffectObject::SetOuterTime(float outerTime)
    {
        return WalkNodes(&IGenericFx::SetNodeOuterTime, outerTime);
    }

    // Retail: 0x0621f850
    Genresult DACOM_API CFXEffectObject::SetLODInput(float lodInput)
    {
        return WalkNodes(&IGenericFx::SetNodeLODInput, lodInput);
    }

    // Retail: 0x0621f880
    Genresult DACOM_API CFXEffectObject::GetBoundingSphere(BoundingSphere* outSphere)
    {
        return MergeNodeBoundsSphere(outSphere);
    }

    // Retail: 0x0621fd00
    Genresult DACOM_API CFXEffectObject::GetBoundComponent(void** out)
    {
        IFxEffectArchetype* const bound = m_Archetype;
        *out = bound;
        bound->AddRef();
        return GR_OK;
    }

    // Retail: 0x0621eed0
    Genresult DACOM_API CFXEffectObject::Initialize(ComponentDesc* desc)
    {
        // Reads desc->Archetype unconditionally (no size test).
        FXEffectCreateDesc* extended = static_cast<FXEffectCreateDesc*>(desc);
        IFxEffectArchetype* const initialArchetype = extended->Archetype;
        BindArchetype(initialArchetype);
        return InstantiateNodesFromArchetype(initialArchetype, extended);
    }

    void CFXEffectObject::BindArchetype(IFxEffectArchetype* archetype)
    {
        // Initialize's inline rebind: if the archetype changes, release the old, store and
        // AddRef the new.
        if (m_Archetype == archetype)
            return;
        if (m_Archetype != nullptr)
            m_Archetype->Release();
        m_Archetype = archetype;
        if (m_Archetype != nullptr)
            m_Archetype->AddRef();
    }

    // Dead nodes get the value too, and the results of the calls are ignored.
    Genresult CFXEffectObject::WalkNodes(Genresult (DACOM_API IGenericFx::*method)(float), float value)
    {
        for (const NodeRecord& record : m_Nodes)
            (record.Node.Pointer->*method)(value);
        return GR_OK;
    }

    Genresult CFXEffectObject::WalkNodesAlchemy(
        Genresult (DACOM_API IAlchemy::*method)(void*, IDAComponent*), void* value)
    {
        Genresult result = GR_OK;
        for (long index = 0; index < m_RootNodeCount; ++index)
        {
            IGenericFx* const node = m_Nodes[index].Node.Pointer;
            if ((unsigned char)node->IsNodeDead() != 0)
                continue;
            result = (g_EffectAlchemy->*method)(value, node);
        }
        return result;
    }

    bool CFXEffectObject::CallNodeFlagSlot(
        IDAComponent* node, Genresult (DACOM_API IGenericFx::*query)(unsigned char*))
    {
        unsigned char outFlag = 0;
        (AsFX(node)->*query)(&outFlag);
        return outFlag != 0;
    }

    bool CFXEffectObject::MatchesNodeClass(IDAComponent* node, unsigned long nodeClasses)
    {
        if ((nodeClasses & FX_NODE_CLASS_EMITTER) && CallNodeFlagSlot(node, &IGenericFx::GetIsEmitter))
            return true;
        if ((nodeClasses & FX_NODE_CLASS_FIELD) && CallNodeFlagSlot(node, &IGenericFx::GetIsField))
            return true;
        return (nodeClasses & FX_NODE_CLASS_APPEARANCE) && CallNodeFlagSlot(node, &IGenericFx::GetIsAppearance);
    }

    // The extra transform follows the effect and can outlive every visible node.
    // Retail: 0x0621fa80
    Genresult DACOM_API CFXEffectObject::IsFinished(unsigned long nodeClasses)
    {
        for (const NodeRecord& record : m_Nodes)
        {
            IGenericFx* const node = record.Node.Pointer;
            if (node == m_TransformNode || (unsigned char)node->IsNodeDead() != 0)
                continue;
            if (nodeClasses == FX_NODE_CLASS_ALL || MatchesNodeClass(node, nodeClasses))
                return 0;
        }
        return 1;
    }

    // Full teardown hands the roots to Alchemy and discards the node records.
    // A partial stop keeps the tree so the remaining nodes can finish.
    // Retail: 0x0621fba0
    Genresult DACOM_API CFXEffectObject::DestroyNodes(unsigned long nodeClasses)
    {
        if (nodeClasses == FX_NODE_CLASS_ALL)
        {
            for (long index = 0; index < m_RootNodeCount; ++index)
            {
                IGenericFx* const node = m_Nodes[index].Node.Pointer;
                if ((unsigned char)node->IsNodeDead() == 0)
                    g_EffectAlchemy->SubmitNode(node);
            }
            ClearNodes();
            return GR_OK;
        }
        for (const NodeRecord& record : m_Nodes)
        {
            IGenericFx* const node = record.Node.Pointer;
            if ((unsigned char)node->IsNodeDead() == 0 && MatchesNodeClass(node, nodeClasses))
                g_EffectAlchemy->SubmitNode(node);
        }
        return GR_OK;
    }

    Genresult CFXEffectObject::WalkNodesEnumerate(void* callback, void* context)
    {
        using EnumNodeFn = unsigned long(__cdecl*)(const NodeIDPair*, void*);
        EnumNodeFn visitNode = reinterpret_cast<EnumNodeFn>(callback);
        for (const NodeRecord& record : m_Nodes)
        {
            const NodeIDPair pair = {record.ID, record.Node.Pointer};
            if (visitNode(&pair, context) != 0)
                break;
        }
        return GR_OK;
    }

    Genresult CFXEffectObject::MergeNodeBoundsSphere(BoundingSphere* sphere)
    {
        unsigned long sphereCount = 0;
        for (const NodeRecord& record : m_Nodes)
        {
            IGenericFx* const fx = record.Node.Pointer;
            if (sphereCount == 0)
            {
                if (fx->GetBoundingSphere(sphere) == GR_OK)
                    sphereCount = 1;
                continue;
            }

            BoundingSphere nodeSphere;
            if (fx->GetBoundingSphere(&nodeSphere) != GR_OK)
                continue;
            ++sphereCount;

            MergeBoundingSphere(*sphere, nodeSphere);
        }
        return sphereCount != 0 ? GR_OK : GR_GENERIC;
    }

    // Retail: 0x0621ee50
    float CFXEffectObject::ComputeMaxSubtreeDuration(IDAComponent* firstSibling)
    {
        float maxDuration = 0.0f;
        for (IDAComponent* sibling = firstSibling; sibling != nullptr;)
        {
            IGenericFx* fx = AsFX(sibling);

            float ownDuration = 0.0f;
            fx->GetSubtreeDuration(&ownDuration);
            if (ownDuration > maxDuration)
                maxDuration = ownDuration;

            IDAComponent* child = fx->GetFirstChild();
            if (child != nullptr)
            {
                // The first result is reused: the walk only reads stored durations and links.
                const float subtreeMax = ComputeMaxSubtreeDuration(child);
                if (!(subtreeMax < maxDuration))
                    maxDuration = subtreeMax;
            }

            sibling = fx->GetNextSibling();
        }
        return maxDuration;
    }

    // Helpers local to this file.
    namespace
    {
        // Clones the prototype a record names or creates a group node. Null, with an error line,
        // when that fails.
        ComReference<IGenericFx> CreateRecordNode(const ALERec16& rec)
        {
            IDAComponent* created = nullptr;
            ComReference<IGenericFx> node;
            if (rec.Kind == ALE_REC_KIND_PROTOTYPE)
            {
                // rec.NameHash is the node-name hash (HashNameCRC, as LoadNodeLibrary inserts it),
                // not rec.ParentID, the parent tag used later for the list insert.
                if (g_EffectNodeLibrary->CreateNodeByHash(rec.NameHash, &created) < 0)
                {
                    g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s",
                          __FILE__, __LINE__, "couldn't create instace of node\n");
                    return node;
                }
                node.Pointer = AsFX(created);
                return node;
            }

            ComponentDesc desc = {};
            desc.Size = sizeof(desc);
            desc.InterfaceName = FX_NODE_FACTORY;
            if (DACOM_Acquire()->CreateInstance(&desc, reinterpret_cast<void**>(&created)) < 0)
            {
                g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s",
                      __FILE__, __LINE__, "couldn't create instace of folder\n");
                return node;
            }
            node.Pointer = AsFX(created);
            return node;
        }
    } // namespace

    // Finds the record of the transform folder's ID. The effect has no transform node when the ID is
    // NODE_PARENT_ROOT or names no node of the effect.
    void CFXEffectObject::BindTransformNode(IFxEffectArchetype* initialArchetype, unsigned long overrideID)
    {
        m_TransformNode = nullptr;
        if (overrideID == NODE_PARENT_ROOT)
            return;
        m_TransformNode = FindNodeByID(overrideID);
        if (m_TransformNode == nullptr && IsFirstReport(initialArchetype, overrideID, NODE_PARENT_ROOT))
            g_Fdump(FDUMP_ERROR,
                    "%s(%d) : *** ERROR: Effect %s names node 0x%08lx as its transform node, "
                    "which the effect does not have; the effect has no transform node\n",
                    __FILE__, __LINE__, initialArchetype->GetName(), overrideID);
    }

    // Every record of kind ALE_REC_KIND_GROUP (the "FxNode" groups) gets the max duration
    // of its subtree (ComputeMaxSubtreeDuration) through SetNodeDuration; a group with
    // no children gets 0. Leaf nodes keep their own 100.0 default.
    void CFXEffectObject::SetGroupDurations()
    {
        for (const NodeRecord& record : m_Nodes)
        {
            if (record.Kind != ALE_REC_KIND_GROUP)
                continue;
            IDAComponent* const child = record.Node.Pointer->GetFirstChild();
            record.Node.Pointer->SetNodeDuration(child != nullptr ? ComputeMaxSubtreeDuration(child) : 0.0f);
        }
    }

    Genresult CFXEffectObject::InstantiateNodesFromArchetype(
        IFxEffectArchetype* initialArchetype, const FXEffectCreateDesc* desc)
    {
        const unsigned long recCount = initialArchetype->GetRec16Count();
        ClearNodes();
        m_Nodes.reserve(recCount);
        size_t sortedRootCount = 0;
        unsigned long overrideID = NODE_PARENT_ROOT;
        for (long index = 0; index < (long)recCount; ++index)
        {
            ALERec16 rec = {};
            initialArchetype->GetRec16((unsigned long)index, &rec);

            ComReference<IGenericFx> node = CreateRecordNode(rec);
            if (node.Pointer == nullptr)
                return GR_GENERIC;
            if (rec.Kind != ALE_REC_KIND_PROTOTYPE && rec.NameHash == TRANSFORM_FOLDER_NAME_HASH)
                overrideID = rec.ID;

            // Root nodes go in front of all others, after the roots with the same or a lower sort key.
            size_t position = m_Nodes.size();
            if (rec.ParentID == NODE_PARENT_ROOT)
            {
                const int sortKey = node.Pointer->GetSortKey();
                position = 0;
                while (position < sortedRootCount && m_Nodes[position].Node.Pointer->GetSortKey() <= sortKey)
                    ++position;
                ++sortedRootCount;
            }
            m_Nodes.insert(m_Nodes.begin() + position, {std::move(node), rec.Kind, rec.ID, rec.ParentID});
        }
        BindTransformNode(initialArchetype, overrideID);
        AttachAlchemyTree(desc, initialArchetype);
        BindRec8Associates(initialArchetype);
        SetGroupDurations();
        return GR_OK;
    }

    IGenericFx* CFXEffectObject::FindNodeByID(unsigned long id) const
    {
        for (const NodeRecord& record : m_Nodes)
        {
            if (record.ID == id)
                return record.Node.Pointer;
        }
        return nullptr;
    }

    void CFXEffectObject::AttachAlchemyTree(const FXEffectCreateDesc* desc, IFxEffectArchetype* archetype)
    {
        m_RootNodeCount = 0;
        for (const NodeRecord& record : m_Nodes)
        {
            IDAComponent* parent = desc->RootParent;
            if (record.Parent != NODE_PARENT_ROOT)
            {
                parent = FindNodeByID(record.Parent);
                // A parent id this effect does not have: the node stays out of the tree.
                if (parent == nullptr)
                {
                    if (IsFirstReport(archetype, record.ID, record.Parent))
                        g_Fdump(FDUMP_ERROR,
                                "%s(%d) : *** ERROR: Effect %s puts node 0x%08lx under node "
                                "0x%08lx, which the effect does not have; the node is left out\n",
                                __FILE__, __LINE__, archetype->GetName(), record.ID,
                                record.Parent);
                    continue;
                }
            }
            else
            {
                ++m_RootNodeCount;
            }
            g_EffectAlchemy->AttachNode(parent, record.Node.Pointer);
        }
    }

    // The first node's interface selects the association, emitter to appearance or appearance to field.
    void CFXEffectObject::BindRec8Associates(IFxEffectArchetype* initialArchetype)
    {
        const unsigned long rec8Count = initialArchetype->GetRec8Count();
        for (long index = 0; index < (long)rec8Count; ++index)
        {
            ALERec8 rec8 = {};
            initialArchetype->GetRec8((unsigned long)index, &rec8);
            IGenericFx* const sourceNode = FindNodeByID(rec8.SourceID);
            // A pair naming a node this effect does not have is skipped.
            if (sourceNode == nullptr)
            {
                ReportBadNodePair(initialArchetype, rec8, "but the effect has no node with the first id");
                continue;
            }
            ComReference<IGenericFx> emitter;
            ComReference<IGenericFx> appearance;
            if (sourceNode->QueryInterface(IID_IFxEmitter,
                                     reinterpret_cast<void**>(&emitter.Pointer)) >= 0)
            {
                IGenericFx* const targetNode = FindNodeByID(rec8.TargetID);
                if (targetNode == nullptr)
                {
                    ReportBadNodePair(initialArchetype, rec8, "but the effect has no node with the second id");
                    continue;
                }
                // An emitter paired with a node of another kind keeps no appearance. Two nodes
                // of one name share their id, so the lookup can find either of them.
                if (targetNode->QueryInterface(IID_IFxAppearance,
                                          reinterpret_cast<void**>(&appearance.Pointer)) < 0)
                    ReportBadNodePair(initialArchetype, rec8,
                                      "but the second node is no appearance; two nodes may share one name");
                emitter.Pointer->AssociateAppearance(appearance.Pointer);
                continue;
            }
            if (sourceNode->QueryInterface(IID_IFxAppearance,
                                     reinterpret_cast<void**>(&appearance.Pointer)) >= 0)
            {
                ComReference<IGenericFx> field;
                IGenericFx* const targetNode = FindNodeByID(rec8.TargetID);
                if (targetNode == nullptr)
                {
                    ReportBadNodePair(initialArchetype, rec8, "but the effect has no node with the second id");
                    continue;
                }
                // Every field an appearance holds is run on each update, so a node of another
                // kind is not stored. Two nodes of one name share their id, so the lookup can
                // find either of them.
                if (targetNode->QueryInterface(IID_IFxField, reinterpret_cast<void**>(&field.Pointer)) < 0)
                {
                    ReportBadNodePair(initialArchetype, rec8,
                                      "but the second node is no field; two nodes may share one name");
                    continue;
                }
                appearance.Pointer->AssociateField(field.Pointer);
                continue;
            }

            g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s",
                  __FILE__, __LINE__, "Unknown associate combination\n");
        }
    }

    void CFXEffectObject::ClearNodes()
    {
        m_TransformNode = nullptr;
        m_RootNodeCount = 0;
        m_Nodes.clear();
    }

} // namespace AlchemyImpl
