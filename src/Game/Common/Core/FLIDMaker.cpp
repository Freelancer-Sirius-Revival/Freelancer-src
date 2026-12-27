// The hashes of names (CreateID, MakeID) and the ids of new objects. Saves and packets contain
// them.
//
// Retail: Common.dll, Common\FLIDMaker.cpp.

#include "Common/FLIDMaker.h"
#include "Server/IServerTypes.h"

#include "DACOM/DACOM.h"
#include "DACOM/CallDacomStricmp.h"

#include <map>
#include <mutex>
#include <new>
#include <string>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// A reflected CRC with a table. The start value and the final XOR are 0.
struct FlidCRCState
{
    unsigned int Table[256];
    unsigned int RegisterWidth;
    unsigned int CRCWidth;
    unsigned int Polynomial;
    unsigned int RunningCRC;

    void UpdateCRC(unsigned char byte);
};

// Retail: 0x0630d330
void FlidCRCState::UpdateCRC(unsigned char byte)
{
    unsigned int crc = RunningCRC;
    RunningCRC = Table[(crc & 0xFF) ^ byte] ^ (crc >> 8);
}

FLIDMaker* FLIDMaker::s_TheMaker = nullptr;

// Helpers local to this file.
namespace
{
    const unsigned int NICKNAME_COPY_BYTES = 256;
    const unsigned int MAKE_ID_COPY_BYTES = 128;
    const unsigned int ID_STRING_HEX_SLOTS = 4;
    const unsigned int ID_STRING_HEX_SLOT_BYTES = 0x20;

    char s_IDStringHexScratch[ID_STRING_HEX_SLOTS * ID_STRING_HEX_SLOT_BYTES];
    unsigned int s_IDStringHexSlot = 0;

    // CRC-16-CCITT.
    const unsigned int MAKE_ID_POLYNOMIAL = 0x1021;
    const unsigned int MAKE_ID_CRC_TOP_BIT = 0x8000;
    const unsigned int MAKE_ID_CRC_MASK = 0xFFFF;
    const unsigned short MAKE_ID_CRC_START = 0xFFFF;

    const unsigned int LOG_ID_TEXT_SLOTS = 4;

    unsigned short s_MakeIDTable[256];
    bool s_MakeIDTableReady = false;

    void InitMakeIDTable()
    {
        if (s_MakeIDTableReady)
            return;

        unsigned int byteIndex = 0;
        do
        {
            unsigned int work = byteIndex << 8;
            int bit = 8;
            do
            {
                if ((work & MAKE_ID_CRC_TOP_BIT) == 0)
                    work = work << 1;
                else
                    work = (work << 1) ^ MAKE_ID_POLYNOMIAL;
                work &= MAKE_ID_CRC_MASK;
                bit -= 1;
            } while (bit != 0);
            s_MakeIDTable[byteIndex] = (unsigned short)work;
            byteIndex += 1;
        } while (byteIndex < 256);

        s_MakeIDTableReady = true;
    }

    unsigned int ReflectBits(unsigned int value, int bitCount)
    {
        unsigned int result = value;
        unsigned int source = value;
        int bitIndex = 0;
        while (bitIndex < bitCount)
        {
            unsigned int mask = 1u << ((bitCount - bitIndex) - 1);
            if ((source & 1) == 0)
                result = result & ~mask;
            else
                result = result | mask;
            source >>= 1;
            bitIndex += 1;
        }
        return result;
    }

    void AsciiToLower(char* text, unsigned int length)
    {
        unsigned int index = 0;
        while (index < length)
        {
            unsigned char charValue = (unsigned char)text[index];
            if (charValue >= 'A' && charValue <= 'Z')
                text[index] = (char)(charValue + ('a' - 'A'));
            index += 1;
        }
    }

