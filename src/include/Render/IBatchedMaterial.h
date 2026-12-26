// A material that draws in batches. An override material asks the replaced material for this
// interface and, when it has it, leaves binding and drawing to it.
//
// Retail: flmaterials.dll, IBatchedMaterial.

#pragma once

#include "DACOM/DACOM.h"

struct MaterialSubmitContext;

struct IBatchedMaterial : IDAComponent
{
    virtual Genresult DACOM_API CreateInnerMaterial(const char* name) = 0;
    virtual Genresult DACOM_API SetBatchBin(unsigned long bin) = 0;
    virtual Genresult DACOM_API GetBatchBin(unsigned long* out) = 0;
    virtual Genresult DACOM_API Bind(const MaterialSubmitContext* context) = 0;
    virtual Genresult DACOM_API Teardown(const MaterialSubmitContext* context) = 0;
    virtual Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType,
                                       unsigned long start, unsigned long count,
                                      unsigned long ibStart, unsigned long indexSpan,
                                      unsigned long flags) = 0;
};
