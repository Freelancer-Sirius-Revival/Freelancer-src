// FLIDMaker, CreateID and IDString: the hash-id maker of Common.dll that turns names into the
// 32-bit ids the data files use.
//
// The decorated exports match the original Common.dll. Common.dll is linked into freelancer.exe
// as well as being a project of its own.
//
// Retail: Common.dll, Common\FLIDMaker.cpp.

#pragma once

#include "Exports.h"

struct FlidCRCState;

// The singleton that hashes names into static ids and hands out dynamic object ids.
class COMMON_API FLIDMaker  // retail: CFLIDMaker
{
public:
    // The value bits of an id (nickname, system, base, archetype, object, player and IDString
    // ids). The top two bits tag the kind of id (CreateID sets the top one).
    enum IDBits : unsigned int
    {
        ID_VALUE_MASK = 0x3fffffff,
        // The bit CreateStaticID sets in every id it makes, which tells a hashed nickname from a
        // dynamic object id.
        STATIC_ID_FLAG = 0x80000000u
    };

    static FLIDMaker* __cdecl GetInstance();
    static void __cdecl Shutdown();

    int Initialize();
    unsigned int CreateStaticID(char const* name);
    unsigned int AllocateObjectID();

    static FLIDMaker* s_TheMaker;  // retail: m_pTheMaker

protected:
    FLIDMaker();
    ~FLIDMaker();

    // Copy ctor / operator= stay implicit: the compiler-generated copy assignment is exported, and
    // no copy ctor.

private:
    FlidCRCState* m_CRCState;
    unsigned int m_NextDynamicID;
};

// Whether an id is set: any of its lower 30 bits is not zero.
inline bool IsSetID(unsigned int id)
{
    return (id & FLIDMaker::ID_VALUE_MASK) != 0;
}

COMMON_API unsigned int __cdecl CreateID(char const* name);

// Data loaders remember the spelling of nicknames for diagnostics. Ordinary CreateID
// calls, including names supplied by a player, do not add entries.
COMMON_API unsigned int __cdecl CreateNicknameID(char const* name);
// Decimal by default. Like GetString, valid for four calls on the calling thread.
COMMON_API char const* __cdecl FormatLogID(unsigned int id, bool hex = false);

// 4-byte nickname-id holder. Not a string: GetString formats ID as "0x"+hex into a rotating scratch.
// Only these three members are exported (no class-level export: no operator=).
struct IDString  // retail: ID_String
{
public:
    unsigned int ID;

    COMMON_API void Clear();  // retail: clear
    COMMON_API bool IsEmpty() const;
    COMMON_API char const* GetString() const;  // retail: get_string
    char const* GetLogString() const { return FormatLogID(ID, true); }
};

static_assert(sizeof(IDString) == 4, "IDString is a single uint");

// Hashes the hexadecimal base ID, an underscore and the location name together.
COMMON_API unsigned int __cdecl MakeLocationID(unsigned int baseID, char const* name);
// A separate 16-bit CRC over the first 127 bytes of the name, folded to lower case.
COMMON_API unsigned short __cdecl MakeID(char const* name);  // retail: MakeId
