// The texture library.
//
// Retail: Shading.dll, Src\Shading\TextureLibrary\TextureLibrary.cpp.

#pragma once

#include "ShadingInternal.h"
#include "DACOM/AggregatedComponent.h"

#include <map>

// One use of a texture with its own time. It holds a reference to Source.
struct TexturePlayback
{
    TextureEntry* Source;
    float LocalRate;
    bool UseLocalRate;
    float PlaybackDirection;
    unsigned int CurrentFrame;
    unsigned int FrameCount;
    double ElapsedTime;
    double TotalDuration;
    unsigned int RefCount;
    int WrapMode;

    TexturePlayback() : Source(nullptr), LocalRate(0.0f), UseLocalRate(false),
        PlaybackDirection(1.0f), CurrentFrame(0), FrameCount(0), ElapsedTime(0.0),
        TotalDuration(0.0), RefCount(0), WrapMode(TEXTURE_WRAP_LOOP) {}

    Genresult ReadFrame(unsigned int frame, TextureFrame* out);
    void Initialize(TextureEntry* source);
    // The local rate or that of the texture, in frames per second.
    float GetRate() const;
    void UpdateDuration();
    Genresult SetFrame(unsigned int index);
    void SetElapsed(float seconds);
    void Advance(float seconds);
};

// The textures of one file, a playback for each.
struct TextureGroup
{
    std::string Name;
    std::vector<int> Members;
};

class MappedFile;

// The group of a file without textures.
constexpr int NO_TEXTURE_GROUP = -1;

