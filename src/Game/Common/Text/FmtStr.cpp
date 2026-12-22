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
FmtStr::Val::Val(unsigned short type, void* data, unsigned char flags)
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
    {
        if (Subtree != nullptr)
        {
            Val* child = Subtree->m_Head;
            while (child != nullptr)
            {
                Val* nextChild = child->Next;
                delete child;
                child = nextChild;
            }
            Subtree->m_Head = nullptr;
            delete Subtree;
        }
    }
    else if (TypeTag == FmtStr::TAG_NAV_MARKER)
    {
        delete Marker;
    }
}

// Next is copied too. Nested strings and markers are copied.
// Retail: 0x0630d6c0
FmtStr::Val const& FmtStr::Val::operator=(const Val& other)
{
    Next = other.Next;
    Value = other.Value;
    TypeTag = other.TypeTag;
    Flags = other.Flags;

    if (TypeTag == FmtStr::TAG_FMT_STR)
    {
        FmtStr* const newSub = new (std::nothrow) FmtStr();
        if (newSub != nullptr)
            *newSub = *other.Subtree;
        Subtree = newSub;
    }
    else if (TypeTag == FmtStr::TAG_NAV_MARKER)
    {
        NavMarker* const newBlock = new (std::nothrow) NavMarker;
        *newBlock = *other.Marker;
        Marker = newBlock;
    }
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

    FmtStr const* thisSub = Subtree;
    FmtStr const* otherSub = other.Subtree;
    if (thisSub->m_MadLibID != otherSub->m_MadLibID)
    {
        return false;
    }
    Val* a = thisSub->m_Head;
    Val* b = otherSub->m_Head;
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
        FmtStr* sub = new (std::nothrow) FmtStr();
        Subtree = sub;
        if (sub == nullptr)
        {
            FmtStr scratch;
            return scratch.Unflatten((void*)&rec->Subtree, 0) + FMT_VAL_HEADER_BYTES;
        }
        int const consumed = sub->Unflatten((void*)&rec->Subtree, 0);
        return consumed + FMT_VAL_HEADER_BYTES;
    }
    if (tag == FmtStr::TAG_NAV_MARKER)
    {
        NavMarker* block = new (std::nothrow) NavMarker;
        if (block != nullptr)
            std::memcpy(block, &rec->Marker, sizeof(NavMarker));
        Marker = block;
        return sizeof(FmtValFlat);
    }
    Value = rec->Value;
    return FMT_VAL_SIMPLE_BYTES;
}

// Retail: 0x0630d460
unsigned int FmtStr::Val::Flatten(void* dest, unsigned int maxSize) const
{
    unsigned char* p = static_cast<unsigned char*>(dest);
    FmtValFlat* const rec = static_cast<FmtValFlat*>(dest);
    rec->TypeTag = TypeTag;
    rec->Flags = Flags;

    if (TypeTag == FmtStr::TAG_FMT_STR)
    {
        FmtStr const* sub = Subtree;
        rec->Subtree.MadLibID = sub->m_MadLibID;
        unsigned int nodeCount = 0;
        for (Val* v = sub->m_Head; v != nullptr; v = v->Next)
        {
            nodeCount++;
        }
        unsigned short childCount = (unsigned short)nodeCount;
        rec->Subtree.NodeCount = childCount;
        unsigned char* cur = p + FMT_VAL_HEADER_BYTES + sizeof(FmtStrFlat);
        unsigned int remaining = maxSize - sizeof(FmtStrFlat);
        for (Val* v = sub->m_Head; v != nullptr; v = v->Next)
        {
            unsigned int written = v->Flatten(cur, remaining);
            cur += written;
            remaining -= written;
        }
        return (unsigned int)(cur - p);
    }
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
    for (Val* v = Subtree->m_Head; v != nullptr; v = v->Next)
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
    unsigned char& counter = m_ValueIndex[kind];
    FmtStr::Val* const node = static_cast<FmtStr::Val*>(malloc(sizeof(FmtStr::Val)));
    if (node == nullptr)
        return;
    node->Flags = counter;
    ++counter;
    node->Value = value;
    node->Next = nullptr;
    node->TypeTag = tag;
    LinkTail(node);
}

