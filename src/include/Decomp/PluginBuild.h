// Decomp-only. The host and plugins that use its C++ headers must agree on the layout of
// standard containers. DecompBuildStamp.h includes this check in both.

#pragma once

#ifdef __cplusplus
#include <vector>

#ifdef _DEBUG
static_assert(_ITERATOR_DEBUG_LEVEL == 2, "The decomp requires _ITERATOR_DEBUG_LEVEL=2 in Debug");
#else
static_assert(_ITERATOR_DEBUG_LEVEL == 1, "The decomp requires _ITERATOR_DEBUG_LEVEL=1 in Release");
#endif
#endif
