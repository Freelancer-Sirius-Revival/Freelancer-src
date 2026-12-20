// The "default" static ID of Content.dll, a second header included after StaticIDs.h.
//
// One more static id, CreateID("default"), private to the file. Internal linkage, so each
// including source file gets its own copy.
//
// Retail: Content.dll.

#pragma once

#include "Common/FLIDMaker.h"

static unsigned int const ID_DEFAULT = CreateID("default");
