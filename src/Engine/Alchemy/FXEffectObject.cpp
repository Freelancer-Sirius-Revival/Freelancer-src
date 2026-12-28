// Retail: alchemy.dll, Src\Alchemy\FxEffect.cpp.

#include "FXEffectObject.h"
#include "FXEffectLibrary.h"

#include "Shared.h"
#include "Decomp/TextBuffer.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <set>
#include <string>
#include <utility>

namespace AlchemyImpl
{
    // The parent ID of a root node.
    constexpr unsigned long NODE_PARENT_ROOT = 0x8000;

    // The node with this name hash is the transform node of its effect. The name is not known.
    constexpr unsigned long TRANSFORM_FOLDER_NAME_HASH = 0xEE223B51;

    // ALERec16::Kind: a copy of a node from the node library, or an FxNode as a group.
    constexpr unsigned long ALE_REC_KIND_PROTOTYPE = 0;
    constexpr unsigned long ALE_REC_KIND_GROUP = 1;

    // False when the same fault was reported before; every effect made from the archetype has it.
    static bool IsFirstReport(IFxEffectArchetype const* archetype, unsigned long firstID,
                              unsigned long secondID)
    {
        static std::set<std::string> s_Reported;
        char key[ALE_NAME_MAX + 24];
        FormatToBuffer(key, "%s/%08lx/%08lx", archetype->GetName(), firstID, secondID);
        return s_Reported.insert(key).second;
    }

    static void ReportBadNodePair(IFxEffectArchetype const* archetype, const ALERec8& pair,
                                  const char* problem)
    {
        if (!IsFirstReport(archetype, pair.SourceID, pair.TargetID))
            return;
        g_Fdump(FDUMP_ERROR,
                "%s(%d) : *** ERROR: Effect %s pairs node 0x%08lx with node 0x%08lx, %s; the "
                "pair is left out\n",
                __FILE__, __LINE__, archetype->GetName(), pair.SourceID, pair.TargetID, problem);
    }

    static IGenericFx* AsFX(IDAComponent* node)
    {
        return static_cast<IGenericFx*>(node);
    }

    CFXEffectObject::~CFXEffectObject() noexcept(false)
    {
        if (m_Archetype != nullptr)
            m_Archetype->Release();
    }

