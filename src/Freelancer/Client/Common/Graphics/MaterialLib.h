// The material files of the client, loaded once and counted, and the lighting of a room's objects
// in the material batcher.
//
// Retail: freelancer.exe, Client\cmn\MaterialLib.cpp.

#pragma once

#include <vector>

struct IFileSystem;
struct CRoomObject;
struct CRoomRuntime;

// With high detail textures off, use the limit of the settings ([Graphics]
// low_detail_texture_size).
static const unsigned int DEFAULT_TEXTURE_SIZE_LIMIT = 0xffffffff;

namespace Archetype
{
    struct CliMaterialEntry;

    struct CliMaterialPathPair
    {
        const char* Path;
        unsigned TextureSizeLimit;  // in pixels, or DEFAULT_TEXTURE_SIZE_LIMIT
    };

    // Load the file or take another reference. Null when it contains nothing usable.
    // textureSizeLimit only applies with high detail textures off.
    CliMaterialEntry* ResolveMaterialEntry(const char* path, bool forceApply, unsigned textureSizeLimit);

    // The same with a file system that is already open; path is only the name.
    CliMaterialEntry* ResolveMaterialEntryFromFs(IFileSystem* filesys, const char* path,
                                                  bool forceApply, unsigned textureSizeLimit);

    // Load up to maximum files. Returns how many entries were written; an entry is null when its
    // file could not be loaded.
    int ResolveMaterialEntryList(const std::vector<CliMaterialPathPair>* paths,
                                 CliMaterialEntry** out, int maximum);

    // Find the textures of the materials again. -1 for a null entry, otherwise 0.
    int ForceRealizeMaterialEntry(const CliMaterialEntry* entry);

    // Release a reference and set the slot to null; the last reference unloads the file.
    int ReleaseMaterialEntrySlot(CliMaterialEntry** slot);

    // Unload all files whatever their reference counts. Returns how many there were.
    int FlushMaterialCache();
}

// Call this before a room's opaque objects are drawn: the batcher then lights each object when it
// draws it.
void RoomBatcherBegin();
// Draw everything that is queued and end the lighting.
void RoomBatcherEnd();
// The object of everything that is queued from now on.
void RoomBatcherTagObject(CRoomRuntime* room, CRoomObject* object);
void RoomBatcherUntagObject();