    unsigned int FinalizeStaticID(FlidCRCState const* state)
    {
        unsigned int width32 = state->RegisterWidth;
        unsigned int crcWidth = state->CRCWidth;
        unsigned int msb = 1u << (crcWidth - 1);
        unsigned int mask = (msb * 2 - 1u) | 1u;
        unsigned int remain = mask & state->RunningCRC;

        unsigned int folded = 0;
        unsigned int shiftPos = 8;
        do
        {
            unsigned int byte = remain & 0xFF;
            folded = folded | (byte << (width32 - shiftPos));
            shiftPos += 8;
            remain >>= 8;
        } while (shiftPos <= width32);

        return (folded >> (width32 - crcWidth)) | FLIDMaker::STATIC_ID_FLAG;
    }
} // namespace

FLIDMaker::FLIDMaker()
    : m_CRCState(nullptr)
    , m_NextDynamicID(1)
{
}

// Retail: 0x0630d030
FLIDMaker::~FLIDMaker()
{
    delete m_CRCState;
}

// Retail: 0x0630cff0
FLIDMaker* __cdecl FLIDMaker::GetInstance()
{
    if (s_TheMaker == nullptr)
        s_TheMaker = new (std::nothrow) FLIDMaker();
    return s_TheMaker;
}

// Retail: 0x0630d040
void __cdecl FLIDMaker::Shutdown()
{
    if (s_TheMaker != nullptr)
    {
        delete s_TheMaker;
        s_TheMaker = nullptr;
    }
}

// The table of the 30-bit CRC.
// Retail: 0x0630d070
int FLIDMaker::Initialize()
{
    if (m_CRCState != nullptr)
        return 1;

    FlidCRCState* state = new (std::nothrow) FlidCRCState;
    if (state == nullptr)
        return 0;

    state->RegisterWidth = 0x20;
    state->CRCWidth = 0x1e;
    state->Polynomial = 0x8005;

    unsigned int byteIndex = 0;
    do
    {
        unsigned int work = ReflectBits(byteIndex, 8);

        unsigned int msb = 1u << (state->CRCWidth - 1);
        work = work << (state->CRCWidth - 8);
        int bit = 8;
        do
        {
            if ((msb & work) == 0)
                work = work << 1;
            else
                work = (work * 2) ^ state->Polynomial;
            bit -= 1;
        } while (bit != 0);

        work = ReflectBits(work, (int)state->CRCWidth);

        unsigned int mask = (msb * 2 - 1u) | 1u;
        state->Table[byteIndex] = mask & work;
        byteIndex += 1;
    } while (byteIndex < 0x100);

    m_CRCState = state;
    return 1;
}

// Only the first 255 characters count, without case.
// Retail: 0x0630d1f0
unsigned int FLIDMaker::CreateStaticID(char const* name)
{
    if (m_CRCState == nullptr)
        Initialize();

    if (name == nullptr)
        return 0;

    unsigned int length = (unsigned int)strlen(name);
    if (length > NICKNAME_COPY_BYTES - 1)
        length = NICKNAME_COPY_BYTES - 1;

    char local[NICKNAME_COPY_BYTES];
    memcpy(local, name, length);
    local[length] = '\0';
    AsciiToLower(local, length);

    m_CRCState->RunningCRC = 0;

    unsigned int remain = length;
    char const* ptr = local;
    while (remain > 0)
    {
        m_CRCState->UpdateCRC((unsigned char)*ptr);
        ptr += 1;
        remain -= 1;
    }

    return FinalizeStaticID(m_CRCState);
}

// Retail: 0x062a3a70
WorldObjectID FLIDMaker::AllocateObjectID()
{
    unsigned int id = m_NextDynamicID;
    m_NextDynamicID = id + 1;
    return (WorldObjectID)(id & ID_VALUE_MASK);
}

unsigned int __cdecl CreateID(char const* name)
{
    FLIDMaker* maker = FLIDMaker::GetInstance();
    if (maker == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", __FILE__, __LINE__,
              "Failed to get pointer to global ID maker instance.\n");
        return 0;
    }
    return maker->CreateStaticID(name);
}

// The names for the log. Two names with the same id leave an empty text, so that the log does not
// show a wrong name.
namespace
{
    std::mutex s_NicknameLock;
    std::map<unsigned int, std::string> s_Nicknames;
}

