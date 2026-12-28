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
        struct ArchLODContext
        {
            LODRangeList const* List;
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
                                "Factor on all LODranges distances of ships, solars and "
                                "equipment, applied at load. Above 1 detailed models stay visible "
                                "farther away. If the detail slider would raise a last range from "
                                "below to above 15000 m, all ranges are capped at 15000 m. "
                                "Original: 1.")
                .AtLeast(0.0),
        };

        DecompExtended::Registration s_ArchLODKeysRegistration(ARCH_LOD_KEYS);

        static float const ARCH_LOD_FAR_CUTOFF = 15000.0f;
        static float const ARCH_LOD_RANGE_SCALE = 0.700208f;

        // Models with fewer ranges use all levels.
        const unsigned MIN_RANGES_FOR_MIN_SPEC_LOD = 3;

        // Null when no set is for this part.
        LODRangeSet const* FindRangeSet(LODRangeList const& list, unsigned long partCRC)
        {
            for (LODRangeSet const& set : list)
            {
                if (set.ObjCRC == 0 || set.ObjCRC == partCRC)
                    return &set;
            }
            return nullptr;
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
            if (lodCount > MAX_LOD_RANGES && !s_ArchLODWarned)
            {
                s_ArchLODWarned = true;
                g_Fdump(FDUMP_ERROR,
                        "%s(%d) : *** ERROR: number of lods(%d) in mesh exceeded max lods(%d) for %s",
                        __FILE__, __LINE__, lodCount, MAX_LOD_RANGES, partName);
            }

            unsigned long const partCRC = DACOM_CRC::GetCRC32(partName);
            LODRangeSet const* const match = FindRangeSet(*ctx->List, partCRC);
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
    } // namespace

    // Retail: 0x00402310
    bool ReadLODValue(INIReader* reader, LODRangeList& list)
    {
        if (reader->IsValue("LODranges"))
        {
            if (list.empty())
                list.emplace_back();

            LODRangeSet& set = list.front();
            unsigned index = 0;
            while (!reader->IsValueEmpty(index) && index < MAX_LOD_RANGES)
            {
                set.Ranges[index] = reader->GetValueFloat(index) * s_LODRangeScale;
                index += 1;
            }
            set.Ranges[index] = LOD_RANGES_END;
            if (index < MIN_RANGES_FOR_MIN_SPEC_LOD)
                set.MinSpecLOD = 0;
            return true;
        }

        if (reader->IsValue("MinSpecLOD"))
        {
            if (!list.empty())
                list.front().MinSpecLOD = reader->GetValueInt(0);
            return true;
        }

        return false;
    }

    // Retail: 0x004023f0
    void ApplyLODSection(LODRangeList& list, INIReader* reader)
    {
        LODRangeList section; // at most one set
        while (reader->ReadValue())
        {
            if (reader->IsValue("obj"))
            {
                // The last obj of a section counts.
                section.assign(1, LODRangeSet());
                section.front().ObjCRC = DACOM_CRC::GetCRC32(reader->GetValueString());
            }
            else
            {
                ReadLODValue(reader, section);
            }
        }

        if (section.empty() || section.front().Ranges[0] < 0.0f)
            return;
        list.insert(list.begin(), section.front());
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

    // Retail: 0x004021b0
    float ComputeLODPick(long engineIndex, LODRangeList& list, float const* blendSource,
                         bool solarOrShip)
    {
        if (blendSource != nullptr && blendSource != list.front().Ranges)
        {
            for (LODRangeSet& set : list)
            {
                int i = 0;
                for (; i < MAX_LOD_RANGES && blendSource[i] >= 0.0f; ++i)
                    set.Ranges[i] = blendSource[i];
                set.Ranges[i] = LOD_RANGES_END;
            }
        }

        if (engineIndex == INVALID_ARCHETYPE_INDEX)
            return NO_LOD_PICK;

        ArchLODContext ctx;
        ctx.List = &list;
        ctx.MaxDistance = NO_LOD_PICK;
        ctx.SolarOrShip = solarOrShip ? 1 : 0;
        ctx.MinSpecCap = 0;
        ctx.DistanceScale = s_ArchLODScale;
        if (s_ArchLODMute)
            ctx.MinSpecCap = list.front().MinSpecLOD;

        if (DALib::g_Engine->IsCompoundArchetype(engineIndex))
        {
            DALib::g_Engine->EnumerateArchetypeChildren(engineIndex, ApplyArchLODRanges, &ctx);
            return ctx.MaxDistance;
        }
        ApplyArchLODRanges(INVALID_ARCHETYPE_INDEX, engineIndex, 0, &ctx);
        return ctx.MaxDistance;
    }
}
