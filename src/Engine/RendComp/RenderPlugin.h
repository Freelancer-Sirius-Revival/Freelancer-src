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

enum GeometryQueryMode : int
{
    GEOMETRY_QUERY_TRIANGLES = 0,
    GEOMETRY_QUERY_TRIANGLES_ALT = 2,
    GEOMETRY_QUERY_VERTICES = 3
};

// Only this combination of query flags lets the plugin write a count.
constexpr int GEOMETRY_QUERY_FORMAT_MASK = 0xFFF;
constexpr int GEOMETRY_QUERY_COUNT_FORMAT = 3;
constexpr int GEOMETRY_QUERY_COUNT_REQUIRED = 0x4000;

// VMesh and TriMesh translate renderer flags into material submission flags.
constexpr int DRAW_SKIP_DEPTH_COMPUTATION = 0x4000;
constexpr int MESH_SUBMIT_NO_VERTEX_COPY = 0x80;

inline bool QueryGeometryCanWrite(int queryMode, unsigned long flags, void* out)
{
    if (queryMode != GEOMETRY_QUERY_TRIANGLES && queryMode != GEOMETRY_QUERY_TRIANGLES_ALT &&
        queryMode != GEOMETRY_QUERY_VERTICES)
        return false;
    if ((flags & GEOMETRY_QUERY_FORMAT_MASK) != GEOMETRY_QUERY_COUNT_FORMAT)
        return false;
    if ((flags & GEOMETRY_QUERY_COUNT_REQUIRED) == 0)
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
    void* DACOM_API CloneHandle(void* /*handle*/) override
    {
        return nullptr;
    }

    // Invalid handle -> -1, else the handle object's QueryInterface.
    Genresult DACOM_API QueryHandle(void* handle, const char* iid, void** out) override
    {
        if (!IsValidHandle(handle))
            return GR_GENERIC;
        IDAComponent* object = static_cast<IDAComponent*>(handle);
        return object->QueryInterface(iid, out);
    }

    void DACOM_API UpdateMeshInstance(InstanceIndex /*instID*/, float /*seconds*/) override
    {
    }

    void DACOM_API UpdateMeshInstances(float /*seconds*/) override
    {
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

    // Reset and delete the instance's object and drop it from the map.
    void DACOM_API DestroyMeshInstance(InstanceIndex instID, void* /*handle*/) override
    {
        InstanceType* object = FindInstance(instID);
        if (object == nullptr)
            return;
        object->Reset();
        delete object;
        if (m_LastHit != nullptr && m_LastHitKey == instID)
        {
            m_LastHit = nullptr;
            m_LastHitKey = INVALID_INSTANCE_INDEX;
        }
        m_Instances.erase(instID);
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
