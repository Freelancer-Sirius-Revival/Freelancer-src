// The base class of the TriMesh and SphereMesh render plugins: the IRenderComponent plumbing, the
// instance map with its last-hit cache and the tick helpers.
//
// Methods that touch CTriMeshAnim are defined in TriMesh.cpp; CSphereMeshPlugin
// derives from this class too.
//
// Retail: RendComp.dll, Src\RendComp\TriMesh\TriMesh.cpp.

#pragma once

#include "RendCompInternal.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <map>

static int IrcHandleOk(void* handle)
{
    if (handle == nullptr || handle == (void*)HANDLE_FAIL)
        return 0;
    return 1;
}

// Modes 0 and 2 request triangle counts. Mode 3 requests the vertex count.
static int QueryGeometryCanWrite(int queryMode, unsigned long flags, void* out)
{
    if (queryMode != 0 && queryMode != 2 && queryMode != 3)
        return 0;
    if ((flags & 0xFFF) != 3)
        return 0;
    if ((flags & 0x4000) == 0)
        return 0;
    if (out == nullptr)
        return 0;
    return 1;
}

class CTriMeshAnim;

class CRenderPlugin : public IRenderComponent
{
private:
    unsigned long m_RefCount;

protected:
    std::map<long, CTriMeshAnim*> m_InstanceMap;   // retail: std::map<long,...>, signed keys
    void* m_LastHitKey;
    CTriMeshAnim* m_LastHitAnim;
    unsigned char m_LastHit;
    unsigned long m_LookupCount;
    unsigned long m_HitCount;

public:
    CRenderPlugin()
        : m_RefCount(1)
        , m_LastHitKey(nullptr)
        , m_LastHitAnim(nullptr)
        , m_LastHit(0)
        , m_LookupCount(0)
        , m_HitCount(0)
    {
    }

    virtual ~CRenderPlugin();

    CTriMeshAnim* FindInstance(void* instID);
    void ClearLastHit(void* instID);
    void DropInstance(void* instID);
    void TickInstance(void* instID, void* deltaBits);
    void TickAllInstances(void* deltaBits);
    void DestroyInstanceMap();

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override
    {
        if (std::strcmp(iid, IID_IRenderComponent) != 0)
        {
            *out = nullptr;
            return GR_INTERFACE_UNSUPPORTED;
        }
        IRenderComponent* interfaceObject = static_cast<IRenderComponent*>(this);
        interfaceObject->AddRef();
        *out = interfaceObject;
        return GR_OK;
    }

    unsigned long DACOM_API AddRef() override
    {
        m_RefCount += 1;
        return m_RefCount;
    }

    unsigned long DACOM_API Release() override
    {
        if (m_RefCount != 0)
            m_RefCount -= 1;
        const unsigned long count = m_RefCount;
        if (count == 0)
        {
            delete this;
            return 0;
        }
        return count;
    }

    int DACOM_API CloneHandle(void* /*Handle*/) override
    {
        return (int)HANDLE_FAIL;
    }

    int DACOM_API QueryHandle(void* handle, const char* iid, void** out) override
    {
        if (handle == nullptr || handle == (void*)HANDLE_FAIL)
            return -1;
        IDAComponent* object = static_cast<IDAComponent*>(handle);
        return object->QueryInterface(iid, out);
    }

    int DACOM_API CreateMeshInstance(InstanceIndex /*instID*/, void* handle) override
    {
        if (handle == nullptr || handle == (void*)HANDLE_FAIL)
            return 0;
        return 1;
    }

    int DACOM_API DestroyMeshInstance(InstanceIndex instID, void* /*Handle*/) override
    {
        DropInstance((void*)instID);
        return 0;
    }

    int DACOM_API UpdateMeshInstance(InstanceIndex /*instID*/, void* /*deltaBits*/) override
    {
        return 0;
    }

    // Defined in TriMesh.cpp, after CTriMeshAnim.
    int DACOM_API QueryMeshInstance(InstanceIndex instID, void* /*Handle*/, const char* iid, void** out) override;

    int DACOM_API UpdateMeshInstances(void* /*deltaBits*/) override
    {
        return 0;
    }

    // The base implementation checks the request only. Each mesh plugin supplies its own counts.
    int DACOM_API QueryGeometry(void* handle, int /*Lod*/, void* queryMode, void* flags,
                                void* /*param5*/, int* out, void* /*param7*/) override
    {
        if (IrcHandleOk(handle) == 0)
            return 0;
        const int mode = (int)((intptr_t)queryMode);
        const unsigned long flagBits = (unsigned long)((uintptr_t)flags);
        if (QueryGeometryCanWrite(mode, flagBits, out) == 0)
            return 0;
        return 1;
    }

    int DACOM_API GetBounds(void* handle, float /*Lod*/, float* /*Out*/) override
    {
        if (handle == nullptr || handle == (void*)HANDLE_FAIL)
            return 0;
        return 1;
    }

    int DACOM_API GetCentroid(void* handle, float /*Lod*/, void* /*Out*/) override
    {
        if (handle == nullptr || handle == (void*)HANDLE_FAIL)
            return 0;
        return 1;
    }

    // As in SphereMesh, whose split always fails: 0 either way.
    int DACOM_API SplitByPlane(void* handle, float* /*Plane*/, void* /*PlaneDBits*/,
                               void** /*OutFront*/, void** /*OutBack*/, void* /*Flags*/,
                               void* /*param7*/) override
    {
        if (IrcHandleOk(handle) == 0)
            return 0;
        return 0;
    }

    // SphereMesh overrides it. Defined in TriMesh.cpp, after CTriMeshAnim.
    int DACOM_API BindMeshInstance(InstanceIndex instID, void* handle) override;
};
