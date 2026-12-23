// Functions that call the render pipeline with the caller's types, and a saved render state.
//
// Retail: rp8.dll.

#pragma once

#include "DACOM/DACOM.h"
#include "Render/IRenderPipeline.h"

static const int RENDERER_GET_EXTENTS = 4;

static const int BATCHED_SLOT7 = 7;
static const int BATCHED_SLOT8 = 8;

inline Genresult PipelineQueryDeviceAbility(IRenderPipeline* pipeline, unsigned long index,
                                            unsigned long* out)
{
    return pipeline->QueryDeviceAbility((unsigned int)index, out);
}

inline Genresult PipelineSetModelview(IRenderPipeline* pipeline, const Transform* modelview)
{
    return pipeline->SetModelview(modelview);
}

inline Genresult PipelineDrawPrimitiveVB(IRenderPipeline* pipeline, unsigned long prim, void* vb,
                                          unsigned long startVertex, unsigned long count)
{
    return pipeline->DrawPrimitiveVB(prim, vb, (unsigned int)startVertex,
                                     (unsigned int)count, nullptr);
}

inline Genresult PipelineSetPerspective(IRenderPipeline* pipeline, float fovDeg, float aspect,
                                         float nearPlane, float farPlane)
{
    return pipeline->SetPerspective(fovDeg, aspect, nearPlane, farPlane);
}

inline Genresult PipelineSetRenderState(IRenderPipeline* pipeline, D3DRENDERSTATETYPE state,
                                         unsigned long value)
{
    return pipeline->SetRenderState(state, (int)value);
}

inline Genresult PipelineGetRenderState(IRenderPipeline* pipeline, D3DRENDERSTATETYPE state,
                                         unsigned long* out)
{
    int value = 0;
    const Genresult result = pipeline->GetRenderState(state, &value);
    *out = (unsigned long)value;
    return result;
}

// Restores a render state at the end of the scope. Saved states are restored in reverse order.
class SavedRenderState
{
public:
    SavedRenderState(IRenderPipeline* pipeline, D3DRENDERSTATETYPE state)
        : m_Pipeline(pipeline), m_State(state)
    {
        m_Pipeline->GetRenderState(m_State, &m_Value);
    }
    // Also sets the state to value.
    SavedRenderState(IRenderPipeline* pipeline, D3DRENDERSTATETYPE state, int value)
        : SavedRenderState(pipeline, state)
    {
        m_Pipeline->SetRenderState(m_State, value);
    }
    ~SavedRenderState()
    {
        m_Pipeline->SetRenderState(m_State, m_Value);
    }
    SavedRenderState(const SavedRenderState&) = delete;
    SavedRenderState& operator=(const SavedRenderState&) = delete;

private:
    IRenderPipeline* m_Pipeline;
    D3DRENDERSTATETYPE m_State;
    int m_Value = 0;
};

inline Genresult PipelineSetTextureStageState(IRenderPipeline* pipeline, unsigned long stage,
                                               unsigned long type, unsigned long value)
{
    return pipeline->SetTextureStageState((int)stage, (int)type,
                                         (int)value);
}

inline Genresult PipelineGetTextureStageState(IRenderPipeline* pipeline, unsigned long stage,
                                               unsigned long type, unsigned long* out)
{
    int value = 0;
    const Genresult result =
        pipeline->GetTextureStageState((int)stage, (int)type, &value);
    *out = (unsigned long)value;
    return result;
}

inline Genresult PipelineSetTextureStageTexture(IRenderPipeline* pipeline, unsigned long stage,
                                                 RpTextureHandle* handle)
{
    return pipeline->SetTextureStageTexture((int)stage, handle);
}

inline Genresult PipelineSetTextureStageTransform(IRenderPipeline* pipeline, unsigned long stage,
                                                   const float* matrix16)
{
    return pipeline->SetTextureStageTransform((int)stage, matrix16);
}

inline Genresult PipelineVerifyState(IRenderPipeline* pipeline)
{
    return pipeline->VerifyState();
}

// A table is a list of state and value; the state 0 ends it.
inline void PipelineApplyRsTable(IRenderPipeline* pipeline, const unsigned long* table)
{
    unsigned long state = table[0];
    const unsigned long* cursor = table;
    while (state != 0)
    {
        PipelineSetRenderState(pipeline, (D3DRENDERSTATETYPE)state, cursor[1]);
        state = cursor[2];
        cursor += 2;
    }
}

inline void PipelineApplyTssTable(IRenderPipeline* pipeline, unsigned long stage,
                                  const unsigned long* table)
{
    unsigned long type = table[0];
    const unsigned long* cursor = table;
    while (type != 0)
    {
        PipelineSetTextureStageState(pipeline, stage, type, cursor[1]);
        type = cursor[2];
        cursor += 2;
    }
}
