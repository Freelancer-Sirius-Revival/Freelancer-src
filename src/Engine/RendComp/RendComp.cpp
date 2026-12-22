// DllMain, the services record, and small helpers for file system access, matrix math and the pipeline submit that
// the mesh plugins use.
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
            Transform const extraWorld = MultiplyTransforms(*extra, *world);
            modelview = MultiplyTransforms(*cameraView, extraWorld);
        }
        else
        {
            modelview = MultiplyTransforms(*cameraView, *world);
        }
        g_Services.Pipeline->SetModelview(&modelview);
        return;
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

// Retail: 0x06c34080
BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID /*Reserved*/)
{
    if (reason != DLL_PROCESS_ATTACH)
        return TRUE;

    DisableThreadLibraryCalls(module);
    RegisterRenderManager();
    RegisterTriMesh();
    RegisterSphereMesh();
    RegisterVMesh();
    return TRUE;
}
