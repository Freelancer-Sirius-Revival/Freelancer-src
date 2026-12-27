// FmtStr, the text of a string resource with values for its placeholders, and its packed form in
// packets and saves.
//
// Retail: Common.dll, class FmtStr.

#pragma once

#include "Common/Exports.h"
#include "Common/IDTypes.h"
#include "Math/Math3D.h"

#include <cstddef>

// A string resource id and a list of typed values. Each value gets the running number of its kind
// (m_ValueIndex, copied to Val::Flags); a placeholder of the text names the kind and the number.
struct FmtStr
{
    struct NavMarker;

    // One value of the list.
    struct COMMON_API Val
    {
        Val* Next;
        union
        {
            FmtStr* Subtree;    // TAG_FMT_STR, owned
            NavMarker* Marker;  // TAG_NAV_MARKER, owned
            // Every other tag: the id or the number.
            unsigned int Value;
        };
        unsigned short TypeTag; // a ValTag
        unsigned char Flags;

        Val(unsigned short type, void const* data, unsigned char flags);
        // From the packed form. outConsumed is the number of bytes read.
        Val(void const* src, int& outConsumed);
        explicit Val(void const* src);
        // A copy owns copies of the nested string and the marker.
        Val(const Val& other);
        ~Val();

        Val const& operator=(const Val& other);
        bool operator==(const Val& other) const;

        static void* operator new(size_t size);
        static void operator delete(void* ptr);

        unsigned int Flatten(void* dest, unsigned int maxSize) const;  // retail: flatten
        unsigned int GetFlattenedSize() const;  // retail: get_flattened_size

    private:
        friend struct FmtStr;
        int InitFromVoid(const void* src);
    };

    // A position in a system with a name. The packed form contains it as it is.
    struct NavMarker
    {
        StarSystemID SystemID;
        int TextIDs;
        Vector Position;
    };

    // The kind of a value.
    enum ValTag
    {
        TAG_FMT_STR = 0x21,       // '!' a nested FmtStr
        TAG_NAV_MARKER = 0x4E,    // 'N' a NavMarker
        TAG_SYSTEM = 0x53,       // 'S'
        TAG_BASE = 0x42,         // 'B'
        TAG_STRING = 0x73,       // 's' id of a string resource
        TAG_GOOD = 0x47,         // 'G'
        TAG_INT = 0x64,          // 'd'
        TAG_REP_INSTANCE = 0x52,  // 'R'
        TAG_REP_GROUP = 0x46,     // 'F'
        TAG_ZONE_ID = 0x5A,       // 'Z'
        TAG_SPACE_OBJ_ID = 0x4F,   // 'O'
        TAG_INSTALLATION = 0x49, // 'I'
        TAG_LOOT = 0x4C          // 'L'
    };
    // The kinds with a running number of their own (m_ValueIndex).
    enum ValueKind
    {
        KIND_NAV_MARKER = 0,
        KIND_SYSTEM = 1,
        KIND_BASE = 2,
        KIND_STRING = 3,
        KIND_GOOD = 4,
        KIND_UNUSED0D = 5,
        KIND_INT = 6,
        KIND_REP_INSTANCE = 7,
        KIND_REP_GROUP = 8,
        KIND_ZONE_ID = 9,
        KIND_SPACE_OBJ_ID = 10,
        KIND_FMT_STR = 11,

        KIND_INSTALLATION = 12,
        KIND_LOOT = 13,
        KIND_COUNT = 14
    };

private:
    Val* m_Head;
    unsigned int m_MadLibID;              // id of the string resource
    unsigned char m_ValueIndex[KIND_COUNT];

public:
    Val* GetHead() const { return m_Head; }
    unsigned int GetMadLibID() const { return m_MadLibID; }

    FmtStr()
        : m_Head(nullptr), m_MadLibID(0)
    {
        for (int index = 0; index < KIND_COUNT; ++index)
        {
            m_ValueIndex[index] = 0;
        }
    }
    COMMON_API FmtStr(const FmtStr& other);
    COMMON_API FmtStr(unsigned int madLibID, const Val* valueList);
    COMMON_API ~FmtStr();

    COMMON_API const FmtStr& operator=(const FmtStr& other);
    COMMON_API bool operator==(const FmtStr& other) const;

    COMMON_API void Destroy();  // retail: destroy

    // Back to the state of a new object.
    void Reset()
    {
        Destroy();
        m_MadLibID = 0;
        for (int index = 0; index < KIND_COUNT; ++index)
        {
            m_ValueIndex[index] = 0;
        }
    }

    COMMON_API void BeginMadLib(unsigned int id);  // retail: begin_mad_lib

    // Takes over the node.
    COMMON_API void Append(Val* node);  // retail: append
    COMMON_API void AppendFmtStr(const FmtStr& other);  // retail: append_fmt_str
    COMMON_API void AppendNavMarker(const NavMarker& marker);  // retail: append_nav_marker
    COMMON_API int AppendVoid(void const* data);  // retail: append_void

