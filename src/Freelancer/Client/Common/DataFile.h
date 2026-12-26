// Opens files of the DATA folder.
//
// Decomp-only: no retail counterpart.

#pragma once

#include "ReadFile/ReadFile.h"

#include <wrl/client.h>

// path is relative to the DATA folder. Null when the file cannot be opened. implementation chooses
// the kind of file system, for example "UTF"; null lets the components try the file.
Microsoft::WRL::ComPtr<IFileSystem> OpenDataFile(const char* path, const char* implementation = nullptr);
