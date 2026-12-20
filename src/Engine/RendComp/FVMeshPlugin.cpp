// The VMesh render plugin: an IRenderComponent that hands a VMesh part out as its LOD handle and
// draws it, and the factory that creates the plugin.
//
// The part archetype is declared in FVMeshPart.h and implemented in FVMeshPart.cpp.
//
// Retail: RendComp.dll, the VMesh render plugin.

#include "FVMeshPart.h"
#include "Decomp/BitCast.h"
#include "RendCompInternal.h"
#include "RenderPlugin.h"
#include "Render/ICamera.h"
#include "Shading/Shading.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>

// The VMesh parts are shared by all their instances, so the plugin keeps no object per instance.
class CFVMeshPlugin : public CRenderPluginBase
{
public:
    CFVMeshPlugin()
        : m_Bound(nullptr)
    {
    }

private:
    CFVMeshPart* m_Bound;          // set by BindMeshInstance
    // The original has a dword here that its allocation zeroes; nothing reads it.

public:

    // Return the new part as the LOD handle. DestroyHandle owns its deletion.
    void* DACOM_API Claim(IFileSystem* file) override
    {
        if (file->OpenNode("VMeshPart") == 0)
            return nullptr;
        CFVMeshPart* part = new CFVMeshPart();
        if (part->Claim(file) < 0)
        {
            delete part;
            part = nullptr;
        }
        file->OpenNode("..");
        return part;
    }

    // The part clone is not implemented: a NOTICE and no handle.
    // Retail: 0x06c2d7e0
    void* DACOM_API CloneHandle(void* /*handle*/) override
    {
        FdumpAt(FDUMP_NOTICE, __FILE__, __LINE__, "VMPartArch clone: not implemented");
        return nullptr;
    }

    // A valid handle is destroyed.
    // Retail: 0x06c2d820
    void DACOM_API DestroyHandle(void* handle) override
    {
        if (IsValidHandle(handle))
            delete static_cast<CFVMeshPart*>(handle);
    }

    // Count this use of the shared part and supply its bounds only for a nonpositive instance radius.
    bool DACOM_API CreateMeshInstance(InstanceIndex instID, void* handle) override
    {
        if (!IsValidHandle(handle))
            return false;
        CFVMeshPart* part = static_cast<CFVMeshPart*>(handle);
        part->IncrementUseCount();
        part->AddRef();
        // The handle argument doubles as the radius out-parameter, so the start value is the
        // handle's bits.
        float radius;
        BitCopy(radius, handle);
        Vector center;
        g_Services.Engine->GetInstanceExtent(instID, INSTANCE_EXTENT_SELF, &radius, &center);
        if (!(radius <= 0.0f))
            return true;

        center = part->GetRef()->Center;
        radius = part->GetRef()->Radius;
        g_Services.Engine->SetInstanceExtent(instID, INSTANCE_EXTENT_SELF, radius, &center);
        return true;
    }

    // The last use of this part releases the group's buffers. Other parts can rebuild them on demand.
    void DACOM_API DestroyMeshInstance(InstanceIndex /*instID*/, void* handle) override
    {
        if (!IsValidHandle(handle))
            return;
        CFVMeshPart* part = static_cast<CFVMeshPart*>(handle);
        part->DecrementUseCount();
        if (part->GetUseCount() <= 0 && part->GetData() != nullptr && part->GetData()->Group != nullptr)
        {
            part->GetData()->Group->DestroyVB();
            part->GetData()->Group->DestroyIB();
        }
        part->Release();
    }

    // Retail: 0x06c2daa0
    Genresult DACOM_API QueryMeshInstance(InstanceIndex /*instID*/, void* handle, const char* iid,
                                          void** out) override
    {
        return QueryHandle(handle, iid, out);
    }

    // Query 3 gives the vertices, queries 0 and 2 the triangles.
    bool DACOM_API QueryGeometry(void* handle, int query, unsigned long flags, int* outCount) override
    {
        if (!IsValidHandle(handle))
            return false;
        CFVMeshPart* part = static_cast<CFVMeshPart*>(handle);
        if (part->GetData() == nullptr)
            return false;
        if (!QueryGeometryCanWrite(query, flags, outCount))
            return false;
        if (query == GEOMETRY_QUERY_VERTICES)
            *outCount = part->GetRef()->VertexCount;
        else
            *outCount = part->TriangleCount();
        return true;
    }

    // Copies VmeshRef::Bounds (6 dwords).
    // Retail: 0x06c2d8f0
    bool DACOM_API GetBounds(void* handle, float* out) override
    {
        if (!IsValidHandle(handle))
            return false;
        std::memcpy(out, static_cast<CFVMeshPart*>(handle)->GetRef()->Bounds, sizeof(VmeshRef::Bounds));
        return true;
    }

    // Retail: 0x06c2da70
    bool DACOM_API GetCentroid(void* handle, Vector* out) override
    {
        if (!IsValidHandle(handle))
            return false;
        *out = static_cast<CFVMeshPart*>(handle)->GetRef()->Center;
        return true;
    }

    // Draw the part bound by BindMeshInstance (the handle argument is not read) with the
    // flag word translated: 0x4000 clear -> MATERIAL_SUBMIT_COMPUTE_DEPTH, 0x1000 -> 2,
    // DRAW_NO_VERTEX_COPY -> 0x80.
    // Retail: 0x06c2da10
    bool DACOM_API RenderInstance(ICamera* camera, InstanceIndex inst, unsigned long flags,
                                  const Transform* xform, IMaterial* override) override
    {
        unsigned long partFlags = 0;
        if ((flags & DRAW_SKIP_DEPTH_COMPUTATION) == 0)
            partFlags = MATERIAL_SUBMIT_COMPUTE_DEPTH;
        if ((flags & 0x1000) != 0)
            partFlags |= 2;
        if ((flags & DRAW_NO_VERTEX_COPY) != 0)
            partFlags |= MESH_SUBMIT_NO_VERTEX_COPY;
        return m_Bound->Draw(camera, inst, partFlags, xform, override);
    }

    // Retail: 0x06c2dac0
    bool DACOM_API BindMeshInstance(InstanceIndex /*inst*/, void* handle) override
    {
        if (!IsValidHandle(handle))
            return false;
        m_Bound = static_cast<CFVMeshPart*>(handle);
        return true;
    }
};

// Only a 0x10 creation descriptor whose name matches the factory's (else *out = 0, -3);
// allocation failure -> *out = 0, -4. The descriptor's Parent and Engine must then be set,
// otherwise the object is freed, *out = 0, -2.
// Retail: 0x06c2db50
Genresult DACOM_API CVMeshPluginFactory::CreateInstance(ComponentDesc* desc, void** out)
{
    if (desc->Size != sizeof(RenderPluginDesc) || std::strcmp(desc->InterfaceName, Name) != 0)
    {
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }
    RenderPluginDesc* extended = static_cast<RenderPluginDesc*>(desc);
    CFVMeshPlugin* plugin = new (std::nothrow) CFVMeshPlugin();
    if (plugin == nullptr)
    {
        *out = nullptr;
        return GR_OUT_OF_MEMORY;
    }
    Genresult result = GR_OK;
    if (extended->Parent == nullptr || extended->Engine == nullptr)
        result = GR_INVALID_PARMS;
    if (result != GR_OK)
    {
        delete plugin;
        *out = nullptr;
        return result;
    }
    *out = plugin;
    return result;
}
