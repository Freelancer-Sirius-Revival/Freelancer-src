// The ALE node-library data: the readers of ramps, node properties and node links, and the
// writers of node properties.
// Declared in NodeLibraryFile.h.
//
// Retail: alchemy.dll, Src\Alchemy\FxNodeLibrary.cpp.

#include "Shared.h"
#include "NodeLibraryFile.h"
#include "Decomp/BitCast.h"
#include "Render/ICamera.h"

// The concrete ramp classes the node-lib readers construct with `new`.
#include "Ramp.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <intrin.h>
#include <xmmintrin.h>

namespace AlchemyImpl
{
    const unsigned long ALE_VERSION10_BITS = 0x3F800000;
    const unsigned long ALE_VERSION11_BITS = 0x3F8CCCCD; // 1.1f

    // Constants local to this file.
    namespace
    {
        // The animated transform header: three packed-mode bytes, then this byte, which has
        // TRANSFORM_HEADER_HAS_CHANNELS set when the nine channels follow.
        constexpr int TRANSFORM_HEADER_CHANNELS_BYTE = 3;
        constexpr unsigned char TRANSFORM_HEADER_HAS_CHANNELS = 0x80;

        // The LOD curve hashes of old node libraries and the hashes of Emitter_LODCurve and
        // Appearance_LODCurve that replace them.
        constexpr unsigned long OLD_EMITTER_LOD_CURVE_HASH = 0xEE1429BA;
        constexpr unsigned long EMITTER_LOD_CURVE_HASH = 0xFE077E05;
        constexpr unsigned long OLD_APPEARANCE_LOD_CURVE_HASH = 0xF0382D6B;
        constexpr unsigned long APPEARANCE_LOD_CURVE_HASH = 0x0C53B008;

        // The type word that ends a node's property list.
        constexpr unsigned short NODE_LIB_TYPE_END = 0;
    } // namespace
    template <typename InterfaceType>
    struct AlchemyReaderRef
    {
        InterfaceType* Pointer;

        explicit AlchemyReaderRef(InterfaceType* pointer = nullptr) : Pointer(pointer) {}
        AlchemyReaderRef(const AlchemyReaderRef&) = delete;
        AlchemyReaderRef& operator=(const AlchemyReaderRef&) = delete;
        ~AlchemyReaderRef() { ReleaseDescriptorSlot(Pointer); }

        InterfaceType* Detach()
        {
            InterfaceType* result = Pointer;
            Pointer = nullptr;
            return result;
        }
    };

    // Target mutations are interleaved with the chunk reads.
    // Retail: 0x0622ae40
    int ReadRampSingleBlock(ALEChunk* chunk, IRampSingle* target)
    {
        if (target == nullptr)
            return GR_GENERIC;
        target->Reset();
        unsigned char mode;
        if (chunk->ReadBytes(&mode, sizeof(mode)) < 0)
            return GR_ALE_LOAD_FAIL;
        target->SetMode(mode);
        unsigned char count;
        int result = chunk->ReadBytes(&count, sizeof(count));
        if (result < 0)
            return GR_ALE_LOAD_FAIL;
        for (unsigned char index = 0; index < count; ++index)
        {
            float time;
            if (chunk->ReadBytes(&time, sizeof(time)) < 0)
                return GR_ALE_LOAD_FAIL;
            float value;
            result = chunk->ReadBytes(&value, sizeof(value));
            if (result < 0)
                return GR_ALE_LOAD_FAIL;
            target->AddKey(time, &value);
        }
        return result;
    }

    // Mode/count bytes followed by time and three-float colour.
    // Retail: 0x0622af10
    int ReadRampColorBlock(ALEChunk* chunk, IRampColor* target)
    {
        if (target == nullptr)
            return GR_GENERIC;
        target->Reset();
        unsigned char mode;
        if (chunk->ReadBytes(&mode, sizeof(mode)) < 0)
            return GR_ALE_LOAD_FAIL;
        target->SetMode(mode);
        unsigned char count;
        int result = chunk->ReadBytes(&count, sizeof(count));
        if (result < 0)
            return GR_ALE_LOAD_FAIL;
        for (unsigned char index = 0; index < count; ++index)
        {
            float time;
            if (chunk->ReadBytes(&time, sizeof(time)) < 0)
                return GR_ALE_LOAD_FAIL;
            float rgb[3];
            result = chunk->ReadBytes(rgb, sizeof(rgb));
            if (result < 0)
                return GR_ALE_LOAD_FAIL;
            target->AddKey(time, rgb);
        }
        return result;
    }

