// The container serializer: builds, copies and frees the std::list-shaped containers (equipment
// handles and collision-group lists) that seven packet types carry in their payload. The
// layouts are documented at the top of Containers.h. The FmtStr flatten helpers are at the end.
//
// Retail: rpclocal.dll.

#include "Containers.h"
#include "Payloads.h"
#include "ContainersInternal.h"

// EquipDesc::IsInternal and MakeInternal are the hardpoint gate on both sides of the wire.
#include "Common/CmnMisc.h"
#include "PacketClasses.h"
#include "Decomp/BitCast.h"

#include <cstddef>
#include <cstring>
#include <map>
#include <new>
#include <string>

// Ownership, as retail has it:
//   * the equipment handle (the payload of the four EQUIPMENT/CARGO types) owns its
//     list header, its dummy node, every node, every record and every hardpoint
//     string that hangs off a record;
//   * the collision-group list header IS the payload, and owns its dummy node and every
//     node;
//   * the EquipDescList and std::vector<EquipDesc> the receivers build are stack
//     temporaries that die with the call.
//
// Retail's per-type packet classes do the allocation and the teardown in their own
// constructor/destructor, and so does this decomp (PacketClasses.h); what is left
// here are the list and handle primitives those bodies and the codecs share.

// ===========================================================================
// Small helpers. Retail calls MSVCRT's VC6 operator new, which returns NULL on failure, and
// operator delete directly. The decomp uses std::nothrow and tests every result: a block that
// cannot be allocated (memory exhausted) leaves its element out or makes the function report
// the failure, as each function's comment says.
// ===========================================================================

// Helpers local to this file.
namespace
{
    // Retail's inline strlen, with no null test in front.
    unsigned int RPCContainerStringLength(const char* text) {
        unsigned int length = 0;
        while (text[length] != '\0') {
            ++length;
        }
        return length;
    }

    // new(sizeWithNul), then retail's byte loop, bounded by the terminator, not by the size it
    // allocated. Null when the block cannot be allocated (memory exhausted).
    char* RPCContainerCopyString(const char* text, unsigned int sizeWithNul) {
        char* block = static_cast<char*>(::operator new(sizeWithNul, std::nothrow));
        if (block == nullptr) {
            return nullptr;
        }
        char* out = block;
        char byte;
        do {
            byte = *text;
            ++text;
            *out = byte;
            ++out;
        } while (byte != '\0');
        return block;
    }

    void RPCContainerFreeRecord(RPCEquipWireRecord* record) {
        // One record of RPCEquipWireHandle::Destroy. The HardpointSize field is NOT consulted.
        if (record == nullptr) {
            return;
        }
        if (record->Hardpoint != nullptr) {
            ::operator delete(record->Hardpoint);
        }
        ::operator delete(record);
    }
} // namespace

// Retail: 0x06d913e0
RPCEquipWireListHeader* RPCEquipWireHandle::GetList() const {
    return m_List;
}

// ===========================================================================
// push_back. When the handle is still null it first builds the list (header and self-linked
// dummy node), then links a new node in front of the dummy.
// ===========================================================================
// The "build the list" half. Retail inlines it twice, identically: in push_back and in the
// deep copy. A null header is stored into the handle all the same before the caller bails out
// on it; when the dummy cannot be allocated (memory exhausted) the header is freed and the
// handle stays without a list.
RPCEquipWireListHeader* RPCEquipWireHandle::BuildList() {
    RPCEquipWireListHeader* header =
        static_cast<RPCEquipWireListHeader*>(::operator new(sizeof(RPCEquipWireListHeader),
                                                             std::nothrow));
    if (header != nullptr) {
        // Allocator is the list's (empty) allocator object: retail copies one byte of an
        // allocator temporary that holds no value.
        header->Allocator = 0;
        RPCEquipWireNode* dummy =
            static_cast<RPCEquipWireNode*>(::operator new(sizeof(RPCEquipWireNode),
                                                           std::nothrow));
        if (dummy == nullptr) {
            ::operator delete(header);
            m_List = nullptr;
            return nullptr;
        }
        dummy->Next = dummy;
        dummy->Prev = dummy;
        dummy->Value = nullptr;   // never written by retail; the dummy's value is never read
        header->Head = dummy;
        header->Size = 0;
    }
    m_List = header;
    return header;
}

// Helpers local to this file.
namespace
{
    // The common half of push_back, which the deep copy also inlines. False when the node
    // cannot be allocated (memory exhausted); the record is then not linked.
    bool RPCEquipHandleLinkBack(RPCEquipWireListHeader* header, RPCEquipWireRecord* record) {
        RPCEquipWireNode* dummy = header->Head;
        RPCEquipWireNode* tail = dummy->Prev;
        RPCEquipWireNode* node =
            static_cast<RPCEquipWireNode*>(::operator new(sizeof(RPCEquipWireNode), std::nothrow));
        if (node == nullptr) {
            return false;
        }
        node->Next = dummy;
        // As in the original: when the dummy's prev is still null the new node becomes its own
        // predecessor. The dummy is always self-linked, so this never fires; reproduced anyway.
        if (tail == nullptr) {
            tail = node;
        }
        node->Prev = tail;
        dummy->Prev = node;
        node->Prev->Next = node;
        node->Value = record;
        ++header->Size;
        return true;
    }
} // namespace

// Takes ownership of the record only when it can link the new node.
// Retail: 0x06d91580
bool RPCEquipWireHandle::PushBack(RPCEquipWireRecord* record) {
    if (m_List == nullptr && BuildList() == nullptr) {
        return false;
    }
    return RPCEquipHandleLinkBack(m_List, record);
}

// ===========================================================================
// The handle's destructor
// ===========================================================================
// Retail: 0x06d91340
void RPCEquipWireHandle::Destroy() {
    // The handle itself is not tested.
    if (m_List == nullptr) {
        return;
    }
    // Phase 1: free the records, leaving the chain intact. The loop bound re-reads
    // the handle's dummy every round.
    for (RPCEquipWireNode* node = m_List->Head->Next; node != m_List->Head;
         node = node->Next) {
        RPCContainerFreeRecord(node->Value);
    }
    // Phase 2: the handle is re-read and re-tested, then every node is
    // unlinked and freed with the size decremented as retail does, then the dummy.
    RPCEquipWireListHeader* header = m_List;
    if (header == nullptr) {
        return;
    }
    RPCEquipWireNode* dummy = header->Head;
    RPCEquipWireNode* node = dummy->Next;
    while (node != dummy) {
        RPCEquipWireNode* next = node->Next;
        node->Prev->Next = node->Next;
        node->Next->Prev = node->Prev;
        ::operator delete(node);
        --header->Size;
        node = next;
    }
    ::operator delete(dummy);
    header->Head = nullptr;
    header->Size = 0;
    ::operator delete(header);
    // Retail leaves the caller's handle pointing at the freed header; the decomp nulls it. The
    // release runs on the receiver statics, whose handle is filled again by the next packet
    // before anything reads it.
    m_List = nullptr;
}

// Retail runs Destroy on every handle object on both the normal and the unwind path.
__declspec(dllexport) RPCEquipWireHandle::~RPCEquipWireHandle() {
    Destroy();
}

