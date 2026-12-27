// FmtStr and its packed form, and the mission log data built from it.
//
// Retail: Common.dll.

#include "Common/FmtStr.h"
#include "Common/RichText.h"
#include "DACOM/DACOM.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <cwctype>
#include <map>
#include <string>
#include <deque>
#include <list>
#include <new>
#include <vector>
#include <windows.h>

void __cdecl AppendMissionLogData(FmtStr const* fmt, unsigned char*& buffer, int& offset, int maxSize)
{
    int result = fmt->Flatten(buffer, maxSize);
    offset += result;
    buffer += result;
}

void __cdecl ExtractMissionLogData(FmtStr* fmt, unsigned char*& buffer, int& remaining)
{
    // Data that does not fit in remaining or nests too deep gives an empty text and moves nothing.
    if (remaining <= 0 || FmtStrFlatSize(buffer, (unsigned int)remaining) == 0)
    {
        fmt->Unflatten(nullptr, 0);
        return;
    }
    int result = fmt->Unflatten(buffer, 0);
    remaining -= result;
    buffer += result;
}

// maxSize counts from the end of the header.
int __cdecl PackMissionLogData(int type, FmtStr const* fmt, unsigned char* buffer, int maxSize)
{
    MissionLogDataHeader* const header = reinterpret_cast<MissionLogDataHeader*>(buffer);
    header->Type = type;
    if (type == MISSION_LOG_DATA_EMPTY)
    {
        header->Count = 0;
        return sizeof(MissionLogDataHeader);
    }
    if (type == MISSION_LOG_DATA_ONE_FMTSTR)
    {
        header->Count = 1;
        int result = fmt->Flatten(buffer + sizeof(MissionLogDataHeader), maxSize);
        return result + (int)sizeof(MissionLogDataHeader);
    }
    return sizeof(MissionLogDataHeader);
}

// Retail: 0x0630d570
FmtStr::Val::Val(unsigned short type, void const* data, unsigned char flags)
{
    Next = nullptr;
    Value = (unsigned int)(std::uintptr_t)data;
    TypeTag = type;
    Flags = flags;
}

// Retail: 0x0630d660
FmtStr::Val::Val(void const* src, int& outConsumed)
{
    Next = nullptr;
    outConsumed = InitFromVoid(src);
}

// Retail: 0x0630d680
FmtStr::Val::Val(void const* src)
{
    Next = nullptr;
    InitFromVoid(src);
}

// Retail: 0x0630d6a0
FmtStr::Val::Val(const Val& other)
{
    *this = other;
}

// Retail: 0x0630d510
FmtStr::Val::~Val()
{
    if (TypeTag == FmtStr::TAG_FMT_STR)
        delete Subtree;
    else if (TypeTag == FmtStr::TAG_NAV_MARKER)
        delete Marker;
}

// Next is copied too. Nested strings and markers are copied.
// Retail: 0x0630d6c0
FmtStr::Val const& FmtStr::Val::operator=(const Val& other)
{
    Next = other.Next;
    Value = other.Value;
    TypeTag = other.TypeTag;
    Flags = other.Flags;

    if (TypeTag == FmtStr::TAG_FMT_STR && other.Subtree != nullptr)
        Subtree = new FmtStr(*other.Subtree);
    else if (TypeTag == FmtStr::TAG_NAV_MARKER && other.Marker != nullptr)
        Marker = new NavMarker(*other.Marker);
    return *this;
}

// Helpers local to this file.
namespace
{
    bool NavCoordinateNear(float a, float b)
    {
        double const delta = (double)a - (double)b;
        double const diff = delta * delta;
        return diff <= 0.01f;
    }
} // namespace

// Without Flags. Positions of markers may differ by 0.1 on each axis.
// Retail: 0x0630d770
bool FmtStr::Val::operator==(const Val& other) const
{
    if (TypeTag != other.TypeTag)
    {
        return false;
    }
    if (TypeTag == FmtStr::TAG_NAV_MARKER)
    {
        FmtStr::NavMarker const* const thisMarker = Marker;
        FmtStr::NavMarker const* const otherMarker = other.Marker;
        if (thisMarker->SystemID != otherMarker->SystemID ||
            thisMarker->TextIDs != otherMarker->TextIDs)
        {
            return false;
        }
        return NavCoordinateNear(thisMarker->Position.x, otherMarker->Position.x) &&
               NavCoordinateNear(thisMarker->Position.y, otherMarker->Position.y) &&
               NavCoordinateNear(thisMarker->Position.z, otherMarker->Position.z);
    }
    if (TypeTag != FmtStr::TAG_FMT_STR)
        return Value == other.Value;

    return *Subtree == *other.Subtree;
}

// Retail: 0x062fd560
void* FmtStr::Val::operator new(size_t size)
{
    return malloc(size);
}

// Retail: 0x062fd570
void FmtStr::Val::operator delete(void* ptr)
{
    free(ptr);
}

