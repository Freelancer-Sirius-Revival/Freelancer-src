// The node library: prototypes of the effect nodes by the hash of their name. CAlchemy has one, and
// the FxNodeLibrary component is another.
//
// Retail: alchemy.dll, Src\Alchemy\FxNodeLibrary.cpp.

#pragma once

#include "AlchemyInternal.h"
#include "Shared.h"
#include "DACOM/CountedComponent.h"

#include <map>
#include <vector>

namespace AlchemyImpl
{
    using ::IFxNodeLibrary;

    class NodePrototypeRegistry
    {
    public:
        NodePrototypeRegistry() = default;
        NodePrototypeRegistry(const NodePrototypeRegistry&) = delete;
        NodePrototypeRegistry& operator=(const NodePrototypeRegistry&) = delete;

        IGenericFx* Find(unsigned long hash) const;
        Genresult FindWithRef(unsigned long hash, IDAComponent** out);
        Genresult Insert(IFxNodeLibrary* library, const char* name, IDAComponent* node,
                         unsigned long* outHash);
        Genresult Remove(unsigned long hash);
        Genresult Enumerate(NodeLibraryEnumCallback callback, void* context);
        Genresult Load(IFxNodeLibrary* library, IFileSystem* filesys);
        Genresult Save(IFileSystem* filesys);
        // The first of name and name with "#N" before its extension that no prototype has. *out
        // points to a static buffer.
        Genresult MakeUniqueName(const char* name, const char** out);
        // Makes a clone of the prototype. Without one, GR_ALE_CREATE_FAIL, and *out stays as it is.
        Genresult CreateByHash(unsigned long hash, IDAComponent** out);
        void Clear();

    private:
        std::map<unsigned long, ComReference<IGenericFx>> m_Prototypes;
        std::vector<IGenericFx*> m_InsertionOrder;
    };

    class CFXNodeLibrary final : public CCountedComponent<CFXNodeLibrary, IFxNodeLibrary>
    {
    public:
        CFXNodeLibrary()
        {
        }
        CFXNodeLibrary(const CFXNodeLibrary&) = delete;
        CFXNodeLibrary& operator=(const CFXNodeLibrary&) = delete;

        IDAComponent* FindInterface(const char* iid);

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
        Genresult DACOM_API CreateNodeByHash(unsigned long hash, IDAComponent** out) override;
        // *out receives a reference to the prototype.
        Genresult DACOM_API FindNodeByHash(unsigned long hash, IDAComponent** out) override;

    private:
        NodePrototypeRegistry m_NodeRegistry;
    };

} // namespace AlchemyImpl