// ===========================================================================
// Deep copy, `this` = the destination handle, argument = the source.
//
// Retail bails out at once when the SOURCE has no list, lazily builds the destination list,
// then per source node allocates a fresh record (a null one skips the node), copies the
// scalar fields -- including Mission -- and, when HardpointSize is non-zero, copies
// the name up to its NUL.
// ===========================================================================
// Retail: 0x06d913f0
bool RPCEquipWireHandle::Copy(const RPCEquipWireHandle* source) {
    if (source->m_List == nullptr) {
        return true;
    }
    if (m_List == nullptr && BuildList() == nullptr) {
        return false;
    }
    bool complete = true;
    // The loop bound re-reads the source's dummy every round.
    for (const RPCEquipWireNode* node = source->m_List->Head->Next; node != source->m_List->Head;
         node = node->Next) {
        const RPCEquipWireRecord* from = node->Value;
        RPCEquipWireRecord* to =
            static_cast<RPCEquipWireRecord*>(::operator new(sizeof(RPCEquipWireRecord),
                                                             std::nothrow));
        if (to == nullptr) {
            complete = false;
            continue;
        }
        RPCContainerInitRecord(to);
        to->HardpointSize = from->HardpointSize;
        to->ArchID = from->ArchID;
        to->Health = from->Health;
        to->Count = from->Count;
        to->ID = from->ID;
        to->Equipped = from->Equipped;
        to->Mission = from->Mission;
        if (to->HardpointSize != 0) {
            to->Hardpoint = RPCContainerCopyString(from->Hardpoint, to->HardpointSize);
        }
        // A mounted item whose hardpoint cannot be copied would read as internal: it is left
        // out, as is a record whose node cannot be allocated.
        if ((to->HardpointSize != 0 && to->Hardpoint == nullptr) ||
            !RPCEquipHandleLinkBack(m_List, to)) {
            RPCContainerFreeRecord(to);
            complete = false;
        }
    }
    return complete;
}

// The payload's four bytes hold a POINTER to the handle, not the handle itself: retail
// allocates the handle with operator new(4), stores its address in the payload and hands THAT
// address to RPCEquipWireHandle::Copy as the destination. The receiver reads the same dword
// back and passes it as the SOURCE (ExtractEquipHandle). Both indirections are reproduced.
// Retail: 0x06d8fa90
bool CRPCEquipListPacket::AssignEquipHandle(const RPCEquipWireHandle* source) {
    if (EquipHandle == nullptr) {
        RPCEquipWireHandle* handle =
            static_cast<RPCEquipWireHandle*>(::operator new(sizeof(RPCEquipWireHandle),
                                                             std::nothrow));
        if (handle != nullptr) {
            handle->ClearList();
        }
        EquipHandle = handle;
    }
    // False when the handle cannot be allocated or the copy is incomplete (memory exhausted).
    if (EquipHandle == nullptr) {
        return false;
    }
    return EquipHandle->Copy(source);
}

// ===========================================================================
// Appends a deep copy to dest. A missing handle leaves dest unchanged.
// ===========================================================================
// Retail: 0x06d95d20
bool CRPCEquipListPacket::ExtractEquipHandle(RPCEquipWireHandle* dest) const {
    if (EquipHandle == nullptr) {
        return true;
    }
    return dest->Copy(EquipHandle);
}

// ===========================================================================
// Remote cargo updates omit equipped items. SETCARGO and SETEQUIPMENT keep the whole vector.
// ===========================================================================
// Retail: 0x06d8c750
void RPCEquipHandleFromVector(RPCEquipWireHandle* handle,
                              const EquipDescVector* source,
                              bool includeEquipped) {
    const EquipDesc* item = source->begin();
    const EquipDesc* end = source->End;

    for (; item != end; ++item) {
        if (!includeEquipped && item->Equipped) {
            continue;
        }
        // A record that cannot be allocated (memory exhausted) is left out.
        RPCEquipWireRecord* record =
            static_cast<RPCEquipWireRecord*>(::operator new(sizeof(RPCEquipWireRecord),
                                                             std::nothrow));
        if (record == nullptr) {
            continue;
        }
        RPCContainerInitRecord(record);
        record->ArchID = item->ArchID;
        record->Count = item->Count;
        record->Health = item->Health;
        record->ID = item->ID;
        record->Equipped = item->Equipped;

        // EquipDesc::IsInternal() is the ONLY gate: a non-internal hardpoint
        // travels even when it is the empty string, as size 1 and a lone NUL. The size is
        // stored before the allocation it sizes.
        if (!item->IsInternal()) {
            record->HardpointSize =
                (unsigned short)(RPCContainerStringLength(item->Hardpoint.Value) + 1);
            record->Hardpoint = RPCContainerCopyString(item->Hardpoint.Value, record->HardpointSize);
        }
        // A mounted item without its hardpoint would read as internal; it is left out, as is a
        // record the list cannot take.
        if ((record->HardpointSize != 0 && record->Hardpoint == nullptr) ||
            !handle->PushBack(record)) {
            RPCContainerFreeRecord(record);
        }
    }
}

// ===========================================================================
// Handle -> std::vector<EquipDesc>
// ===========================================================================
void RPCEquipDescVectorRelease(EquipDescVector* vector) {
    // As retail inlines it: _Destroy(first, last) then operator delete(first). EquipDesc owns no
    // heap (its hardpoint is an interned StringAlloc string).
    for (EquipDesc* it = vector->begin(); it != vector->End; ++it) {
        it->~EquipDesc();
    }
    ::operator delete(vector->begin());
    vector->Begin = nullptr;
    vector->End = nullptr;
    vector->Cap = nullptr;
}

// Builds an equipment vector in one allocation. RPCEquipDescVectorRelease frees it.
// Retail: 0x06d84d60
__declspec(dllexport) void RPCEquipVectorFromHandle(EquipDescVector* dest,
                              const RPCEquipWireHandle* source) {
    const RPCEquipWireListHeader* header = source->GetList();
    if (header == nullptr) {
        return;
    }

    // Retail reserves size elements (moving any existing ones in). Every caller hands in a
    // fresh, empty vector, so the decomp just replaces the block; on an empty vector the two
    // are the same. When the block cannot be allocated (memory exhausted) the vector stays
    // empty, with a null Begin.
    const unsigned int wanted = header->Size;
    if (wanted != 0) {
        RPCEquipDescVectorRelease(dest);
        EquipDesc* block = static_cast<EquipDesc*>(
            ::operator new(sizeof(EquipDesc) * wanted, std::nothrow));
        if (block == nullptr) {
            return;
        }
        dest->Begin = block;
        dest->End = block;
        dest->Cap = block + wanted;
    }

    const RPCEquipWireNode* dummy = header->Head;
    for (const RPCEquipWireNode* node = dummy->Next; node != dummy; node = node->Next) {
        const RPCEquipWireRecord* record = node->Value;
        if (record == nullptr) {
            continue;
        }
        // Retail inserts a default EquipDesc at end and runs the setters on it in this order;
        // the reserved block never reallocates, so constructing in place is the same object.
        EquipDesc* slot = new (dest->End) EquipDesc();
        ++dest->End;
        slot->SetArchID(record->ArchID);
        slot->SetCount(record->Count);
        slot->SetStatus(record->Health);
        slot->SetID(record->ID);
        slot->SetEquipped(record->Equipped);
        // Interning is not cosmetic: SetHardpoint just stores the pointer, and the RECORD's
        // copy is freed with the packet.
        if (record->HardpointSize != 0) {
            CacheString hardpoint;
            hardpoint.Value = StringAlloc(record->Hardpoint, false);
            slot->SetHardpoint(hardpoint);
        } else {
            slot->MakeInternal();
        }
    }
}