// Retail: 0x0630d5a0
int FmtStr::Val::InitFromVoid(const void* src)
{
    const FmtValFlat* rec = static_cast<const FmtValFlat*>(src);
    unsigned short tag = rec->TypeTag;
    TypeTag = tag;
    Flags = rec->Flags;

    if (tag == FmtStr::TAG_FMT_STR)
    {
        Subtree = new FmtStr();
        return Subtree->Unflatten((void*)&rec->Subtree, 0) + FMT_VAL_HEADER_BYTES;
    }
    if (tag == FmtStr::TAG_NAV_MARKER)
    {
        Marker = new NavMarker;
        std::memcpy(Marker, &rec->Marker, sizeof(NavMarker));
        return sizeof(FmtValFlat);
    }
    Value = rec->Value;
    return FMT_VAL_SIMPLE_BYTES;
}

// Retail: 0x0630d460
unsigned int FmtStr::Val::Flatten(void* dest, unsigned int maxSize) const
{
    FmtValFlat* const rec = static_cast<FmtValFlat*>(dest);
    rec->TypeTag = TypeTag;
    rec->Flags = Flags;

    if (TypeTag == FmtStr::TAG_FMT_STR)
        return Subtree->Flatten(&rec->Subtree, maxSize) + FMT_VAL_HEADER_BYTES;

    if (TypeTag == FmtStr::TAG_NAV_MARKER)
    {
        std::memcpy(&rec->Marker, Marker, sizeof(NavMarker));
        return sizeof(FmtValFlat);
    }
    rec->Value = Value;
    return FMT_VAL_SIMPLE_BYTES;
}

// Retail: 0x06263a20
unsigned int FmtStr::Val::GetFlattenedSize() const
{
    if (TypeTag != FmtStr::TAG_FMT_STR)
    {
        if (TypeTag == FmtStr::TAG_NAV_MARKER)
        {
            return sizeof(FmtValFlat);
        }
        return FMT_VAL_SIMPLE_BYTES;
    }
    unsigned int total = sizeof(FmtStrFlat);
    for (Val const* v = Subtree->m_Head; v != nullptr; v = v->Next)
    {
        total += v->GetFlattenedSize();
    }
    return total + FMT_VAL_HEADER_BYTES;
}

void FmtStr::LinkTail(Val* node)
{
    FmtStr::Val** link = &m_Head;
    while (*link != nullptr)
        link = &(*link)->Next;
    *link = node;
}

void FmtStr::AppendValueNode(unsigned short tag, unsigned int value, ValueKind kind)
{
    Val* const node = new Val(tag, nullptr, m_ValueIndex[kind]);
    node->Value = value;
    ++m_ValueIndex[kind];
    LinkTail(node);
}

// Retail: 0x0630de20
void FmtStr::CopyChain(Val const* src)
{
    Destroy();
    Val** link = &m_Head;
    for (Val const* source = src; source != nullptr; source = source->Next)
    {
        *link = new Val(*source);
        link = &(*link)->Next;
    }
}

// Retail: 0x0630e1f0
FmtStr::FmtStr(const FmtStr& other)
{
    m_Head = nullptr;
    *this = other;
}

// Retail: 0x0630e2d0
FmtStr::FmtStr(unsigned int madLibID, const Val* valueList)
{
    m_Head = nullptr;
    memset(m_ValueIndex, 0, sizeof(m_ValueIndex));
    m_MadLibID = madLibID;
    CopyChain(valueList);
}

// Retail: 0x0630e210
FmtStr::~FmtStr()
{
    Destroy();
}

// An assignment to itself changes nothing.
// Retail: 0x0630dda0
const FmtStr& FmtStr::operator=(const FmtStr& other)
{
    if (this != &other)
    {
        m_MadLibID = other.m_MadLibID;
        CopyChain(other.m_Head);
        memcpy(m_ValueIndex, other.m_ValueIndex, sizeof(m_ValueIndex));
    }
    return *this;
}

// Retail: 0x0630e110
bool FmtStr::operator==(const FmtStr& other) const
{
    if (m_MadLibID != other.m_MadLibID)
    {
        return false;
    }
    Val const* a = m_Head;
    Val const* b = other.m_Head;
    while (a != nullptr && b != nullptr)
    {
        if (!(*a == *b))
        {
            return false;
        }
        a = a->Next;
        b = b->Next;
    }
    return a == nullptr && b == nullptr;
}

// Retail: 0x0630e270
void FmtStr::Destroy()
{
    while (m_Head != nullptr)
    {
        Val* const next = m_Head->Next;
        delete m_Head;
        m_Head = next;
    }
}

// Retail: 0x06309b30
void FmtStr::BeginMadLib(unsigned int id)
{
    m_MadLibID = id;
}

// node can be the first of a chain. Null is ignored.
// Retail: 0x0630d850
void FmtStr::Append(Val* node)
{
    if (node == nullptr)
        return;
    LinkTail(node);
}

// Retail: 0x0630dc50
void FmtStr::AppendFmtStr(const FmtStr& other)
{
    LinkTail(new Val(TAG_FMT_STR, new FmtStr(other), m_ValueIndex[KIND_FMT_STR]));
    ++m_ValueIndex[KIND_FMT_STR];
}

