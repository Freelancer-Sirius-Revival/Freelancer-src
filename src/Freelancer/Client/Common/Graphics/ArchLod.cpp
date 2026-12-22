// The levels of detail (LOD) of the archetypes.
//
// Retail: freelancer.exe, Client\cmn\ArchLod.cpp.

#include "ArchLod.h"

#include "Common/INIReader.h"
#include "Common/DecompExtended.h"
#include "DACOM/DACOM.h"
#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "RendComp/RendComp.h"

#include <cstddef>
#include <cstdio>
#include <cstring>

namespace Archetype
{
    namespace
    {
        LODNode* MakeLODNode()
        {
            LODNode* node = new LODNode();
            node->Ranges[0] = LOD_RANGES_END;
            node->MinSpecLOD = 1;
            return node;
        }

        struct ArchLODContext
        {
            LODNode* Head;
            float MaxDistance;    // the result
            int SolarOrShip;
            int MinSpecCap;       // the number of levels that are not used
            float DistanceScale;
        };

        // The level_of_detail option.
        bool s_ArchLODMute = false;
        float s_ArchLODScale = 1.0f;
        bool s_ArchLODWarned = false;

        // Multiplies the LODranges values ([Graphics] lod_range_scale of decomp_extended.ini).
        float s_LODRangeScale = 15.0f;

        const DecompExtended::Key ARCH_LOD_KEYS[] = {
            DecompExtended::Float("Graphics", "lod_range_scale", &s_LODRangeScale, 15.0f,
                                DecompExtended::SIDE_CLIENT, "factor",
                                "Multiply all LODranges distances for "
                                "ships, solars and equipment when loading "
                                "the data. Values above 1 keep detailed "
                                "models visible farther away. The detail "
                                "slider normally scales only the start "
                                "of the first level and the far cutoff. "
                                "If the last range is below 15000 m but "
                                "the slider would raise it above 15000 "
                                "m, the game caps every range that "
                                "would exceed 15000 m at that distance.")
                .AtLeast(0.0),
        };

        DecompExtended::Registration s_ArchLODKeysRegistration(ARCH_LOD_KEYS);

        static float const ARCH_LOD_FAR_CUTOFF = 15000.0f;
        static float const ARCH_LOD_RANGE_SCALE = 0.700208f;

        // Models with fewer ranges use all levels.
        const unsigned MIN_RANGES_FOR_MIN_SPEC_LOD = 3;

        // Null when no node is for this part.
        LODNode const* FindLODNode(LODNode const* head, unsigned long partCRC)
        {
            LODNode const* node = head;
            while (node != nullptr && node->ObjCRC != 0 && node->ObjCRC != partCRC)
                node = node->Next;
            return node;
        }

        // Turn off the first levels, but not more than there are ranges. Returns how many.
        int DisableTopLevels(ArchetypeIndex meshHandle, float const* ranges, int cap)
        {
            for (int index = 0; index < cap; ++index)
            {
                if (ranges[index + 1] < 0.0f)
                {
                    g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s",
                          __FILE__, __LINE__,
                          "top lod specified more than the number of lods in the file???");
                    return index;
                }
                DALib::g_Renderer->SetArchetypeLODRange(meshHandle, index, 0.0f, 0.0f);
            }
            return cap > 0 ? cap : 0;
        }

        // Called for every part of the model; returns 1 to continue.
        int __cdecl ApplyArchLODRanges(ArchetypeIndex parentOrNeg1, ArchetypeIndex meshHandle, int /*Zero*/,
                                       void* contextRaw)
        {
            ArchLODContext* const ctx = static_cast<ArchLODContext*>(contextRaw);

            int lodCount = 0;
            DALib::g_Renderer->GetArchetypeLODCount(meshHandle, &lodCount);
            if (lodCount == 0)
                return 1;

            const char* partName = DALib::g_Engine2->FindArchetypeChild(parentOrNeg1, meshHandle);
            if (partName == nullptr)
                partName = "Root";

            // Reported once.
            if (lodCount > MAX_LOD_RANGES)
            {
                char message[0x2000];
                _snprintf(message, sizeof(message),
                          "number of lods(%d) in mesh exceeded max lods(%d) for %s",
                          lodCount, MAX_LOD_RANGES, partName);
                if (!s_ArchLODWarned)
                {
                    s_ArchLODWarned = true;
                    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
                          __FILE__, __LINE__, message);
                }
            }

            unsigned long const partCRC = DACOM_CRC::GetCRC32(partName);
            LODNode const* const match = FindLODNode(ctx->Head, partCRC);
            if (match == nullptr)
                return 1;
            float const* const raw = match->Ranges;

            float priorScaled = raw[0] * ctx->DistanceScale * ARCH_LOD_RANGE_SCALE;
            int cap = ctx->MinSpecCap;
            if (cap > lodCount)
                cap = lodCount;

            // A mod's model can have more than MAX_LOD_RANGES levels.
            int const farSlot = lodCount < MAX_LOD_RANGES ? lodCount : MAX_LOD_RANGES;
            bool const farClamp = raw[farSlot] < ARCH_LOD_FAR_CUTOFF &&
                                  raw[farSlot] * s_ArchLODScale > ARCH_LOD_FAR_CUTOFF;

            int const applied = DisableTopLevels(meshHandle, raw, cap);

            if (applied >= lodCount)
                return 1;

            if (raw[applied] > ctx->MaxDistance)
                ctx->MaxDistance = raw[applied];

