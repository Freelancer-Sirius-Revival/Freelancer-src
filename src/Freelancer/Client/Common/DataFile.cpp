// Opens files of the DATA folder.
//
// Decomp-only: no retail counterpart.

#include "DataFile.h"

#include "DACOM/DACOM.h"
#include "DALib/DALib.h"

Microsoft::WRL::ComPtr<IFileSystem> OpenDataFile(const char* path, const char* implementation)
{
    FileSystemDesc desc;
    desc.Init(path, "FileSystem");
    desc.Implementation = implementation;

    Microsoft::WRL::ComPtr<IFileSystem> file;
    if (DALib::g_DataFileSystem->CreateInstance(&desc, reinterpret_cast<void**>(file.GetAddressOf())) != GR_OK)
        return nullptr;
    return file;
}
