// The node library registry shared by CAlchemy's embedded IFxNodeLibrary and the standalone
// g_FXNodeLibrary component. A map by name hash owns the node prototypes, and a list keeps the
// order in which they were inserted, in which they are enumerated and saved.
//
// Retail: alchemy.dll, Src\Alchemy\FxNodeLibrary.cpp.

#pragma once

#include "AlchemyInternal.h"
#include "Shared.h"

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

        // Null when no prototype has the hash.
        IGenericFx* Find(unsigned long hash) const;
        Genresult FindWithRef(unsigned long hash, IDAComponent** out);
        Genresult Insert(IFxNodeLibrary* library, const char* name, IDAComponent* node,
                         unsigned long* outHash);
        Genresult Remove(unsigned long hash);
        Genresult Enumerate(NodeLibraryEnumCallback callback, void* context);
        Genresult Load(IFxNodeLibrary* library, IFileSystem* filesys);
        // The node library file: version, count and each prototype's properties.
        Genresult Save(IFileSystem* filesys);
        // name, or name with "#N" before its extension, the first that is not in the table
        // (in a static buffer).
        Genresult MakeUniqueName(const char* name, const char** out);
        // CloneNode of the prototype with hash; a miss is GR_ALE_CREATE_FAIL with *out
        // untouched.
        Genresult CreateByHash(unsigned long hash, IDAComponent** out);
        void Clear();

    private:
        std::map<unsigned long, ComReference<IGenericFx>> m_Prototypes;
        std::vector<IGenericFx*> m_InsertionOrder;
    };

    class CFXNodeLibrary final : public IFxNodeLibrary
    {
    public:
        CFXNodeLibrary()
            : m_RefCount(1)
        {
        }
        CFXNodeLibrary(const CFXNodeLibrary&) = delete;
        CFXNodeLibrary& operator=(const CFXNodeLibrary&) = delete;

        Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
        unsigned long DACOM_API AddRef() override { return ++m_RefCount; }
        unsigned long DACOM_API Release() override;

        Genresult DACOM_API LoadNodeLibrary(IFileSystem* filesys) override;
        Genresult DACOM_API SaveNodeLibrary(IFileSystem* filesys) override;
        unsigned long DACOM_API HashNodeName(const char* name) override
        {
            return HashNameCRC(name);
        }
        // Name, prototype, optional output hash.
        Genresult DACOM_API InsertNode(const char* name, IDAComponent* node,
                                       unsigned long* outHash) override;
        Genresult DACOM_API RemoveNodeByHash(unsigned long hash) override;
        // Enumerate this object's own node-lib entries,
        // callback(node, context), stop at first nonzero result.
        Genresult DACOM_API EnumerateNodes(NodeLibraryEnumCallback callback, void* context) override;
        Genresult DACOM_API ClearNodeLibrary() override;
        // "#N" collision-avoidance MakeUniqueName, checked
        // against this object's own table (not CAlchemy's).
        Genresult DACOM_API MakeUniqueName(const char* name, const char** out) override;
        // Find the prototype by hash, then CloneNode(out).
        // Miss = GR_ALE_CREATE_FAIL (-8), output untouched.
        Genresult DACOM_API CreateNodeByHash(unsigned long hash, IDAComponent** out) override;
        // Find CRC in this object's own table, out = stored
        // node, AddRef.
        Genresult DACOM_API FindNodeByHash(unsigned long hash, IDAComponent** out) override;

    private:
        unsigned long m_RefCount;
        NodePrototypeRegistry m_NodeRegistry;
    };

} // namespace AlchemyImpl