            // Each level reaches from the end of the one before to the next range.
            int index = applied;
            do
            {
                float range = raw[index + 1];
                if (range < 0.0f)
                    return 1;
                if (farClamp && range * ctx->DistanceScale > ARCH_LOD_FAR_CUTOFF)
                    range = index + ARCH_LOD_FAR_CUTOFF;
                float const currentScaled = range * ARCH_LOD_RANGE_SCALE;
                if (range > ctx->MaxDistance)
                    ctx->MaxDistance = range;
                DALib::g_Renderer->SetArchetypeLODRange(meshHandle, index, priorScaled, currentScaled);
                DALib::g_Renderer->SetArchetypeRootLODSelection(meshHandle, reinterpret_cast<void*>(-1),
                                        (unsigned long)ctx->SolarOrShip);
                priorScaled = currentScaled;
                ++index;
            } while (index < lodCount);

            return 1;
        }

        // Retail: 0x004021b0
        float ComputeLODPickThis(LODNode* lodHead, long engineIndex, float const* blendSource,
                                 bool solarOrShip)
        {
            float const result = NO_LOD_PICK;

            if (blendSource != nullptr && lodHead != nullptr && blendSource != lodHead->Ranges)
            {
                LODNode* node = lodHead;
                while (node != nullptr)
                {
                    int i = 0;
                    while (i < MAX_LOD_RANGES)
                    {
                        if (blendSource[i] < 0.0f)
                            break;
                        node->Ranges[i] = blendSource[i];
                        i += 1;
                    }
                    node->Ranges[i] = LOD_RANGES_END;
                    node = node->Next;
                }
            }

            if (engineIndex == INVALID_ARCHETYPE_INDEX)
                return result;

            ArchLODContext ctx;
            ctx.Head = lodHead;
            ctx.MaxDistance = NO_LOD_PICK;
            ctx.SolarOrShip = solarOrShip ? 1 : 0;
            ctx.MinSpecCap = 0;
            ctx.DistanceScale = s_ArchLODScale;
            if (s_ArchLODMute)
                ctx.MinSpecCap = lodHead->MinSpecLOD;

            const ArchetypeIndex handle = engineIndex;
            if (DALib::g_Engine->IsCompoundArchetype(handle))
            {
                DALib::g_Engine->EnumerateArchetypeChildren(handle, ApplyArchLODRanges, &ctx);
                return ctx.MaxDistance;
            }
            ApplyArchLODRanges(INVALID_ARCHETYPE_INDEX, handle, 0, &ctx);
            return ctx.MaxDistance;
        }
    } // namespace

    void FreeLODList(LODNode* head)
    {
        LODNode* node = head;
        while (node != nullptr)
        {
            LODNode* next = node->Next;
            delete node;
            node = next;
        }
    }

    // Retail: 0x00402310
    bool ReadLODValue(INIReader* reader, LODNode** nodeSlot)
    {
        if (reader->IsValue("LODranges"))
        {
            if (*nodeSlot == nullptr)
                *nodeSlot = MakeLODNode();

            LODNode* node = *nodeSlot;
            unsigned index = 0;
            while (!reader->IsValueEmpty(index) && index < MAX_LOD_RANGES)
            {
                node->Ranges[index] = reader->GetValueFloat(index) * s_LODRangeScale;
                index += 1;
            }
            node->Ranges[index] = LOD_RANGES_END;
            if (index < MIN_RANGES_FOR_MIN_SPEC_LOD)
                node->MinSpecLOD = 0;
            return true;
        }

        if (reader->IsValue("MinSpecLOD"))
        {
            if (*nodeSlot != nullptr)
                (*nodeSlot)->MinSpecLOD = reader->GetValueInt(0);
            return true;
        }

        return false;
    }

    // Retail: 0x004023f0
    void ApplyLODSection(LODNode** head, INIReader* reader)
    {
        LODNode* node = nullptr;
        if (!reader->ReadValue())
            return;

        do
        {
            if (reader->IsValue("obj"))
            {
                node = MakeLODNode();
                char const* name = reader->GetValueString();
                node->ObjCRC = DACOM_CRC::GetCRC32(name);
            }
            else
                ReadLODValue(reader, &node);
        } while (reader->ReadValue());

        if (node == nullptr)
            return;

        if (node->Ranges[0] < 0.0f)
        {
            delete node;
            return;
        }

        node->Next = *head;
        *head = node;
    }

    // Retail: 0x004022b0
    void SetArchLODGlobals(bool mute, float scale)
    {
        s_ArchLODMute = mute;
        s_ArchLODScale = scale;
    }

    // Retail: 0x004022d0
    bool GetArchLODGlobals(float* outScale)
    {
        if (outScale != nullptr)
            *outScale = s_ArchLODScale;
        return s_ArchLODMute;
    }

    // Retail: 0x004022f0
    float ComputeLODPick(long engineIndex, LODNode* lodHead, float const* blendSource,
                         bool solarOrShip)
    {
        return ComputeLODPickThis(lodHead, engineIndex, blendSource, solarOrShip);
    }

    // Free the list and leave the slot empty. A list that is also the source is kept, because it
    // belongs to the source.
    // Retail: 0x00402500
    void CopyLODChain(LODNode** destSlot, LODNode* source)
    {
        if (*destSlot != source)
            FreeLODList(*destSlot);
        *destSlot = nullptr;
    }
}