// ===========================================================================
// Handle -> equipment list
//
// Retail builds its EquipDescList with COMMON.DLL std::list<EquipDesc>::_Buynode; the element
// is a default EquipDesc filled through the five setters in this order, then SetHardpoint
// (interned) or MakeInternal. Appending is a raw tail insert, NOT AddEquipmentItem -- retail
// does no combinable merging here. The original has the rebuild inline in its two receivers,
// DeliverReqEquipment and DeliverReqCargo (PayloadChannel3.cpp).
// ===========================================================================
__declspec(dllexport) void RPCEquipListFromHandle(EquipDescList& dest, const RPCEquipWireHandle* source) {
    const RPCEquipWireListHeader* header = source->GetList();
    if (header == nullptr) {
        // A null list means an empty EquipDescList, not a failure.
        return;
    }

    const RPCEquipWireNode* dummy = header->Head;
    for (const RPCEquipWireNode* node = dummy->Next; node != dummy; node = node->Next) {
        // The record is used with no test.
        const RPCEquipWireRecord* record = node->Value;
        EquipDesc desc;
        desc.SetArchID(record->ArchID);
        desc.SetCount(record->Count);
        desc.SetStatus(record->Health);
        desc.SetID(record->ID);
        desc.SetEquipped(record->Equipped);
        // A zero length is the internal case. Interning is not cosmetic: SetHardpoint only
        // stores the pointer, and the RECORD's copy dies with the packet.
        if (record->HardpointSize != 0) {
            CacheString hardpoint;
            hardpoint.Value = StringAlloc(record->Hardpoint, false);
            desc.SetHardpoint(hardpoint);
        } else {
            desc.MakeInternal();
        }
        dest.Add(desc);
    }
}

// ===========================================================================
// Equipment list -> handle, the loop inlined in IServerImpl::ReqEquipment
//
// ArchID, Count, Health, ID and Equipped copy across by name; internal equipment
// (IsInternal) sends no hardpoint, else strlen + 1 into HardpointSize and the copy into
// Hardpoint.
//
// Retail leaves the record's Mission at zero: REQEQUIPMENT/REQCARGO do not carry it; only
// ch2 0x03 CHARACTERINFO does. Kept as in the original.
// ===========================================================================
bool RPCEquipHandleFromList(RPCEquipWireHandle* handle, const EquipDescList& source) {
    for (std::list<EquipDesc>::const_iterator it = source.begin();
         it != source.end(); ++it) {
        // A record that cannot be allocated, copied or linked (memory exhausted) fails the
        // whole list: the server takes REQEQUIPMENT as the ship's complete equipment.
        RPCEquipWireRecord* record =
            static_cast<RPCEquipWireRecord*>(::operator new(sizeof(RPCEquipWireRecord),
                                                             std::nothrow));
        if (record == nullptr) {
            return false;
        }
        RPCContainerInitRecord(record);
        record->ArchID = it->ArchID;
        record->Count = it->Count;
        record->Health = it->Health;
        record->ID = it->ID;
        record->Equipped = it->Equipped;

        // The ONLY gate is IsInternal(), so an empty but non-internal
        // hardpoint travels as size 1 and a lone terminator. No null test on the hardpoint
        // (a non-internal one always points at an interned string). The size is written
        // BEFORE the allocation it sizes.
        if (!it->IsInternal()) {
            record->HardpointSize =
                (unsigned short)(RPCContainerStringLength(it->Hardpoint.Value) + 1);
            record->Hardpoint = RPCContainerCopyString(it->Hardpoint.Value, record->HardpointSize);
        }
        if ((record->HardpointSize != 0 && record->Hardpoint == nullptr) ||
            !handle->PushBack(record)) {
            RPCContainerFreeRecord(record);
            return false;
        }
    }
    return true;
}

// ===========================================================================
// Collision groups
// ===========================================================================

// The payload's own list header.
// Retail: 0x06d8f7d0
__declspec(dllexport) const RPCCollisionGroupList* RPCPacketCollisionGroups(const CDAPacket* packet) {
    return &static_cast<const CRPCCollisionGroupPacket*>(packet)->Wire;
}

// Stand-in for the create-object record constructors' std::list ctor, which builds the dummy
// node (the packet classes build theirs in their constructors in PacketClasses.h). False
// when the dummy cannot be allocated (memory exhausted); Head then stays null.
bool RPCCollisionGroupList::Init() {
    if (Head != nullptr) {
        return true;   // already constructed
    }
    RPCCollisionGroupNode* dummy =
        static_cast<RPCCollisionGroupNode*>(::operator new(sizeof(RPCCollisionGroupNode),
                                                            std::nothrow));
    if (dummy == nullptr) {
        return false;
    }
    dummy->Next = dummy;
    dummy->Prev = dummy;
    // The dummy's value is never read.
    dummy->Value.ID = 0;
    dummy->Value.Pad02 = 0;
    dummy->Value.Health = 0.0f;
    Allocator = 0;
    Head = dummy;
    Size = 0;
    return true;
}

// The payload list = source. Retail's self-assignment test (`payload ==
// &source`) has no counterpart: both callers pass a packet the factory has just created, so
// the destination is never the caller's list.
// Retail: 0x06d8f710
bool CRPCCollisionGroupPacket::AssignGroups(const std::list<CollisionGroupDesc>& source) {
    return Wire.AssignRange(source.begin(), source.end());
}

// ===========================================================================
// The CREATELOOT list (ch2 0x28)
// ===========================================================================

// The CREATELOOT list header in the payload.
// Retail: 0x06d931b0
__declspec(dllexport) const RPCLootWireList* RPCPacketLootList(const CDAPacket* packet) {
    return &static_cast<const CServerCreateLootPacket*>(packet)->Wire.Items;
}

// Stand-in for the CREATELOOT packet constructor's list constructor. When the dummy cannot be
// allocated (memory exhausted) Head stays null.
void CServerCreateLootPacket::InitLootList() {
    RPCLootWireList* list = &Wire.Items;
    if (list->Head != nullptr) {
        return;   // already constructed
    }
    RPCLootWireNode* dummy =
        static_cast<RPCLootWireNode*>(::operator new(sizeof(RPCLootWireNode),
                                                      std::nothrow));
    if (dummy == nullptr) {
        return;
    }
    dummy->Next = dummy;
    dummy->Prev = dummy;
    unsigned char* value = reinterpret_cast<unsigned char*>(&dummy->Value);
    for (unsigned int i = 0; i < (unsigned int)sizeof(RPCLootWireRecord); ++i) {
        value[i] = 0;   // the dummy's value is never read
    }
    list->Allocator = 0;
    list->Head = dummy;
    list->Size = 0;
}

// push_back: a node allocation, the value copied field by field. False when the list has no
// dummy or the node cannot be allocated (memory exhausted).
// Retail: 0x06d93160
bool CServerCreateLootPacket::PushBackLoot(const RPCLootWireRecord& record) {
    InitLootList();
    RPCLootWireList* list = &Wire.Items;
    RPCLootWireNode* dummy = list->Head;
    if (dummy == nullptr) {
        return false;
    }
    RPCLootWireNode* tail = dummy->Prev;
    RPCLootWireNode* newNode =
        static_cast<RPCLootWireNode*>(::operator new(sizeof(RPCLootWireNode),
                                                      std::nothrow));
    if (newNode == nullptr) {
        return false;
    }
    newNode->Next = dummy;
    if (tail == nullptr) {
        // As in the original (never fires on a self-linked dummy).
        tail = newNode;
    }
    newNode->Prev = tail;
    dummy->Prev = newNode;
    newNode->Prev->Next = newNode;
    newNode->Value = record;
    ++list->Size;
    return true;
}

