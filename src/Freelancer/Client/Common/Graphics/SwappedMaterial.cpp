// Replaces the texture of a material by one from a UTF file.
//
// Retail: freelancer.exe, Client\cmn\SwappedMaterial.cpp.

#include "SwappedMaterial.h"

#include "DALib/DALib.h"
#include "Common/CmnMisc.h"
#include "DACOM/DACOM.h"
#include "Shading/Shading.h"

#include <string.h>

namespace
{
    char const* const NO_DT_NAME = "%s(%d) : *** ERROR: Cannot find Dt_name parameter in material %s";
    char const* const NO_MATERIAL = "%s(%d) : *** ERROR: cannot find material name %s\n";

    // out keeps its value when the texture is not found.
    void FindTextureRecord(char const* name, void** out)
    {
        NameKey query = {};
        query.CRC = DACOM_CRC::GetCRC32(name);
        DALib::g_TextureLib->FindTextureByCRC(&query, out);
    }

    void ReleasePropertyRecord(ShadingPropertyRecord& record)
    {
        record.Maximum.ReleaseOwnedPayload();
        record.Minimum.ReleaseOwnedPayload();
        record.Current.ReleaseOwnedPayload();
    }

    // The first material of group 0 whose name starts with name. The caller releases it.
    IMaterial* FindMaterial(char const* name)
    {
        int count = 0;
        DALib::g_MaterialLib->GetGroupMaterialCount(0, &count);
        for (unsigned long index = 0; index < (unsigned long)count; ++index)
        {
            IMaterial* material = nullptr;
            DALib::g_MaterialLib->EnumGroupMaterial(0, index, &material);
            char materialNameBuffer[0x400];
            material->GetName(materialNameBuffer, sizeof(materialNameBuffer) - 1);
            if (_strnicmp(materialNameBuffer, name, strlen(name)) == 0)
                return material;
            material->Release();
        }
        return nullptr;
    }

    bool IsDtName(char const* parameterName)
    {
        return memcmp(parameterName, "Dt_name", sizeof("Dt_name")) == 0;
    }
} // namespace

// Retail: 0x0042cc10
SwappedMaterial::SwappedMaterial()
{
    MaterialName = nullptr;
    OriginalTexture = nullptr;
    OriginalTexRecord = nullptr;
    SwapTexRecord = nullptr;
    Swapped = false;
}

// Retail: 0x0042cc30
void SwappedMaterial::Reset()
{
    MaterialName = nullptr;
    OriginalTexture = nullptr;
    OriginalTexRecord = nullptr;
    SwapTexRecord = nullptr;
    Swapped = false;
}

// Retail: 0x0042cc50
void SwappedMaterial::Release()
{
    if (Swapped)
    {
        SetDtName(OriginalTexture);
        if (OriginalTexRecord != nullptr)
        {
            DALib::g_TextureLib->ReleaseTextureRecord(OriginalTexRecord);
            OriginalTexRecord = nullptr;
        }
        if (SwapTexRecord != nullptr)
        {
            DALib::g_TextureLib->ReleaseTextureRecord(SwapTexRecord);
            SwapTexRecord = nullptr;
        }
        Swapped = false;
    }

    MallocStrfree(&MaterialName);
    MallocStrfree(&OriginalTexture);
    if (OriginalTexRecord != nullptr)
    {
        DALib::g_TextureLib->ReleaseTextureRecord(OriginalTexRecord);
        OriginalTexRecord = nullptr;
    }
    if (SwapTexRecord != nullptr)
    {
        DALib::g_TextureLib->ReleaseTextureRecord(SwapTexRecord);
        SwapTexRecord = nullptr;
    }
}

