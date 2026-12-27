// local_packets.cpp -- Single player packet trace (local_packet_trace = true).

#include "probe_internal.h"

#include <memory>

namespace probe {

// ---------------------------------------------------------------------------
// Single player packet trace (local_packet_trace = true)
// ---------------------------------------------------------------------------
//
// In single player rpclocal.dll carries every call between freelancer.exe and Server.dll as a
// CDAPacket object: the client's calls go to IServerImpl::PushToServer, the server's to
// CLocalClientProxy::PushToClient. rpclocal reaches both only through their vtable slots, so the
// probe replaces the two slots in the vtables of the objects that rpclocal's GetServerInterface
// and GetClientInterface return (the slots found by their symbols in rpclocal.pdb). At the push,
// before the packet is queued, it writes one `local_packet` trace line: the direction, the
// channel and opcode of the packet id, the packet's class (the `vftable` symbol of its vptr)
// and the values of the class's members, laid out by rpclocal.pdb's type information, which is
// read once per class.
//
// Left out: the CDAPacket base (use count, queue link, marshal state), padding members (`Pad`
// and then `_` or a hex digit) and the allocator bytes of the lists (`Allocator`, `AllocPad`), which hold uninitialised
// bytes. A pointer is written as null or "ptr", except:
//   - a pointer to char or wchar_t: its text up to the NUL;
//   - a pointer to numbers or void whose length is a member of the same struct (`<name>Size` or
//     `<stem>Size` in bytes; `<name>Count`, `<name>Length`, `<stem>Count` or `<stem>CharCount`
//     in elements, the stem being the name without `Buffer`, `Data`, `Chars`, `IDs` or a final
//     `s`; `Size` for `Buffer`): up to 32 values, else {"bytes":n,"fnv":"<FNV-1a of the bytes>"};
//   - a pointer to a struct: the struct's members, at most kMaxDepth pointers deep from the
//     packet (not a list node, which is written as a pointer).
// An array with such a length member has only that many elements written (the rest is not
// set). A struct left with one pointer or array without a length member and a member `Count`
// pairs these two.
// Three container shapes become arrays: a list (a `Head` / `_Myhead` pointer to nodes with
// `Next` and `Prev` and a `Size` / `_Mysize` count; the nodes' values), a range (`Begin` /
// `_Myfirst` to `End` / `_Mylast`; bytes are written as their number and hash) and a string
// (`_Bx`, `_Mysize`, `_Myres`; its text). A struct whose only member's name starts with `_` (a
// standard library wrapper) is written as that member. Floats have 9 significant digits,
// doubles 17; a value that is no finite number is written as its bit pattern.

namespace {

constexpr DWORD kTagUdt = 11;       // cvconst.h SymTagUDT
constexpr DWORD kTagEnum = 12;      // cvconst.h SymTagEnum
constexpr DWORD kTagPointer = 14;   // cvconst.h SymTagPointerType
constexpr DWORD kTagArray = 15;     // cvconst.h SymTagArrayType
constexpr DWORD kTagBaseType = 16;  // cvconst.h SymTagBaseType
constexpr DWORD kTagTypedef = 17;   // cvconst.h SymTagTypedef

constexpr DWORD kDataIsMember = 7;  // cvconst.h DataKind
constexpr DWORD kUdtUnion = 2;      // cvconst.h UdtKind

// cvconst.h BasicType
constexpr DWORD kBtVoid = 1;
constexpr DWORD kBtChar = 2;
constexpr DWORD kBtWChar = 3;
constexpr DWORD kBtInt = 6;
constexpr DWORD kBtUInt = 7;
constexpr DWORD kBtFloat = 8;
constexpr DWORD kBtBool = 10;
constexpr DWORD kBtLong = 13;
constexpr DWORD kBtULong = 14;
constexpr DWORD kBtChar16 = 30;
constexpr DWORD kBtChar32 = 31;
constexpr DWORD kBtChar8 = 32;

// Pointers followed from the packet.
constexpr int kMaxDepth = 6;

// List nodes and range elements written at most.
constexpr uint32_t kMaxItems = 4096;

// Characters of a text without a length member.
constexpr uint32_t kMaxText = 4096;

// Bytes of a block read at most.
constexpr uint64_t kMaxBlock = 1u << 20;

// A block of more values, or an array of more elements, is written as its hash.
constexpr uint64_t kMaxBlockValues = 32;
constexpr uint32_t kMaxArrayValues = 64;

// Slots of a vtable searched for a push function.
constexpr int kMaxVtableSlots = 160;

HANDLE g_PacketSymbols = reinterpret_cast<HANDLE>(static_cast<uintptr_t>(0x0F1F1F5F));

bool g_PacketSymbolsInitialised = false;

DWORD64 g_PacketSymbolBase = 0;

// The rpclocal.dll image the hooks and the type information belong to.
HMODULE g_PacketModule = nullptr;

uintptr_t g_PacketModuleEnd = 0;

int g_PushToServerSlot = -1;

int g_PushToClientSlot = -1;

// CDAPacket::PacketID, from the PDB when it has the member.
long g_PacketIdOffset = 0x0C;

SRWLOCK g_LocalPacketLock = SRWLOCK_INIT;

using FnPushToServer = void(__fastcall*)(void* self, void* unused, void* packet);

using FnPushToClient = void(__fastcall*)(void* self, void* unused, unsigned int clientID, void* packet);

FnPushToServer g_RealPushToServer = nullptr;

FnPushToClient g_RealPushToClient = nullptr;

// Copies size bytes from src; false when src is null or the read faults.
bool CopyGuarded(const void* src, void* dst, size_t size) {
    if (src == nullptr) {
        return false;
    }
    __try {
        std::memcpy(dst, src, size);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    return true;
}

DWORD TypeInfoDword(ULONG id, IMAGEHLP_SYMBOL_TYPE_INFO what) {
    DWORD value = 0;
    return SymGetTypeInfo(g_PacketSymbols, g_PacketSymbolBase, id, what, &value) ? value : 0;
}

ULONG64 TypeLength(ULONG id) {
    ULONG64 length = 0;
    SymGetTypeInfo(g_PacketSymbols, g_PacketSymbolBase, id, TI_GET_LENGTH, &length);
    return length;
}

std::string TypeName(ULONG id) {
    WCHAR* name = nullptr;
    if (!SymGetTypeInfo(g_PacketSymbols, g_PacketSymbolBase, id, TI_GET_SYMNAME, &name) || name == nullptr) {
        return std::string();
    }
    const std::string out = WideToUtf8(name);
    LocalFree(name);
    return out;
}

std::vector<ULONG> TypeChildren(ULONG id) {
    const DWORD count = TypeInfoDword(id, TI_GET_CHILDRENCOUNT);
    if (count == 0) {
        return {};
    }
    std::vector<char> buffer(sizeof(TI_FINDCHILDREN_PARAMS) + count * sizeof(ULONG));
    auto* params = reinterpret_cast<TI_FINDCHILDREN_PARAMS*>(buffer.data());
    params->Count = count;
    params->Start = 0;
    if (!SymGetTypeInfo(g_PacketSymbols, g_PacketSymbolBase, id, TI_FINDCHILDREN, params)) {
        return {};
    }
    return std::vector<ULONG>(params->ChildId, params->ChildId + count);
}

// The type index of a type by its name; 0 when the PDB has none.
ULONG TypeByName(const std::string& name) {
    std::vector<char> buffer(sizeof(SYMBOL_INFO) + 512);
    auto* sym = reinterpret_cast<SYMBOL_INFO*>(buffer.data());
    sym->SizeOfStruct = sizeof(SYMBOL_INFO);
    sym->MaxNameLen = 511;
    return SymGetTypeFromName(g_PacketSymbols, g_PacketSymbolBase, name.c_str(), sym) ? sym->TypeIndex : 0;
}

// How a value is written, read once from the PDB per type.
enum class ValueKind { Opaque, Signed, Unsigned, Bool, Float, Char, Array, Struct, Pointer };

struct TypePlan;

struct ValuePlan {
    ValueKind kind = ValueKind::Opaque;
    uint32_t size = 0;   // bytes of the value
    uint32_t count = 0;  // Array: elements
    // A bit field: its first bit and its width in bits.
    int bitPos = -1;
    uint32_t bits = 0;
    std::shared_ptr<ValuePlan> element;  // Array: the element; Pointer: the target
    TypePlan* type = nullptr;            // Struct
};

struct FieldPlan {
    std::string name;
    uint32_t offset = 0;
    ValuePlan value;
    // A pointer whose length is another member of the same struct: that member's offset and
    // width, and whether it counts elements (else bytes).
    int lengthOffset = -1;
    uint32_t lengthSize = 0;
    bool lengthInElements = false;
};

enum class Shape { Fields, List, Range, Text };

struct TypePlan {
    Shape shape = Shape::Fields;
    uint32_t size = 0;
    // Has Next and Prev pointers: a pointer to it is not followed (its list is walked).
    bool listNode = false;
    std::vector<FieldPlan> fields;
    // List: the head pointer and the count; Range: the begin and end pointers; Text: the buffer,
    // the length and the capacity.
    uint32_t first = 0;
    uint32_t second = 0;
    uint32_t third = 0;
    // List: the node's next pointer, its value and its size.
    uint32_t nextOffset = 0;
    uint32_t valueOffset = 0;
    uint32_t nodeSize = 0;
    // Text: characters the buffer holds itself.
    uint32_t inlineChars = 0;
    // List: the node value; Range: the element; Text: the character.
    ValuePlan item;
};

std::map<ULONG, std::unique_ptr<TypePlan>> g_TypePlans;

TypePlan* BuildType(ULONG type);

ValuePlan BuildValue(ULONG type) {
    ValuePlan value;
    const DWORD tag = TypeInfoDword(type, TI_GET_SYMTAG);
    if (tag == kTagTypedef) {
        return BuildValue(TypeInfoDword(type, TI_GET_TYPEID));
    }
    value.size = static_cast<uint32_t>(TypeLength(type));
    if (tag == kTagBaseType) {
        switch (TypeInfoDword(type, TI_GET_BASETYPE)) {
        case kBtVoid:
            value.kind = ValueKind::Opaque;
            break;
        case kBtBool:
            value.kind = ValueKind::Bool;
            break;
        case kBtFloat:
            value.kind = ValueKind::Float;
            break;
        case kBtChar:
        case kBtWChar:
        case kBtChar8:
        case kBtChar16:
        case kBtChar32:
            value.kind = ValueKind::Char;
            break;
        case kBtInt:
        case kBtLong:
            value.kind = ValueKind::Signed;
            break;
        default:
            value.kind = ValueKind::Unsigned;
            break;
        }
    } else if (tag == kTagEnum) {
        // The ID types are enums over unsigned int.
        const DWORD baseType = TypeInfoDword(type, TI_GET_BASETYPE);
        value.kind = baseType == kBtUInt || baseType == kBtULong ? ValueKind::Unsigned : ValueKind::Signed;
    } else if (tag == kTagPointer) {
        value.kind = ValueKind::Pointer;
        value.element = std::make_shared<ValuePlan>(BuildValue(TypeInfoDword(type, TI_GET_TYPEID)));
    } else if (tag == kTagArray) {
        value.kind = ValueKind::Array;
        value.count = TypeInfoDword(type, TI_GET_COUNT);
        value.element = std::make_shared<ValuePlan>(BuildValue(TypeInfoDword(type, TI_GET_TYPEID)));
    } else if (tag == kTagUdt) {
        // A declaration without a body: the type of that name that has one.
        ULONG defined = type;
        if (value.size == 0) {
            const ULONG named = TypeByName(TypeName(type));
            if (named != 0) {
                defined = named;
                value.size = static_cast<uint32_t>(TypeLength(named));
            }
        }
        value.kind = ValueKind::Struct;
        value.type = BuildType(defined);
    }
    return value;
}

// A padding member: `Pad` and then `_` or a hex digit (Pad_0x05, Pad02).
bool IsPadding(const std::string& name) {
    return name.size() > 3 && name.compare(0, 3, "Pad") == 0 &&
           (name[3] == '_' || std::isxdigit(static_cast<unsigned char>(name[3])));
}

// The channel 3 collision traces predate the float members. Keep their unsigned bit patterns
// and field names, without changing how Vector or Damage is printed in other packets. Older
// PDBs already have the trace fields.
bool CollectHitPosition(const FieldPlan& hit, std::vector<FieldPlan>& fields) {
    if (hit.value.kind != ValueKind::Struct || hit.value.size != 12 || hit.value.type->fields.size() != 3) {
        return false;
    }
    const auto& components = hit.value.type->fields;
    constexpr const char* names[] = {"x", "y", "z"};
    constexpr const char* keys[] = {"HitPosX", "HitPosY", "HitPosZ"};
    for (size_t i = 0; i < 3; ++i) {
        const auto& component = components[i];
        if (component.name != names[i] || component.value.kind != ValueKind::Float || component.value.size != 4) {
            return false;
        }
    }
    for (size_t i = 0; i < 3; ++i) {
        FieldPlan component = components[i];
        component.name = keys[i];
        component.offset += hit.offset;
        component.value.kind = ValueKind::Unsigned;
        fields.push_back(std::move(component));
    }
    return true;
}

// The data members of a type, those of its base classes included (offsets from the type's
// start), except the CDAPacket base, padding and allocator bytes.
void CollectMembers(ULONG type, uint32_t base, std::vector<FieldPlan>& fields) {
    for (const ULONG child : TypeChildren(type)) {
        const DWORD tag = TypeInfoDword(child, TI_GET_SYMTAG);
        const DWORD offset = TypeInfoDword(child, TI_GET_OFFSET);
        const ULONG childType = TypeInfoDword(child, TI_GET_TYPEID);
        if (tag == kSymTagBaseClass) {
            if (TypeName(childType) != "CDAPacket") {
                CollectMembers(childType, base + offset, fields);
            }
            continue;
        }
        if (tag != kSymTagData || TypeInfoDword(child, TI_GET_DATAKIND) != kDataIsMember) {
            continue;
        }
        FieldPlan field;
        field.name = TypeName(child);
        if (IsPadding(field.name) || field.name == "Allocator" || field.name == "AllocPad") {
            continue;
        }
        field.offset = base + offset;
        field.value = BuildValue(childType);
        if (field.value.kind == ValueKind::Opaque) {
            continue;
        }
        DWORD bitPos = 0;
        const ULONG64 bits = TypeLength(child);
        if (SymGetTypeInfo(g_PacketSymbols, g_PacketSymbolBase, child, TI_GET_BITPOSITION, &bitPos) && bits > 0 &&
            bits < static_cast<ULONG64>(field.value.size) * 8) {
            field.value.bitPos = static_cast<int>(bitPos);
            field.value.bits = static_cast<uint32_t>(bits);
        }
        if (field.name == "HitPos" && TypeName(type) == "SPMunitionCollisionInfo" &&
            CollectHitPosition(field, fields)) {
            continue;
        }
        if (field.name == "Damage" && TypeName(type) == "SPObjCollisionInfo" &&
            field.value.kind == ValueKind::Float && field.value.size == 4) {
            field.name = "DamageBits";
            field.value.kind = ValueKind::Unsigned;
        }
        fields.push_back(std::move(field));
    }
}

const FieldPlan* FindField(const TypePlan& plan, const char* name, const char* otherName) {
    for (const FieldPlan& field : plan.fields) {
        if (field.name == name || field.name == otherName) {
            return &field;
        }
    }
    return nullptr;
}

bool IsPointer(const FieldPlan* field) {
    return field != nullptr && field->value.kind == ValueKind::Pointer && field->value.element != nullptr;
}

bool IsCount(const FieldPlan* field) {
    return field != nullptr && (field->value.kind == ValueKind::Unsigned || field->value.kind == ValueKind::Signed) &&
           field->value.bitPos < 0;
}

bool EndsWith(const std::string& text, const std::string& suffix) {
    return text.size() > suffix.size() && text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
}

// A pointer to numbers, characters or void, or an array other than a text: a member whose length
// another member can hold.
bool HasLength(const FieldPlan& field) {
    return field.value.element != nullptr &&
           ((field.value.kind == ValueKind::Pointer && field.value.element->kind != ValueKind::Struct) ||
            (field.value.kind == ValueKind::Array && field.value.element->kind != ValueKind::Char));
}

// Pairs each pointer and array of HasLength with the member that holds its length; a struct with
// one such member left and a member `Count` pairs these two.
void PairLengths(TypePlan& plan) {
    FieldPlan* unpaired = nullptr;
    int unpairedCount = 0;
    for (FieldPlan& field : plan.fields) {
        if (!HasLength(field)) {
            continue;
        }
        const std::string& name = field.name;
        std::string stem = name;
        for (const char* suffix : {"Buffer", "Data", "Chars", "IDs", "s"}) {
            if (EndsWith(name, suffix)) {
                stem = name.substr(0, name.size() - std::strlen(suffix));
                break;
            }
        }
        const std::pair<std::string, bool> candidates[] = {
            {name + "Size", false},     {stem + "Size", false},  {name + "Count", true},
            {name + "Length", true},    {stem + "Count", true},  {stem + "CharCount", true},
            {name == "Buffer" ? "Size" : "", false}};
        for (const auto& candidate : candidates) {
            const FieldPlan* length =
                candidate.first.empty() ? nullptr : FindField(plan, candidate.first.c_str(), candidate.first.c_str());
            if (IsCount(length)) {
                field.lengthOffset = static_cast<int>(length->offset);
                field.lengthSize = length->value.size;
                field.lengthInElements = candidate.second;
                break;
            }
        }
        if (field.lengthOffset < 0) {
            unpaired = &field;
            ++unpairedCount;
        }
    }
    const FieldPlan* count = FindField(plan, "Count", "Count");
    if (unpairedCount == 1 && IsCount(count)) {
        unpaired->lengthOffset = static_cast<int>(count->offset);
        unpaired->lengthSize = count->value.size;
        unpaired->lengthInElements = true;
    }
}

// The container shapes (list, range, string); the length members of the pointers otherwise.
void SetShape(TypePlan& plan) {
    plan.listNode = IsPointer(FindField(plan, "Next", "_Next")) && IsPointer(FindField(plan, "Prev", "_Prev"));
    const FieldPlan* head = FindField(plan, "Head", "_Myhead");
    const FieldPlan* count = FindField(plan, "Size", "_Mysize");
    if (IsPointer(head) && IsCount(count) && head->value.element->kind == ValueKind::Struct &&
        head->value.element->type->listNode) {
        const TypePlan& node = *head->value.element->type;
        const FieldPlan* next = FindField(node, "Next", "_Next");
        const FieldPlan* value = FindField(node, "Value", "_Myval");
        if (value != nullptr) {
            plan.shape = Shape::List;
            plan.first = head->offset;
            plan.second = count->offset;
            plan.nextOffset = next->offset;
            plan.valueOffset = value->offset;
            plan.nodeSize = node.size;
            plan.item = value->value;
            return;
        }
    }
    const FieldPlan* begin = FindField(plan, "Begin", "_Myfirst");
    const FieldPlan* end = FindField(plan, "End", "_Mylast");
    if (IsPointer(begin) && IsPointer(end)) {
        plan.shape = Shape::Range;
        plan.first = begin->offset;
        plan.second = end->offset;
        plan.item = *begin->value.element;
        return;
    }
    const FieldPlan* buffer = FindField(plan, "_Bx", "_Bx");
    const FieldPlan* capacity = FindField(plan, "_Myres", "_Myres");
    if (buffer != nullptr && buffer->value.kind == ValueKind::Struct && !buffer->value.type->fields.empty() &&
        IsCount(count) && IsCount(capacity)) {
        const ValuePlan& inlineBuffer = buffer->value.type->fields[0].value;
        if (inlineBuffer.kind == ValueKind::Array && inlineBuffer.element->kind == ValueKind::Char) {
            plan.shape = Shape::Text;
            plan.first = buffer->offset;
            plan.second = count->offset;
            plan.third = capacity->offset;
            plan.inlineChars = inlineBuffer.count;
            plan.item = *inlineBuffer.element;
            return;
        }
    }
    PairLengths(plan);
}

TypePlan* BuildType(ULONG type) {
    const auto found = g_TypePlans.find(type);
    if (found != g_TypePlans.end()) {
        return found->second.get();
    }
    // Stored before the members are read, so a member that points back to the type finds it.
    TypePlan* plan = (g_TypePlans[type] = std::make_unique<TypePlan>()).get();
    plan->size = static_cast<uint32_t>(TypeLength(type));
    CollectMembers(type, 0, plan->fields);
    // A union: its first member.
    if (TypeInfoDword(type, TI_GET_UDTKIND) == kUdtUnion && plan->fields.size() > 1) {
        plan->fields.resize(1);
    }
    SetShape(*plan);
    return plan;
}

// ---------------------------------------------------------------------------
// Values written as JSON
// ---------------------------------------------------------------------------

uint64_t ReadUnsigned(const unsigned char* at, uint32_t size) {
    uint64_t value = 0;
    std::memcpy(&value, at, size < 8 ? size : 8);
    return value;
}

uint32_t ValueSize(const ValuePlan& value) {
    return value.kind == ValueKind::Struct && value.type != nullptr ? value.type->size : value.size;
}

void AppendHash(std::string& out, const unsigned char* bytes, uint64_t size) {
    char text[64];
    std::snprintf(text, sizeof(text), "{\"bytes\":%llu,\"fnv\":\"%08x\"}", static_cast<unsigned long long>(size),
                  Fnv1a(bytes, static_cast<unsigned long>(size)));
    out += text;
}

void AppendNumber(std::string& out, const ValuePlan& value, const unsigned char* at) {
    uint64_t raw = ReadUnsigned(at, value.size);
    uint32_t bits = value.size * 8;
    if (value.bitPos >= 0) {
        raw = (raw >> value.bitPos) & ((1ull << value.bits) - 1);
        bits = value.bits;
    }
    char text[48];
    if (value.kind == ValueKind::Bool) {
        out += raw != 0 ? "true" : "false";
        return;
    }
    if (value.kind == ValueKind::Float && value.size == 4) {
        float number = 0.0f;
        std::memcpy(&number, at, sizeof(number));
        if (std::isfinite(number)) {
            std::snprintf(text, sizeof(text), "%.9g", static_cast<double>(number));
        } else {
            std::snprintf(text, sizeof(text), "\"0x%08x\"", static_cast<unsigned int>(raw));
        }
    } else if (value.kind == ValueKind::Float && value.size == 8) {
        double number = 0.0;
        std::memcpy(&number, at, sizeof(number));
        if (std::isfinite(number)) {
            std::snprintf(text, sizeof(text), "%.17g", number);
        } else {
            std::snprintf(text, sizeof(text), "\"0x%016llx\"", static_cast<unsigned long long>(raw));
        }
    } else if (value.kind == ValueKind::Signed && bits > 0 && bits < 64) {
        if ((raw >> (bits - 1)) & 1) {
            raw |= ~0ull << bits;
        }
        std::snprintf(text, sizeof(text), "%lld", static_cast<long long>(raw));
    } else {
        std::snprintf(text, sizeof(text), "%llu", static_cast<unsigned long long>(raw));
    }
    out += text;
}

// count characters of charSize bytes, up to the first NUL, as a JSON string (single bytes as
// Latin-1).
void AppendText(std::string& out, const unsigned char* chars, uint64_t count, uint32_t charSize) {
    std::string text;
    if (charSize == 1) {
        for (uint64_t i = 0; i < count && chars[i] != 0; ++i) {
            const unsigned char c = chars[i];
            if (c < 0x80) {
                text += static_cast<char>(c);
            } else {
                text += static_cast<char>(0xC0 | (c >> 6));
                text += static_cast<char>(0x80 | (c & 0x3F));
            }
        }
    } else if (charSize == 2 || charSize == 4) {
        std::wstring wide;
        for (uint64_t i = 0; i < count; ++i) {
            const uint64_t c = ReadUnsigned(chars + i * charSize, charSize);
            if (c == 0) {
                break;
            }
            wide += static_cast<wchar_t>(c);
        }
        text = WideToUtf8(wide.c_str());
    }
    out += "\"" + JsonEscape(text) + "\"";
}

// At most maxChars characters at address, up to and without the first NUL or the first
// character that cannot be read.
std::vector<unsigned char> ReadChars(uintptr_t address, uint64_t maxChars, uint32_t charSize) {
    std::vector<unsigned char> bytes;
    unsigned char c[8] = {};
    for (uint64_t i = 0; i < maxChars && charSize <= sizeof(c); ++i) {
        if (!CopyGuarded(reinterpret_cast<const void*>(address + i * charSize), c, charSize) ||
            ReadUnsigned(c, charSize) == 0) {
            break;
        }
        bytes.insert(bytes.end(), c, c + charSize);
    }
    return bytes;
}

// The length member's value of a pointer field.
struct Length {
    uint64_t value = 0;
    bool inElements = false;
};

void AppendStruct(std::string& out, const TypePlan& plan, const unsigned char* data, int depth);

void AppendValue(std::string& out, const ValuePlan& value, const unsigned char* at, int depth,
                 const Length* length = nullptr);

void AppendPointer(std::string& out, const ValuePlan& value, uintptr_t address, int depth, const Length* length) {
    if (address == 0) {
        out += "null";
        return;
    }
    const ValuePlan& target = *value.element;
    if (depth >= kMaxDepth) {
        out += "\"ptr\"";
        return;
    }
    if (target.kind == ValueKind::Char) {
        const uint32_t charSize = target.size != 0 ? target.size : 1;
        uint64_t maxChars = kMaxText;
        if (length != nullptr) {
            maxChars = (std::min)(length->inElements ? length->value : length->value / charSize, kMaxBlock);
        }
        const std::vector<unsigned char> bytes = ReadChars(address, maxChars, charSize);
        AppendText(out, bytes.data(), bytes.size() / charSize, charSize);
        return;
    }
    if (target.kind == ValueKind::Struct) {
        if (target.type == nullptr || target.type->listNode || target.type->size == 0) {
            out += "\"ptr\"";
            return;
        }
        std::vector<unsigned char> data(target.type->size);
        if (!CopyGuarded(reinterpret_cast<const void*>(address), data.data(), data.size())) {
            out += "\"unreadable\"";
            return;
        }
        AppendStruct(out, *target.type, data.data(), depth + 1);
        return;
    }
    if (length == nullptr || target.kind == ValueKind::Pointer || target.kind == ValueKind::Array) {
        out += "\"ptr\"";
        return;
    }
    const uint32_t unit = target.size;
    const uint64_t bytes = length->inElements ? length->value * (unit != 0 ? unit : 1) : length->value;
    if (bytes > kMaxBlock) {
        out += "{\"bytes\":" + std::to_string(bytes) + ",\"fnv\":null}";
        return;
    }
    std::vector<unsigned char> block(static_cast<size_t>(bytes));
    if (bytes != 0 && !CopyGuarded(reinterpret_cast<const void*>(address), block.data(), block.size())) {
        out += "\"unreadable\"";
        return;
    }
    if (unit != 0 && target.kind != ValueKind::Opaque && bytes % unit == 0 && bytes / unit <= kMaxBlockValues) {
        out += "[";
        for (uint64_t i = 0; i < bytes / unit; ++i) {
            if (i != 0) {
                out += ",";
            }
            AppendNumber(out, target, block.data() + i * unit);
        }
        out += "]";
        return;
    }
    AppendHash(out, block.data(), bytes);
}

// An array: its elements, only the first `length` of them when another member holds its length.
void AppendArray(std::string& out, const ValuePlan& value, const unsigned char* at, int depth, const Length* length) {
    const ValuePlan& element = *value.element;
    const uint32_t elementSize = ValueSize(element);
    if (element.kind == ValueKind::Char) {
        AppendText(out, at, value.count, element.size);
        return;
    }
    uint32_t count = value.count;
    if (length != nullptr && elementSize != 0) {
        count = static_cast<uint32_t>(
            (std::min)(length->inElements ? length->value : length->value / elementSize, static_cast<uint64_t>(count)));
    }
    if (count > kMaxArrayValues || elementSize == 0) {
        AppendHash(out, at, static_cast<uint64_t>(count) * elementSize);
        return;
    }
    out += "[";
    for (uint32_t i = 0; i < count; ++i) {
        if (i != 0) {
            out += ",";
        }
        AppendValue(out, element, at + i * elementSize, depth);
    }
    out += "]";
}

void AppendValue(std::string& out, const ValuePlan& value, const unsigned char* at, int depth, const Length* length) {
    switch (value.kind) {
    case ValueKind::Struct:
        AppendStruct(out, *value.type, at, depth);
        return;
    case ValueKind::Array:
        AppendArray(out, value, at, depth, length);
        return;
    case ValueKind::Pointer:
        AppendPointer(out, value, static_cast<uintptr_t>(ReadUnsigned(at, sizeof(void*))), depth, length);
        return;
    default:
        AppendNumber(out, value, at);
        return;
    }
}

// A list: the values of its nodes, from the head's next node on.
void AppendList(std::string& out, const TypePlan& plan, const unsigned char* data, int depth) {
    const uintptr_t head = static_cast<uintptr_t>(ReadUnsigned(data + plan.first, sizeof(void*)));
    const uint64_t count = ReadUnsigned(data + plan.second, 4);
    std::vector<unsigned char> node(plan.nodeSize);
    out += "[";
    if (head != 0 && depth < kMaxDepth && CopyGuarded(reinterpret_cast<const void*>(head), node.data(), node.size())) {
        uintptr_t address = static_cast<uintptr_t>(ReadUnsigned(node.data() + plan.nextOffset, sizeof(void*)));
        for (uint64_t i = 0; i < count && i < kMaxItems && address != head && address != 0; ++i) {
            if (i != 0) {
                out += ",";
            }
            if (!CopyGuarded(reinterpret_cast<const void*>(address), node.data(), node.size())) {
                out += "\"unreadable\"";
                break;
            }
            AppendValue(out, plan.item, node.data() + plan.valueOffset, depth + 1);
            address = static_cast<uintptr_t>(ReadUnsigned(node.data() + plan.nextOffset, sizeof(void*)));
        }
    }
    out += "]";
}

void AppendRange(std::string& out, const TypePlan& plan, const unsigned char* data, int depth) {
    const uintptr_t begin = static_cast<uintptr_t>(ReadUnsigned(data + plan.first, sizeof(void*)));
    const uintptr_t end = static_cast<uintptr_t>(ReadUnsigned(data + plan.second, sizeof(void*)));
    const uint32_t elementSize = ValueSize(plan.item);
    if (begin == 0 || end <= begin || elementSize == 0 || depth >= kMaxDepth) {
        out += "[]";
        return;
    }
    const bool isBytes = plan.item.kind == ValueKind::Unsigned && elementSize == 1;
    const uint64_t maxItems = isBytes ? kMaxBlock : kMaxItems;
    const uint64_t count = (std::min)(static_cast<uint64_t>((end - begin) / elementSize), maxItems);
    std::vector<unsigned char> elements(static_cast<size_t>(count * elementSize));
    if (!CopyGuarded(reinterpret_cast<const void*>(begin), elements.data(), elements.size())) {
        out += "\"unreadable\"";
        return;
    }
    if (isBytes) {
        AppendHash(out, elements.data(), elements.size());
        return;
    }
    out += "[";
    for (uint64_t i = 0; i < count; ++i) {
        if (i != 0) {
            out += ",";
        }
        AppendValue(out, plan.item, elements.data() + i * elementSize, depth + 1);
    }
    out += "]";
}

// A string: its characters in the buffer itself while they fit, else behind the buffer's
// pointer.
void AppendString(std::string& out, const TypePlan& plan, const unsigned char* data) {
    const uint64_t size = ReadUnsigned(data + plan.second, 4);
    const uint64_t capacity = ReadUnsigned(data + plan.third, 4);
    const uint32_t charSize = plan.item.size != 0 ? plan.item.size : 1;
    if (capacity < plan.inlineChars) {
        AppendText(out, data + plan.first, (std::min)(size, static_cast<uint64_t>(plan.inlineChars)), charSize);
        return;
    }
    const uintptr_t address = static_cast<uintptr_t>(ReadUnsigned(data + plan.first, sizeof(void*)));
    const std::vector<unsigned char> bytes = ReadChars(address, (std::min)(size, kMaxBlock), charSize);
    AppendText(out, bytes.data(), bytes.size() / charSize, charSize);
}

void AppendStruct(std::string& out, const TypePlan& plan, const unsigned char* data, int depth) {
    switch (plan.shape) {
    case Shape::List:
        AppendList(out, plan, data, depth);
        return;
    case Shape::Range:
        AppendRange(out, plan, data, depth);
        return;
    case Shape::Text:
        AppendString(out, plan, data);
        return;
    default:
        break;
    }
    if (plan.fields.size() == 1 && plan.fields[0].name.rfind('_', 0) == 0) {
        AppendValue(out, plan.fields[0].value, data + plan.fields[0].offset, depth);
        return;
    }
    out += "{";
    bool first = true;
    for (const FieldPlan& field : plan.fields) {
        if (!first) {
            out += ",";
        }
        first = false;
        out += "\"" + JsonEscape(field.name) + "\":";
        Length length;
        if (field.lengthOffset >= 0) {
            length.value = ReadUnsigned(data + field.lengthOffset, field.lengthSize);
            length.inElements = field.lengthInElements;
        }
        AppendValue(out, field.value, data + field.offset, depth, field.lengthOffset >= 0 ? &length : nullptr);
    }
    out += "}";
}

// ---------------------------------------------------------------------------
// Packet classes and the hooks
// ---------------------------------------------------------------------------

struct PacketClass {
    std::string name;
    TypePlan* plan = nullptr;
};

// By vptr.
std::map<uintptr_t, PacketClass> g_PacketClasses;

const PacketClass& ClassOfVptr(uintptr_t vptr) {
    const auto found = g_PacketClasses.find(vptr);
    if (found != g_PacketClasses.end()) {
        return found->second;
    }
    PacketClass& entry = g_PacketClasses[vptr];
    std::vector<char> buffer(sizeof(SYMBOL_INFO) + 512);
    auto* sym = reinterpret_cast<SYMBOL_INFO*>(buffer.data());
    sym->SizeOfStruct = sizeof(SYMBOL_INFO);
    sym->MaxNameLen = 511;
    DWORD64 displacement = 0;
    const std::string suffix = "::`vftable'";
    if (SymFromAddr(g_PacketSymbols, static_cast<DWORD64>(vptr), &displacement, sym) && displacement == 0) {
        const std::string name(sym->Name, sym->NameLen);
        if (EndsWith(name, suffix)) {
            entry.name = name.substr(0, name.size() - suffix.size());
            const ULONG type = TypeByName(entry.name);
            if (type != 0) {
                entry.plan = BuildType(type);
            }
        }
    }
    if (entry.name.empty()) {
        // The vptr as an offset in rpclocal.dll, which does not change between runs.
        const uintptr_t base = reinterpret_cast<uintptr_t>(g_PacketModule);
        char text[48];
        if (vptr >= base && vptr < g_PacketModuleEnd) {
            std::snprintf(text, sizeof(text), "rpclocal+0x%x", static_cast<unsigned int>(vptr - base));
        } else {
            std::snprintf(text, sizeof(text), "unknown");
        }
        entry.name = text;
    }
    return entry;
}

// The log event of a packet that local_packet_events names: the members of its `Wire` struct are
// fields of the event itself. All text is lower case, like the keys of [expect].
void LogLocalPacketEvent(const char* direction, const std::string& className, const std::string& fields) {
    for (const std::string& name : g_Config.localPacketEvents) {
        if (ToLower(className).find(name) == std::string::npos) {
            continue;
        }
        const std::string wire = "{\"Wire\":{";
        std::string members = "\"fields\":" + (fields.empty() ? "null" : fields);
        if (fields.compare(0, wire.size(), wire) == 0) {
            members = fields.substr(wire.size(), fields.size() - wire.size() - 2);
        }
        // `kind` last: a member may have the same name, and a reader takes the last one.
        WriteLogLine("\"event\":\"local_packet\",\"frame\":" + std::to_string(g_TotalFrames) +
                     (members.empty() ? "" : "," + ToLower(members)) + ",\"dir\":\"" + direction +
                     "\",\"kind\":\"" + JsonEscape(name) + "\"");
        CountGameEvent("local_packet." + name);
        return;
    }
}

void TraceLocalPacket(const char* direction, const void* packet) {
    std::string body = std::string("\"event\":\"local_packet\",\"dir\":\"") + direction + "\"";
    std::string className;
    std::string fields;
    AcquireSRWLockExclusive(&g_LocalPacketLock);
    uintptr_t vptr = 0;
    unsigned int packetId = 0;
    if (!CopyGuarded(packet, &vptr, sizeof(vptr)) ||
        !CopyGuarded(static_cast<const unsigned char*>(packet) + g_PacketIdOffset, &packetId, sizeof(packetId))) {
        body += packet == nullptr ? ",\"packet\":null" : ",\"packet\":\"unreadable\"";
    } else {
        const PacketClass& cls = ClassOfVptr(vptr);
        char text[64];
        std::snprintf(text, sizeof(text), ",\"ch\":%u,\"op\":%u", packetId >> 16, packetId & 0xFFFFu);
        body += text;
        className = cls.name;
        body += ",\"type\":\"" + JsonEscape(cls.name) + "\"";
        if (cls.plan != nullptr && cls.plan->size != 0) {
            std::vector<unsigned char> data(cls.plan->size);
            if (CopyGuarded(packet, data.data(), data.size())) {
                AppendStruct(fields, *cls.plan, data.data(), 0);
                body += ",\"fields\":" + fields;
            } else {
                body += ",\"fields\":\"unreadable\"";
            }
        }
    }
    ReleaseSRWLockExclusive(&g_LocalPacketLock);
    if (g_Config.localPacketTrace) {
        AppendTraceLine(body);
    }
    LogLocalPacketEvent(direction, className, fields);
}

void __fastcall HookPushToServer(void* self, void* unused, void* packet) {
    TraceLocalPacket("to_server", packet);
    g_RealPushToServer(self, unused, packet);
}

void __fastcall HookPushToClient(void* self, void* unused, unsigned int clientID, void* packet) {
    TraceLocalPacket("to_client", packet);
    g_RealPushToClient(self, unused, clientID, packet);
}

// The slot of an object's vtable whose function's symbol ends with `suffix`; -1 when none of the
// slots up to the first one outside rpclocal.dll has it.
int FindVtableSlot(void* object, const char* suffix) {
    void** vtable = nullptr;
    if (!CopyGuarded(object, &vtable, sizeof(vtable))) {
        return -1;
    }
    std::vector<char> buffer(sizeof(SYMBOL_INFO) + 512);
    auto* sym = reinterpret_cast<SYMBOL_INFO*>(buffer.data());
    for (int slot = 0; slot < kMaxVtableSlots; ++slot) {
        void* function = nullptr;
        if (!CopyGuarded(&vtable[slot], &function, sizeof(function))) {
            return -1;
        }
        const uintptr_t address = reinterpret_cast<uintptr_t>(function);
        if (address < reinterpret_cast<uintptr_t>(g_PacketModule) || address >= g_PacketModuleEnd) {
            return -1;
        }
        sym->SizeOfStruct = sizeof(SYMBOL_INFO);
        sym->MaxNameLen = 511;
        DWORD64 displacement = 0;
        if (SymFromAddr(g_PacketSymbols, static_cast<DWORD64>(address), &displacement, sym) && displacement == 0 &&
            EndsWith(std::string(sym->Name, sym->NameLen), suffix)) {
            return slot;
        }
    }
    return -1;
}

// rpclocal.pdb for the module at its address; the type information of the previous image is
// dropped.
bool LoadPacketSymbols(HMODULE mod) {
    g_PacketClasses.clear();
    g_TypePlans.clear();
    if (!g_PacketSymbolsInitialised) {
        SymSetOptions(SymGetOptions() | SYMOPT_UNDNAME);
        g_PacketSymbolsInitialised = SymInitialize(g_PacketSymbols, GetExeDir().c_str(), FALSE) != FALSE;
        if (!g_PacketSymbolsInitialised) {
            return false;
        }
    }
    if (g_PacketSymbolBase != 0) {
        SymUnloadModule64(g_PacketSymbols, g_PacketSymbolBase);
        g_PacketSymbolBase = 0;
    }
    char path[MAX_PATH] = {};
    GetModuleFileNameA(mod, path, MAX_PATH);
    MODULEINFO info = {};
    K32GetModuleInformation(GetCurrentProcess(), mod, &info, sizeof(info));
    g_PacketModuleEnd = reinterpret_cast<uintptr_t>(mod) + info.SizeOfImage;
    g_PacketSymbolBase = SymLoadModuleEx(g_PacketSymbols, nullptr, path, nullptr,
                                         static_cast<DWORD64>(reinterpret_cast<uintptr_t>(mod)), info.SizeOfImage,
                                         nullptr, 0);
    if (g_PacketSymbolBase == 0) {
        return false;
    }
    const ULONG packetType = TypeByName("CDAPacket");
    const long idOffset = packetType != 0 ? PdbMemberOffset(g_PacketSymbols, g_PacketSymbolBase, packetType,
                                                            L"PacketID", 0)
                                          : -1;
    if (idOffset >= 0) {
        g_PacketIdOffset = idOffset;
    }
    return true;
}

bool SlotHolds(void* object, int slot, void* function) {
    void** vtable = nullptr;
    void* current = nullptr;
    return CopyGuarded(object, &vtable, sizeof(vtable)) && CopyGuarded(&vtable[slot], &current, sizeof(current)) &&
           current == function;
}

}  // namespace

void InstallLocalPacketHooks() {
    if (!g_Config.localPacketTrace && g_Config.localPacketEvents.empty()) {
        return;
    }
    const HMODULE mod = GetModuleHandleA("rpclocal.dll");
    if (mod == nullptr) {
        return;
    }
    using FnGetInterface = void*(__cdecl*)();
    const auto getServer = reinterpret_cast<FnGetInterface>(GetProcAddress(mod, "GetServerInterface"));
    const auto getClient = reinterpret_cast<FnGetInterface>(GetProcAddress(mod, "GetClientInterface"));
    if (getServer == nullptr || getClient == nullptr) {
        return;
    }
    void* server = getServer();
    void* client = getClient();
    if (mod == g_PacketModule) {
        if (g_PushToServerSlot < 0 || g_PushToClientSlot < 0 ||
            (SlotHolds(server, g_PushToServerSlot, reinterpret_cast<void*>(&HookPushToServer)) &&
             SlotHolds(client, g_PushToClientSlot, reinterpret_cast<void*>(&HookPushToClient)))) {
            return;
        }
    } else {
        g_PacketModule = mod;
        const bool symbols = LoadPacketSymbols(mod);
        g_PushToServerSlot = symbols ? FindVtableSlot(server, "::PushToServer") : -1;
        g_PushToClientSlot = symbols ? FindVtableSlot(client, "::PushToClient") : -1;
    }
    const bool ok = g_PushToServerSlot >= 0 && g_PushToClientSlot >= 0;
    if (ok) {
        ReplaceVtableSlot(server, static_cast<size_t>(g_PushToServerSlot), reinterpret_cast<void*>(&HookPushToServer),
                          reinterpret_cast<void**>(&g_RealPushToServer));
        ReplaceVtableSlot(client, static_cast<size_t>(g_PushToClientSlot), reinterpret_cast<void*>(&HookPushToClient),
                          reinterpret_cast<void**>(&g_RealPushToClient));
    }
    char msg[256];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"local_packet_hook\",\"ok\":%s,\"symbols\":%s,\"push_to_server_slot\":%d,"
                  "\"push_to_client_slot\":%d,\"packet_id_offset\":%ld,\"frame\":%d",
                  ok ? "true" : "false", g_PacketSymbolBase != 0 ? "true" : "false", g_PushToServerSlot,
                  g_PushToClientSlot, g_PacketIdOffset, g_TotalFrames);
    WriteLogLine(msg);
}

}  // namespace probe