// ===========================================================================
// The reputation relation list (ch2 0x29, 0x2b)
// ===========================================================================

bool RPCRelationListPushBack(RPCRelationList* list, const RPCRelation& value) {
    // The value lives in its own new(8) block. A block or node that cannot be allocated
    // (memory exhausted) gives false and links nothing.
    RPCRelation* block =
        static_cast<RPCRelation*>(::operator new(sizeof(RPCRelation), std::nothrow));
    if (block == nullptr) {
        return false;
    }
    block->GroupID = value.GroupID;
    block->FeelingBits = value.FeelingBits;
    if (!list->Link(block)) {
        ::operator delete(block);
        return false;
    }
    return true;
}

// Takes ownership of the relation only on success.
// Retail: 0x06d8cad0
bool RPCRelationList::Link(RPCRelation* block) {
    // The dummy is read untested: every list this reaches was built by its packet's
    // constructor. False when the node cannot be allocated (memory exhausted).
    RPCRelationNode* dummy = Head;
    RPCRelationNode* tail = dummy->Prev;
    RPCRelationNode* newNode =
        static_cast<RPCRelationNode*>(::operator new(sizeof(RPCRelationNode),
                                                      std::nothrow));
    if (newNode == nullptr) {
        return false;
    }
    newNode->Next = dummy;
    if (tail == nullptr) {
        tail = newNode;
    }
    newNode->Prev = tail;
    dummy->Prev = newNode;
    newNode->Prev->Next = newNode;
    newNode->Value = block;
    ++Size;
    return true;
}

// ===========================================================================
// The mission-objective record list (ch2 0x35)
// ===========================================================================

// Updates the list size. The sender maintains the separate objective count in the payload.
// Retail: 0x06d8fc10
bool RPCMissionObjectiveList::PushBack(RPCMissionObjectiveRecord* record) {
    // A null record is silently dropped and neither counter moves (retail's own test).
    if (record == nullptr) {
        return true;
    }
    // The dummy is read untested: the packet constructor built it.
    RPCMissionObjectiveNode* dummy = Head;
    RPCMissionObjectiveNode* tail = dummy->Prev;
    // False when the node cannot be allocated (memory exhausted); the record then stays the
    // caller's.
    RPCMissionObjectiveNode* newNode =
        static_cast<RPCMissionObjectiveNode*>(
            ::operator new(sizeof(RPCMissionObjectiveNode), std::nothrow));
    if (newNode == nullptr) {
        return false;
    }
    newNode->Next = dummy;
    if (tail == nullptr) {
        tail = newNode;
    }
    newNode->Prev = tail;
    dummy->Prev = newNode;
    newNode->Prev->Next = newNode;
    newNode->Value = record;
    ++Size;
    return true;
}

// Walks from the first objective on every lookup and returns null past the last one.
// Retail: 0x06d8fc60
__declspec(dllexport) const RPCMissionObjectiveRecord* RPCMissionObjectiveListAt(
    const RPCMissionObjectiveList* list, unsigned int index) {
    // The dummy is read untested.
    const RPCMissionObjectiveNode* dummy = list->Head;
    const RPCMissionObjectiveNode* node = dummy->Next;
    unsigned int at = 0;
    while (node != dummy) {
        if (at == index) {
            return node->Value;
        }
        node = node->Next;
        ++at;
    }
    return nullptr;
}

// ===========================================================================
// The seam between the retail-shaped containers some payloads still keep (the equipment
// handle, the SETCOLLISIONGROUPS / REQCOLLISIONGROUPS collision image) and the Common.dll
// types the shared CEqObjCreateInfo (src/include/Server/CreateInfo.h) really holds. See
// the declarations in Containers.h.
// ===========================================================================

// std::list assignment, each value a byte copy of the whole record. The receiver's static
// has been cleared since the previous packet, so in practice only the append runs.
__declspec(dllexport) void RPCCollisionGroupListFromWire(std::list<CollisionGroupDesc>& dest,
                                   const RPCCollisionGroupList* source) {
    const RPCCollisionGroupNode* dummy = source->Head;
    const RPCCollisionGroupNode* node = dummy->Next;
    std::list<CollisionGroupDesc>::iterator it = dest.begin();
    while (it != dest.end() && node != dummy) {
        std::memcpy(&*it, &node->Value, sizeof(node->Value));
        ++it;
        node = node->Next;
    }
    dest.erase(it, dest.end());
    while (node != dummy) {
        dest.push_back(node->Value);
        node = node->Next;
    }
}

// Helpers local to this file.
namespace
{
    // Inlined in RPCCreateObjectHeaderWrite: one wire record per EquipDesc, with NO equipped
    // filter (this is not RPCEquipHandleFromVector's cargo path). Health goes through x87; the
    // same field map and IsInternal() gate as RPCEquipHandleFromList.
    void RPCEquipHandleFromEquipDescVector(RPCEquipWireHandle* handle,
                                           const EquipDescVector& source) {
        for (const EquipDesc* item = source.begin(); item != source.End; ++item) {
            // A record that cannot be allocated (memory exhausted) is left out.
            RPCEquipWireRecord* record =
                static_cast<RPCEquipWireRecord*>(::operator new(sizeof(RPCEquipWireRecord),
                                                                 std::nothrow));
            if (record == nullptr) {
                continue;
            }
            RPCContainerInitRecord(record);
            record->ArchID = item->ArchID;
            record->Count = item->Count;
            record->Health = item->Health;
            record->ID = item->ID;
            record->Equipped = item->Equipped;
            // The size is stored before the allocation it sizes.
            if (!item->IsInternal()) {
                record->HardpointSize =
                    (unsigned short)(RPCContainerStringLength(item->Hardpoint.Value) + 1);
                record->Hardpoint = RPCContainerCopyString(item->Hardpoint.Value, record->HardpointSize);
            }
            // A mounted item without its hardpoint would read as internal; it is left out, as
            // is a record the list cannot take.
            if ((record->HardpointSize != 0 && record->Hardpoint == nullptr) ||
                !handle->PushBack(record)) {
                RPCContainerFreeRecord(record);
            }
        }
    }

    // Retail appends through COMMON.DLL::std::vector<EquipDesc>::insert(end, 1, value);
    // VC6 grows that by doubling. The block comes from ::operator new because
    // ~EquipDescVector releases it with ::operator delete. False when the grown block cannot
    // be allocated (memory exhausted); the vector is then unchanged.
    bool RPCEquipDescVectorPushBack(EquipDescVector& vector, const EquipDesc& item) {
        if (vector.End == vector.Cap) {
            const unsigned int count = (unsigned int)(vector.End - vector.begin());
            const unsigned int newCap = (count == 0) ? 1u : count * 2;
            // VC6 allocator<EquipDesc>::allocate.
            EquipDesc* block = static_cast<EquipDesc*>(
                ::operator new(sizeof(EquipDesc) * newCap, std::nothrow));
            if (block == nullptr) {
                return false;
            }
            for (unsigned int index = 0; index < count; ++index) {
                new (&block[index]) EquipDesc(vector.begin()[index]);
            }
            ::operator delete(vector.begin());
            vector.Begin = block;
            vector.End = block + count;
            vector.Cap = block + newCap;
        }
        new (vector.End) EquipDesc(item);
        ++vector.End;
        return true;
    }

