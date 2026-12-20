// FmtStr, the formatted string made of a string id and its values, FmtStr::Val, and the mission
// log pack helpers.
//
// A FmtStr holds a string resource id plus typed values (numbers, strings, nav markers) that fill
// the placeholders of the resource text; AppendMissionLogData, ExtractMissionLogData and
// PackMissionLogData serialise one into the mission log buffer. Declared in RichText.h.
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

// Constants local to this file.
namespace
{
    // The wire form of a node (FmtValFlat): its header (tag and flags), and the size of a node
    // with a dword value.
    const unsigned int FMT_VAL_HEADER_BYTES = offsetof(FmtValFlat, Value);
    const unsigned int FMT_VAL_SIMPLE_BYTES = FMT_VAL_HEADER_BYTES + sizeof(unsigned int);

    // PackMissionLogData's type (MissionLogDataHeader::Type): no record, or one FmtStr.
    const int MISSION_LOG_DATA_EMPTY = 0;
    const int MISSION_LOG_DATA_ONE_FMTSTR = 1;
} // namespace


// Advances both the buffer pointer and the byte offset by the size of one entry.
void __cdecl AppendMissionLogData(FmtStr const* fmt, unsigned char*& buffer, int& offset, int maxSize)
{
    int result = fmt->Flatten(buffer, maxSize);
    offset += result;
    buffer += result;
}

// A complete entry advances the cursor. An invalid one clears the destination.
void __cdecl ExtractMissionLogData(FmtStr* fmt, unsigned char*& buffer, int& remaining)
{
    // Decomp-only: fmt is emptied (as Unflatten of nothing does) and nothing moves when the
    // entry does not fit in remaining or nests deeper than 16 levels. The original read on past
    // remaining.
    if (remaining <= 0 || FmtStrFlatSize(buffer, (unsigned int)remaining) == 0)
    {
        fmt->Unflatten(nullptr, 0);
        return;
    }
    int result = fmt->Unflatten(buffer, 0);
    remaining -= result;
    buffer += result;
}

// MISSION_LOG_DATA_ONE_FMTSTR adds one entry after the header and passes the full buffer size
// to Flatten.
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

// ============================================================================
// FmtStr -- linked-list formatted string.
// ============================================================================

// Retail: 0x0630d570
FmtStr::Val::Val(unsigned short type, void* data, unsigned char flags)
{
    // The exported signature takes the payload as void*; the value is stored as-is, whatever
    // the tag.
    Next = nullptr;
    Value = (unsigned int)(std::uintptr_t)data;
    TypeTag = type;
    Flags = flags;
}

// Retail: 0x0630d660
FmtStr::Val::Val(void const* src, int& outConsumed)
{
    // From a serialized Val, reporting the bytes consumed.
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
    // Forwards to operator=, which deep-copies the TAG_FMT_STR and TAG_NAV_MARKER payloads.
    *this = other;
}

// Retail: 0x0630d510
FmtStr::Val::~Val()
{
    // TAG_FMT_STR: delete each child, clear the subtree's head, delete the subtree.
    // TAG_NAV_MARKER: delete the block.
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
            // ~FmtStr on the emptied subtree does nothing.
            delete Subtree;
        }
    }
    else if (TypeTag == FmtStr::TAG_NAV_MARKER)
    {
        // No store afterwards.
        delete Marker;
    }
}