    IDAComponent* CFXEffectObject::FindInterface(const char* iid)
    {
        if (Iids::EqualNoNullTest(iid, IID_IFxEffect) || Iids::EqualNoNullTest(iid, IID_IDAComponent))
            return this;
        return nullptr;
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
            FdumpAt(FDUMP_WARNING, __FILE__, __LINE__, "Failed to set node transform. Continuing.");
        }
        return GR_OK;
    }

    // Retail: 0x0621f6a0
    Genresult DACOM_API CFXEffectObject::GetTransform(unsigned long slot, Transform** out) const
    {
        if (m_TransformNode != nullptr)
            return m_TransformNode->GetNodeTransform(slot, out);
        if (m_Nodes.empty())
            return GR_GENERIC;
        return m_Nodes[0].Node.Pointer->GetNodeTransform(slot, out);
    }

    // Retail: 0x0621f6d0
    Genresult DACOM_API CFXEffectObject::ComposeTransforms(float dt)
    {
        return WalkNodesAlchemy(&IAlchemy::ComposeNodeTransforms, dt);
    }

    // Retail: 0x0621f730
    Genresult DACOM_API CFXEffectObject::Update(float dt)
    {
        return WalkNodesAlchemy(&IAlchemy::UpdateNodes, dt);
    }

    // Retail: 0x0621f790
    Genresult DACOM_API CFXEffectObject::Draw(ICamera* camera)
    {
        return WalkNodesAlchemy(&IAlchemy::DrawNodes, camera);
    }

    // Retail: 0x0621fa40
    Genresult DACOM_API CFXEffectObject::FindNodeByID(void const* idRaw, void** out)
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
        FXEffectCreateDesc const* extended = static_cast<FXEffectCreateDesc*>(desc);
        IFxEffectArchetype* const initialArchetype = extended->Archetype;
        BindArchetype(initialArchetype);
        return InstantiateNodesFromArchetype(initialArchetype, extended);
    }

    void CFXEffectObject::BindArchetype(IFxEffectArchetype* archetype)
    {
        if (m_Archetype == archetype)
            return;
        if (m_Archetype != nullptr)
            m_Archetype->Release();
        m_Archetype = archetype;
        if (m_Archetype != nullptr)
            m_Archetype->AddRef();
    }

    // Also for nodes that are dead.
    Genresult CFXEffectObject::WalkNodes(Genresult (DACOM_API IGenericFx::*method)(float), float value)
    {
        for (const NodeRecord& record : m_Nodes)
            (record.Node.Pointer->*method)(value);
        return GR_OK;
    }

    template <class T>
    Genresult CFXEffectObject::WalkNodesAlchemy(
        Genresult (DACOM_API IAlchemy::*method)(T, IDAComponent*), T value)
    {
        Genresult result = GR_OK;
        for (long index = 0; index < m_RootNodeCount; ++index)
        {
            IGenericFx* const node = m_Nodes[index].Node.Pointer;
            if ((unsigned char)node->IsNodeDead() != 0)
                continue;
            result = (CFXEffectLibrary::GetBoundAlchemy()->*method)(value, node);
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

    // The transform node does not count.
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

    // With FX_NODE_CLASS_ALL the effect loses its nodes. Otherwise the nodes of the given classes
    // are only marked as dead, so that the others can finish.
    // Retail: 0x0621fba0
    Genresult DACOM_API CFXEffectObject::DestroyNodes(unsigned long nodeClasses)
    {
        if (nodeClasses == FX_NODE_CLASS_ALL)
        {
            for (long index = 0; index < m_RootNodeCount; ++index)
            {
                IGenericFx* const node = m_Nodes[index].Node.Pointer;
                if ((unsigned char)node->IsNodeDead() == 0)
                    CFXEffectLibrary::GetBoundAlchemy()->SubmitNode(node);
            }
            ClearNodes();
            return GR_OK;
        }
        for (const NodeRecord& record : m_Nodes)
        {
            IGenericFx* const node = record.Node.Pointer;
            if ((unsigned char)node->IsNodeDead() == 0 && MatchesNodeClass(node, nodeClasses))
                CFXEffectLibrary::GetBoundAlchemy()->SubmitNode(node);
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
                const float subtreeMax = ComputeMaxSubtreeDuration(child);
                if (subtreeMax >= maxDuration)
                    maxDuration = subtreeMax;
            }

            sibling = fx->GetNextSibling();
        }
        return maxDuration;
    }

    // Helpers local to this file.
    namespace
    {
        // Null, with a log line, when the node cannot be made.
        ComReference<IGenericFx> CreateRecordNode(const ALERec16& rec)
        {
            IDAComponent* created = nullptr;
            ComReference<IGenericFx> node;
            if (rec.Kind == ALE_REC_KIND_PROTOTYPE)
            {
                if (CFXEffectLibrary::GetBoundNodeLibrary()->CreateNodeByHash(rec.NameHash, &created) < 0)
                {
                    FdumpAt(FDUMP_ERROR, __FILE__, __LINE__, "couldn't create instace of node\n");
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
                FdumpAt(FDUMP_ERROR, __FILE__, __LINE__, "couldn't create instace of folder\n");
                return node;
            }
            node.Pointer = AsFX(created);
            return node;
        }
    } // namespace

    // The effect has no transform node when overrideID is NODE_PARENT_ROOT or no node has it.
    void CFXEffectObject::BindTransformNode(IFxEffectArchetype const* initialArchetype, unsigned long overrideID)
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

    // A group lives as long as the longest life below it, and 0 seconds without children.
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

            // Root nodes come before all others, ordered by their sort key.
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

    void CFXEffectObject::AttachAlchemyTree(const FXEffectCreateDesc* desc, IFxEffectArchetype const* archetype)
    {
        m_RootNodeCount = 0;
        for (const NodeRecord& record : m_Nodes)
        {
            IDAComponent* parent = desc->RootParent;
            if (record.Parent != NODE_PARENT_ROOT)
            {
                parent = FindNodeByID(record.Parent);
                // The effect has no node with the parent's ID. The node stays out of the tree.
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
            CFXEffectLibrary::GetBoundAlchemy()->AttachNode(parent, record.Node.Pointer);
        }
    }

    // An emitter gets its appearance, an appearance one of its fields.
    void CFXEffectObject::BindRec8Associates(IFxEffectArchetype* initialArchetype)
    {
        const unsigned long rec8Count = initialArchetype->GetRec8Count();
        for (long index = 0; index < (long)rec8Count; ++index)
        {
            ALERec8 rec8 = {};
            initialArchetype->GetRec8((unsigned long)index, &rec8);
            IGenericFx* const sourceNode = FindNodeByID(rec8.SourceID);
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
                // Two nodes of the same name share their ID, so the wrong one can be found.
                if (targetNode->QueryInterface(IID_IFxAppearance,
                                          reinterpret_cast<void**>(&appearance.Pointer)) < 0)
                {
                    ReportBadNodePair(initialArchetype, rec8,
                                      "but the second node is no appearance; two nodes may share one name");
                    continue;
                }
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
                // Only a field may be stored, because the appearance calls every one of them. Two
                // nodes of the same name share their ID, so the wrong one can be found.
                if (targetNode->QueryInterface(IID_IFxField, reinterpret_cast<void**>(&field.Pointer)) < 0)
                {
                    ReportBadNodePair(initialArchetype, rec8,
                                      "but the second node is no field; two nodes may share one name");
                    continue;
                }
                appearance.Pointer->AssociateField(field.Pointer);
                continue;
            }

            FdumpAt(FDUMP_ERROR, __FILE__, __LINE__, "Unknown associate combination\n");
        }
    }

    void CFXEffectObject::ClearNodes()
    {
        m_TransformNode = nullptr;
        m_RootNodeCount = 0;
        m_Nodes.clear();
    }

} // namespace AlchemyImpl