    static void DumpUnknownRampVersion(int line)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s",
              __FILE__,
              line, "Unknown version");
    }

    // Reset, header, SetWeight, keys, then SetLoopType.
    // Retail: 0x06227a20
    int ReadAnimatedSingleBlock(ALEChunk* chunk, IFxAnimatedSingle* target)
    {
        if (target == nullptr)
            return GR_GENERIC;
        target->Reset();
        float weight;
        if (chunk->ReadBytes(&weight, sizeof(weight)) < 0)
            return GR_ALE_LOAD_FAIL;
        unsigned short loopType;
        if (chunk->ReadBytes(&loopType, sizeof(loopType)) < 0)
            return GR_ALE_LOAD_FAIL;
        unsigned short keyCount;
        int result = chunk->ReadBytes(&keyCount, sizeof(keyCount));
        if (result < 0)
            return GR_ALE_LOAD_FAIL;
        target->SetWeight(weight);
        for (unsigned short index = 0; index < keyCount; ++index)
        {
            float time;
            float value[3] = {0.0f, 0.0f, 0.0f};
            if (chunk->ReadBytes(&time, sizeof(time)) < 0)
                return GR_ALE_LOAD_FAIL;
            result = chunk->ReadBytes(value, sizeof(value));
            if (result < 0)
                return GR_ALE_LOAD_FAIL;
            target->AddKey(time, value);
        }
        if (target->SetLoopType(loopType) == GR_OK || loopType == 0)
            return result;

        g_Fdump(FDUMP_WARNING, FDUMP_WARNING_FMT,
              __FILE__, __LINE__, "Failed to set non-zero loop type for animated single on load.\n");
        return GR_GENERIC;
    }

    // ALE 1.0 stores one track at time zero. ALE 1.1 stores a mode and timed tracks.
    // The temporary child exists before its time is read.
    // Retail: 0x06227c70
    int ReadAnimatedSingleRamp(ALEChunk* chunk, INestedSingleRamp* outer,
                               unsigned long versionBits)
    {
        if (outer == nullptr)
            return GR_GENERIC;
        outer->Reset();
        if (versionBits == ALE_VERSION10_BITS)
        {
            AlchemyReaderRef<IFxAnimatedSingle> child(new CFXAnimatedSingle());
            const int result = ReadAnimatedSingleBlock(chunk, child.Pointer);
            if (result < 0)
                return GR_ALE_LOAD_FAIL;
            outer->AddKey(0.0f, child.Pointer);
            return result;
        }
        if (versionBits == ALE_VERSION11_BITS)
        {
            unsigned char mode;
            if (chunk->ReadBytes(&mode, sizeof(mode)) < 0)
                return GR_ALE_LOAD_FAIL;
            outer->SetMode(mode);
            unsigned char count;
            int result = chunk->ReadBytes(&count, sizeof(count));
            if (result < 0)
                return GR_ALE_LOAD_FAIL;
            for (unsigned char index = 0; index < count; ++index)
            {
                AlchemyReaderRef<IFxAnimatedSingle> child(new CFXAnimatedSingle());
                float time;
                if (chunk->ReadBytes(&time, sizeof(time)) < 0)
                    return GR_ALE_LOAD_FAIL;
                result = ReadAnimatedSingleBlock(chunk, child.Pointer);
                if (result < 0)
                    return GR_ALE_LOAD_FAIL;
                outer->AddKey(time, child.Pointer);
            }
            return result;
        }
        DumpUnknownRampVersion(__LINE__);
        return GR_GENERIC;
    }

    // Packed modes and, under the header sign gate, nine channels.
    // Retail: 0x062280a0
    int ReadAnimatedTransform(ALEChunk* chunk, IAnimatedTransform* anim,
                              unsigned long versionBits)
    {
        if (anim == nullptr)
            return GR_GENERIC;
        signed char header[4];
        int result = chunk->ReadBytes(header, sizeof(header));
        if (result < 0)
            return GR_ALE_LOAD_FAIL;
        anim->SetPackedModes((unsigned long)(long)header[0],
                             (unsigned long)(long)header[1],
                             (unsigned long)(long)header[2]);
        if (header[TRANSFORM_HEADER_CHANNELS_BYTE] >= 0)
            return result;
        for (unsigned long channel = 0; channel < CFXAnimatedTransform::CHANNEL_COUNT; ++channel)
        {
            AlchemyReaderRef<IDAComponent> child;
            anim->GetChild(channel, &child.Pointer);
            result = ReadAnimatedSingleRamp(chunk,
                                            static_cast<INestedSingleRamp*>(child.Pointer),
                                            versionBits);
            if (result < 0)
                return GR_ALE_LOAD_FAIL;
        }
        anim->UpdateChannelFlags();
        return result;
    }

    // ReadNodeLibProperty's FX_PROP_SINGLE_RAMP_RAMP case. Empty children receive a zero key only after
    // the version-specific read completed; every getter reloads the live key count.
    static void ReadNestedSingleRamp(ALEChunk* chunk, INestedSingleRamp* ramp,
                                      unsigned long versionBits)
    {
        ramp->Reset();
        if (versionBits == ALE_VERSION10_BITS)
        {
            AlchemyReaderRef<IRampSingle> child(new CRampSingle());
            if (ReadRampSingleBlock(chunk, child.Pointer) < 0)
                return;
            ramp->AddKey(0.0f, child.Pointer);
        }
        else if (versionBits == ALE_VERSION11_BITS)
        {
            unsigned char mode;
            if (chunk->ReadBytes(&mode, sizeof(mode)) < 0)
                return;
            ramp->SetMode(mode);
            unsigned char count;
            if (chunk->ReadBytes(&count, sizeof(count)) < 0)
                return;
            for (unsigned char index = 0; index < count; ++index)
            {
                AlchemyReaderRef<IRampSingle> child(new CRampSingle());
                float time;
                if (chunk->ReadBytes(&time, sizeof(time)) < 0)
                    return;
                if (ReadRampSingleBlock(chunk, child.Pointer) < 0)
                    return;
                ramp->AddKey(time, child.Pointer);
            }
        }
        else
        {
            DumpUnknownRampVersion(__LINE__);
            return;
        }
        for (int index = 0; index < ramp->GetKeyCount(); ++index)
        {
            AlchemyReaderRef<IDAComponent> child;
            ramp->GetKeyValue(index, &child.Pointer);
            IRampSingle* track = static_cast<IRampSingle*>(child.Pointer);
            if (track->GetKeyCount() == 0)
            {
                const float zero = 0.0f;
                track->AddKey(0.0f, &zero);
            }
        }
    }

    // ReadNodeLibProperty's FX_PROP_COLOR_RAMP_RAMP case, with a grey default for empty
    // colour tracks.
    static void ReadNestedColorRamp(ALEChunk* chunk, IRampColorRamp* ramp,
                                     unsigned long versionBits)
    {
        ramp->Reset();
        if (versionBits == ALE_VERSION10_BITS)
        {
            AlchemyReaderRef<IRampColor> child(new CRampColor());
            if (ReadRampColorBlock(chunk, child.Pointer) < 0)
                return;
            ramp->AddKey(0.0f, child.Pointer);
        }
        else if (versionBits == ALE_VERSION11_BITS)
        {
            unsigned char mode;
            if (chunk->ReadBytes(&mode, sizeof(mode)) < 0)
                return;
            ramp->SetMode(mode);
            unsigned char count;
            if (chunk->ReadBytes(&count, sizeof(count)) < 0)
                return;
            for (unsigned char index = 0; index < count; ++index)
            {
                AlchemyReaderRef<IRampColor> child(new CRampColor());
                float time;
                if (chunk->ReadBytes(&time, sizeof(time)) < 0)
                    return;
                if (ReadRampColorBlock(chunk, child.Pointer) < 0)
                    return;
                ramp->AddKey(time, child.Pointer);
            }
        }
        else
        {
            DumpUnknownRampVersion(__LINE__);
            return;
        }
        for (int index = 0; index < ramp->GetKeyCount(); ++index)
        {
            AlchemyReaderRef<IRampColor> child;
            ramp->GetKeyValue(index, &child.Pointer);
            if (child.Pointer->GetKeyCount() == 0)
            {
                const float grey[3] = {0.8f, 0.8f, 0.8f};
                child.Pointer->AddKey(0.0f, grey);
            }
        }
    }


    // The helpers below call IGenericFx (AlchemyInternal.h) on the stored node pointer with
    // no QueryInterface.
    IGenericFx* AsFXNode(void* node)
    {
        return static_cast<IGenericFx*>(node);
    }

    // Null for a null node.
    // Retail: 0x06201e90
    IDAComponent* CallGetAttachParent(void* node)
    {
        return (node != nullptr) ? AsFXNode(node)->GetAttachParent() : nullptr;
    }

    IDAComponent* CallGetFirstChild(void* node)
    {
        return (node != nullptr) ? AsFXNode(node)->GetFirstChild() : nullptr;
    }

    IDAComponent* CallGetNextSibling(void* node)
    {
        return (node != nullptr) ? AsFXNode(node)->GetNextSibling() : nullptr;
    }

    // Insert after all siblings with the same sort key.
    // Retail: 0x06201e00
    void LinkNodeTree(IDAComponent* parent, IDAComponent* child)
    {
        IGenericFx* const parentNode = AsFXNode(parent);
        IGenericFx* const childNode = AsFXNode(child);
        childNode->SetParent(parent);
        IDAComponent* const first = parentNode->GetFirstChild();
        if (first == nullptr)
        {
            parentNode->SetFirstChild(child);
            return;
        }
        const int childKey = childNode->GetSortKey();
        IDAComponent* cursor = parentNode->GetFirstChild();
        IDAComponent* prev = nullptr;
        while (cursor != nullptr)
        {
            if (AsFXNode(cursor)->GetSortKey() > childKey)
                break;
            prev = cursor;
            cursor = AsFXNode(cursor)->GetNextSibling();
        }
        if (prev != nullptr)
            AsFXNode(prev)->SetNextSibling(child);
        else
            parentNode->SetFirstChild(child);
        if (cursor != nullptr)
            AsFXNode(cursor)->SetPrevSibling(child);
        childNode->SetPrevSibling(prev);
        childNode->SetNextSibling(cursor);
    }

    // The type word of a property in an ALE node-library stream: the FXPropKind in the low
    // 15 bits, and for a bool its value in bit 15.
    const unsigned long NODE_LIB_TYPE_KIND_MASK = 0x7FFF;
    const unsigned long NODE_LIB_TYPE_BOOL_SET = 0x8000;

    // Map old LOD curve hashes to Emitter_LODCurve and Appearance_LODCurve.
    unsigned long RemapNodeLibHash(unsigned long hash)
    {
        if (hash == OLD_EMITTER_LOD_CURVE_HASH)
            return EMITTER_LOD_CURVE_HASH;
        if (hash == OLD_APPEARANCE_LOD_CURVE_HASH)
            return APPEARANCE_LOD_CURVE_HASH;
        return hash;
    }

    // A version 1.0 file writes FX_PROP_SINGLE_RAMP_RAMP, FX_PROP_COLOR_RAMP_RAMP and
    // FX_PROP_ANIMATED_SINGLE_RAMP as FX_PROP_SINGLE_RAMP, FX_PROP_COLOR_RAMP and
    // FX_PROP_ANIMATED_SINGLE.
    unsigned long RemapNodeLibKind(unsigned long kind, unsigned long versionBits)
    {
        if (versionBits != ALE_VERSION10_BITS)
            return kind;
        if (kind == FX_PROP_SINGLE_RAMP)
            return FX_PROP_SINGLE_RAMP_RAMP;
        if (kind == FX_PROP_COLOR_RAMP)
            return FX_PROP_COLOR_RAMP_RAMP;
        if (kind == FX_PROP_ANIMATED_SINGLE)
            return FX_PROP_ANIMATED_SINGLE_RAMP;
        return kind;
    }


    // One property; the stream continues whatever happens here.
    // Retail: 0x062291a0
    static void ReadNodeLibProperty(ALEChunk* chunk, IFxNodePropertySet* set,
                                    unsigned long hash, unsigned long type,
                                    unsigned long versionBits)
    {
        const unsigned long kind = type & NODE_LIB_TYPE_KIND_MASK;
        if (kind == FX_PROP_BOOL)
        {
            set->SetPropBool(hash, (type & NODE_LIB_TYPE_BOOL_SET) == NODE_LIB_TYPE_BOOL_SET ? 1 : 0);
        }
        else if (kind == FX_PROP_INT || kind == FX_PROP_FLOAT)
        {
            unsigned long value;
            if (chunk->ReadBytes(&value, sizeof(value)) < 0)
                return;
            if (kind == FX_PROP_INT)
            {
                set->SetPropInt(hash, value);
            }
            else
            {
                float floatValue;
                BitCopy(floatValue, value); // a file dword, passed on unchanged
                set->SetPropFloat(hash, floatValue);
            }
        }
        else if (kind == FX_PROP_NAME)
        {
            char name[ALE_NAME_MAX];
            if (chunk->ReadString(name, ALE_NAME_MAX) < 0)
                return;
            set->SetPropName(hash, name);
        }
        else if (kind == FX_PROP_PAIR)
        {
            unsigned long pair[2];
            if (chunk->ReadBytes(pair, sizeof(pair)) < 0)
                return;
            set->SetPropPair(hash, pair);
        }
        else if (kind == FX_PROP_SINGLE_RAMP)
        {
            AlchemyReaderRef<IRampSingle> ramp;
            set->GetPropSingleRamp(hash, &ramp.Pointer);
            ReadRampSingleBlock(chunk, ramp.Pointer);
        }
        else if (kind == FX_PROP_COLOR_RAMP)
        {
            AlchemyReaderRef<IRampColor> ramp;
            set->GetPropColorRamp(hash, &ramp.Pointer);
            ReadRampColorBlock(chunk, ramp.Pointer);
        }
        else if (kind == FX_PROP_ANIMATED_SINGLE)
        {
            AlchemyReaderRef<IFxAnimatedSingle> single;
            set->GetPropAnimatedSingle(hash, &single.Pointer);
            ReadAnimatedSingleBlock(chunk, single.Pointer);
        }
        else if (kind == FX_PROP_TRANSFORM)
        {
            AlchemyReaderRef<IAnimatedTransform> anim;
            set->GetPropTransform(hash, &anim.Pointer);
            ReadAnimatedTransform(chunk, anim.Pointer, versionBits);
        }
        else if (kind == FX_PROP_SINGLE_RAMP_RAMP)
        {
            AlchemyReaderRef<INestedSingleRamp> ramp;
            if (set->GetPropSingleRampRamp(hash, &ramp.Pointer) < 0)
            {
                ReleaseDescriptorSlot(ramp.Pointer);
                AlchemyReaderRef<IDAComponent> created;
                CreateRampKeyValue("FxRampSingleRamp", &created.Pointer);
                ramp.Pointer = static_cast<INestedSingleRamp*>(created.Detach());
            }
            if (ramp.Pointer != nullptr)
                ReadNestedSingleRamp(chunk, ramp.Pointer, versionBits);
        }
        else if (kind == FX_PROP_COLOR_RAMP_RAMP)
        {
            AlchemyReaderRef<IRampColorRamp> ramp;
            set->GetPropColorRampRamp(hash, &ramp.Pointer);
            if (ramp.Pointer != nullptr)
                ReadNestedColorRamp(chunk, ramp.Pointer, versionBits);
        }
        else if (kind == FX_PROP_ANIMATED_SINGLE_RAMP)
        {
            AlchemyReaderRef<INestedSingleRamp> ramp;
            if (set->GetPropAnimatedSingleRamp(hash, &ramp.Pointer) < 0)
            {
                ReleaseDescriptorSlot(ramp.Pointer);
                AlchemyReaderRef<IDAComponent> created;
                CreateRampKeyValue("FxAnimatedSingleRamp", &created.Pointer);
                ramp.Pointer = static_cast<INestedSingleRamp*>(created.Detach());
            }
            ReadAnimatedSingleRamp(chunk, ramp.Pointer, versionBits);
        }
        else
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s", __FILE__, __LINE__,
                  "Unknown type of property");
        }
    }


    // The node library loader's property loop over its already-acquired set: {type u16
    // (0 or a short read ends it), hash (a short read ends it), RemapNodeLibHash, for a 1.0
    // file RemapNodeLibKind on the whole 16-bit type, ReadNodeLibProperty}. Nothing a
    // property does ends the loop.
    // Returns 0 when a zero type ended it, -1 on a short read.
    int ReadNodeLibProperties(ALEChunk* chunk, IFxNodePropertySet* set, unsigned long versionBits)
    {
        int result = 0;
        for (;;)
        {
            unsigned short type = 0;
            if (chunk->ReadBytes(&type, sizeof(type)) < 0)
            {
                result = -1;
                break;
            }
            if (type == NODE_LIB_TYPE_END)
                break;
            unsigned long hash = 0;
            if (chunk->ReadBytes(&hash, sizeof(hash)) < 0)
            {
                result = -1;
                break;
            }
            hash = RemapNodeLibHash(hash);
            const unsigned long remappedType =
                RemapNodeLibKind((unsigned long)type, versionBits);
            ReadNodeLibProperty(chunk, set, hash, remappedType, versionBits);
        }
        return result;
    }

    // Types and helpers local to this file.
    namespace
    {
        // The context WriteNodeLibProperties hands WriteNodeProperty.
        struct NodeWriteContext
        {
            ALEChunk* Chunk;
            IFxNodePropertySet* Set;
        };

        // The mode and the key count as one byte each, then per key the time and the value,
        // four bytes each. Write results are ignored throughout the writer.
        // Retail: 0x0622ace0
        void WriteRampSingleBlock(ALEChunk* chunk, IRampSingle* ramp)
        {
            const unsigned char mode = (unsigned char)ramp->GetMode();
            const unsigned char count = (unsigned char)ramp->GetKeyCount();
            chunk->WriteBytes(&mode, sizeof(mode));
            chunk->WriteBytes(&count, sizeof(count));
            for (unsigned char index = 0; index < count; ++index)
            {
                float time = 0.0f;
                float value = 0.0f;
                ramp->GetKeyTime(index, &time);
                ramp->GetKeyValue(index, &value);
                chunk->WriteBytes(&time, sizeof(time));
                chunk->WriteBytes(&value, sizeof(value));
            }
        }

        // The same over IRampColor, with GetKeyRGB's twelve bytes per key.
        // Retail: 0x0622ad90
        void WriteRampColorBlock(ALEChunk* chunk, IRampColor* ramp)
        {
            const unsigned char mode = (unsigned char)ramp->GetMode();
            const unsigned char count = (unsigned char)ramp->GetKeyCount();
            chunk->WriteBytes(&mode, sizeof(mode));
            chunk->WriteBytes(&count, sizeof(count));
            for (unsigned char index = 0; index < count; ++index)
            {
                float time = 0.0f;
                float rgb[3];
                ramp->GetKeyTime(index, &time);
                ramp->GetKeyRGB(index, rgb);
                chunk->WriteBytes(&time, sizeof(time));
                chunk->WriteBytes(rgb, sizeof(rgb));
            }
        }

        // The weight (4 bytes), the loop type's low word and the key count's low word; per
        // key (u16 index) a zeroed triple filled by GetKeyValue, then the time (4) and the
        // triple (12).
        // Retail: 0x06227950
        void WriteAnimatedSingleBlock(ALEChunk* chunk, IFxAnimatedSingle* single)
        {
            float weight = 0.0f;
            single->GetWeight(&weight);
            const unsigned long keyCount = (unsigned long)single->GetKeyCount();
            unsigned long loopType = 0;
            single->GetLoopType(&loopType);
            chunk->WriteBytes(&weight, sizeof(weight));
            chunk->WriteBytes(&loopType, sizeof(unsigned short));
            chunk->WriteBytes(&keyCount, sizeof(unsigned short));
            const unsigned short count = (unsigned short)keyCount;
            for (unsigned short index = 0; index < count; ++index)
            {
                float value[3] = {0.0f, 0.0f, 0.0f};
                float time = 0.0f;
                single->GetKeyTime(index, &time);
                single->GetKeyValue(index, value);
                chunk->WriteBytes(&time, sizeof(time));
                chunk->WriteBytes(value, sizeof(value));
            }
        }

        // The nested writers of WriteNodeProperty (FX_PROP_SINGLE_RAMP_RAMP /
        // FX_PROP_ANIMATED_SINGLE_RAMP) and of WriteAnimatedTransformBlock for each
        // channel: the mode and count bytes, then per key the time and the child block; the
        // child, AddRef'd by GetKeyValue, is released after.
        void WriteRampSingleRampBlock(ALEChunk* chunk, INestedSingleRamp* ramp)
        {
            const unsigned char mode = (unsigned char)ramp->GetMode();
            const unsigned char count = (unsigned char)ramp->GetKeyCount();
            chunk->WriteBytes(&mode, sizeof(mode));
            chunk->WriteBytes(&count, sizeof(count));
            for (unsigned char index = 0; index < count; ++index)
            {
                float time = 0.0f;
                IDAComponent* child = nullptr;
                ramp->GetKeyTime(index, &time);
                ramp->GetKeyValue(index, &child);
                chunk->WriteBytes(&time, sizeof(time));
                WriteRampSingleBlock(chunk, static_cast<IRampSingle*>(child));
                if (child != nullptr)
                    child->Release();
            }
        }

        void WriteAnimatedSingleRampBlock(ALEChunk* chunk, INestedSingleRamp* ramp)
        {
            const unsigned char mode = (unsigned char)ramp->GetMode();
            const unsigned char count = (unsigned char)ramp->GetKeyCount();
            chunk->WriteBytes(&mode, sizeof(mode));
            chunk->WriteBytes(&count, sizeof(count));
            for (unsigned char index = 0; index < count; ++index)
            {
                float time = 0.0f;
                IDAComponent* child = nullptr;
                ramp->GetKeyTime(index, &time);
                ramp->GetKeyValue(index, &child);
                chunk->WriteBytes(&time, sizeof(time));
                WriteAnimatedSingleBlock(chunk, static_cast<IFxAnimatedSingle*>(child));
                if (child != nullptr)
                    child->Release();
            }
        }

        // FX_PROP_COLOR_RAMP_RAMP: the mode and count bytes, then per key the time and
        // WriteRampColorBlock of the child (AddRef'd by GetKeyValue, released after).
        void WriteRampColorRampBlock(ALEChunk* chunk, IRampColorRamp* ramp)
        {
            const unsigned char mode = (unsigned char)ramp->GetMode();
            const unsigned char count = (unsigned char)ramp->GetKeyCount();
            chunk->WriteBytes(&mode, sizeof(mode));
            chunk->WriteBytes(&count, sizeof(count));
            for (unsigned char index = 0; index < count; ++index)
            {
                float time = 0.0f;
                IRampColor* child = nullptr;
                ramp->GetKeyTime(index, &time);
                ramp->GetKeyValue(index, &child);
                chunk->WriteBytes(&time, sizeof(time));
                WriteRampColorBlock(chunk, child);
                if (child != nullptr)
                    child->Release();
            }
        }

        // GetPackedModes into header bytes 0..2, UpdateChannelFlags, GetChannelFlags; byte
        // TRANSFORM_HEADER_CHANNELS_BYTE = 0 when the flags are CHANNEL_ALL_IDENTITY, else
        // TRANSFORM_HEADER_HAS_CHANNELS; the four bytes; then,
        // unless the flags are CHANNEL_ALL_IDENTITY, each of the nine channels (GetChild,
        // AddRef'd) as a nested animated-single ramp, released.
        // Retail: 0x06227ef0
        void WriteAnimatedTransformBlock(ALEChunk* chunk, IAnimatedTransform* anim)
        {
            unsigned long modes[3] = {0, 0, 0};
            anim->GetPackedModes(&modes[0], &modes[1], &modes[2]);
            unsigned char header[4];
            header[0] = (unsigned char)modes[0];
            header[1] = (unsigned char)modes[1];
            header[2] = (unsigned char)modes[2];
            anim->UpdateChannelFlags();
            unsigned long flags = 0;
            anim->GetChannelFlags(&flags);
            header[TRANSFORM_HEADER_CHANNELS_BYTE] =
                flags == CHANNEL_ALL_IDENTITY ? 0 : TRANSFORM_HEADER_HAS_CHANNELS;
            chunk->WriteBytes(header, sizeof(header));
            if (flags == CHANNEL_ALL_IDENTITY)
                return;
            for (unsigned long channel = 0; channel < CFXAnimatedTransform::CHANNEL_COUNT; ++channel)
            {
                IDAComponent* childObject = nullptr;
                anim->GetChild(channel, &childObject);
                INestedSingleRamp* const child = static_cast<INestedSingleRamp*>(childObject);
                WriteAnimatedSingleRampBlock(chunk, child);
                if (child != nullptr)
                    child->Release();
            }
        }

        // The save's enumeration callback: Node_ClassName is skipped (the save writes it
        // before the list); the type is the row's kind (low word), with
        // NODE_LIB_TYPE_BOOL_SET when a bool reads non-zero; the type (2 bytes) and hash
        // (4); then per kind the getter and its bytes. Always returns 0, so the walk visits
        // every row.
        // Retail: 0x06228350
        int WriteNodeProperty(const NodePropertyRow* row, void* contextRaw)
        {
            if (row->Hash == NODE_CLASS_NAME_HASH)
                return 0;
            NodeWriteContext* const context = static_cast<NodeWriteContext*>(contextRaw);
            ALEChunk* const chunk = context->Chunk;
            IFxNodePropertySet* const set = context->Set;
            const unsigned long hash = row->Hash;
            const unsigned long kind = row->Kind;

            unsigned short type = (unsigned short)kind;
            if (kind == FX_PROP_BOOL)
            {
                unsigned char value = 0;
                set->GetPropBool(hash, &value);
                if (value != 0)
                    type = (unsigned short)(type | NODE_LIB_TYPE_BOOL_SET);
            }
            chunk->WriteBytes(&type, sizeof(type));
            chunk->WriteBytes(&hash, sizeof(hash));

            if (kind == FX_PROP_BOOL)
            {
            }
            else if (kind == FX_PROP_INT)
            {
                unsigned long value = 0;
                set->GetPropInt(hash, &value);
                chunk->WriteBytes(&value, sizeof(value));
            }
            else if (kind == FX_PROP_FLOAT)
            {
                float value = 0.0f;
                set->GetPropFloat(hash, &value);
                chunk->WriteBytes(&value, sizeof(value));
            }
            else if (kind == FX_PROP_SINGLE_RAMP)
            {
                IRampSingle* ramp = nullptr;
                set->GetPropSingleRamp(hash, &ramp);
                WriteRampSingleBlock(chunk, ramp);
                ramp->Release();
            }
            else if (kind == FX_PROP_COLOR_RAMP)
            {
                IRampColor* ramp = nullptr;
                set->GetPropColorRamp(hash, &ramp);
                WriteRampColorBlock(chunk, ramp);
                ramp->Release();
            }
            else if (kind == FX_PROP_ANIMATED_SINGLE)
            {
                IFxAnimatedSingle* single = nullptr;
                set->GetPropAnimatedSingle(hash, &single);
                WriteAnimatedSingleBlock(chunk, single);
                if (single != nullptr)
                    single->Release();
            }
            else if (kind == FX_PROP_NAME)
            {
                const char* name = nullptr;
                set->GetPropName(hash, &name);
                chunk->WriteString(name);
            }
            else if (kind == FX_PROP_PAIR)
            {
                unsigned long pair[2];
                set->GetPropPair(hash, pair);
                chunk->WriteBytes(pair, sizeof(pair));
            }
            else if (kind == FX_PROP_TRANSFORM)
            {
                IAnimatedTransform* anim = nullptr;
                set->GetPropTransform(hash, &anim);
                WriteAnimatedTransformBlock(chunk, anim);
                if (anim != nullptr)
                    anim->Release();
            }
            else if (kind == FX_PROP_SINGLE_RAMP_RAMP)
            {
                INestedSingleRamp* ramp = nullptr;
                set->GetPropSingleRampRamp(hash, &ramp);
                WriteRampSingleRampBlock(chunk, ramp);
                if (ramp != nullptr)
                    ramp->Release();
            }
            else if (kind == FX_PROP_COLOR_RAMP_RAMP)
            {
                IRampColorRamp* ramp = nullptr;
                set->GetPropColorRampRamp(hash, &ramp);
                WriteRampColorRampBlock(chunk, ramp);
                if (ramp != nullptr)
                    ramp->Release();
            }
            else if (kind == FX_PROP_ANIMATED_SINGLE_RAMP)
            {
                INestedSingleRamp* ramp = nullptr;
                set->GetPropAnimatedSingleRamp(hash, &ramp);
                WriteAnimatedSingleRampBlock(chunk, ramp);
                if (ramp != nullptr)
                    ramp->Release();
            }
            else
            {
                g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s", __FILE__, __LINE__,
                      "Unknown type of property");
            }
            return 0;
        }
    } // namespace

    // The save's per-node body: the node's property set, its Node_ClassName as a string,
    // the set's rows through WriteNodeProperty, a zero u16, the set released. Write
    // results are ignored; returns 0.
    int WriteNodeLibProperties(ALEChunk* chunk, IDAComponent* node)
    {
        struct PropertySetReference
        {
            PropertySetReference() : Set(nullptr) {}
            ~PropertySetReference()
            {
                if (Set != nullptr)
                    Set->Release();
            }
            IFxNodePropertySet* Set;
        } owner;
        AsFXNode(node)->GetPropertySet(&owner.Set);
        const char* className = nullptr;
        owner.Set->GetPropName(NODE_CLASS_NAME_HASH, &className);
        chunk->WriteString(className);
        NodeWriteContext context;
        context.Chunk = chunk;
        context.Set = owner.Set;
        owner.Set->EnumerateProps(&WriteNodeProperty, &context);
        const unsigned short end = NODE_LIB_TYPE_END;
        chunk->WriteBytes(&end, sizeof(end));
        return 0;
    }
} // namespace AlchemyImpl