// Next, TypeTag and Flags are copied shallowly; TAG_FMT_STR and TAG_NAV_MARKER payloads get
// a fresh deep copy, as CopyChain does. No self-assignment guard.
// Retail: 0x0630d6c0
FmtStr::Val const& FmtStr::Val::operator=(const Val& other)
{
    Next = other.Next;
    Value = other.Value; // the raw payload dword, whatever the tag
    TypeTag = other.TypeTag;
    Flags = other.Flags;

    if (TypeTag == FmtStr::TAG_FMT_STR)
    {
        // VC6 operator new returns null on failure (hence nothrow); a null subtree skips the
        // copy.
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
    // One nav-marker coordinate pair within the epsilon: the square of the difference stays
    // unrounded (x87) against 0.01f; NaN is unequal.
    bool NavCoordinateNear(float a, float b)
    {
        double const delta = (double)a - (double)b;
        double const diff = delta * delta;
        return diff <= 0.01f;
    }
} // namespace

// Compares the tag and payload, ignoring Flags. Marker positions allow a tolerance per axis.
// Retail: 0x0630d770
bool FmtStr::Val::operator==(const Val& other) const
{
    if (TypeTag != other.TypeTag)
    {
        return false;
    }
    if (TypeTag == FmtStr::TAG_NAV_MARKER)
    {
        // SystemID and TextIDs compare as integers, the position x, y, z with a float
        // epsilon. Neither payload is null-tested.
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

    // m_MadLibID first, then both child lists. Neither subtree is null-tested.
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

// Reads a single tagged value and returns its byte count, including any nested values.
// Retail: 0x0630d5a0
int FmtStr::Val::InitFromVoid(const void* src)
{
    const FmtValFlat* rec = static_cast<const FmtValFlat*>(src);
    unsigned short tag = rec->TypeTag;
    TypeTag = tag;
    Flags = rec->Flags;

    if (tag == FmtStr::TAG_FMT_STR)
    {
        // A nested subtree: the bytes Unflatten consumed plus this node's header.
        FmtStr* sub = new (std::nothrow) FmtStr();
        Subtree = sub;
        if (sub == nullptr)
        {
            // With the address space exhausted the node keeps a null subtree, as in
            // AppendFmtStr; a scratch subtree measures the bytes to skip.
            FmtStr scratch;
            return scratch.Unflatten((void*)&rec->Subtree, 0) + FMT_VAL_HEADER_BYTES;
        }
        int const consumed = sub->Unflatten((void*)&rec->Subtree, 0);
        return consumed + FMT_VAL_HEADER_BYTES;
    }
    if (tag == FmtStr::TAG_NAV_MARKER)
    {
        // Data block: 5 dwords. With the address space exhausted the node keeps a null
        // block, as in AppendNavMarker.
        NavMarker* block = new (std::nothrow) NavMarker;
        if (block != nullptr)
        {
            const unsigned int* srcBlock = rec->Marker.Data;
            for (int i = 0; i < 5; i++)
            {
                block->Data[i] = srcBlock[i];
            }
        }
        Marker = block;
        return sizeof(FmtValFlat);
    }
    Value = rec->Value;
    return FMT_VAL_SIMPLE_BYTES;
}

// Writes one tagged value. Nested children start after both headers.
// Retail: 0x0630d460
unsigned int FmtStr::Val::Flatten(void* dest, unsigned int maxSize) const
{
    unsigned char* p = static_cast<unsigned char*>(dest);
    FmtValFlat* const rec = static_cast<FmtValFlat*>(dest);
    rec->TypeTag = TypeTag;
    rec->Flags = Flags;

    if (TypeTag == FmtStr::TAG_FMT_STR)
    {
        // A 9-byte header (tag, flags, the subtree's m_MadLibID, child count), then the children;
        // the result is the bytes written. The subtree is not null-tested.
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
        // Copy 5 dwords from Data block
        unsigned int const* srcBlock = Marker->Data;
        unsigned int* destBlock = rec->Marker.Data;
        for (int i = 0; i < 5; i++)
        {
            destBlock[i] = srcBlock[i];
        }
        return sizeof(FmtValFlat);
    }
    rec->Value = Value;
    return FMT_VAL_SIMPLE_BYTES;
}

// Includes both the tag header and the full payload of any nested string.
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
    // A nested subtree, not null-tested.
    unsigned int total = sizeof(FmtStrFlat);
    for (Val* v = Subtree->m_Head; v != nullptr; v = v->Next)
    {
        total += v->GetFlattenedSize();
    }
    return total + FMT_VAL_HEADER_BYTES;
}

// The tail link every Append* inlines: walk to the last node and store the new one there,
// or into m_Head when the list is empty.
void FmtStr::LinkTail(Val* node)
{
    FmtStr::Val** link = &m_Head;
    while (*link != nullptr)
        link = &(*link)->Next;
    *link = node;
}

// The simple Append* bodies (AppendSystem ... AppendLoot): a malloc'd node;
// when that fails nothing happens (the counter does not move either). Otherwise Flags = the
// kind's counter (post-incremented), and the node goes to the tail.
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

// Shared by operator= and the (id, list) constructor: free this chain, then copy src node by
// node. TAG_NAV_MARKER gets a fresh copy of the block, TAG_FMT_STR a new FmtStr (null on
// failure, else operator=). A payload whose allocation failed stays null, and a null
// source payload is not copied. A failed node malloc ends the chain at the nodes copied so
// far.
// Retail: 0x0630de20
void FmtStr::CopyChain(Val const* src)
{
    Destroy();
    FmtStr::Val** link = &m_Head;
    for (FmtStr::Val const* cur = src; cur != nullptr; cur = cur->Next)
    {
        FmtStr::Val* const node = static_cast<FmtStr::Val*>(malloc(sizeof(FmtStr::Val)));
        *link = node;
        // With the address space exhausted the copy ends here; the link stored above is null.
        if (node == nullptr)
            return;
        node->Next = cur->Next;
        node->Value = cur->Value; // the raw payload slot, whatever the tag
        node->TypeTag = cur->TypeTag;
        node->Flags = cur->Flags;
        if (node->TypeTag == FmtStr::TAG_FMT_STR)
        {
            // A null subtree (VC6 new, hence nothrow) skips the copy.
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

// FmtStr::FmtStr() is inline in FmtStr.h and not exported -- see the note on the struct.

// Retail: 0x0630e1f0
FmtStr::FmtStr(const FmtStr& other)
{
    // operator= sets every member; CopyChain frees the old chain from m_Head.
    m_Head = nullptr;
    *this = other;
}

// Retail: 0x0630e2d0
FmtStr::FmtStr(unsigned int madLibID, const Val* valueList)
{
    // The mad-lib id and the head of a node chain to deep-copy.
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

// The id, a deep copy of the chain, then all fourteen counters. Returns a const reference.
// Decomp-only: self-assignment keeps the chain. The original freed the chain it was about to
// copy.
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
    // m_MadLibID first, then the node lists.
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

// Only the node chain goes; the counters and the mad-lib id stay.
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

// Retail: 0x062a8920
void FmtStr::EndMadLib()
{
    // Does nothing.
}

// Takes ownership of an already-built node; a null node is ignored.
// node->Next is not touched, so a chain is appended whole.
// Retail: 0x0630d850
void FmtStr::Append(Val* node)
{
    if (node == nullptr)
        return;
    LinkTail(node);
}

// TAG_FMT_STR, a nested subtree, with its own counter (KIND_FMT_STR). A failed malloc does
// nothing; a null subtree (VC6 new) still appends the node with a null payload.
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

// A failed malloc does nothing; the payload block is null-tested here (on failure the node
// keeps a null payload).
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

// A node straight from a serialized Val, so the flags come from the source and no counter
// moves. Returns the bytes consumed. A failed malloc returns the data pointer itself.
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
    // An IDS id.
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
    // Signed, unlike its group sibling.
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

// Writes the entire chain recursively. The caller must ensure it fits.
// Retail: 0x0630df60
int FmtStr::Flatten(void* dest, unsigned int maxSize) const
{
    // The wire header is {mad-lib id : dword, node count : word}.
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
            // The nested flatten gets the same (not reduced) budget; its byte count plus the
            // node's header is this node's size. The subtree is not null-tested.
            written = v->Subtree->Flatten(&rec->Subtree, remaining) + FMT_VAL_HEADER_BYTES;

        }
        else if (v->TypeTag == FmtStr::TAG_NAV_MARKER)
        {
            rec->Marker = *v->Marker;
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

// The inverse of Flatten. Returns the bytes consumed. The whole object (head,
// id and all fourteen counters) is zeroed before the null test, and the wire format never
// carries the counters, so they end up zero.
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
        // With the address space exhausted the chain ends at the nodes read so far.
        if (node == nullptr)
            break;
        node->Next = nullptr;
        cursor += node->InitFromVoid(cursor);
        *link = node;
        link = &node->Next;
    }
    return (int)(cursor - base);
}
