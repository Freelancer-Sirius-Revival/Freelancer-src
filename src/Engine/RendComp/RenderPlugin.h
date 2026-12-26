// The base classes of the mesh plugins. CMeshPlugin is for plugins that keep an object for each
// instance.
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

// QueryGeometry answers only this combination of query flags.
constexpr int GEOMETRY_QUERY_FORMAT_MASK = 0xFFF;
constexpr int GEOMETRY_QUERY_COUNT_FORMAT = 3;
constexpr int GEOMETRY_QUERY_COUNT_REQUIRED = 0x4000;

// Draw flags, and the submit flag that they become.
constexpr int DRAW_SKIP_DEPTH_COMPUTATION = 0x4000;
constexpr int MESH_SUBMIT_NO_VERTEX_COPY = 0x80;

// The flags for IMaterial::Submit.
inline unsigned long SubmitFlagsOfDraw(unsigned long drawFlags)
{
    unsigned long submitFlags = 0;
    if ((drawFlags & DRAW_SKIP_DEPTH_COMPUTATION) == 0)
        submitFlags |= MATERIAL_SUBMIT_COMPUTE_DEPTH;
    if ((drawFlags & 0x1000) != 0)
        submitFlags |= 0x2;
    if ((drawFlags & DRAW_NO_VERTEX_COPY) != 0)
        submitFlags |= MESH_SUBMIT_NO_VERTEX_COPY;
    return submitFlags;
}

inline bool QueryGeometryCanWrite(int queryMode, unsigned long flags, const void* out)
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
class CRenderPluginBase : public CCountedComponent<CRenderPluginBase, IRenderComponent>
{
public:
    virtual ~CRenderPluginBase()
    {
    }

    // IRenderComponent only.
    IDAComponent* FindInterface(const char* iid)
    {
        return std::strcmp(iid, IID_IRenderComponent) == 0 ? this : nullptr;
    }

    // Parent and Engine of the descriptor must be set; TriMesh also reads its settings.
    Genresult InitializeFromDescriptor(const RenderPluginDesc* desc)
    {
        return desc->Parent != nullptr && desc->Engine != nullptr ? GR_OK : GR_INVALID_PARMS;
    }

    void* DACOM_API CloneHandle(void* /*handle*/) override
    {
        return nullptr;
    }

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

// The plugin's CreateMeshInstance makes the objects, DestroyMeshInstance deletes them. The
// destructor does not delete those that are left.
template <typename InstanceType>
class CMeshPlugin : public CRenderPluginBase
{
private:
    std::map<InstanceIndex, InstanceType*> m_Instances;
    // The result of the last search.
    InstanceIndex m_LastHitKey;
    InstanceType* m_LastHit;

public:
    CMeshPlugin()
        : m_LastHitKey(INVALID_INSTANCE_INDEX)
        , m_LastHit(nullptr)
    {
    }

    void DACOM_API DestroyMeshInstance(InstanceIndex instID, void* /*handle*/) override
    {
        InstanceType* object = FindInstance(instID);
        if (object == nullptr)
            return;
        delete object;
        if (m_LastHit != nullptr && m_LastHitKey == instID)
        {
            m_LastHit = nullptr;
            m_LastHitKey = INVALID_INSTANCE_INDEX;
        }
        m_Instances.erase(instID);
    }

protected:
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

    // An instance that already has an object keeps it. Returns the object of the instance.
    InstanceType* AddInstance(InstanceIndex instID, InstanceType* object)
    {
        std::pair<typename std::map<InstanceIndex, InstanceType*>::iterator, bool> inserted =
            m_Instances.insert(std::make_pair(instID, object));
        m_LastHitKey = instID;
        m_LastHit = inserted.first->second;
        return m_LastHit;
    }

    template <typename FunctionType>
    void ForEachInstance(FunctionType function)
    {
        for (typename std::map<InstanceIndex, InstanceType*>::iterator walk = m_Instances.begin();
             walk != m_Instances.end(); ++walk)
            function(walk->first, walk->second);
    }
};