    // Inlined in RPCCreateObjectHeaderRead. Per node a default EquipDesc is APPENDED to the
    // record's vector and the setters run on it in this order (note SetStatus last), then
    // SetHardpoint (interned) or MakeInternal. Unlike RPCEquipVectorFromHandle there is no
    // null-record test here.
    void RPCEquipDescVectorAppendFromHandle(EquipDescVector& dest,
                                            const RPCEquipWireHandle* source) {
        const RPCEquipWireListHeader* header = source->GetList();
        if (header == nullptr) {
            return;
        }
        const RPCEquipWireNode* dummy = header->Head;
        for (const RPCEquipWireNode* node = dummy->Next; node != dummy; node = node->Next) {
            const RPCEquipWireRecord* record = node->Value;
            EquipDesc blank;
            // An item the vector has no room for (memory exhausted) is left out; the two
            // receivers then drop the packet (RPCCreateObjectEquipmentComplete).
            if (!RPCEquipDescVectorPushBack(dest, blank)) {
                continue;
            }
            EquipDesc& slot = *(dest.End - 1);
            slot.SetArchID(record->ArchID);
            slot.SetCount(record->Count);
            slot.SetID(record->ID);
            slot.SetEquipped(record->Equipped);
            slot.SetStatus(record->Health);
            if (record->HardpointSize != 0) {
                CacheString hardpoint;
                hardpoint.Value = StringAlloc(record->Hardpoint, false);
                slot.SetHardpoint(hardpoint);
            } else {
                slot.MakeInternal();
            }
        }
    }
} // namespace

// ===========================================================================
// The create-object header (ch2 0x04 CREATESHIP, 0x42 CREATESOLAR)
//
// RPCCreateObjectHeaderWrite and RPCCreateObjectHeaderRead on the shared CEqObjCreateInfo; the
// wire side is laid out in Containers.h.
// ===========================================================================

// The abstract base's constructor part, inlined into both packet constructors in the same
// order: the four ids, then the costume fields and the id block zeroed from the last one
// back, the voice id and position, the identity quaternion, the hit points, the loadout and
// the handle. Nothing is tested. The two Common.dll containers that follow are the derived
// RPCCreateObjectWire's members.
RPCCreateObjectHead::RPCCreateObjectHead() {
    ObjID = 0;
    ArchetypeNickname = 0;
    DockingBaseID = 0;
    VibeGroupID = 0;
    IDs = nullptr;
    IDCount = 0;
    CostumeRightHand = 0;
    CostumeLeftHand = 0;
    CostumeBody = 0;
    CostumeHead = 0;
    VoiceID = 0;
    PosX = 0.0f;
    PosY = 0.0f;
    PosZ = 0.0f;
    OrientW = 1.0f;
    OrientX = 0.0f;
    OrientY = 0.0f;
    OrientZ = 0.0f;
    HitPts = 0;
    LoadoutID = 0;
    Equipment.ClearList();
}

// The tail of the base part of both packet destructors: the handle through
// RPCEquipWireHandle::Destroy, then the id block freed (no nulling). The two containers above
// it in memory were destroyed first by the derived RPCCreateObjectWire's member destructors,
// which is also retail's unwind order.
RPCCreateObjectHead::~RPCCreateObjectHead() {
    // The handle goes first; its own member destructor then finds it null.
    Equipment.Destroy();
    if (IDs != nullptr) {
        ::operator delete(IDs);
    }
}

// Copies the shared ship and solar fields, including a packet-owned copy of the accessories.
// Retail: 0x06d8c830
void RPCCreateObjectHeaderWrite(RPCCreateObjectWire* wire,
                                const CEqObjCreateInfo& source) {
    wire->ObjID = source.ObjID;
    wire->ArchetypeNickname = source.ArchetypeNickname;
    wire->DockingBaseID = source.DockingBaseID;
    wire->VibeGroupID = source.VibeGroupID;
    wire->CostumeHead = source.CostumeHead;
    wire->CostumeBody = source.CostumeBody;
    wire->CostumeLeftHand = source.CostumeLeftHand;
    wire->CostumeRightHand = source.CostumeRightHand;

    // A new(count << 2), made unconditionally (a count of 0 included), then a signed-guarded
    // copy. A count above the accessory slots is cut to COSTUME_ACCESSORY_CAPACITY, a negative
    // count gives none; with the address space exhausted the wire record carries no
    // accessories.
    int count = source.CostumeAccessoryCount;
    if (count < 0)
        count = 0;
    else if (count > (int)COSTUME_ACCESSORY_CAPACITY)
        count = (int)COSTUME_ACCESSORY_CAPACITY;
    unsigned int* block = static_cast<unsigned int*>(
        ::operator new((unsigned int)count << 2, std::nothrow));
    if (block == nullptr)
        count = 0;
    wire->IDCount = count;
    wire->IDs = block;
    const unsigned int* accessory = &source.CostumeAccessory[0];
    for (int i = 0; i < count; ++i) {
        block[i] = accessory[i];
    }

    wire->VoiceID = source.VoiceID;
    wire->PosX = source.Position.x;
    wire->PosY = source.Position.y;
    wire->PosZ = source.Position.z;
    wire->OrientW = source.Orientation.w;
    wire->OrientX = source.Orientation.x;
    wire->OrientY = source.Orientation.y;
    wire->OrientZ = source.Orientation.z;
    wire->HitPts = (unsigned int)source.HitPts;
    wire->LoadoutID = source.LoadoutID;

    RPCEquipHandleFromEquipDescVector(&wire->Equipment, source.Equipment);
    // Into the lists the packet constructor built.
    wire->CollisionGroups = source.CollisionGroups;
    wire->Damage = source.Damage;
}

// Appends equipment to the cleared receiver record and replaces its collision and damage lists.
// Retail: 0x06d84ed0
__declspec(dllexport) void RPCCreateObjectHeaderRead(CEqObjCreateInfo& dest,
                               const RPCCreateObjectWire* wire) {
    dest.ObjID = wire->ObjID;
    dest.ArchetypeNickname = wire->ArchetypeNickname;
    dest.DockingBaseID = wire->DockingBaseID;
    dest.VibeGroupID = wire->VibeGroupID;
    dest.CostumeHead = wire->CostumeHead;
    dest.CostumeBody = wire->CostumeBody;
    dest.CostumeLeftHand = wire->CostumeLeftHand;
    dest.CostumeRightHand = wire->CostumeRightHand;

    // An unsigned loop after a signed guard, so a negative count copies nothing. No bound on
    // the destination and no test on the id block: the count and the block were produced
    // together by RPCCreateObjectHeaderWrite (at most eight).
    const int count = wire->IDCount;
    dest.CostumeAccessoryCount = count;
    if (count > 0) {
        unsigned int* accessory = &dest.CostumeAccessory[0];
        for (unsigned int i = 0; i < (unsigned int)wire->IDCount; ++i) {
            accessory[i] = wire->IDs[i];
        }
    }

    dest.VoiceID = wire->VoiceID;
    dest.Position = {wire->PosX, wire->PosY, wire->PosZ};
    dest.Orientation.w = wire->OrientW;
    dest.Orientation.x = wire->OrientX;
    dest.Orientation.y = wire->OrientY;
    dest.Orientation.z = wire->OrientZ;
    dest.HitPts = (int)wire->HitPts;
    dest.LoadoutID = wire->LoadoutID;

    RPCEquipDescVectorAppendFromHandle(dest.Equipment, &wire->Equipment);
    // Into the record's own list (emptied by clear() since the last packet).
    dest.CollisionGroups = wire->CollisionGroups;
    dest.Damage = wire->Damage;
}

