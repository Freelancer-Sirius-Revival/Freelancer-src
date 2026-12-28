// Retail: alchemy.dll, Src\Alchemy\Alchemy.cpp.

#include "Alchemy.h"

#include "Shared.h"
#include "GenericFXObjectBase.h"

#include <algorithm>
#include <cfloat>
#include <cstdio>
#include <cstdlib>
#include <new>

namespace AlchemyImpl
{
    static const char MSG_ACQUIRE_PIPELINE[] = "Alchemy: init: unable to acquire IID_IRenderPipeline";
    static const char MSG_ACQUIRE_TEX_LIB[] =
        "Alchemy: init: unable to acquire IID_ITextureLibrary";
    static const char MSG_ACQUIRE_VB[] = "Alchemy: init: unable to acquire IID_IRPVertexBuffer";
    static const char MSG_ACQUIRE_IB[] = "Alchemy: init: unable to acquire IID_IRPIndexBuffer";
    static const char MSG_ACQUIRE_DRAW[] = "Alchemy: init: unable to acquire IID_IRPDraw";
    static const char MSG_CREATE_VB[] = "Alchemy unable to create Vertex Buffer.  Effects will not work";
    static const char MSG_DRAW_WITHOUT_BEGIN[] =
        "You must call begin_draw method before call any draw method of Alchemy.\n";
    static const char MSG_BEGIN_WITHOUT_END[] =
        "You must call end_draw method before call beging_draw method.\n";
    static const char MSG_END_WITHOUT_BEGIN[] =
        "You must call begin_draw method before call end_draw method.\n";

    // Variables local to this file.
    namespace
    {
        CAlchemy::UpdateCallbackFn s_UpdateCallback = nullptr;
        CAlchemy::FilterCallbackFn s_FilterCallback = nullptr;
        // The first node of the tree. It belongs to the Alchemy component that made it.
        IDAComponent* s_RootNode = nullptr;
    } // namespace

    // Helpers local to this file.
    namespace
    {
        // Calls visit for startNode and its descendants, parents first, until it returns false.
        template <typename VisitFnType>
        void WalkNodePreOrder(IDAComponent* startNode, VisitFnType&& visit)
        {
            IDAComponent* node = startNode;
            while (node != nullptr)
            {
                if (!visit(node))
                    return;
                IDAComponent* next = CallGetFirstChild(node);
                if (next != nullptr)
                {
                    node = next;
                    continue;
                }
                if (node == startNode)
                {
                    node = nullptr;
                    continue;
                }
                next = CallGetNextSibling(node);
                if (next != nullptr)
                {
                    node = next;
                    continue;
                }
                IDAComponent* parent = CallGetAttachParent(node);
                node = nullptr;
                while (parent != nullptr && parent != startNode)
                {
                    IDAComponent* sib = CallGetNextSibling(parent);
                    parent = CallGetAttachParent(parent);
                    if (sib != nullptr)
                    {
                        node = sib;
                        break;
                    }
                }
            }
        }

        // The transform of the parent during a walk over the node tree.
        Transform s_NodeWalkXform = {Matrix(1.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 1.f), {0.f, 0.f, 0.f}};

        // Composes the world transforms of node, its next siblings and everything below them.
        // Retail: 0x06201620
        void PropagateNodeChainTransform(IDAComponent* node, float dt)
        {
            while (node != nullptr)
            {
                IGenericFx* const fx = AsFXNode(node);
                fx->ComposeNodeTransform(dt, &s_NodeWalkXform);
                IDAComponent* const child = fx->GetFirstChild();
                if (child != nullptr)
                {
                    Transform* world = nullptr;
                    fx->GetNodeTransform(FX_TRANSFORM_WORLD, &world);
                    Transform saved = s_NodeWalkXform;
                    s_NodeWalkXform = *world;
                    PropagateNodeChainTransform(child, dt);
                    s_NodeWalkXform = saved;
                }
                node = fx->GetNextSibling();
            }
        }
    } // namespace

    // Updates node, its next siblings and everything below them. A node whose life is over is
    // detached with its children instead.
    // Retail: 0x06201810
    void CAlchemy::WalkNodeChainFlagDispatch(float dt, IDAComponent* node)
    {
        while (node != nullptr)
        {
            IDAComponent* next = CallGetNextSibling(node);
            AsFXNode(node)->UpdateNode(dt);
            unsigned long flag = 0;
            AsFXNode(node)->GetNodeFlags(&flag);
            if ((flag & NODE_FLAG_LIFETIME_OVER) != 0)
            {
                SubmitNode(node);
            }
            else
            {
                IDAComponent* child = CallGetFirstChild(node);
                if (child != nullptr)
                    WalkNodeChainFlagDispatch(dt, child);
            }
            node = next;
        }
    }

