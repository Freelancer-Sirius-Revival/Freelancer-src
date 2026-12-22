// The method bodies of FXTextureWrapper, the texture-library handle of an appearance's texture
// name.
//
// Retail: alchemy.dll, Src\ALIL\ImpFxTexInfo.cpp.

#include "GenericFXObjectBase.h"
#include "AlDrawContext.h"

#include "Shared.h"

namespace AlchemyImpl
{
    // Helpers local to this file.
    namespace
    {
        // The name every texture key carries.
        const char TEX_INFO_KEY_NAME[] = "???";
        const char TEX_INFO_RESOLVE_FAIL_FMT[] = "couldnt get effect texture %s";

        ITextureLibrary2* TexInfoLibrary()
        {
            return g_TextureLibrary;
        }
    } // namespace

    // Retail: 0x06244b20
    FXTextureWrapper::FXTextureWrapper()
        : m_TexCRC(0), m_Handle(NO_HANDLE), m_FrameCount(0)
    {
        m_Frame.Handle = nullptr;
        m_Frame.U0 = 0.0f;
        m_Frame.V0 = 0.0f;
        m_Frame.U1 = 0.0f;
        m_Frame.V1 = 0.0f;
    }

    // Always clear the CRC. Clear the playback handle only when the library can release it.
    // Retail: 0x06244b50
    void FXTextureWrapper::ReleaseHandle()
    {
        if (m_Handle != NO_HANDLE && g_TextureLibrary != nullptr)
        {
            TexInfoLibrary()->DecRefByID(m_Handle);
            m_Handle = NO_HANDLE;
        }
        m_TexCRC = 0;
    }

    // Releases the handle as ReleaseHandle does, then takes the new CRC.
    // Retail: 0x06244b80
    void FXTextureWrapper::SetTexture(const NameKey* key)
    {
        if (m_TexCRC == key->CRC)
            return;
        if (m_Handle != NO_HANDLE && g_TextureLibrary != nullptr)
        {
            TexInfoLibrary()->DecRefByID(m_Handle);
            m_Handle = NO_HANDLE;
        }
        m_TexCRC = key->CRC;
    }

    // Retail: 0x06244df0
    void FXTextureWrapper::Resolve()
    {
        int id = NO_HANDLE;
        if (m_Handle != NO_HANDLE)
            return;
        if (m_TexCRC == 0)
            return;
        NameKey key;
        key.CRC = m_TexCRC;
        key.Name = TEX_INFO_KEY_NAME;
        void* record = nullptr;
        if (TexInfoLibrary()->FindTextureByCRC(&key, &record) < 0)
        {
            char message[0x2000];
            g_Fdump(FDUMP_WARNING, FDUMP_WARNING_FMT, __FILE__, __LINE__,
                  FormatFdumpText(message, TEX_INFO_RESOLVE_FAIL_FMT, TEX_INFO_KEY_NAME));
            return;
        }
        TexInfoLibrary()->CreatePlaybackGroup(record, &id);
        TexInfoLibrary()->GetFrameCount(record, &m_FrameCount);
        TexInfoLibrary()->ReleaseTextureRecord(record);
        m_Handle = id;
        m_Frame.Handle = nullptr;
        TexInfoLibrary()->SetWrapMode(id, TEXTURE_WRAP_CLAMP);
        TexInfoLibrary()->GetFrame(m_Handle, TEXTURE_FRAME_CURRENT, &m_Frame);
    }

    // Retail: 0x06244ef0
    void FXTextureWrapper::Advance(float dt)
    {
        if (m_Handle == NO_HANDLE)
            return;
        TexInfoLibrary()->AdvanceTime(m_Handle, dt);
        TexInfoLibrary()->GetFrame(m_Handle, TEXTURE_FRAME_CURRENT, &m_Frame);
    }

    // A missing playback handle leaves the caller's frame unchanged.
    // Retail: 0x06244f30
    void FXTextureWrapper::LookupFrame(int frameIndex, TextureFrame* out)
    {
        if (m_Handle == NO_HANDLE)
            return;
        TexInfoLibrary()->GetFrame(m_Handle, frameIndex, out);
    }
} // namespace AlchemyImpl