// Retail: 0x0630de20
void FmtStr::CopyChain(Val const* src)
{
    Destroy();
    FmtStr::Val** link = &m_Head;
    for (FmtStr::Val const* cur = src; cur != nullptr; cur = cur->Next)
    {
        FmtStr::Val* const node = static_cast<FmtStr::Val*>(malloc(sizeof(FmtStr::Val)));
        *link = node;
        if (node == nullptr)
            return;
        node->Next = cur->Next;
        node->Value = cur->Value;
        node->TypeTag = cur->TypeTag;
        node->Flags = cur->Flags;
        if (node->TypeTag == FmtStr::TAG_FMT_STR)
        {
            FmtStr* const sub = new (std::nothrow) FmtStr();
            if (sub != nullptr && cur->Subtree != nullptr)
                *sub = *cur->Subtree;
            node->Subtree = sub;
        }
        else if (node->TypeTag == FmtStr::TAG_NAV_MARKER)
        {
            FmtStr::NavMarker* block = nullptr;
            if (cur->Marker != nullptr)
                block = new (std::nothrow) FmtStr::NavMarker;
            if (block != nullptr)
                *block = *cur->Marker;
            node->Marker = block;
        }
        link = &node->Next;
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
    Val* a = m_Head;
    Val* b = other.m_Head;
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
    Val* current = m_Head;
    while (current != nullptr)
    {
        Val* next = current->Next;
        if (current->TypeTag == FmtStr::TAG_FMT_STR && current->Subtree != nullptr)
        {
            FmtStr* subTree = current->Subtree;
            subTree->Destroy();
            delete subTree;
        }
        else if (current->TypeTag == FmtStr::TAG_NAV_MARKER)
        {
            delete current->Marker;
        }
        free(current);
        current = next;
    }
    m_Head = nullptr;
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
    Val* const node = static_cast<Val*>(malloc(sizeof(Val)));
    if (node == nullptr)
        return;
    FmtStr* const sub = new (std::nothrow) FmtStr();
    if (sub != nullptr)
        *sub = other;
    node->Flags = m_ValueIndex[KIND_FMT_STR];
    ++m_ValueIndex[KIND_FMT_STR];
    node->Subtree = sub;
    node->Next = nullptr;
    node->TypeTag = FmtStr::TAG_FMT_STR;
    LinkTail(node);
}

// Retail: 0x0630d8e0
void FmtStr::AppendNavMarker(const NavMarker& marker)
{
    Val* const node = static_cast<Val*>(malloc(sizeof(Val)));
    if (node == nullptr)
        return;
    NavMarker* const block = new (std::nothrow) NavMarker;
    if (block != nullptr)
        *block = marker;
    node->Flags = m_ValueIndex[KIND_NAV_MARKER];
    ++m_ValueIndex[KIND_NAV_MARKER];
    node->Next = nullptr;
    node->Marker = block;
    node->TypeTag = FmtStr::TAG_NAV_MARKER;
    LinkTail(node);
}

// Reads one value in packed form. It keeps its running number, and the counter of its kind does not
// move. Returns the bytes read.
// Retail: 0x0630d870
int FmtStr::AppendVoid(void* data)
{
    Val* const node = static_cast<Val*>(malloc(sizeof(Val)));
    if (node == nullptr)
        return (int)(std::uintptr_t)data;
    node->Next = nullptr;
    int const consumed = node->InitFromVoid(data);
    LinkTail(node);
    return consumed;
}

// Retail: 0x0630d980
void FmtStr::AppendSystem(const unsigned int& id)
{
    AppendValueNode(FmtStr::TAG_SYSTEM, id, KIND_SYSTEM);
}

// Retail: 0x0630d9d0
void FmtStr::AppendBase(const unsigned int& id)
{
    AppendValueNode(FmtStr::TAG_BASE, id, KIND_BASE);
}

// Retail: 0x0630da20
void FmtStr::AppendString(unsigned int id)
{
    AppendValueNode(FmtStr::TAG_STRING, id, KIND_STRING);
}

// Retail: 0x0630da70
void FmtStr::AppendGood(const unsigned int& id)
{
    AppendValueNode(FmtStr::TAG_GOOD, id, KIND_GOOD);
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
void FmtStr::AppendRepGroup(const unsigned int& id)
{
    AppendValueNode(FmtStr::TAG_REP_GROUP, id, KIND_REP_GROUP);
}

// Retail: 0x0630dbb0
void FmtStr::AppendZoneID(const unsigned int& id)
{
    AppendValueNode(FmtStr::TAG_ZONE_ID, id, KIND_ZONE_ID);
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
        FmtValFlat* const rec = reinterpret_cast<FmtValFlat*>(cursor);
        rec->TypeTag = v->TypeTag;
        rec->Flags = v->Flags;

        unsigned int written;
        if (v->TypeTag == FmtStr::TAG_FMT_STR)
        {
            written = v->Subtree->Flatten(&rec->Subtree, remaining) + FMT_VAL_HEADER_BYTES;

        }
        else if (v->TypeTag == FmtStr::TAG_NAV_MARKER)
        {
            std::memcpy(&rec->Marker, v->Marker, sizeof(NavMarker));
            written = sizeof(FmtValFlat);
        }
        else
        {
            rec->Value = v->Value;
            written = FMT_VAL_SIMPLE_BYTES;
        }
        cursor += written;
        remaining -= written;
    }
    return (int)(cursor - base);
}

// Does not check the data: use FmtStrFlatSize first. The counters of the kinds start at 0 again.
// Returns the bytes read.
// Retail: 0x0630e010
int FmtStr::Unflatten(void* src, unsigned int size)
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
        Val* const node = static_cast<Val*>(malloc(sizeof(Val)));
        if (node == nullptr)
            break;
        node->Next = nullptr;
        cursor += node->InitFromVoid(cursor);
        *link = node;
        link = &node->Next;
    }
    return (int)(cursor - base);
}