// Retail: 0x0630d8e0
void FmtStr::AppendNavMarker(const NavMarker& marker)
{
    LinkTail(new Val(TAG_NAV_MARKER, new NavMarker(marker), m_ValueIndex[KIND_NAV_MARKER]));
    ++m_ValueIndex[KIND_NAV_MARKER];
}

// Reads one value in packed form. It keeps its running number, and the counter of its kind does not
// move. Returns the bytes read.
// Retail: 0x0630d870
int FmtStr::AppendVoid(void const* data)
{
    int consumed = 0;
    LinkTail(new Val(data, consumed));
    return consumed;
}

// Retail: 0x0630d980
void FmtStr::AppendSystem(const StarSystemID& id)
{
    AppendValueNode(FmtStr::TAG_SYSTEM, (unsigned int)id, KIND_SYSTEM);
}

// Retail: 0x0630d9d0
void FmtStr::AppendBase(const UniverseBaseID& id)
{
    AppendValueNode(FmtStr::TAG_BASE, (unsigned int)id, KIND_BASE);
}

// Retail: 0x0630da20
void FmtStr::AppendString(unsigned int id)
{
    AppendValueNode(FmtStr::TAG_STRING, id, KIND_STRING);
}

// Retail: 0x0630da70
void FmtStr::AppendGood(const TradeGoodID& id)
{
    AppendValueNode(FmtStr::TAG_GOOD, (unsigned int)id, KIND_GOOD);
}

// Retail: 0x0630dac0
void FmtStr::AppendInt(unsigned int value)
{
    AppendValueNode(FmtStr::TAG_INT, value, KIND_INT);
}

// Retail: 0x0630db10
void FmtStr::AppendRepInstance(const int& id)
{
    AppendValueNode(FmtStr::TAG_REP_INSTANCE, id, KIND_REP_INSTANCE);
}

// Retail: 0x0630db60
void FmtStr::AppendRepGroup(const ReputationGroupID& id)
{
    AppendValueNode(FmtStr::TAG_REP_GROUP, (unsigned int)id, KIND_REP_GROUP);
}

// Retail: 0x0630dbb0
void FmtStr::AppendZoneID(const SpaceZoneID& id)
{
    AppendValueNode(FmtStr::TAG_ZONE_ID, (unsigned int)id, KIND_ZONE_ID);
}

// Retail: 0x0630dc00
void FmtStr::AppendSpaceobjID(const unsigned int& id)
{
    AppendValueNode(FmtStr::TAG_SPACE_OBJ_ID, id, KIND_SPACE_OBJ_ID);
}

// Retail: 0x0630dd00
void FmtStr::AppendInstallation(int id)
{
    AppendValueNode(FmtStr::TAG_INSTALLATION, id, KIND_INSTALLATION);
}

// Retail: 0x0630dd50
void FmtStr::AppendLoot(int id)
{
    AppendValueNode(FmtStr::TAG_LOOT, id, KIND_LOOT);
}

// Does not check maxSize. GetFlattenedSize gives the size of a value.
// Retail: 0x0630df60
int FmtStr::Flatten(void* dest, unsigned int maxSize) const
{
    unsigned char* const base = static_cast<unsigned char*>(dest);
    FmtStrFlat* const header = static_cast<FmtStrFlat*>(dest);
    header->MadLibID = m_MadLibID;

    unsigned short nodeCount = 0;
    for (Val const* v = m_Head; v != nullptr; v = v->Next)
        nodeCount += 1;
    header->NodeCount = nodeCount;

    unsigned char* cursor = base + sizeof(FmtStrFlat);
    unsigned int remaining = maxSize - sizeof(FmtStrFlat);
    for (Val const* v = m_Head; v != nullptr; v = v->Next)
    {
        unsigned int const written = v->Flatten(cursor, remaining);
        cursor += written;
        remaining -= written;
    }
    return (int)(cursor - base);
}

// Does not check the data: use FmtStrFlatSize first. The counters of the kinds start at 0 again.
// Returns the bytes read.
// Retail: 0x0630e010
int FmtStr::Unflatten(void const* src, unsigned int size)
{
    (void)size;
    Destroy();
    m_MadLibID = 0;
    memset(m_ValueIndex, 0, sizeof(m_ValueIndex));
    if (src == nullptr)
        return 0;

    unsigned char const* const base = reinterpret_cast<unsigned char const*>(src);
    FmtStrFlat const* const header = static_cast<FmtStrFlat const*>(src);
    m_MadLibID = header->MadLibID;
    unsigned short const nodeCount = header->NodeCount;

    unsigned char const* cursor = base + sizeof(FmtStrFlat);
    Val** link = &m_Head;
    for (unsigned int index = 0; index < nodeCount; ++index)
    {
        int consumed = 0;
        *link = new Val(cursor, consumed);
        cursor += consumed;
        link = &(*link)->Next;
    }
    return (int)(cursor - base);
}
