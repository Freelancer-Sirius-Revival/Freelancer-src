// IBatchedMaterial ("1.11_IBatchedMaterial"): the batched face a material can be asked for.
//
// FLMaterials queries MaterialSubmitContext::ReplacedMaterial for this interface. On success
// the replacement delegates binding, drawing and teardown to the batched material.
//
// Retail: flmaterials.dll, IBatchedMaterial.

#pragma once

#include "DACOM/DACOM.h"

struct MaterialSubmitContext;

struct IBatchedMaterial : IDAComponent
{
    // Creates the wrapped inner IMaterial.
    virtual Genresult DACOM_API CreateInnerMaterial(char const* name) = 0;
    virtual Genresult DACOM_API SetBatchBin(unsigned long bin) = 0;
    virtual Genresult DACOM_API GetBatchBin(unsigned long* out) = 0;
    virtual Genresult DACOM_API Bind(MaterialSubmitContext* context) = 0;
    virtual Genresult DACOM_API Teardown(MaterialSubmitContext* context) = 0;
    virtual Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType,
                                       unsigned long start, unsigned long count,
                                      unsigned long ibStart, unsigned long indexSpan,
                                      unsigned long flags) = 0;
};
