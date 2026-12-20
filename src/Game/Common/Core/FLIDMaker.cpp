// Name ids: FLIDMaker, the CRC hash that turns a name into an id, CreateID, MakeID and
// MakeLocationID, and the IDString and CharacterID types.
//
// The declarations are in FLIDMaker.h.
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

// The FLIDMaker CRC state.
struct FlidCRCState
{
    unsigned int Table[256];
    unsigned int RegisterWidth;
    unsigned int CRCWidth;
    unsigned int Polynomial;
    unsigned int XorIn;
    unsigned int XorOut;
    unsigned char ReflectIn;
    unsigned char UseTablePath;
    unsigned int RunningCRC;

    // Feeds one byte into RunningCRC.
    void UpdateCRC(unsigned char byte);
};

// Retail: 0x0630d330
void FlidCRCState::UpdateCRC(unsigned char byte)
{
    if (ReflectIn != 0)
    {
        if (UseTablePath != 0)
        {
            unsigned int crc = RunningCRC;
            RunningCRC = Table[(crc & 0xFF) ^ byte] ^ (crc >> 8);
            return;
        }
        unsigned int shift = CRCWidth - 8;
        RunningCRC =
            ((unsigned int)byte << shift) ^
            Table[RunningCRC & 0xFF] ^
            (RunningCRC >> 8);
        return;
    }

    unsigned int crc = RunningCRC;
    unsigned int shift = CRCWidth - 8;
    if (UseTablePath != 0)
    {
        RunningCRC = Table[((crc >> shift) & 0xFF) ^ byte] ^ (crc << 8);
        return;
    }
    RunningCRC = Table[(crc >> shift) & 0xFF] ^ (crc << 8) ^ byte;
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

    // MakeID's CRC-16-CCITT: the polynomial, the top bit and mask of the 16-bit register, and
    // the register's start value.
    const unsigned int MAKE_ID_POLYNOMIAL = 0x1021;
    const unsigned int MAKE_ID_CRC_TOP_BIT = 0x8000;
    const unsigned int MAKE_ID_CRC_MASK = 0xFFFF;
    const unsigned short MAKE_ID_CRC_START = 0xFFFF;

    // The bit CreateStaticID sets in every id it makes, which tells a hashed nickname from a
    // dynamic object id.
    const unsigned int STATIC_ID_FLAG = 0x80000000u;

    // The rotating buffers of FormatLogID.
    const unsigned int LOG_ID_TEXT_SLOTS = 4;

    unsigned short s_MakeIDTable[256];
    bool s_MakeIDTableReady = false;

    void InitMakeIDTable()
    {
        // MSB-first table.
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
        // Overwrites the low bitCount bits with value's bits reversed.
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

    unsigned int FinalizeStaticID(FlidCRCState* state)
    {
        // The tail of CreateStaticID; STATIC_ID_FLAG marks a static id.
        unsigned int width32 = state->RegisterWidth;
        unsigned int crcWidth = state->CRCWidth;
        unsigned int msb = 1u << (crcWidth - 1);
        unsigned int mask = (msb * 2 - 1u) | 1u;
        unsigned int xored = mask & (state->RunningCRC ^ state->XorOut);

        unsigned int folded = 0;
        if (state->ReflectIn == 0)
        {
            folded = xored << (width32 - crcWidth);
        }
        else
        {
            unsigned int shiftPos = 8;
            unsigned int remain = xored;
            if (width32 > 7)
            {
                do
                {
                    unsigned int byte = remain & 0xFF;
                    folded = folded | (byte << (width32 - shiftPos));
                    shiftPos += 8;
                    remain >>= 8;
                } while (shiftPos <= width32);
            }
        }

        return (folded >> (width32 - crcWidth)) | STATIC_ID_FLAG;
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
    if (m_CRCState != nullptr)
        delete m_CRCState;
}

// Retail: 0x0630cff0
FLIDMaker* __cdecl FLIDMaker::GetInstance()
{
    // VC6 operator new returns null; nothrow here.
    if (s_TheMaker == nullptr)
    {
        s_TheMaker = new (std::nothrow) FLIDMaker();
        if (s_TheMaker == nullptr)
            return nullptr;
    }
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

// Builds the reflected 30-bit CRC table on first use.
// Retail: 0x0630d070
int FLIDMaker::Initialize()
{
    if (m_CRCState != nullptr)
        return 1;

    FlidCRCState* state = new (std::nothrow) FlidCRCState;
    if (state == nullptr)
    {
        m_CRCState = nullptr;
        return 0;
    }

    state->RegisterWidth = 0x20;
    state->CRCWidth = 0x1e;
    state->Polynomial = 0x8005;
    state->XorIn = 0;
    state->XorOut = 0;
    state->ReflectIn = 1;
    state->UseTablePath = 1;
    state->RunningCRC = 0;

    unsigned int byteIndex = 0;
    do
    {
        unsigned int work = byteIndex;
        if (state->ReflectIn != 0)
            work = ReflectBits(byteIndex, 8);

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

        if (state->ReflectIn != 0 && (int)state->CRCWidth > 0)
            work = ReflectBits(work, (int)state->CRCWidth);

        unsigned int mask = (msb * 2 - 1u) | 1u;
        state->Table[byteIndex] = mask & work;
        byteIndex += 1;
    } while (byteIndex < 0x100);

    m_CRCState = state;
    return 1;
}

// Initialize's result is not checked (a failed allocation faults on the next read).
// Decomp-only: at most 0xff bytes of the name are copied into the 0x100-byte stack buffer and
// hashed. The original's copy was unbounded.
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

    m_CRCState->RunningCRC = m_CRCState->XorIn;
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

// Advances the full counter and returns just its value bits.
// Retail: 0x062a3a70
unsigned int FLIDMaker::AllocateObjectID()
{
    unsigned int id = m_NextDynamicID;
    m_NextDynamicID = id + 1;
    return id & ID_VALUE_MASK;
}

// Hashes a nickname with the shared ID maker. Returns zero if the maker is unavailable.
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

// Index game data and built-in nicknames for logs. A genuine hash collision
// leaves an empty entry so a warning never attributes that ID to the wrong record.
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
    // One message can name several objects. Copy the text before unlocking so that
    // loading more data on another thread cannot change a pending message.
    static thread_local char slots[LOG_ID_TEXT_SLOTS][128];
    static thread_local unsigned int next;
    char* const text = slots[next++ % LOG_ID_TEXT_SLOTS];
    int const length = snprintf(text, sizeof(slots[0]), hex ? "0x%x" : "%u", id);
    if ((id & STATIC_ID_FLAG) != 0)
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

// The fourth subsequent call reuses the returned hex buffer.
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

// ---------------------------------------------------------------------------
// CharacterID — the seven symbols Common.dll exports. All seven are COMMON_API in
// IServerTypes.h, so all seven must have exactly one out-of-line definition, here.
// ---------------------------------------------------------------------------

// The whole buffer is zeroed (nothing reads past the terminator).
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

// One byte only.
// Retail: 0x06261050
void CharacterID::Invalidate()
{
    Buffer[0] = '\0';
}

// A strcpy, not a full-buffer copy.
// Retail: 0x0632e720
CharacterID const& CharacterID::operator=(CharacterID const& other)
{
    strcpy(Buffer, other.Buffer);
    return *this;
}

// The comparisons use DACOM.DLL stricmp.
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

// A null name prints "(null)" in both CRTs. Decomp-only: the text is truncated at the 0x100
// buffer, which the original's sprintf overran.
// Retail: 0x062662d0
unsigned int __cdecl MakeLocationID(unsigned int baseID, char const* name)
{
    char local[0x100];
    _snprintf(local, sizeof(local), "%X_%s", baseID, name);
    local[sizeof(local) - 1] = '\0';
    return CreateID(local);
}

// Lower-cased, CRC from MAKE_ID_CRC_START through s_MakeIDTable. Decomp-only: at most 0x7f bytes are
// copied into the 0x80-byte buffer, which the original's copy overran. The table is computed
// on first use.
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