// Retail: 0x0042cd00
bool SwappedMaterial::CaptureOriginal()
{
    IMaterial* const material = FindMaterial(MaterialName);
    if (material == nullptr)
        return false;

    unsigned long parameterCount = 0;
    material->GetParameterCount(&parameterCount);
    bool found = false;
    for (unsigned long parameter = 0; parameter < parameterCount; ++parameter)
    {
        ShadingPropertyRecord descriptor = {};
        material->GetParameterDescriptor(parameter, &descriptor);
        if (IsDtName(descriptor.Name))
        {
            ShadingPropertyValue value = {};
            material->GetParameterValue(parameter, &value);
            if (value.Type == MATERIAL_PARAM_TEXTURE_NAME)
            {
                MallocStrcpy(&OriginalTexture, value.Text);
                FindTextureRecord(OriginalTexture, &OriginalTexRecord);
                found = true;
            }
            value.ReleaseOwnedPayload();
        }
        ReleasePropertyRecord(descriptor);
    }

    if (!found)
        g_Fdump(FDUMP_ERROR, NO_DT_NAME, __FILE__, __LINE__, MaterialName);
    material->Release();
    return true;
}

// Retail: 0x0042d1d0
void SwappedMaterial::SetDtName(char const* textureName)
{
    IMaterial* const material = FindMaterial(MaterialName);
    if (material == nullptr)
    {
        g_Fdump(FDUMP_ERROR, NO_MATERIAL, __FILE__, __LINE__, MaterialName);
        return;
    }

    // The material parameter owns its text, which is allocated on the process heap.
    unsigned long parameterCount = 0;
    material->GetParameterCount(&parameterCount);
    bool found = false;
    for (unsigned long parameter = 0; parameter < parameterCount; ++parameter)
    {
        ShadingPropertyRecord descriptor = {};
        material->GetParameterDescriptor(parameter, &descriptor);
        if (IsDtName(descriptor.Name))
        {
            ShadingPropertyValue value = {};
            material->GetParameterValue(parameter, &value);
            if (value.Type == MATERIAL_PARAM_TEXTURE_NAME)
            {
                if (value.Text != nullptr)
                {
                    HeapFree(GetProcessHeap(), 0, value.Text);
                    value.Text = nullptr;
                }
                if (textureName != nullptr)
                {
                    size_t const size = strlen(textureName) + 1;
                    char* const copy = static_cast<char*>(HeapAlloc(GetProcessHeap(), 0, size));
                    memcpy(copy, textureName, size);
                    value.Text = copy;
                }
                material->SetParameterValue(parameter, &value);
                found = true;
            }
            value.ReleaseOwnedPayload();
        }
        ReleasePropertyRecord(descriptor);
    }

    if (!found)
        g_Fdump(FDUMP_ERROR, NO_DT_NAME, __FILE__, __LINE__, MaterialName);

    material->ApplyVerify(nullptr, 1.0f);
    material->Release();
}

// Retail: 0x0042d4c0
bool SwappedMaterial::Init(char const* newMaterialName)
{
    MallocStrcpy(&MaterialName, newMaterialName);
    bool const result = CaptureOriginal();
    Swapped = false;
    return result;
}

// The new name is applied even when the texture was not found. Without the file the original
// texture stays.
// Retail: 0x0042d4f0
void SwappedMaterial::Swap(char const* textureName, char const* utfFile)
{
    if (Swapped)
    {
        SetDtName(OriginalTexture);
        if (OriginalTexRecord != nullptr)
        {
            DALib::g_TextureLib->ReleaseTextureRecord(OriginalTexRecord);
            OriginalTexRecord = nullptr;
        }
        if (SwapTexRecord != nullptr)
        {
            DALib::g_TextureLib->ReleaseTextureRecord(SwapTexRecord);
            SwapTexRecord = nullptr;
        }
        Swapped = false;
    }

    // utfFile has no entry with that name: load the whole library, keep the texture and release the
    // rest.
    IFileSystem* fileSystem = nullptr;
    DAEngineCreateFilesystem(utfFile, &fileSystem, "UTF"); // logs a missing file
    if (fileSystem == nullptr)
        return;
    if (DALib::g_TextureLib->LoadTextureLibrary(fileSystem, textureName) != GR_OK)
    {
        int group;
        DALib::g_TextureLib->LoadTextureGroup(fileSystem, &group);
        FindTextureRecord(textureName, &SwapTexRecord);
        DALib::g_TextureLib->GarbageCollect(group);
    }
    else
    {
        FindTextureRecord(textureName, &SwapTexRecord);
    }
    DAEngineReleaseFilesystem(&fileSystem);

    SetDtName(textureName);
    Swapped = true;
}