    COMMON_API void AppendBase(const UniverseBaseID& id);  // retail: append_base
    COMMON_API void AppendGood(const TradeGoodID& id);   // retail: append_good
    COMMON_API void AppendInstallation(int id);  // retail: append_installation
    COMMON_API void AppendInt(unsigned int value);  // retail: append_int
    COMMON_API void AppendLoot(int id);  // retail: append_loot
    COMMON_API void AppendRepGroup(const ReputationGroupID& id);  // retail: append_rep_group
    COMMON_API void AppendRepInstance(const int& id);  // retail: append_rep_instance
    COMMON_API void AppendSpaceobjID(const unsigned int& id);  // retail: append_spaceobj_id
    COMMON_API void AppendString(unsigned int id);  // retail: append_string
    COMMON_API void AppendSystem(const StarSystemID& id);  // retail: append_system
    COMMON_API void AppendZoneID(const SpaceZoneID& id);  // retail: append_zone_id

    COMMON_API int Flatten(void* dest, unsigned int maxSize) const;  // retail: flatten
    COMMON_API int Unflatten(void const* src, unsigned int size);  // retail: unflatten

    // The size of the text in the mission log block of a character file (CharacterFile.cpp).
    int MissionLogEntrySize() const;

    // The value of the kind code with the running number index, or null.
    Val const* FindVal(unsigned char index, unsigned short code) const;
    // Writes at most destChars characters with the terminator. Returns the number without the
    // terminator.
    // retail: sprintf
    int Sprintf(wchar_t* dest, int destChars) const;

private:
    // Replaces the values by copies of src.
    void CopyChain(Val const* src);

    void LinkTail(Val* node);
    void AppendValueNode(unsigned short tag, unsigned int value, ValueKind kind);
};
static_assert(sizeof(FmtStr::NavMarker) == 0x14, "FmtStr::NavMarker must be 0x14");
static_assert(offsetof(FmtStr::NavMarker, TextIDs) == 0x04, "FmtStr::NavMarker::TextIDs offset");
static_assert(offsetof(FmtStr::NavMarker, Position) == 0x08, "FmtStr::NavMarker::Position offset");

// The packed form of a FmtStr: this header, then NodeCount records of FmtValFlat.
#pragma pack(push, 1)
struct FmtStrFlat
{
    unsigned int MadLibID;     // +0x00
    unsigned short NodeCount;  // +0x04, the records follow at +0x06
};

// One value in packed form: 3 bytes of header, then the payload of the tag. A nested string takes
// the size of its own packed form, a marker 0x14 bytes, every other value 4 bytes.
struct FmtValFlat
{
    unsigned short TypeTag;  // +0x00
    unsigned char Flags;     // +0x02
    union
    {
        FmtStrFlat Subtree;       // +0x03 TAG_FMT_STR
        FmtStr::NavMarker Marker;  // +0x03 TAG_NAV_MARKER
        unsigned int Value;        // +0x03 every other tag
    };
};
#pragma pack(pop)
static_assert(offsetof(FmtStrFlat, NodeCount) == 0x04, "FFmtStrFlat::NodeCount offset");
static_assert(sizeof(FmtStrFlat) == 0x06, "FFmtStrFlat size");
static_assert(offsetof(FmtValFlat, Flags) == 0x02, "FFmtValFlat::Flags offset");
static_assert(offsetof(FmtValFlat, Value) == 0x03, "FFmtValFlat::Value offset");
static_assert(sizeof(FmtValFlat) == 0x17, "FFmtValFlat size (the TagNavMarker record)");

constexpr unsigned int FMT_VAL_HEADER_BYTES = offsetof(FmtValFlat, Value);
constexpr unsigned int FMT_VAL_SIMPLE_BYTES = FMT_VAL_HEADER_BYTES + sizeof(unsigned int);

// The deepest nesting that the packed form may have. Stock content nests one level.
const unsigned int FMT_STR_FLAT_MAX_DEPTH = 16;

// The bytes of the packed FmtStr at data. 0 when it does not fit in size bytes or nests deeper than
// depth levels. Used to check data from a packet before FmtStr::Unflatten reads it.
inline unsigned int FmtStrFlatSizeAt(unsigned char const* data, unsigned int size,
                                     unsigned int depth)
{
    if (size < sizeof(FmtStrFlat))
        return 0;
    unsigned short const nodeCount = reinterpret_cast<FmtStrFlat const*>(data)->NodeCount;
    unsigned int used = sizeof(FmtStrFlat);
    for (unsigned int index = 0; index < nodeCount; ++index)
    {
        if (size - used < FMT_VAL_HEADER_BYTES)
            return 0;
        unsigned short const tag = reinterpret_cast<FmtValFlat const*>(data + used)->TypeTag;
        unsigned int nodeSize = FMT_VAL_SIMPLE_BYTES;
        if (tag == FmtStr::TAG_NAV_MARKER)
        {
            nodeSize = sizeof(FmtValFlat);
        }
        else if (tag == FmtStr::TAG_FMT_STR)
        {
            if (depth == 0)
                return 0;
            unsigned int const nested =
                FmtStrFlatSizeAt(data + used + FMT_VAL_HEADER_BYTES,
                                 size - used - FMT_VAL_HEADER_BYTES, depth - 1);
            if (nested == 0)
                return 0;
            nodeSize = nested + FMT_VAL_HEADER_BYTES;
        }
        if (nodeSize > size - used)
            return 0;
        used += nodeSize;
    }
    return used;
}

inline unsigned int FmtStrFlatSize(void const* data, unsigned int size)
{
    return FmtStrFlatSizeAt(static_cast<unsigned char const*>(data), size, FMT_STR_FLAT_MAX_DEPTH);
}
