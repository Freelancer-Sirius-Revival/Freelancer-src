// The ALE node-library data: the readers of ramps, node properties and node links, and the
// writers of node properties.
// Declared in NodeLibraryFile.h.
//
// Retail: alchemy.dll, Src\Alchemy\FxNodeLibrary.cpp.

#include "Shared.h"
#include "NodeLibraryFile.h"

// The concrete ramp classes the node-lib readers construct with `new`.
#include "Ramp.h"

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

        // The LOD curve hashes of old node libraries, replaced by EMITTER_LOD_CURVE_HASH and
        // APPEARANCE_LOD_CURVE_HASH.
        constexpr unsigned long OLD_EMITTER_LOD_CURVE_HASH = 0xEE1429BA;
        constexpr unsigned long OLD_APPEARANCE_LOD_CURVE_HASH = 0xF0382D6B;

        // The type word that ends a node's property list.
        constexpr unsigned short NODE_LIB_TYPE_END = 0;
    } // namespace

    // The readers: false when the stream ends early or holds something unknown. What was read
    // until then stays in the target.
    namespace
    {
        // A reference to a component, released at the end of the scope.
        template <typename InterfaceType>
        struct ComponentReference
        {
            InterfaceType* Pointer;

            explicit ComponentReference(InterfaceType* pointer = nullptr) : Pointer(pointer) {}
            ComponentReference(const ComponentReference&) = delete;
            ComponentReference& operator=(const ComponentReference&) = delete;
            ~ComponentReference() { ReleaseDescriptorSlot(Pointer); }
        };

        template <typename ValueType>
        bool ReadValue(ALEChunk* chunk, ValueType& value)
        {
            return chunk->ReadBytes(&value, sizeof(value)) >= 0;
        }

        // The mode and the number of keys of a ramp, one byte each.
        template <typename RampType>
        bool ReadRampHeader(ALEChunk* chunk, RampType* ramp, unsigned char& keyCount)
        {
            unsigned char mode;
            if (!ReadValue(chunk, mode))
                return false;
            ramp->SetMode(mode);
            return ReadValue(chunk, keyCount);
        }

        // Per key the time and VALUE_COUNT floats.
        template <int VALUE_COUNT, typename TrackType>
        bool ReadKeys(ALEChunk* chunk, TrackType* track, int keyCount)
        {
            for (int index = 0; index < keyCount; ++index)
            {
                float time;
                float values[VALUE_COUNT];
                if (!ReadValue(chunk, time) || !ReadValue(chunk, values))
                    return false;
                track->AddKey(time, values);
            }
            return true;
        }

        // Retail: 0x0622ae40
        bool ReadTrack(ALEChunk* chunk, IRampSingle* ramp)
        {
            ramp->Reset();
            unsigned char keyCount;
            return ReadRampHeader(chunk, ramp, keyCount) && ReadKeys<1>(chunk, ramp, keyCount);
        }

        // Retail: 0x0622af10
        bool ReadTrack(ALEChunk* chunk, IRampColor* ramp)
        {
            ramp->Reset();
            unsigned char keyCount;
            return ReadRampHeader(chunk, ramp, keyCount) && ReadKeys<3>(chunk, ramp, keyCount);
        }

        // Retail: 0x06227a20
        bool ReadTrack(ALEChunk* chunk, IFxAnimatedSingle* single)
        {
            single->Reset();
            float weight;
            unsigned short loopType;
            unsigned short keyCount;
            if (!ReadValue(chunk, weight) || !ReadValue(chunk, loopType) || !ReadValue(chunk, keyCount))
                return false;
            single->SetWeight(weight);
            if (!ReadKeys<3>(chunk, single, keyCount))
                return false;
            if (single->SetLoopType(loopType) == GR_OK || loopType == 0)
                return true;

            g_Fdump(FDUMP_WARNING, FDUMP_WARNING_FMT,
                  __FILE__, __LINE__, "Failed to set non-zero loop type for animated single on load.\n");
            return false;
        }

        // A ramp of tracks. Version 1.0 stores one track, which gets the time 0; version 1.1
        // the mode and the tracks with their times. A track without keys gets the key
        // emptyTrackValue at time 0, unless that is null.
        // Retail: 0x06227c70
        template <typename TrackClass, typename RampType>
        bool ReadNestedRamp(ALEChunk* chunk, RampType* ramp, unsigned long versionBits,
                            const float* emptyTrackValue)
        {
            ramp->Reset();
            unsigned char trackCount = 1;
            const bool timedTracks = versionBits == ALE_VERSION11_BITS;
            if (timedTracks)
            {
                if (!ReadRampHeader(chunk, ramp, trackCount))
                    return false;
            }
            else if (versionBits != ALE_VERSION10_BITS)
            {
                g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s", __FILE__, __LINE__, "Unknown version");
                return false;
            }

            for (unsigned char index = 0; index < trackCount; ++index)
            {
                ComponentReference<TrackClass> track(new TrackClass());
                float time = 0.0f;
                if (timedTracks && !ReadValue(chunk, time))
                    return false;
                if (!ReadTrack(chunk, track.Pointer))
                    return false;
                if (emptyTrackValue != nullptr && track.Pointer->GetKeyCount() == 0)
                    track.Pointer->AddKey(0.0f, emptyTrackValue);
                ramp->AddKey(time, track.Pointer);
            }
            return true;
        }

        // Three mode bytes and the byte TRANSFORM_HEADER_CHANNELS_BYTE, then the channels.
        // Retail: 0x062280a0
        bool ReadAnimatedTransform(ALEChunk* chunk, IAnimatedTransform* anim, unsigned long versionBits)
        {
            signed char header[4];
            if (!ReadValue(chunk, header))
                return false;
            anim->SetPackedModes((unsigned long)(long)header[0],
                                 (unsigned long)(long)header[1],
                                 (unsigned long)(long)header[2]);
            if (((unsigned char)header[TRANSFORM_HEADER_CHANNELS_BYTE] & TRANSFORM_HEADER_HAS_CHANNELS) == 0)
                return true;
            for (unsigned long channel = 0; channel < CFXAnimatedTransform::CHANNEL_COUNT; ++channel)
            {
                ComponentReference<IDAComponent> child;
                anim->GetChild(channel, &child.Pointer);
                if (!ReadNestedRamp<CFXAnimatedSingle>(chunk, static_cast<INestedSingleRamp*>(child.Pointer),
                                                       versionBits, nullptr))
                    return false;
            }
            anim->UpdateChannelFlags();
            return true;
        }
    } // namespace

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


    // One property. What is wrong with it does not end the loading. The bytes of a ramp the
    // set does not have are read into a ramp of its own, those of a colour ramp are not read.
    // Retail: 0x062291a0
    static void ReadNodeLibProperty(ALEChunk* chunk, IFxNodePropertySet* set, unsigned long hash,
                                    unsigned long type, unsigned long versionBits)
    {
        switch (type & NODE_LIB_TYPE_KIND_MASK)
        {
        case FX_PROP_BOOL:
            set->SetPropBool(hash, (type & NODE_LIB_TYPE_BOOL_SET) != 0 ? 1 : 0);
            break;
        case FX_PROP_INT:
        {
            unsigned long value;
            if (ReadValue(chunk, value))
                set->SetPropInt(hash, value);
            break;
        }
        case FX_PROP_FLOAT:
        {
            float value;
            if (ReadValue(chunk, value))
                set->SetPropFloat(hash, value);
            break;
        }
        case FX_PROP_NAME:
        {
            char name[ALE_NAME_MAX];
            if (chunk->ReadString(name, ALE_NAME_MAX) >= 0)
                set->SetPropName(hash, name);
            break;
        }
        case FX_PROP_PAIR:
        {
            unsigned long pair[2];
            if (ReadValue(chunk, pair))
                set->SetPropPair(hash, pair);
            break;
        }
        case FX_PROP_SINGLE_RAMP:
        {
            ComponentReference<IRampSingle> ramp;
            set->GetPropSingleRamp(hash, &ramp.Pointer);
            if (ramp.Pointer != nullptr)
                ReadTrack(chunk, ramp.Pointer);
            break;
        }
        case FX_PROP_COLOR_RAMP:
        {
            ComponentReference<IRampColor> ramp;
            set->GetPropColorRamp(hash, &ramp.Pointer);
            if (ramp.Pointer != nullptr)
                ReadTrack(chunk, ramp.Pointer);
            break;
        }
        case FX_PROP_ANIMATED_SINGLE:
        {
            ComponentReference<IFxAnimatedSingle> single;
            set->GetPropAnimatedSingle(hash, &single.Pointer);
            if (single.Pointer != nullptr)
                ReadTrack(chunk, single.Pointer);
            break;
        }
        case FX_PROP_TRANSFORM:
        {
            ComponentReference<IAnimatedTransform> anim;
            set->GetPropTransform(hash, &anim.Pointer);
            if (anim.Pointer != nullptr)
                ReadAnimatedTransform(chunk, anim.Pointer, versionBits);
            break;
        }
        case FX_PROP_SINGLE_RAMP_RAMP:
        {
            ComponentReference<INestedSingleRamp> ramp;
            if (set->GetPropSingleRampRamp(hash, &ramp.Pointer) < 0)
                ramp.Pointer = new CRampSingleRamp();
            const float zero = 0.0f;
            ReadNestedRamp<CRampSingle>(chunk, ramp.Pointer, versionBits, &zero);
            break;
        }
        case FX_PROP_COLOR_RAMP_RAMP:
        {
            ComponentReference<IRampColorRamp> ramp;
            set->GetPropColorRampRamp(hash, &ramp.Pointer);
            const float grey[3] = {DEFAULT_COLOR_KEY_GREY, DEFAULT_COLOR_KEY_GREY, DEFAULT_COLOR_KEY_GREY};
            if (ramp.Pointer != nullptr)
                ReadNestedRamp<CRampColor>(chunk, ramp.Pointer, versionBits, grey);
            break;
        }
        case FX_PROP_ANIMATED_SINGLE_RAMP:
        {
            ComponentReference<INestedSingleRamp> ramp;
            if (set->GetPropAnimatedSingleRamp(hash, &ramp.Pointer) < 0)
                ramp.Pointer = new CAnimatedSingleRamp();
            ReadNestedRamp<CFXAnimatedSingle>(chunk, ramp.Pointer, versionBits, nullptr);
            break;
        }
        default:
            g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s", __FILE__, __LINE__,
                  "Unknown type of property");
            break;
        }
    }

    int ReadNodeLibProperties(ALEChunk* chunk, IFxNodePropertySet* set, unsigned long versionBits)
    {
        for (;;)
        {
            unsigned short type;
            if (!ReadValue(chunk, type))
                return -1;
            if (type == NODE_LIB_TYPE_END)
                return 0;
            unsigned long hash;
            if (!ReadValue(chunk, hash))
                return -1;
            ReadNodeLibProperty(chunk, set, RemapNodeLibHash(hash), RemapNodeLibKind(type, versionBits),
                                versionBits);
        }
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

        // The writers mirror the readers above. Failed writes are ignored.
        template <typename ValueType>
        void WriteValue(ALEChunk* chunk, const ValueType& value)
        {
            chunk->WriteBytes(&value, sizeof(value));
        }

        // Returns the number of keys written into the header.
        template <typename RampType>
        unsigned char WriteRampHeader(ALEChunk* chunk, RampType* ramp)
        {
            const unsigned char keyCount = (unsigned char)ramp->GetKeyCount();
            WriteValue(chunk, (unsigned char)ramp->GetMode());
            WriteValue(chunk, keyCount);
            return keyCount;
        }

        // Retail: 0x0622ace0
        void WriteTrack(ALEChunk* chunk, IRampSingle* ramp)
        {
            const unsigned char keyCount = WriteRampHeader(chunk, ramp);
            for (unsigned char index = 0; index < keyCount; ++index)
            {
                float time = 0.0f;
                float value = 0.0f;
                ramp->GetKeyTime(index, &time);
                ramp->GetKeyValue(index, &value);
                WriteValue(chunk, time);
                WriteValue(chunk, value);
            }
        }

        // Retail: 0x0622ad90
        void WriteTrack(ALEChunk* chunk, IRampColor* ramp)
        {
            const unsigned char keyCount = WriteRampHeader(chunk, ramp);
            for (unsigned char index = 0; index < keyCount; ++index)
            {
                float time = 0.0f;
                float rgb[3];
                ramp->GetKeyTime(index, &time);
                ramp->GetKeyRGB(index, rgb);
                WriteValue(chunk, time);
                WriteValue(chunk, rgb);
            }
        }

        // Retail: 0x06227950
        void WriteTrack(ALEChunk* chunk, IFxAnimatedSingle* single)
        {
            float weight = 0.0f;
            unsigned long loopType = 0;
            single->GetWeight(&weight);
            single->GetLoopType(&loopType);
            const unsigned short keyCount = (unsigned short)single->GetKeyCount();
            WriteValue(chunk, weight);
            WriteValue(chunk, (unsigned short)loopType);
            WriteValue(chunk, keyCount);
            for (unsigned short index = 0; index < keyCount; ++index)
            {
                float time = 0.0f;
                float value[3] = {0.0f, 0.0f, 0.0f};
                single->GetKeyTime(index, &time);
                single->GetKeyValue(index, value);
                WriteValue(chunk, time);
                WriteValue(chunk, value);
            }
        }

        // KeyValueType is the type in which the ramp hands out its tracks.
        template <typename TrackType, typename KeyValueType, typename RampType>
        void WriteNestedRamp(ALEChunk* chunk, RampType* ramp)
        {
            const unsigned char trackCount = WriteRampHeader(chunk, ramp);
            for (unsigned char index = 0; index < trackCount; ++index)
            {
                float time = 0.0f;
                ComponentReference<KeyValueType> track;
                ramp->GetKeyTime(index, &time);
                ramp->GetKeyValue(index, &track.Pointer);
                WriteValue(chunk, time);
                WriteTrack(chunk, static_cast<TrackType*>(track.Pointer));
            }
        }

        // The channels are left out when all of them are at their identity value.
        // Retail: 0x06227ef0
        void WriteAnimatedTransform(ALEChunk* chunk, IAnimatedTransform* anim)
        {
            unsigned long modes[3] = {0, 0, 0};
            anim->GetPackedModes(&modes[0], &modes[1], &modes[2]);
            anim->UpdateChannelFlags();
            unsigned long flags = 0;
            anim->GetChannelFlags(&flags);
            const bool hasChannels = flags != CHANNEL_ALL_IDENTITY;
            const unsigned char header[4] = {(unsigned char)modes[0], (unsigned char)modes[1], (unsigned char)modes[2],
                                             (unsigned char)(hasChannels ? TRANSFORM_HEADER_HAS_CHANNELS : 0)};
            WriteValue(chunk, header);
            if (!hasChannels)
                return;
            for (unsigned long channel = 0; channel < CFXAnimatedTransform::CHANNEL_COUNT; ++channel)
            {
                ComponentReference<IDAComponent> child;
                anim->GetChild(channel, &child.Pointer);
                WriteNestedRamp<IFxAnimatedSingle, IDAComponent>(chunk, static_cast<INestedSingleRamp*>(child.Pointer));
            }
        }

        // Writes one property: its type word, its hash and its value, which for a bool is in the
        // type word. The class name is left out, it stands in front of the properties.
        // Returns 0, so that the walk visits every row.
        // Retail: 0x06228350
        int WriteNodeProperty(const NodePropertyRow* row, void* contextRaw)
        {
            if (row->Hash == NODE_CLASS_NAME_HASH)
                return 0;
            NodeWriteContext* const context = static_cast<NodeWriteContext*>(contextRaw);
            ALEChunk* const chunk = context->Chunk;
            IFxNodePropertySet* const set = context->Set;
            const unsigned long hash = row->Hash;

            unsigned short type = (unsigned short)row->Kind;
            if (row->Kind == FX_PROP_BOOL)
            {
                unsigned char value = 0;
                set->GetPropBool(hash, &value);
                if (value != 0)
                    type = (unsigned short)(type | NODE_LIB_TYPE_BOOL_SET);
            }
            WriteValue(chunk, type);
            WriteValue(chunk, hash);

            switch (row->Kind)
            {
            case FX_PROP_BOOL:
                break;
            case FX_PROP_INT:
            {
                unsigned long value = 0;
                set->GetPropInt(hash, &value);
                WriteValue(chunk, value);
                break;
            }
            case FX_PROP_FLOAT:
            {
                float value = 0.0f;
                set->GetPropFloat(hash, &value);
                WriteValue(chunk, value);
                break;
            }
            case FX_PROP_NAME:
            {
                const char* name = nullptr;
                set->GetPropName(hash, &name);
                chunk->WriteString(name);
                break;
            }
            case FX_PROP_PAIR:
            {
                unsigned long pair[2];
                set->GetPropPair(hash, pair);
                WriteValue(chunk, pair);
                break;
            }
            case FX_PROP_SINGLE_RAMP:
            {
                ComponentReference<IRampSingle> ramp;
                set->GetPropSingleRamp(hash, &ramp.Pointer);
                WriteTrack(chunk, ramp.Pointer);
                break;
            }
            case FX_PROP_COLOR_RAMP:
            {
                ComponentReference<IRampColor> ramp;
                set->GetPropColorRamp(hash, &ramp.Pointer);
                WriteTrack(chunk, ramp.Pointer);
                break;
            }
            case FX_PROP_ANIMATED_SINGLE:
            {
                ComponentReference<IFxAnimatedSingle> single;
                set->GetPropAnimatedSingle(hash, &single.Pointer);
                WriteTrack(chunk, single.Pointer);
                break;
            }
            case FX_PROP_TRANSFORM:
            {
                ComponentReference<IAnimatedTransform> anim;
                set->GetPropTransform(hash, &anim.Pointer);
                WriteAnimatedTransform(chunk, anim.Pointer);
                break;
            }
            case FX_PROP_SINGLE_RAMP_RAMP:
            {
                ComponentReference<INestedSingleRamp> ramp;
                set->GetPropSingleRampRamp(hash, &ramp.Pointer);
                WriteNestedRamp<IRampSingle, IDAComponent>(chunk, ramp.Pointer);
                break;
            }
            case FX_PROP_COLOR_RAMP_RAMP:
            {
                ComponentReference<IRampColorRamp> ramp;
                set->GetPropColorRampRamp(hash, &ramp.Pointer);
                WriteNestedRamp<IRampColor, IRampColor>(chunk, ramp.Pointer);
                break;
            }
            case FX_PROP_ANIMATED_SINGLE_RAMP:
            {
                ComponentReference<INestedSingleRamp> ramp;
                set->GetPropAnimatedSingleRamp(hash, &ramp.Pointer);
                WriteNestedRamp<IFxAnimatedSingle, IDAComponent>(chunk, ramp.Pointer);
                break;
            }
            default:
                g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s", __FILE__, __LINE__,
                      "Unknown type of property");
                break;
            }
            return 0;
        }
    } // namespace

    int WriteNodeLibProperties(ALEChunk* chunk, IDAComponent* node)
    {
        ComponentReference<IFxNodePropertySet> set;
        AsFXNode(node)->GetPropertySet(&set.Pointer);
        const char* className = nullptr;
        set.Pointer->GetPropName(NODE_CLASS_NAME_HASH, &className);
        chunk->WriteString(className);
        NodeWriteContext context = {chunk, set.Pointer};
        set.Pointer->EnumerateProps(&WriteNodeProperty, &context);
        WriteValue(chunk, NODE_LIB_TYPE_END);
        return 0;
    }
} // namespace AlchemyImpl