// The receiver statics' constructor, per-packet clears and destructor are the shared type's
// inline members in src/include/Server/CreateInfo.h.

// ===========================================================================
// ch2 0x03 CHARACTERINFO -- the record conversions and the wire list
//
// The receiver is IServerImpl::HandleCharacterInfo. The layout derivation is in Containers.h.
// ===========================================================================

// Helpers local to this file.
namespace
{
    // Inlined twice in the sender, once per costume; RPCIDBlockFromWire goes back the other
    // way. The inline block is a Costume (CharacterSet.h).
    void RPCIDBlockToWire(RPCCostumeWire** out, const Costume& source) {
        // new(0x18); with the address space exhausted *out is not written and the record
        // carries no block for this costume.
        RPCCostumeWire* block = static_cast<RPCCostumeWire*>(
            ::operator new(sizeof(RPCCostumeWire), std::nothrow));
        if (block == nullptr)
            return;
        block->IDs = nullptr;
        block->Count = 0;
        block->RightHand = 0;
        block->LeftHand = 0;
        block->Body = 0;
        block->Head = 0;
        *out = block;
        block->Body = source.PartIDs[COSTUME_BODY];
        block->Head = source.PartIDs[COSTUME_HEAD];
        block->LeftHand = source.PartIDs[COSTUME_LEFT_HAND];
        block->RightHand = source.PartIDs[COSTUME_RIGHT_HAND];
        // A count above the accessory slots is cut to COSTUME_ACCESSORY_CAPACITY, a negative
        // count gives none, and with the address space exhausted the block carries no
        // accessories.
        block->Count = (int)source.AccessoryCount;
        if (block->Count < 0)
            block->Count = 0;
        else if (block->Count > (int)COSTUME_ACCESSORY_CAPACITY)
            block->Count = (int)COSTUME_ACCESSORY_CAPACITY;
        if ((unsigned int)block->Count == 0)
            return;
        block->IDs = static_cast<unsigned int*>(
            ::operator new((unsigned int)block->Count << 2, std::nothrow));
        if (block->IDs == nullptr) {
            block->Count = 0;
            return;
        }
        const unsigned int* sourceIDs = &source.AccessoryIDs[0];
        for (unsigned int i = 0; i < (unsigned int)block->Count; ++i) {
            block->IDs[i] = sourceIDs[i];
        }
    }

    // Clears all accessory slots even when the packet omits this costume.
    void RPCIDBlockFromWire(Costume& dest, const RPCCostumeWire* block) {
        // The record constructor's block init: the four part ids and the count. Retail leaves
        // the eight accessory ids as heap garbage; here they start at zero.
        dest.PartIDs[COSTUME_HEAD] = 0;
        dest.PartIDs[COSTUME_BODY] = 0;
        dest.PartIDs[COSTUME_LEFT_HAND] = 0;
        dest.PartIDs[COSTUME_RIGHT_HAND] = 0;
        dest.AccessoryCount = 0;
        for (unsigned int i = 0; i < COSTUME_ACCESSORY_CAPACITY; ++i) {
            dest.AccessoryIDs[i] = 0;
        }
        if (block == nullptr) {
            // A null block pointer skips the whole group.
            return;
        }
        dest.PartIDs[COSTUME_BODY] = block->Body;
        dest.PartIDs[COSTUME_HEAD] = block->Head;
        dest.PartIDs[COSTUME_RIGHT_HAND] = block->RightHand;
        dest.PartIDs[COSTUME_LEFT_HAND] = block->LeftHand;
        dest.AccessoryCount = (unsigned int)block->Count;
        // Unsigned count, no bound against the eight slots, and the wire array is not tested --
        // the sender's loop mirrored.
        unsigned int* destIDs = &dest.AccessoryIDs[0];
        for (unsigned int i = 0; i < (unsigned int)block->Count; ++i) {
            destIDs[i] = block->IDs[i];
        }
    }
} // namespace

// The wire id block's destructor. Called by the CHARACTERINFO packet destructor
// (RPCCharacterInfoWireList::Release); retail also reaches it from three unwind paths, which
// the decomp's non-throwing constructors do not need.
// Retail: 0x06d95b60
void RPCCostumeWire::Destroy() {
    if (IDs != nullptr) {
        ::operator delete(IDs);
    }
}

// Helpers local to this file.
namespace
{
    // The scalar deleting destructor: RPCCostumeWire::Destroy, then the block.
    // Retail: 0x06d84c10
    void RPCIDBlockWireFree(RPCCostumeWire* block) {
        if (block == nullptr) {
            return;
        }
        block->Destroy();
        ::operator delete(block);
    }
} // namespace

// The character list carries the mission flag and a hardpoint string even for internal items.
bool RPCCharacterInfoRecordToWire(RPCCharacterInfoWireRecord* wire,
                                  const CharacterSet::CharacterInfo* source) {
    // Retail's record constructor puts every owning field in a releasable state
    // before a single value is copied; the packet destructor can run after a half-built record.
    wire->ComCostume = nullptr;
    wire->BaseCostume = nullptr;
    wire->Equipment.ClearList();
    wire->CollisionGroups.Allocator = 0;
    wire->CollisionGroups.Head = nullptr;
    wire->CollisionGroups.Size = 0;
    // The record constructor builds the CollisionGroups list (the dummy node). Without it
    // (memory exhausted) the record owns nothing yet and the conversion fails.
    if (!wire->CollisionGroups.Init()) {
        return false;
    }

    wire->CharID = source->ID;
    wire->IsRestart = source->IsRestart;
    wire->IsAutoSave = source->IsAutoSave;
    wire->CharacterName = source->Name;
    wire->Description = source->Description;
    wire->DescripStrID = source->DescripStrID;
    wire->TimestampLow = source->TimestampLow;
    wire->TimestampHigh = source->TimestampHigh;
    wire->ShipArchetype = source->ShipArchetype;
    wire->Money = (unsigned int)source->Money;
    // The permuted nine: the two records order these fields differently.
    wire->SystemID = source->SystemID;
    wire->VoiceID = source->VoiceID;
    wire->Rank = source->Rank;
    wire->BaseID = source->BaseID;
    wire->LocationID = source->LocationID;
    // The record ctor's zero is the ONLY write retail ever makes to Field_0x24c. It still
    // travels -- see the note on the struct.
    wire->Field_0x24c = 0;
    // HullStatus is a float; the sender moves its four bytes as a dword.
    wire->HullStatusBits = BitCast<unsigned int>(source->HullStatus);
    wire->NumKills = (unsigned int)source->NumKills;
    wire->NumMissionFailures = (unsigned int)source->NumMissionFailures;
    wire->NumMissionSuccesses = (unsigned int)source->NumMissionSuccesses;
    // Hop one only zeroes it; the packet-bound hop writes the real value, folded in below once
    // the equipment list exists.
    wire->EquipmentCount = 0;

    RPCIDBlockToWire(&wire->ComCostume, source->ComCostume);
    RPCIDBlockToWire(&wire->BaseCostume, source->BaseCostume);

    // One wire record per EquipDesc. Unlike RPCCreateObjectHeaderWrite this loop has NO
    // IsInternal gate -- it always copies the hardpoint.
    for (std::list<EquipDesc>::const_iterator it = source->Equipment.begin();
         it != source->Equipment.end(); ++it) {
        // A record that cannot be allocated, copied or linked (memory exhausted) is left out.
        RPCEquipWireRecord* record = static_cast<RPCEquipWireRecord*>(
            ::operator new(sizeof(RPCEquipWireRecord), std::nothrow));
        if (record == nullptr) {
            continue;
        }
        RPCContainerInitRecord(record);
        record->ArchID = it->ArchID;
        record->Count = it->Count;
        record->Health = it->Health;
        record->ID = it->ID;
        record->Equipped = it->Equipped;
        // EquipDesc::Mission travels in the record's Mission byte; the receiver puts it straight
        // back. Every other user of the record leaves Mission at zero.
        record->Mission = (unsigned char)(it->Mission ? 1 : 0);
        const unsigned int length = RPCContainerStringLength(it->Hardpoint.Value);
        record->Hardpoint = RPCContainerCopyString(it->Hardpoint.Value, length + 1);
        record->HardpointSize = (unsigned short)(length + 1);
        if (record->Hardpoint == nullptr || !wire->Equipment.PushBack(record)) {
            RPCContainerFreeRecord(record);
        }
    }

    // The packet-bound hop's postscript, the only thing it adds: EquipmentCount = the list's
    // size truncated to a byte, or 0. EquipmentCount is the count the wire codec emits and the
    // decoder loops on, so it must not be left zero.
    {
        const RPCEquipWireListHeader* header = wire->Equipment.GetList();
        wire->EquipmentCount = (header != nullptr) ? (unsigned char)(header->Size & 0xff) : 0;
    }

    // List assignment of the caller's CollisionGroups onto the record's, each value a byte
    // copy of the whole record; groups that cannot be linked (memory exhausted) are left out.
    wire->CollisionGroups.AssignRange(source->CollisionGroups.begin(),
                                      source->CollisionGroups.end());
    return true;
}

