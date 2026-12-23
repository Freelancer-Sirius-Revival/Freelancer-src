// Replaces the diffuse texture of a material by one from a UTF file, and restores it. The mission
// vendor shows its video window with it.
//
// Retail: freelancer.exe, Client\cmn\SwappedMaterial.cpp.

#pragma once

struct SwappedMaterial
{
    SwappedMaterial() = default;
    ~SwappedMaterial() { Release(); }

    SwappedMaterial(SwappedMaterial const&) = delete;
    SwappedMaterial& operator=(SwappedMaterial const&) = delete;

    // Clears the fields without releasing anything.
    void Reset();

    // Restores the original texture and releases everything.
    void Release();

    // Selects the first material of group 0 whose name starts with newMaterialName. False when
    // there is none.
    bool Init(char const* newMaterialName);

    // Shows textureName from utfFile. An earlier swap is undone first.
    void Swap(char const* textureName, char const* utfFile);

    // Stores the texture name of the material. False only when no material matches; a material
    // without a texture name is an error in the log.
    bool CaptureOriginal();

    // Logs an error when the material or its texture name is missing.
    void SetDtName(char const* textureName);

    char* MaterialName = nullptr;
    char* OriginalTexture = nullptr;     // name of the original texture
    void* OriginalTexRecord = nullptr;
    void* SwapTexRecord = nullptr;
    bool Swapped = false;

private:
    void UndoSwap();
};
