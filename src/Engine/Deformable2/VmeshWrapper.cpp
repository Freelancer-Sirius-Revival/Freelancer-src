// A rigid mesh as part of a character.
//
// Retail: Deformable2.dll.

#include "Deformable2Internal.h"
#include "DeformMath.h"
#include "Render/Slots.h"
#include "EyeMaterial.h"
#include "Render/ICamera.h"
#include "Decomp/MsvcrtCompat.h"
#include "X86Math/X86Math.h"

#include <cstddef>
#include <cstdarg>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <new>
#include <vector>

// Retail: 0x065fdc60
CVmeshWrapper::~CVmeshWrapper()
{
    if (m_EngineHandle != INVALID_ARCHETYPE_INDEX)
        g_Engine->ReleaseHandle(m_EngineHandle);
    if (m_VMeshPart != nullptr)
    {
        m_VMeshPart->Release();
        m_VMeshPart = nullptr;
    }
}

// Takes over handle.
// Retail: 0x065fdcc0
CVmeshWrapper::CVmeshWrapper(const char* name, ArchetypeIndex handle, IVMeshPart* part)
    : CDeformMesh(name)
    , m_EngineHandle(handle)
    , m_VMeshPart(part)
{
    if (part != nullptr)
        part->AddRef();
}

bool CVmeshWrapper::GetBoundSphere(float* outRadius, Vector* outCenter)
{
    if (m_VMeshPart == nullptr)
        return false;
    const VmeshRef* const ref = m_VMeshPart->GetRef();
    if (ref == nullptr)
        return false;
    *outCenter = ref->Center;
    *outRadius = ref->Radius;
    return true;
}

// Types local to this file.
namespace
{
    // Restores a render state at the end of the scope.
    struct SavedRenderState
    {
        IRenderPipeline* Pipeline;
        D3DRENDERSTATETYPE State;
        int Old;

        SavedRenderState(IRenderPipeline* pipeline, D3DRENDERSTATETYPE state)
            : Pipeline(pipeline)
            , State(state)
            , Old(0)
        {
            Pipeline->GetRenderState(State, &Old);
        }
        ~SavedRenderState()
        {
            Pipeline->SetRenderState(State, Old);
        }
        SavedRenderState(const SavedRenderState&) = delete;
        SavedRenderState& operator=(const SavedRenderState&) = delete;
    };
} // namespace

// Each vertex has up to four bones, whose matrices are the world matrices from number 1 on.
// Retail: 0x065fdd10
bool CVmeshWrapper::Draw(ICamera* camera, DeformPart* part)
{
    FLODHolder* const holder = part->LOD;
    const Transform* const view = camera->GetViewTransform();
    int viewSpaceLights = 1;
    g_Pipeline->GetPipelineState(Render::PIPELINE_STATE_VIEWSPACE_LIGHTS, &viewSpaceLights);
    if (m_VMeshPart == nullptr)
        return true;
    if (holder->GetBindCursor() > 0)
    {
        int worldIndex = 1;
        do
        {
            CBoneRuntime* const bone = &holder->GetBoneSlots()[worldIndex - 1];
            if (viewSpaceLights != 0)
            {
                Transform copy = MultiplyTransforms(*view, bone->WorldMatrix);
                g_Pipeline->SetWorldN(worldIndex, &copy);
            }
            else
                g_Pipeline->SetWorldN(worldIndex, &bone->WorldMatrix);
            worldIndex += 1;
        } while (worldIndex - 1 < holder->GetBindCursor());
    }

    SavedRenderState softwareVertexProcessing(g_Pipeline, D3DRS_SOFTWAREVERTEXPROCESSING);
    g_Pipeline->SetRenderState(D3DRS_SOFTWAREVERTEXPROCESSING, TRUE);
    SavedRenderState indexedVertexBlend(g_Pipeline, D3DRS_INDEXEDVERTEXBLENDENABLE);
    g_Pipeline->SetRenderState(D3DRS_INDEXEDVERTEXBLENDENABLE, TRUE);
    SavedRenderState vertexBlend(g_Pipeline, D3DRS_VERTEXBLEND);
    g_Pipeline->SetRenderState(D3DRS_VERTEXBLEND, D3DVBF_3WEIGHTS);
    m_VMeshPart->Draw(camera, holder->GetBoneSlots()[0].Instance, 0, nullptr, nullptr);
    return true;
}