class CTextureLibrary final
    : public CAggregatedComponent<CTextureLibrary, ITextureLibrary2, IAggregateComponent>
{
public:
    CTextureLibrary();
    ~CTextureLibrary();

    Genresult InitializeFromDescriptor(const AggregatedComponentDesc* desc);

    // ITextureLibrary2 and IAggregateComponent.
    IDAComponent* FindInterface(const char* iid);

    Genresult DACOM_API Initialize() override;

    Genresult DACOM_API SetSetting(TextureLibrarySetting setting, unsigned long value) override;
    Genresult DACOM_API GetSetting(TextureLibrarySetting setting, unsigned long* out) override;
    Genresult DACOM_API LoadTextureGroup(IFileSystem* fileSystem, int* outGroupID) override;
    Genresult DACOM_API LoadTexture(IFileSystem* fileSystem, const char* name) override;
    Genresult DACOM_API ReleaseGroup(int groupID) override;
    Genresult DACOM_API TickAllPlayback(int filter, float deltaSeconds) override;
    Genresult DACOM_API SetGroupName(int id, const char* name) override;
    Genresult DACOM_API GetGroupName(int id, char* buf, unsigned long size) override;
    Genresult DACOM_API CreateTexture(const char* name, void** outTex) override;
    Genresult DACOM_API FindTextureByCRC(const NameKey* query, void** outTex) override;
    Genresult DACOM_API CreatePlayback(void* sourceRecord, int* outID) override;
    Genresult DACOM_API ReleaseTextureRecord(void* record) override;
    Genresult DACOM_API AddRefPlayback(int id) override;
    Genresult DACOM_API ReleasePlayback(int id) override;
    Genresult DACOM_API CopyName(void* node, char* buf, unsigned long size) override;
    Genresult DACOM_API SetRecordName(void* record, const char* name) override;
    Genresult DACOM_API SetSubTexture(void* record, int index, RpTextureHandle* handle) override;
    Genresult DACOM_API SetFrameImage(void* record, int index, unsigned long image) override;
    Genresult DACOM_API SetFrameRect(void* record, int index, float u0, float v0, float u1,
                                     float v1) override;
    Genresult DACOM_API GetTextureFrame(void* tex, int frame, TextureFrame* out) override;
    Genresult DACOM_API GetTexturePixelFormat(void const* record, int* outFormat) override;
    Genresult DACOM_API SetFrameRate(void* record, float value) override;
    Genresult DACOM_API GetFrameRate(void* record, float* out) override;
    Genresult DACOM_API GetFrameCount(void* record, int* out) override;
    Genresult DACOM_API GetPlaybackTexture(int id, void** out) override;
    Genresult DACOM_API GetFrame(int id, int frame, TextureFrame* out) override;
    Genresult DACOM_API SetElapsedTime(int id, float seconds) override;
    Genresult DACOM_API GetElapsedTime(int id, float* out) override;
    Genresult DACOM_API SetFrameIndex(int id, unsigned int index) override;
    Genresult DACOM_API GetFrameIndex(int id, unsigned int* out) override;
    Genresult DACOM_API SetLocalRate(int id, float value) override;
    Genresult DACOM_API GetEffectiveRate(int id, float* out) override;
    Genresult DACOM_API SetWrapMode(int id, int mode) override;
    Genresult DACOM_API GetWrapMode(int id, int* out) override;
    Genresult DACOM_API AdvanceTime(int id, float deltaSeconds) override;
    Genresult DACOM_API GetGroupCount(unsigned long* out) override;
    Genresult DACOM_API EnumGroup(int index, int* outID) override;
    Genresult DACOM_API GetGroupSize(int id, int* out) override;
    Genresult DACOM_API GetGroupTexture(int id, int index, void** outRecord) override;
    Genresult DACOM_API AddToGroup(int groupID, void* record) override;
    Genresult DACOM_API RemoveFromGroup(int groupID, void const* record) override;
    Genresult DACOM_API PickGPUFormat(const unsigned long* src, unsigned long* outID) override;
    Genresult DACOM_API CreateGroup(int* outID) override;
    Genresult DACOM_API AddRefTextureRecord(void* record) override;

private:
    IDAComponent* m_AggregateOwner; // the descriptor's Outer, borrowed
    IRenderPipeline* m_Pipeline;
    std::map<int, TextureGroup> m_GroupRecords;
    std::map<unsigned long, TextureEntry*> m_CanonicalRecords; // the key is the CRC of the name
    std::map<int, TexturePlayback> m_PlaybackRecords;
    std::map<int, TexturePlayback*> m_ActivePlayback;
    int m_NextPlaybackID;
    int m_NextGroupID;
    unsigned long m_Settings[TEXTURE_SETTING_COUNT] = {}; // the index is a TextureLibrarySetting

    TexturePlayback* FindPlayback(int id);
    int ReleasePlaybackReference(int id);
    TextureGroup* FindGroup(int id);
    TextureEntry* FindEntryByCRC(unsigned long crc);
    void AddRefEntryRecursive(TextureEntry* entry);
    unsigned long SelectTextureMipLevels(unsigned long* width, unsigned long* height);
    Genresult SelectTextureDimensions(unsigned long width, unsigned long height,
                                      unsigned long* outWidth, unsigned long* outHeight);
    Genresult LoadDDSTexture(IFileSystem* fileSystem, const char* name, RpTextureHandle** outHandle);
    Genresult LoadTGATexture(IFileSystem* fileSystem, const char* name, RpTextureHandle** outHandle);
    void UploadTGALevel(RpTextureHandle* handle, int level, const MappedFile& file, unsigned long mip,
                        const char* name);
    Genresult ProbeTextureCubemap(IFileSystem* fileSystem, RpTextureHandle** outHandle);
    Genresult LoadTextureRecord(IFileSystem* rootFileSystem, FileSystemDesc* desc,
                                TextureEntry** out, bool retain);
    bool LoadFrameImages(IFileSystem* rootFileSystem, const char* name, unsigned long count,
                         std::vector<TextureEntry*>* outImages);
    Genresult LoadAnimatedTexture(IFileSystem* rootFileSystem, IFileSystem* textureFileSystem,
                                  const char* name, TextureEntry** out, bool retain);
    void DestroyEntry(TextureEntry* entry);
    void StoreByNameCRC(TextureEntry* entry);
    bool CreateTextureRecord(RpTextureHandle* gpuHandle, const char* name, TextureEntry** out, bool retain);
    int ReleaseEntryReference(TextureEntry* entry, bool cleanup = true);
};
