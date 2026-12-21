// CVmeshWrapper, which lets a VMesh part serve as a deformable mesh.
//
// Retail: Deformable2.dll.

#include "Deformable2Internal.h"
#include "DeformMath.h"
#include "Render/Slots.h"
#include "EyeMaterial.h"
#include "Render/ICamera.h"
#include "Decomp/MsvcrtCompat.h"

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

// Take ownership of the engine handle and retain a separate reference to the VMesh part.
// Retail: 0x065fdcc0
CVmeshWrapper::CVmeshWrapper(const char* name, ArchetypeIndex handle, IVMeshPart* part)
    : CDeformMesh(name)
    , m_EngineHandle(handle)
    , m_VMeshPart(part)
{
    if (part != nullptr)
        part->AddRef();
}

// Copy the VMesh part's local bounding sphere when its reference record exists.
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
    // Saves one render state on construction and puts it back on destruction: CVmeshWrapper::Draw
    // keeps three of them and restores them in reverse order on return.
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

// Load the bone palette from world slot one, using view space when lighting requires it, and
// draw the VMesh with software indexed vertex blending of three weights.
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
                Transform composed;
                AcquireMathEngine()->MulTransform(composed,
                                                  *view,
                                                  bone->WorldMatrix);
                Transform copy = composed;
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
