// The ids of the game: hashes of nicknames and the numbers of objects.
//
// Retail: Common.dll, Common\FLIDMaker.cpp.

#pragma once

#include "Exports.h"
#include "IDTypes.h"

struct FlidCRCState;

class COMMON_API FLIDMaker  // retail: CFLIDMaker
{
public:
    // The top two bits tell the kind of the id.
    enum IDBits : unsigned int
    {
        ID_VALUE_MASK = 0x3fffffff,
        // Set in the hash of a nickname, not in the id of a new object.
        STATIC_ID_FLAG = 0x80000000u
    };

    static FLIDMaker* __cdecl GetInstance();
    static void __cdecl Shutdown();

    int Initialize();
    unsigned int CreateStaticID(const char* name);
    WorldObjectID AllocateObjectID();

    static FLIDMaker* s_TheMaker;  // retail: m_pTheMaker

protected:
    FLIDMaker();
    ~FLIDMaker();

private:
    FlidCRCState* m_CRCState;
    unsigned int m_NextDynamicID;
};

// False when only the bits of the kind are set.
inline bool IsSetID(unsigned int id)
{
    return (id & FLIDMaker::ID_VALUE_MASK) != 0;
}

inline bool IsSetID(StarSystemID id) { return IsSetID((unsigned int)id); }
inline bool IsSetID(GameClientID id) { return IsSetID((unsigned int)id); }
inline bool IsSetID(WorldObjectID id) { return IsSetID((unsigned int)id); }
inline bool IsSetID(UniverseBaseID id) { return IsSetID((unsigned int)id); }
inline bool IsSetID(BaseRoomID id) { return IsSetID((unsigned int)id); }
inline bool IsSetID(GameArchetypeID id) { return IsSetID((unsigned int)id); }
inline bool IsSetID(TradeGoodID id) { return IsSetID((unsigned int)id); }
inline bool IsSetID(SpaceZoneID id) { return IsSetID((unsigned int)id); }
inline bool IsSetID(VoiceProfileID id) { return IsSetID((unsigned int)id); }
inline bool IsSetID(VoiceLineID id) { return IsSetID((unsigned int)id); }
inline bool IsSetID(ContentControllerID id) { return IsSetID((unsigned int)id); }

COMMON_API unsigned int __cdecl CreateID(const char* name);

// As CreateID, and keeps the name for the log. Not for names that a player enters.
COMMON_API unsigned int __cdecl CreateNicknameID(const char* name);
// Valid for four calls on the calling thread.
COMMON_API const char* __cdecl FormatLogID(unsigned int id, bool hex = false);

// The id of a nickname. It does not keep the name: GetString returns the id as hexadecimal number.
struct IDString  // retail: ID_String
{
public:
    unsigned int ID;

    COMMON_API void Clear();  // retail: clear
    COMMON_API bool IsEmpty() const;
    COMMON_API const char* GetString() const;  // retail: get_string
    const char* GetLogString() const { return FormatLogID(ID, true); }
};

// The hash of "<base id in hexadecimal>_<name>".
COMMON_API BaseRoomID __cdecl MakeLocationID(UniverseBaseID baseID, const char* name);
// A 16-bit hash of the first 127 characters, without case.
COMMON_API unsigned short __cdecl MakeID(const char* name);  // retail: MakeId