unsigned int __cdecl CreateNicknameID(char const* name)
{
    unsigned int const id = CreateID(name);
    if (id == 0 || !name || !*name)
        return id;

    std::lock_guard<std::mutex> guard(s_NicknameLock);
    auto const entry = s_Nicknames.try_emplace(id, name);
    if (!entry.second && _stricmp(entry.first->second.c_str(), name) != 0)
        entry.first->second.clear();
    return id;
}

char const* __cdecl FormatLogID(unsigned int id, bool hex)
{
    // One message can name several objects. The copy is made under the lock, because another thread
    // can add names.
    static thread_local char slots[LOG_ID_TEXT_SLOTS][128];
    static thread_local unsigned int next;
    char* const text = slots[next++ % LOG_ID_TEXT_SLOTS];
    int const length = snprintf(text, sizeof(slots[0]), hex ? "0x%x" : "%u", id);
    if ((id & FLIDMaker::STATIC_ID_FLAG) != 0)
    {
        std::lock_guard<std::mutex> guard(s_NicknameLock);
        auto const found = s_Nicknames.find(id);
        if (found != s_Nicknames.end() && !found->second.empty())
            snprintf(text + length, sizeof(slots[0]) - length, " (%.110s)", found->second.c_str());
    }
    return text;
}

void IDString::Clear()
{
    ID = 0;
}

bool IDString::IsEmpty() const
{
    return ID == 0;
}

char const* IDString::GetString() const
{
    unsigned int slotOffset = (s_IDStringHexSlot & (ID_STRING_HEX_SLOTS - 1)) * ID_STRING_HEX_SLOT_BYTES;
    s_IDStringHexSlot += 1;
    char* slot = s_IDStringHexScratch + slotOffset;
    slot[0] = '0';
    slot[1] = 'x';
    _itoa((int)ID, slot + 2, 16);
    return slot;
}

// Retail: 0x06261030
CharacterID::CharacterID()
{
    memset(Buffer, 0, sizeof(Buffer));
}

// Retail: 0x06261040
bool CharacterID::IsValid() const
{
    return Buffer[0] != '\0';
}

// Retail: 0x06261050
void CharacterID::Invalidate()
{
    Buffer[0] = '\0';
}

// Retail: 0x0632e720
CharacterID const& CharacterID::operator=(CharacterID const& other)
{
    strcpy(Buffer, other.Buffer);
    return *this;
}

// Without case.
// Retail: 0x0632e740
bool operator<(CharacterID const& lhs, CharacterID const& rhs)
{
    return CallDacomStricmp(lhs.Buffer, rhs.Buffer) < 0;
}

// Retail: 0x0632e760
bool operator==(CharacterID const& lhs, CharacterID const& rhs)
{
    return CallDacomStricmp(lhs.Buffer, rhs.Buffer) == 0;
}

// Retail: 0x0632e780
bool operator!=(CharacterID const& lhs, CharacterID const& rhs)
{
    return CallDacomStricmp(lhs.Buffer, rhs.Buffer) != 0;
}

// Retail: 0x062662d0
BaseRoomID __cdecl MakeLocationID(UniverseBaseID baseID, char const* name)
{
    char local[0x100];
    _snprintf(local, sizeof(local), "%X_%s", (unsigned int)baseID, name);
    local[sizeof(local) - 1] = '\0';
    return (BaseRoomID)CreateID(local);
}

// Retail: 0x0630e510
unsigned short __cdecl MakeID(char const* name)
{
    InitMakeIDTable();

    char local[MAKE_ID_COPY_BYTES];
    unsigned int length = 0;
    while (length < MAKE_ID_COPY_BYTES - 1 && name[length] != '\0')
    {
        local[length] = name[length];
        length += 1;
    }
    local[length] = '\0';
    AsciiToLower(local, length);

    unsigned short crc = MAKE_ID_CRC_START;

    unsigned int remain = length;
    char const* ptr = local;
    while (remain > 0)
    {
        unsigned int index = (crc & 0xFFu) ^ (unsigned char)*ptr;
        crc = (unsigned short)(s_MakeIDTable[index] ^ (crc >> 8));
        ptr += 1;
        remain -= 1;
    }
    return crc;
}