// Interns the hardpoint names so the character can outlive the packet.
void RPCCharacterInfoRecordFromWire(CharacterSet::CharacterInfo* dest,
                                    const RPCCharacterInfoWireRecord* wire) {
    dest->ID = wire->CharID;
    // The receiver re-normalises both flags to 0/1 instead of copying the byte back verbatim.
    dest->IsRestart = (unsigned char)(wire->IsRestart != 0 ? 1 : 0);
    dest->IsAutoSave = (unsigned char)(wire->IsAutoSave != 0 ? 1 : 0);
    dest->Name = wire->CharacterName;
    dest->Description = wire->Description;
    dest->DescripStrID = wire->DescripStrID;
    dest->TimestampLow = wire->TimestampLow;
    dest->TimestampHigh = wire->TimestampHigh;
    dest->ShipArchetype = wire->ShipArchetype;
    dest->Money = (int)wire->Money;
    dest->VoiceID = wire->VoiceID;
    dest->Rank = wire->Rank;
    dest->BaseID = wire->BaseID;
    dest->LocationID = wire->LocationID;
    dest->SystemID = wire->SystemID;
    std::memcpy(&dest->HullStatus, &wire->HullStatusBits, sizeof(dest->HullStatus));
    dest->NumKills = (int)wire->NumKills;
    dest->NumMissionFailures = (int)wire->NumMissionFailures;
    dest->NumMissionSuccesses = (int)wire->NumMissionSuccesses;

    RPCIDBlockFromWire(dest->ComCostume, wire->ComCostume);
    RPCIDBlockFromWire(dest->BaseCostume, wire->BaseCostume);

    // One EquipDesc per wire record. Only the list HEADER is tested; the dummy and
    // each node's record are used as they are.
    dest->Equipment.Clear();
    const RPCEquipWireListHeader* header = wire->Equipment.GetList();
    if (header != nullptr) {
        for (const RPCEquipWireNode* node = header->Head->Next; node != header->Head;
             node = node->Next) {
            const RPCEquipWireRecord* record = node->Value;
            EquipDesc item;
            item.SetArchID(record->ArchID);
            item.SetCount(record->Count);
            item.SetID(record->ID);
            item.SetEquipped(record->Equipped);
            item.SetStatus(record->Health);
            item.Mission = (record->Mission != 0);        // a direct store, no setter
            // Unlike the other two equipment receivers this one has NO conditional and no
            // MakeInternal branch -- it interns and stores whatever the record holds.
            // Interning is required: SetHardpoint only stores the pointer.
            CacheString hardpoint;
            hardpoint.Value = StringAlloc(record->Hardpoint, false);
            item.SetHardpoint(hardpoint);
            dest->Equipment.Add(item);
        }
    }

    // List assignment from the wire record's CollisionGroups onto the fresh record's empty
    // list, which reduces to one append per node.
    dest->CollisionGroups.clear();
    for (const RPCCollisionGroupNode* node = wire->CollisionGroups.Head->Next;
         node != wire->CollisionGroups.Head; node = node->Next) {
        dest->CollisionGroups.push_back(node->Value);
    }
}

// Inlined in the decoder and in the sender's packet-bound hop: a node allocation, spliced
// before the dummy. The dummy is the one the packet constructor built, so it is read without a
// test, as retail reads it. False when the node cannot be allocated (memory exhausted); the
// record then stays the caller's.
bool RPCCharacterInfoWireList::PushBack(RPCCharacterInfoWireRecord* record) {
    RPCCharacterInfoWireNode* dummy = Head;
    RPCCharacterInfoWireNode* tail = dummy->Prev;
    RPCCharacterInfoWireNode* node = static_cast<RPCCharacterInfoWireNode*>(
        ::operator new(sizeof(RPCCharacterInfoWireNode), std::nothrow));
    if (node == nullptr) {
        return false;
    }
    node->Next = dummy;
    if (tail == nullptr) {
        tail = node;
    }
    node->Prev = tail;
    dummy->Prev = node;
    node->Prev->Next = node;
    node->Value = record;
    ++Size;
    return true;
}

// The CHARACTERINFO destructor's body, in retail's two passes. Pass 1: for every node whose
// value is non-null, the record's owned members in retail's order, then the record; the nodes
// are left alone. Pass 2: every node unlinked and freed, then the sentinel.
// Retail: 0x06d93350
void RPCCharacterInfoWireList::Release() {
    RPCCharacterInfoWireNode* node = Head->Next;
    while (node != Head) {
        RPCCharacterInfoWireRecord* record = node->Value;
        if (record != nullptr) {
            // RPCCostumeWire::Destroy (the id array) and the block, ComCostume then BaseCostume.
            if (record->ComCostume != nullptr) {
                record->ComCostume->Destroy();
                ::operator delete(record->ComCostume);
            }
            if (record->BaseCostume != nullptr) {
                record->BaseCostume->Destroy();
                ::operator delete(record->BaseCostume);
            }
            // COMMON.DLL's list<CollisionGroupDesc>::erase(begin, end), then the sentinel. No
            // test: the record's constructor always built the sentinel.
            RPCCollisionGroupList& groups = record->CollisionGroups;
            RPCCollisionGroupNode* group = groups.Head->Next;
            while (group != groups.Head) {
                RPCCollisionGroupNode* erased = group;
                group = group->Next;
                erased->Prev->Next = erased->Next;
                erased->Next->Prev = erased->Prev;
                ::operator delete(erased);
                --groups.Size;
            }
            ::operator delete(groups.Head);
            groups.Head = nullptr;
            groups.Size = 0;
            record->Equipment.Destroy();
            // The two basic_string destructors (Description then CharacterName) run as the
            // record's member destructors, in the same order.
            delete record;
        }
        node = node->Next;
    }
    RPCCharacterInfoWireNode* sentinel = Head;
    RPCCharacterInfoWireNode* erase = sentinel->Next;
    while (erase != sentinel) {
        RPCCharacterInfoWireNode* erased = erase;
        erase = erase->Next;
        erased->Prev->Next = erased->Next;
        erased->Next->Prev = erased->Prev;
        ::operator delete(erased);
        --Size;
    }
    ::operator delete(Head);
    Head = nullptr;
    Size = 0;
}

