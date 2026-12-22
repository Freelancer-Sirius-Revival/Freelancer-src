// The VMesh plugin. Its handle is a CFVMeshPart.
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

// All instances share the part, so the plugin has no object for each instance.
class CFVMeshPlugin : public CRenderPluginBase
{
public:
    CFVMeshPlugin()
        : m_Bound(nullptr)
    {
    }

private:
    CFVMeshPart* m_Bound;          // the part to draw

public:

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

    // Not implemented; returns null.
    // Retail: 0x06c2d7e0
    void* DACOM_API CloneHandle(void* /*handle*/) override
    {
        FdumpAt(FDUMP_NOTICE, __FILE__, __LINE__, "VMPartArch clone: not implemented");
        return nullptr;
    }

    // Retail: 0x06c2d820
    void DACOM_API DestroyHandle(void* handle) override
    {
        if (IsValidHandle(handle))
            delete static_cast<CFVMeshPart*>(handle);
    }

    // The part gives its extent to an instance that has none.
    bool DACOM_API CreateMeshInstance(InstanceIndex instID, void* handle) override
    {
        if (!IsValidHandle(handle))
            return false;
        CFVMeshPart* part = static_cast<CFVMeshPart*>(handle);
        part->IncrementUseCount();
        part->AddRef();
        // The start value is used when the engine does not know the instance.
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

    // Without instances the buffers of the whole group are released. The other parts create them
    // again when they are drawn.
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

    // Draws the part of the last BindMeshInstance.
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

// Retail: 0x06c2dae0
void RegisterVMesh()
{
    RegisterComponentFactory<CComponentFactoryOf<CFVMeshPlugin, IRenderComponent, RenderPluginDesc>>(
        NAME_VMESH, DACOM_REGISTER_PRIORITY_HIGHER);
    RegisterVMeshLibrary();
    RegisterVMeshWire();
}
