// Declarations of the entry points of movie.dll's own statically linked C runtime that the rest
// of the module calls: operator new and delete.
//
// Retail: movie.dll, the statically linked C runtime.

#pragma once

// movie.dll operator new: null on failure, does not throw.
void* __cdecl MovieOperatorNew(unsigned int size);

// movie.dll operator delete: forwards to the runtime's free.
void __cdecl MovieOperatorDelete(void* block);
