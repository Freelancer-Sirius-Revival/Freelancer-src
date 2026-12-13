// Definitions of the two shared text scratch buffers and their capacity. See TextScratch.h.
//
// Retail: freelancer.exe.

#include "TextScratch.h"

wchar_t g_NNTextScratchA[NN_TEXT_SCRATCH_CAPACITY];
wchar_t g_NNTextScratchB[NN_TEXT_SCRATCH_CAPACITY];
int g_NNTextScratchCapacity = NN_TEXT_SCRATCH_CAPACITY;
