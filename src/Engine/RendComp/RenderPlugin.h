// The base classes of the mesh render plugins: CRenderPluginBase holds the IRenderComponent
// plumbing all three plugins share, CMeshPlugin adds the per-instance map with its last-hit cache
// for the plugins that keep an object per instance (TriMesh, SphereMesh).
//
// Retail: RendComp.dll, Src\RendComp\TriMesh\TriMesh.cpp.

#pragma once

#include "RendCompInternal.h"

#include <cstring>
#include <map>
#include <utility>

// Modes 0 and 2 request triangle counts. Mode 3 requests the vertex count.
inline bool QueryGeometryCanWrite(int queryMode, unsigned long flags, void* out)
{
    if (queryMode != 0 && queryMode != 2 && queryMode != 3)
        return false;
    if ((flags & 0xFFF) != 3)
        return false;
    if ((flags & 0x4000) == 0)
        return false;
    if (out == nullptr)
        return false;
    return true;
}

// The reference count, the interface query and the answers every mesh plugin gives alike.
class CRenderPluginBase : public IRenderComponent
{
private:
    unsigned long m_RefCount;

public:
    CRenderPluginBase()
        : m_RefCount(1)
    {
    }

    virtual ~CRenderPluginBase()
    {
    }

    // Only IRenderComponent; a miss -> *out = 0, GR_INTERFACE_UNSUPPORTED.
    Genresult DACOM_API QueryInterface(const char* iid, void** out) override
    {
        if (std::strcmp(iid, IID_IRenderComponent) != 0)
        {
            *out = nullptr;
            return GR_INTERFACE_UNSUPPORTED;
        }
        AddRef();
        *out = static_cast<IRenderComponent*>(this);
        return GR_OK;
    }

    unsigned long DACOM_API AddRef() override
    {
        m_RefCount += 1;
        return m_RefCount;
    }

    // Decrement when above 0; at 0 pin the count at 1 and delete the object.
    unsigned long DACOM_API Release() override
    {
        if (m_RefCount > 0)
            m_RefCount -= 1;
        if (m_RefCount != 0)
            return m_RefCount;
        m_RefCount = 1;
        delete this;
        return 0;
    }

    // The handle is not cloned.
    int DACOM_API CloneHandle(void* /*Handle*/) override
    {
        return (int)HANDLE_FAIL;
    }

    // Invalid handle -> -1, else the handle object's QueryInterface.
    int DACOM_API QueryHandle(void* handle, const char* iid, void** out) override
    {
        if (!IsValidHandle(handle))
            return -1;
        IDAComponent* object = static_cast<IDAComponent*>(handle);
        return object->QueryInterface(iid, out);
    }

    int DACOM_API UpdateMeshInstance(InstanceIndex /*instID*/, void* /*deltaBits*/) override
    {
        return 0;
    }

    int DACOM_API UpdateMeshInstances(void* /*deltaBits*/) override
    {
        return 0;
    }

    // The split is not supported: 0.
    int DACOM_API SplitByPlane(void* /*Handle*/, float* /*Plane*/, void* /*PlaneDBits*/,
                               void** /*OutFront*/, void** /*OutBack*/, void* /*Flags*/,
                               void* /*param7*/) override
    {
        return 0;
    }
};

// A mesh plugin that keeps one InstanceType object per engine instance. The objects are created
// by the plugin's CreateMeshInstance and deleted by DestroyMeshInstance; the map's destructor only
// frees its nodes.
template <typename InstanceType>
class CMeshPlugin : public CRenderPluginBase
{
private:
    std::map<InstanceIndex, InstanceType*> m_Instances;
    // The last instance found, so that the calls of one draw find it without a map search.
    InstanceIndex m_LastHitKey;
    InstanceType* m_LastHit;

public:
    CMeshPlugin()
        : m_LastHitKey(INVALID_INSTANCE_INDEX)
        , m_LastHit(nullptr)
    {
    }

    // Reset and delete the instance's object and drop it from the map. Returns 0.
    int DACOM_API DestroyMeshInstance(InstanceIndex instID, void* /*Handle*/) override
    {
        InstanceType* object = FindInstance(instID);
        if (object == nullptr)
            return 0;
        object->Reset();
        delete object;
        if (m_LastHit != nullptr && m_LastHitKey == instID)
        {
            m_LastHit = nullptr;
            m_LastHitKey = INVALID_INSTANCE_INDEX;
        }
        m_Instances.erase(instID);
        return 0;
    }

protected:
    // The cached instance first, else a map search that caches a hit. A miss keeps the cache.
    InstanceType* FindInstance(InstanceIndex instID)
    {
        if (m_LastHit != nullptr && m_LastHitKey == instID)
            return m_LastHit;
        typename std::map<InstanceIndex, InstanceType*>::iterator found = m_Instances.find(instID);
        if (found == m_Instances.end())
            return nullptr;
        m_LastHitKey = instID;
        m_LastHit = found->second;
        return m_LastHit;
    }

    // Map the object to the instance unless the instance is mapped already. Returns the mapped
    // object, which becomes the cached one.
    InstanceType* AddInstance(InstanceIndex instID, InstanceType* object)
    {
        std::pair<typename std::map<InstanceIndex, InstanceType*>::iterator, bool> inserted =
            m_Instances.insert(std::make_pair(instID, object));
        m_LastHitKey = instID;
        m_LastHit = inserted.first->second;
        return m_LastHit;
    }

    // function(instance, object) for every mapped instance, in instance order.
    template <typename FunctionType>
    void ForEachInstance(FunctionType function)
    {
        for (typename std::map<InstanceIndex, InstanceType*>::iterator walk = m_Instances.begin();
             walk != m_Instances.end(); ++walk)
            function(walk->first, walk->second);
    }
};
