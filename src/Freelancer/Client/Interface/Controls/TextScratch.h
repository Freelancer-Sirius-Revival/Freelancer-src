// Shared buffers for texts. The next text overwrites them, so copy the text before the function
// returns.
//
// Retail: freelancer.exe.

#pragma once

int const NN_TEXT_SCRATCH_CAPACITY = 0x1000;
extern wchar_t g_NNTextScratchA[NN_TEXT_SCRATCH_CAPACITY];
extern wchar_t g_NNTextScratchB[NN_TEXT_SCRATCH_CAPACITY];
extern int g_NNTextScratchCapacity;
