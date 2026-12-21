// DllMain and the registration of the renderer module's six component factories, the factory
// slots they share, the services record and the math engine, and small helpers for file system access, matrix math
// and the pipeline submit that the mesh plugins use.
//
// Retail: RendComp.dll.

#include "RendCompInternal.h"
#include "ReadFile/ReadFile.h"
#include "Shading/Shading.h"
#include "X86Math/X86Math.h"
#include "Render/ICamera.h"

#include <cstdio>
#include <cstring>
#include <new>

#pragma comment(lib, "dacom.lib")

RendCompServices g_Services = {};

// State local to this file.
namespace
{
    CI3DMathEngine* s_Math = nullptr;
} // namespace

CI3DMathEngine* RendCompMath()
{
    return MathEngineCached(s_Math);
}

void ReleaseIf(IDAComponent* object)
{
    if (object != nullptr)
        object->Release();
}

// Return the original view and world pointers for material submission. The extra transform
// only affects the combined modelview sent with view-space lighting.
void PipelineApplySubmit(ICamera* camera, InstanceIndex inst, const void* extraXform,
                         const Transform** outCameraView, const Transform** outWorld)
{
    const Transform* cameraView = (camera->GetViewTransform());
    const Transform* world =
        static_cast<const Transform*>(g_Services.Engine->GetInstanceTransform(inst));
    *outCameraView = cameraView;
    *outWorld = world;
    int state = 1;
    g_Services.Pipeline->GetPipelineState(Render::PIPELINE_STATE_VIEWSPACE_LIGHTS, &state);

    const Transform* extra = static_cast<const Transform*>(extraXform);
    if (state != 0)
    {
        Transform modelview;
        if (extra != nullptr)
        {
            Transform extraWorld;
            RendCompMath()->MulTransform(extraWorld, *extra, *world);
            RendCompMath()->MulTransform(modelview, *cameraView, extraWorld);
        }
        else
        {
            RendCompMath()->MulTransform(modelview, *cameraView, *world);
        }
        g_Services.Pipeline->SetModelview(&modelview);
        return;
    }

    if (extra != nullptr)
    {
        Transform unused;
        RendCompMath()->MulTransform(unused, *extra, *world);
    }
    g_Services.Pipeline->SetWorld(world);
}

// Retail: 0x06c33090
void VectorNegate3(const Vector* src, Vector* dest)
{
    dest->x = -src->x;
    dest->y = -src->y;
    dest->z = -src->z;
}

// Retail: 0x06c330b0
Matrix* TransposeXform3X3(const Transform* src, Matrix* dest)
{
    dest->e[0][0] = src->rotation.e[0][0];
    dest->e[0][1] = src->rotation.e[1][0];
    dest->e[0][2] = src->rotation.e[2][0];
    dest->e[1][0] = src->rotation.e[0][1];
    dest->e[1][1] = src->rotation.e[1][1];
    dest->e[1][2] = src->rotation.e[2][1];
    dest->e[2][0] = src->rotation.e[0][2];
    dest->e[2][1] = src->rotation.e[1][2];
    dest->e[2][2] = src->rotation.e[2][2];
    return dest;
}

// TransposeTransform through the module's math engine into a local. No fallback.
// Retail: 0x06c33100
Vector* TransformPoint3(Vector* dest, const Transform* xform, const Vector* point)
{
    Vector local;
    RendCompMath()->TransposeTransform(local, xform->rotation, *point);
    *dest = local;
    return dest;
}

// Helpers local to this file.
namespace
{
    template <typename FactoryType>
    // Assume DACOM is available and release the factory immediately after registration.
    void RegisterFactoryUnchecked(const char* name, const char* iid)
    {
        FactoryType* factory = new (std::nothrow) FactoryType(name != nullptr ? name : iid);
        if (factory == nullptr)
            return;
        ICOManager* manager = DACOM_Acquire();
        manager->RegisterComponent(factory, name,
                                   DACOM_REGISTER_PRIORITY_HIGHER);
        factory->Release();
    }

    template <typename FactoryType>
    // Leave the factory reference with the caller even when DACOM is unavailable.
    FactoryType* RegisterFactoryChecked(const char* name, const char* iid)
    {
        FactoryType* factory = new FactoryType(name != nullptr ? name : iid);
        ICOManager* manager = DACOM_Acquire();
        if (manager != nullptr)
            manager->RegisterComponent(factory, name,
                                       DACOM_REGISTER_PRIORITY_HIGHER);
        return factory;
    }

    // Retail: 0x06c2ecf0
    void RegisterVMeshLibrary()
    {
        RegisterFactoryUnchecked<CVMeshLibraryFactory>(NAME_VMESH_LIBRARY, IID_IVMeshLibrary);
    }

    // Retail: 0x06c2f490
    void RegisterVMeshWire()
    {
        RegisterFactoryUnchecked<CVMeshWireFactory>(NAME_VMESH_WIRE, nullptr);
    }

    // Retail: 0x06c21a90
    void RegisterTriMesh()
    {
        CTriMeshFactory* factory =
            RegisterFactoryChecked<CTriMeshFactory>(NAME_TRI_MESH, IID_IRenderComponent);
        factory->Release();
    }

    // Retail: 0x06c2a000
    void RegisterSphereMesh()
    {
        CSphereMeshFactory* factory =
            RegisterFactoryChecked<CSphereMeshFactory>(NAME_SPHERE_MESH, IID_IRenderComponent);
        factory->Release();
    }

    // Registers VMesh, then VMeshLibrary and VMeshWire, and only then releases
    // its own factory.
    // Retail: 0x06c2dae0
    void RegisterVMesh()
    {
        CVMeshPluginFactory* factory =
            RegisterFactoryChecked<CVMeshPluginFactory>(NAME_VMESH, IID_IRenderComponent);
        RegisterVMeshLibrary();
        RegisterVMeshWire();
        factory->Release();
    }
} // namespace

// Retail: 0x06c34080
BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID /*Reserved*/)
{
    if (reason != DLL_PROCESS_ATTACH)
        return TRUE;

    DisableThreadLibraryCalls(module);
    RegisterFactoryUnchecked<CRenderManagerFactory>(NAME_RENDER_MANAGER, IID_IRenderer2);
    RegisterTriMesh();
    RegisterSphereMesh();
    RegisterVMesh();
    return TRUE;
}
