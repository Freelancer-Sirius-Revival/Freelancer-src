// CAlchemy, the Alchemy component (IAlchemy and IFxNodeLibrary): the node library, the node tree
// and the drawing of the effects.
//
// Retail: alchemy.dll, Src\Alchemy\Alchemy.cpp.

#pragma once

#include "AlchemyInternal.h"
#include "DACOM/AggregatedComponent.h"
#include "AlDrawContext.h"
#include "AppearancePool.h"
#include "Shared.h"
#include "FXNodeLibrary.h"

namespace AlchemyImpl
{
    void ApplyParticleDrawRenderState();

    class CAlchemy final : public CAggregatedComponent<CAlchemy, IAlchemy>
    {
    public:
        using UpdateCallbackFn = void(__cdecl*)(unsigned long, void*, unsigned long);
        using FilterCallbackFn = IDAComponent*(__cdecl*)(void*, void*);

        CAlchemy() = default;
        CAlchemy(const CAlchemy&) = delete;
        CAlchemy& operator=(const CAlchemy&) = delete;

        ~CAlchemy();

        IDAComponent* FindInterface(const char* iid);
        Genresult InitializeFromDescriptor(AggregatedComponentDesc* desc) { return Initialize(desc); }

        Genresult DACOM_API LoadNodeLibrary(IFileSystem* filesys) override;
        Genresult DACOM_API SaveNodeLibrary(IFileSystem* filesys) override;
        unsigned long DACOM_API HashNodeName(const char* name) override
        {
            return HashNameCRC(name);
        }
        Genresult DACOM_API InsertNode(const char* name, IDAComponent* node,
                                       unsigned long* outHash) override;
        Genresult DACOM_API RemoveNodeByHash(unsigned long hash) override;
        // Stops at the first result other than 0. The callback must not change the library.
        Genresult DACOM_API EnumerateNodes(NodeLibraryEnumCallback callback, void* context) override;
        Genresult DACOM_API ClearNodeLibrary() override;
        // *out points to a static buffer.
        Genresult DACOM_API MakeUniqueName(const char* name, const char** out) override;
        // Makes a clone of the prototype.
        Genresult DACOM_API CreateNodeByHash(unsigned long hash, IDAComponent** out) override;
        // *out receives a reference to the prototype.
        Genresult DACOM_API FindNodeByHash(unsigned long hash, IDAComponent** out) override;

        Genresult DACOM_API CreateVertexBuffer() override;
        Genresult DACOM_API ReleaseVertexBuffer() override;
        Genresult DACOM_API ComposeNodeTransforms(void* deltaBits,
                                                  IDAComponent* startNode) override;
        Genresult DACOM_API UpdateNodes(void* deltaBits, IDAComponent* startNode) override;
        Genresult DACOM_API DrawNodes(void* cookie, IDAComponent* startNode) override;
        Genresult DACOM_API GetDrawCookie() override
        {
            return (Genresult)reinterpret_cast<unsigned long>(g_DrawCookie);
        }
        Genresult DACOM_API CreateNamedNode(const char* name, void* param2) override;
        Genresult DACOM_API AttachNode(IDAComponent* parentRaw, IDAComponent* childRaw) override;
        Genresult DACOM_API AttachNodeFiltered(void* filterArgument, IDAComponent* child) override;
        Genresult DACOM_API DetachNode(IDAComponent* node) override;
        Genresult DACOM_API SubmitNode(IDAComponent* node) override;
        Genresult DACOM_API SubmitChildNodes(IDAComponent* node) override;
        Genresult DACOM_API GetRootNode(IDAComponent** out) override;
        // *out is written only when a node has the hash searchKey. A null startNode means the root.
        Genresult DACOM_API FindNode(IDAComponent** out, void* searchKey, IDAComponent* startNode) override;
        Genresult DACOM_API SetUpdateCallback(void* fn) override;
        Genresult DACOM_API SetFilterCallback(void* fn) override;

        Genresult DACOM_API BeginDraw() override;
        Genresult DACOM_API EndDraw() override;

        Genresult DACOM_API SetUseMaterialBatcher(bool value) override
        {
            g_Defaults.UseMaterialBatcher = value;
            return GR_OK;
        }
        bool DACOM_API GetUseMaterialBatcher() override
        {
            return g_Defaults.UseMaterialBatcher;
        }
        Genresult DACOM_API EnqueueAppearance(void* listIndexRaw, IDAComponent* appearanceRaw) override;
        void* DACOM_API GetVertexBufferHandle() override
        {
            return g_VBHandle;
        }
        Genresult DACOM_API SetDrawFlags(const AlchemyDrawFlags* flags) override;
        Genresult DACOM_API CopyCounters(unsigned long* out) override;

        Genresult DACOM_API Initialize(ComponentDesc* desc) override;

        bool DACOM_API GetUseDynamicVB() override
        {
            return g_UseDynamicVB != 0;
        }
        bool DACOM_API GetCopyToDynamicVB() override
        {
            return g_CopyToDynamicVB != 0;
        }

    private:
        Genresult AcquirePipelineInterfaces(ComponentDesc* desc);
        void BindInitFXNode();
        void SubmitNodeChain(IDAComponent* node);
        // Updates the descendants of node. deltaBits holds the frame time as the bits of a float.
        void WalkNodeChainFlagDispatch(void* deltaBits, IDAComponent* node);

        NodePrototypeRegistry m_NodeRegistry;
        IDAComponent* m_InitNode = nullptr;
        int m_SavedRsCullMode = 0;
        int m_SavedRsAlphaBlend = 0;
        int m_SavedRsSrcBlend = 0;
        int m_SavedRsDestBlend = 0;
        int m_SavedRsLighting = 0;
        int m_SavedRsZWriteEnable = 0;
    };

} // namespace AlchemyImpl