// Helpers local to this file.
namespace
{
    // RPCCharacterInfoWireList::Copy's id-block copy, run for both costumes: for an unsigned
    // non-zero count a new(count * 4) and a copy whose bound re-reads the destination's count.
    // With the address space exhausted *out is not written, or the block carries no
    // accessories.
    void RPCIDBlockWireCopy(RPCCostumeWire** out, const RPCCostumeWire* source) {
        if (source == nullptr) {
            return;
        }
        RPCCostumeWire* block = static_cast<RPCCostumeWire*>(
            ::operator new(sizeof(RPCCostumeWire), std::nothrow));
        if (block == nullptr)
            return;
        block->IDs = nullptr;
        block->Count = 0;
        block->RightHand = 0;
        block->LeftHand = 0;
        block->Body = 0;
        block->Head = 0;
        *out = block;
        block->Body = source->Body;
        block->Head = source->Head;
        block->RightHand = source->RightHand;
        block->LeftHand = source->LeftHand;
        block->Count = source->Count;
        if ((unsigned int)block->Count == 0)
            return;
        block->IDs = static_cast<unsigned int*>(
            ::operator new((unsigned int)block->Count << 2, std::nothrow));
        if (block->IDs == nullptr) {
            block->Count = 0;
            return;
        }
        for (unsigned int i = 0; i < (unsigned int)block->Count; ++i) {
            block->IDs[i] = source->IDs[i];
        }
    }
} // namespace

// Inlined in IServerImpl::HandleCharacterInfo. Same members, same order as the packet
// destructor's pass 1, but with the id blocks going through RPCIDBlockWireFree (destroy + free).
void RPCCharacterInfoWireRecordFree(RPCCharacterInfoWireRecord* record) {
    if (record->ComCostume != nullptr) {
        RPCIDBlockWireFree(record->ComCostume);
    }
    if (record->BaseCostume != nullptr) {
        RPCIDBlockWireFree(record->BaseCostume);
    }
    // The std::list<CollisionGroupDesc> destructor on CollisionGroups (the dummy was built by
    // the record constructor, so never null).
    RPCCollisionGroupList& groups = record->CollisionGroups;
    RPCCollisionGroupNode* group = groups.Head->Next;
    while (group != groups.Head) {
        RPCCollisionGroupNode* erased = group;
        group = group->Next;
        erased->Prev->Next = erased->Next;
        erased->Next->Prev = erased->Prev;
        ::operator delete(erased);
        --groups.Size;
    }
    ::operator delete(groups.Head);
    groups.Head = nullptr;
    groups.Size = 0;
    record->Equipment.Destroy();
    // The two basic_string destructors (Description then CharacterName) run as the record's
    // member destructors, in the same order.
    delete record;
}

// Deep copy of source onto the tail of this list.
// Retail: 0x06d94460
void RPCCharacterInfoWireList::Copy(const RPCCharacterInfoWireList* source) {
    // The source dummy is read untested; the loop bound re-reads it every round.
    for (const RPCCharacterInfoWireNode* node = source->Head->Next; node != source->Head;
         node = node->Next) {
        const RPCCharacterInfoWireRecord* from = node->Value;
        if (from == nullptr) {
            continue;
        }
        // Retail's constructor leaves ShipArchetype through LocationID alone; every field it
        // does not set is overwritten below. A record that cannot be allocated, or whose
        // collision list or node cannot be (memory exhausted), is left out.
        RPCCharacterInfoWireRecord* to = new (std::nothrow) RPCCharacterInfoWireRecord();
        if (to == nullptr) {
            continue;
        }
        if (!to->CollisionGroups.Init()) {
            delete to;
            continue;
        }

        to->CharID = from->CharID;
        to->IsRestart = from->IsRestart;
        to->IsAutoSave = from->IsAutoSave;
        to->CharacterName = from->CharacterName;
        to->Description = from->Description;
        to->DescripStrID = from->DescripStrID;
        to->TimestampLow = from->TimestampLow;
        to->TimestampHigh = from->TimestampHigh;
        to->ShipArchetype = from->ShipArchetype;
        to->Money = from->Money;
        to->SystemID = from->SystemID;
        to->BaseID = from->BaseID;
        to->LocationID = from->LocationID;
        to->VoiceID = from->VoiceID;
        to->Rank = from->Rank;
        to->Field_0x24c = from->Field_0x24c;
        to->HullStatusBits = from->HullStatusBits;
        to->NumKills = from->NumKills;
        to->NumMissionFailures = from->NumMissionFailures;
        to->NumMissionSuccesses = from->NumMissionSuccesses;

        RPCIDBlockWireCopy(&to->ComCostume, from->ComCostume);
        RPCIDBlockWireCopy(&to->BaseCostume, from->BaseCostume);

        to->Equipment.Copy(&from->Equipment);
        // EquipmentCount is DERIVED from the copy, not copied (the sender's postscript).
        {
            const RPCEquipWireListHeader* header = to->Equipment.GetList();
            to->EquipmentCount = (header != nullptr) ? (unsigned char)(header->Size & 0xff) : 0;
        }

        // List assignment inlined, each value a byte copy of the whole record; groups that
        // cannot be linked are left out.
        to->CollisionGroups.AssignRange(
            RPCCollisionGroupNodeIterator(from->CollisionGroups.Head->Next),
            RPCCollisionGroupNodeIterator(from->CollisionGroups.Head));

        if (!PushBack(to)) {
            RPCCharacterInfoWireRecordFree(to);
        }
    }
}

// ===========================================================================
// The flattened FmtStr (ch1 0x1b, ch2 0x29, 0x34, 0x35, 0x45)
// ===========================================================================

// Counts the four-byte string ID and two-byte node count before the variable-length nodes.
unsigned int RPCFlattenedFmtStrSize(const FmtStr& source) {
    unsigned int total = 6;
    for (const FmtStr::Val* node = source.GetHead(); node != nullptr; node = node->Next) {
        total += node->GetFlattenedSize();
    }
    return total;
}

// Every retail site stores the size and hands new(size) straight to FmtStr::Flatten. When the
// block cannot be allocated (memory exhausted) the result is null and the size 0.
void* RPCFlattenFmtStr(const FmtStr& source, unsigned int& outSize) {
    const unsigned int size = RPCFlattenedFmtStrSize(source);
    outSize = size;
    void* block = ::operator new(size, std::nothrow);
    if (block == nullptr) {
        outSize = 0;
        return nullptr;
    }
    source.Flatten(block, size);
    return block;
}

__declspec(dllexport) void RPCUnflattenFmtStr(FmtStr& dest, void* buffer, unsigned int size) {
    dest.Unflatten(buffer, size);
}

// The two CHARACTERINFO list destructors are ~CMetaList / ~COwnerList of
// COwnerList<CharacterSet::CharacterInfo> (src/include/Common/MetaList.h + CharacterSet.h).