    // BeginDraw saves six of these render states and EndDraw restores them. The texture stage
    // states stay as they are set here.
    // Retail: 0x0623f450
    void ApplyParticleDrawRenderState()
    {
        g_DrawState.Pipeline->SetRenderState(D3DRS_LIGHTING, FALSE);
        g_DrawState.Pipeline->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
        g_DrawState.Pipeline->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
        g_DrawState.Pipeline->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);

        g_DrawState.Pipeline->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE);
        g_DrawState.Pipeline->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
        g_DrawState.Pipeline->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
        g_DrawState.Pipeline->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_MODULATE);
        g_DrawState.Pipeline->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
        g_DrawState.Pipeline->SetTextureStageState(0, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE);
        g_DrawState.Pipeline->SetTextureStageState(0, D3DTSS_TEXCOORDINDEX, 0);
        g_DrawState.Pipeline->SetTextureStageState(0, D3DTSS_ADDRESSU, D3DTADDRESS_CLAMP);
        g_DrawState.Pipeline->SetTextureStageState(0, D3DTSS_ADDRESSV, D3DTADDRESS_CLAMP);
        g_DrawState.Pipeline->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
        g_DrawState.Pipeline->SetTextureStageState(1, D3DTSS_ALPHAOP, D3DTOP_DISABLE);

        g_DrawState.Pipeline->SetTextureStageTexture(1, nullptr);
    }

    // Retail: 0x06201190
    CAlchemy::~CAlchemy()
    {
        // Null when the initialization failed.
        if (m_InitNode != nullptr)
            SubmitNodeChain(AsFXNode(m_InitNode)->GetFirstChild());
        ReleaseDescriptorSlot(m_InitNode);
    }

    // Retail: 0x06204260
    IDAComponent* CAlchemy::FindInterface(const char* iid)
    {
        if (Iids::EqualNoNullTest(iid, IID_IAlchemy) || Iids::EqualNoNullTest(iid, IID_IFxNodeLibrary) ||
            Iids::EqualNoNullTest(iid, IID_IDAComponent))
            return this;
        return nullptr;
    }

    // Retail: 0x062023b0
    Genresult DACOM_API CAlchemy::LoadNodeLibrary(IFileSystem* filesys)
    {
        return m_NodeRegistry.Load(this, filesys);
    }

    // Retail: 0x062023c0
    Genresult DACOM_API CAlchemy::SaveNodeLibrary(IFileSystem* filesys)
    {
        return m_NodeRegistry.Save(filesys);
    }

    // Retail: 0x062023d0
    Genresult DACOM_API CAlchemy::InsertNode(const char* name, IDAComponent* node,
                                                       unsigned long* outHash)
    {
        return m_NodeRegistry.Insert(this, name, node, outHash);
    }

    // Retail: 0x062023e0
    Genresult DACOM_API CAlchemy::RemoveNodeByHash(unsigned long hash)
    {
        return m_NodeRegistry.Remove(hash);
    }

    // Retail: 0x062023f0
    Genresult DACOM_API CAlchemy::EnumerateNodes(NodeLibraryEnumCallback callback, void* context)
    {
        return m_NodeRegistry.Enumerate(callback, context);
    }

    // Retail: 0x06202400
    Genresult DACOM_API CAlchemy::ClearNodeLibrary()
    {
        m_NodeRegistry.Clear();
        return GR_OK;
    }

    // Retail: 0x06202410
    Genresult DACOM_API CAlchemy::MakeUniqueName(const char* name, const char** out)
    {
        return m_NodeRegistry.MakeUniqueName(name, out);
    }

    // Retail: 0x06202420
    Genresult DACOM_API CAlchemy::CreateNodeByHash(unsigned long hash, IDAComponent** out)
    {
        return m_NodeRegistry.CreateByHash(hash, out);
    }

    // Retail: 0x06202430
    Genresult DACOM_API CAlchemy::FindNodeByHash(unsigned long hash, IDAComponent** out)
    {
        return m_NodeRegistry.FindWithRef(hash, out);
    }

    // Helpers local to this file.
    namespace
    {
        void DropVertexBuffer()
        {
            if (g_DrawState.VBHandle != nullptr)
                g_DrawState.VertexBuffer->DestroyVB(&g_DrawState.VBHandle);
            g_DrawState.VBHandle = nullptr;
        }

        // Logs a failure.
        bool RecreateVertexBuffer()
        {
            DropVertexBuffer();
            if (g_DrawState.VertexBuffer->CreateVB(ALCHEMY_VB_FVF, g_DrawState.MaxVertices, &g_DrawState.VBHandle,
                                                   RP_BUFFER_DYNAMIC) >= 0)
                return true;
            FdumpAt(FDUMP_ERROR, __FILE__, __LINE__, MSG_CREATE_VB);
            DropVertexBuffer();
            return false;
        }
    } // namespace

    // Returns GR_OK even without a vertex buffer.
    // Retail: 0x06201330
    Genresult DACOM_API CAlchemy::CreateVertexBuffer()
    {
        if (g_DrawState.VertexBuffer != nullptr)
            RecreateVertexBuffer();
        else
            g_DrawState.VBHandle = nullptr;
        return GR_OK;
    }

    Genresult DACOM_API CAlchemy::ReleaseVertexBuffer()
    {
        IRPVertexBuffer* const vertexBuffer = g_DrawState.VertexBuffer;
        if (vertexBuffer != nullptr)
            vertexBuffer->DestroyVB(&g_DrawState.VBHandle);
        g_DrawState.VBHandle = nullptr;
        return GR_OK;
    }

    // Retail: 0x062016c0
    Genresult DACOM_API CAlchemy::ComposeNodeTransforms(float dt, IDAComponent* startNode)
    {
        // s_NodeWalkXform keeps the transform of the start node afterwards.
        IDAComponent* start = startNode;
        if (start == nullptr)
            start = s_RootNode;
        TransformSetIdentity(s_NodeWalkXform);
        IGenericFx* const startFX = AsFXNode(start);
        startFX->ComposeNodeTransform(dt, &s_NodeWalkXform);
        Transform* world = nullptr;
        startFX->GetNodeTransform(FX_TRANSFORM_WORLD, &world);
        s_NodeWalkXform = *world;
        PropagateNodeChainTransform(startFX->GetFirstChild(), dt);
        return GR_OK;
    }

    // Retail: 0x06201870
    Genresult DACOM_API CAlchemy::UpdateNodes(float dt, IDAComponent* startNode)
    {
        IDAComponent* start = startNode;
        if (start == nullptr)
            start = s_RootNode;
        if (start == nullptr)
            return GR_OK;

        AsFXNode(start)->UpdateNode(dt);
        unsigned long flag = 0;
        AsFXNode(start)->GetNodeFlags(&flag);
        if ((flag & NODE_FLAG_LIFETIME_OVER) != 0)
        {
            SubmitNode(start);
            return GR_OK;
        }
        IDAComponent* child = CallGetFirstChild(start);
        if (child != nullptr)
            WalkNodeChainFlagDispatch(dt, child);
        return GR_OK;
    }

    // Retail: 0x06201910
    Genresult DACOM_API CAlchemy::DrawNodes(ICamera* camera, IDAComponent* startNode)
    {
        if (!g_DrawState.InDraw)
        {
            FdumpAt(FDUMP_WARNING, __FILE__, __LINE__, MSG_DRAW_WITHOUT_BEGIN);
            return GR_GENERIC;
        }
        g_DrawState.Camera = camera;
        IDAComponent* start = startNode;
        if (start == nullptr)
            start = s_RootNode;
        WalkNodePreOrder(start, [](IDAComponent* node) {
            AsFXNode(node)->DrawOrEnqueue();
            return true;
        });
        return GR_OK;
    }

    // Retail: 0x06201d60
    Genresult DACOM_API CAlchemy::CreateNamedNode(const char* name, void* /*unused*/)
    {
        // Of no use for the caller: the node is not handed out and is never freed.
        CFXNode* const node = new (std::nothrow) CFXNode();
        node->InitializeFromDescriptor(nullptr);
        node->SetInstanceName(name);
        return GR_OK;
    }

    // Retail: 0x06201e90
    Genresult DACOM_API CAlchemy::AttachNode(IDAComponent* parentRaw, IDAComponent* childRaw)
    {
        // The child must not have a parent. The tree holds a reference to the child, and the child
        // one to its parent.
        IDAComponent* child = childRaw;
        if (AsFXNode(child)->GetAttachParent() != nullptr)
            return GR_GENERIC;
        IDAComponent* parent = parentRaw;
        LinkNodeTree(parent, child);
        AsFXNode(child)->GetAttachParent()->AddRef();
        child->AddRef();
        return GR_OK;
    }

    // Retail: 0x06201ed0
    Genresult DACOM_API CAlchemy::AttachNodeFiltered(void* filterArgument, IDAComponent* child)
    {
        // The filter gives the node that becomes the parent.
        IDAComponent* filterResult = nullptr;
        if (s_FilterCallback != nullptr)
            filterResult = s_FilterCallback(filterArgument, child);
        // A filter without a result attaches nothing.
        if (filterResult == nullptr)
            return GR_GENERIC;
        return AttachNode(filterResult, child);
    }

    Genresult DACOM_API CAlchemy::DetachNode(IDAComponent* node)
    {
        IDAComponent* child = node;
        IDAComponent* originalParent = AsFXNode(child)->GetAttachParent();
        if (originalParent == nullptr)
            return GR_GENERIC;

        if (AsFXNode(child)->GetPrevSibling() != nullptr)
        {
            IDAComponent* prev = AsFXNode(child)->GetPrevSibling();
            IDAComponent* next = AsFXNode(child)->GetNextSibling();
            AsFXNode(prev)->SetNextSibling(next);
        }
        if (AsFXNode(child)->GetNextSibling() != nullptr)
        {
            IDAComponent* next = AsFXNode(child)->GetNextSibling();
            IDAComponent* prev = AsFXNode(child)->GetPrevSibling();
            AsFXNode(next)->SetPrevSibling(prev);
        }
        IDAComponent* parentAgain = AsFXNode(child)->GetAttachParent();
        if (parentAgain != nullptr)
        {
            if (AsFXNode(parentAgain)->GetFirstChild() == child)
                AsFXNode(parentAgain)->SetFirstChild(AsFXNode(child)->GetNextSibling());
        }
        else
            s_RootNode = AsFXNode(child)->GetNextSibling();
        AsFXNode(child)->SetParent(nullptr);
        AsFXNode(child)->SetNextSibling(nullptr);
        AsFXNode(child)->SetPrevSibling(nullptr);

        originalParent->Release();
        child->Release();
        return GR_OK;
    }

    // Retail: 0x06202010
    Genresult DACOM_API CAlchemy::SubmitNode(IDAComponent* node)
    {
        // Children first. The client hears of every node before it is detached.
        IDAComponent* nodePtr = node;
        SubmitChildNodes(nodePtr);
        unsigned long flag = 0;
        AsFXNode(nodePtr)->GetNodeFlags(&flag);
        flag |= NODE_FLAG_DEAD;
        AsFXNode(nodePtr)->SetNodeFlags(flag);
        if (s_UpdateCallback != nullptr)
            s_UpdateCallback(0, nodePtr, 0);
        DetachNode(nodePtr);
        return GR_OK;
    }

    // Retail: 0x062020e0
    Genresult DACOM_API CAlchemy::SubmitChildNodes(IDAComponent* node)
    {
        IDAComponent* nodePtr = node;
        IDAComponent* child = AsFXNode(nodePtr)->GetFirstChild();
        if (child != nullptr)
            SubmitNodeChain(child);
        return GR_OK;
    }

    Genresult DACOM_API CAlchemy::GetRootNode(IDAComponent** out) const
    {
        if (out == nullptr)
            return GR_GENERIC;
        *out = s_RootNode;
        if (s_RootNode == nullptr)
            return GR_OK;
        s_RootNode->AddRef();
        return GR_OK;
    }

    // *out receives no reference.
    // Retail: 0x06202180
    Genresult DACOM_API CAlchemy::FindNode(IDAComponent** out, void const* searchKey, IDAComponent* startNode)
    {
        IDAComponent** outPtr = out;
        IDAComponent* start = startNode;
        if (start == nullptr)
            start = s_RootNode;
        if (start == nullptr)
            return GR_NODE_NOT_FOUND;

        bool found = false;
        WalkNodePreOrder(start, [&](IDAComponent* node) {
            unsigned long key = 0;
            AsFXNode(node)->GetInstanceNameHash(&key);
            if (key == reinterpret_cast<unsigned long>(searchKey))
            {
                if (outPtr != nullptr)
                    *outPtr = node;
                found = true;
                return false;
            }
            return true;
        });
        return found ? GR_OK : GR_NODE_NOT_FOUND;
    }

    // Retail: 0x062024c0
    Genresult DACOM_API CAlchemy::SetUpdateCallback(void* fn)
    {
        s_UpdateCallback = reinterpret_cast<UpdateCallbackFn>(fn);
        return GR_OK;
    }

    // Retail: 0x062024d0
    Genresult DACOM_API CAlchemy::SetFilterCallback(void* fn)
    {
        s_FilterCallback = reinterpret_cast<FilterCallbackFn>(fn);
        return GR_OK;
    }

    // When the vertex buffer cannot be made, the draw pass counts as begun nevertheless.
    Genresult DACOM_API CAlchemy::BeginDraw()
    {
        if (g_DrawState.InDraw)
        {
            FdumpAt(FDUMP_WARNING, __FILE__, __LINE__, MSG_BEGIN_WITHOUT_END);
            return GR_GENERIC;
        }
        g_DrawState.InDraw = true;
        if (g_DrawState.VertexBuffer->SelectVB(g_DrawState.VBHandle) < 0 && !RecreateVertexBuffer())
            return GR_GENERIC;
        if (g_DrawState.UseMaterialBatcher)
            ClearBatchLists();
        g_DrawState.Pipeline->GetRenderState(D3DRS_CULLMODE, &m_SavedRsCullMode);
        g_DrawState.Pipeline->GetRenderState(D3DRS_LIGHTING, &m_SavedRsLighting);
        g_DrawState.Pipeline->GetRenderState(D3DRS_ZWRITEENABLE, &m_SavedRsZWriteEnable);
        g_DrawState.Pipeline->GetRenderState(D3DRS_ALPHABLENDENABLE, &m_SavedRsAlphaBlend);
        g_DrawState.Pipeline->GetRenderState(D3DRS_SRCBLEND, &m_SavedRsSrcBlend);
        g_DrawState.Pipeline->GetRenderState(D3DRS_DESTBLEND, &m_SavedRsDestBlend);
        ApplyParticleDrawRenderState();
        for (unsigned long& counter : g_DrawState.Counters)
            counter = 0;
        return GR_OK;
    }

    Genresult DACOM_API CAlchemy::EndDraw()
    {
        if (!g_DrawState.InDraw)
        {
            FdumpAt(FDUMP_ERROR, __FILE__, __LINE__, MSG_END_WITHOUT_BEGIN);
            return GR_GENERIC;
        }
        const bool useMaterialBatcher = g_DrawState.UseMaterialBatcher;
        g_DrawState.InDraw = false;
        if (useMaterialBatcher)
            FlushAppearanceBatches();
        g_DrawState.Pipeline->SetRenderState(D3DRS_CULLMODE, m_SavedRsCullMode);
        g_DrawState.Pipeline->SetRenderState(D3DRS_LIGHTING, m_SavedRsLighting);
        g_DrawState.Pipeline->SetRenderState(D3DRS_ZWRITEENABLE, m_SavedRsZWriteEnable);
        g_DrawState.Pipeline->SetRenderState(D3DRS_ALPHABLENDENABLE, m_SavedRsAlphaBlend);
        g_DrawState.Pipeline->SetRenderState(D3DRS_SRCBLEND, m_SavedRsSrcBlend);
        g_DrawState.Pipeline->SetRenderState(D3DRS_DESTBLEND, m_SavedRsDestBlend);
        return GR_OK;
    }

    Genresult DACOM_API CAlchemy::EnqueueAppearance(void const* listIndexRaw, IDAComponent* appearanceRaw)
    {
        return EnqueueAppearanceToList((AppearanceBatchList)reinterpret_cast<std::uintptr_t>(listIndexRaw),
                                       appearanceRaw);
    }

    Genresult DACOM_API CAlchemy::SetDrawFlags(const AlchemyDrawFlags* flags)
    {
        m_UseDynamicVB = flags->UseDynamicVB;
        m_CopyToDynamicVB = flags->CopyToDynamicVB;
        return GR_OK;
    }

    Genresult DACOM_API CAlchemy::CopyCounters(unsigned long* out)
    {
        std::copy(g_DrawState.Counters, g_DrawState.Counters + DRAW_COUNTER_COUNT, out);
        return GR_OK;
    }

    Genresult DACOM_API CAlchemy::Initialize(ComponentDesc* desc)
    {
        const Genresult qi = AcquirePipelineInterfaces(desc);
        if (qi != GR_OK)
            return qi;
        BindInitFXNode();
        return GR_OK;
    }

    // The interfaces are borrowed from the outer component.
    Genresult CAlchemy::AcquirePipelineInterfaces(ComponentDesc* desc)
    {
        IDAComponent* const outer = static_cast<AggregatedComponentDesc*>(desc)->Outer;
        Genresult result = outer->QueryInterface(
            IID_IRenderPipeline8B, reinterpret_cast<void**>(&g_DrawState.Pipeline));
        if (result < 0)
        {
            FdumpAt(FDUMP_ERROR, __FILE__, __LINE__, MSG_ACQUIRE_PIPELINE);
            return GR_GENERIC;
        }
        g_DrawState.Pipeline->Release();

        result = outer->QueryInterface(
            IID_ITextureLibraryA, reinterpret_cast<void**>(&g_DrawState.TextureLibrary));
        if (result < 0)
        {
            FdumpAt(FDUMP_ERROR, __FILE__, __LINE__, MSG_ACQUIRE_TEX_LIB);
            return GR_GENERIC;
        }
        g_DrawState.TextureLibrary->Release();

        result = outer->QueryInterface(
            IID_IRPVertexBuffer, reinterpret_cast<void**>(&g_DrawState.VertexBuffer));
        if (result < 0)
        {
            FdumpAt(FDUMP_ERROR, __FILE__, __LINE__, MSG_ACQUIRE_VB);
            return GR_GENERIC;
        }
        g_DrawState.VertexBuffer->Release();

        result = outer->QueryInterface(
            IID_IRPIndexBuffer, reinterpret_cast<void**>(&g_DrawState.IndexBuffer));
        if (result < 0)
        {
            FdumpAt(FDUMP_ERROR, __FILE__, __LINE__, MSG_ACQUIRE_IB);
            return GR_GENERIC;
        }
        g_DrawState.IndexBuffer->Release();

        result = outer->QueryInterface(
            IID_IRPDraw, reinterpret_cast<void**>(&g_DrawState.Draw));
        if (result < 0)
        {
            FdumpAt(FDUMP_ERROR, __FILE__, __LINE__, MSG_ACQUIRE_DRAW);
            return GR_GENERIC;
        }
        g_DrawState.Draw->Release();
        return GR_OK;
    }

    void CAlchemy::BindInitFXNode()
    {
        if (m_InitNode != nullptr)
        {
            m_InitNode->Release();
            m_InitNode = nullptr;
        }
        ComponentDesc desc;
        desc.Size = sizeof(desc);
        desc.InterfaceName = FX_NODE_FACTORY;
        DACOM_Acquire()->CreateInstance(&desc, reinterpret_cast<void**>(&m_InitNode));
        AsFXNode(m_InitNode)->SetNodeDuration(FLT_MAX);
        if (s_RootNode == nullptr)
        {
            s_RootNode = m_InitNode;
            AsFXNode(m_InitNode)->SetParent(nullptr);
            AsFXNode(m_InitNode)->SetPrevSibling(nullptr);
            AsFXNode(m_InitNode)->SetNextSibling(nullptr);
            return;
        }
        // Added at the end, not ordered by sort key as LinkNodeTree does, and without references.
        AsFXNode(m_InitNode)->SetParent(s_RootNode);
        if (AsFXNode(s_RootNode)->GetFirstChild() == nullptr)
        {
            AsFXNode(s_RootNode)->SetFirstChild(m_InitNode);
            return;
        }
        IDAComponent* last = AsFXNode(s_RootNode)->GetFirstChild();
        while (AsFXNode(last)->GetNextSibling() != nullptr)
        {
            last = AsFXNode(last)->GetNextSibling();
        }
        AsFXNode(last)->SetNextSibling(m_InitNode);
        AsFXNode(m_InitNode)->SetPrevSibling(last);
        AsFXNode(m_InitNode)->SetNextSibling(nullptr);
    }

    // Retail: 0x06202070
    void CAlchemy::SubmitNodeChain(IDAComponent* node)
    {
        // Detaches the children before their parent. The next sibling is read first, because
        // detaching a node clears its links.
        while (node != nullptr)
        {
            IDAComponent* next = CallGetNextSibling(node);
            IDAComponent* child = CallGetFirstChild(node);
            if (child != nullptr)
                SubmitNodeChain(child);
            unsigned long flag = 0;
            AsFXNode(node)->GetNodeFlags(&flag);
            flag |= NODE_FLAG_DEAD;
            AsFXNode(node)->SetNodeFlags(flag);
            if (s_UpdateCallback != nullptr)
                s_UpdateCallback(0, node, 0);
            DetachNode(node);
            node = next;
        }
    }

} // namespace AlchemyImpl
