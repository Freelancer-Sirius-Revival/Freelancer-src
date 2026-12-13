// The level-of-detail ranges of the client archetypes: the [LOD] sections of an archetype's
// ini (a list of FLODNode, one per part), their copy, and their application to the renderer's
// LOD levels with the two level_of_detail globals.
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
    // Types and helpers local to this file.
    namespace
    {
        FLODNode* MakeLODNode()
        {
            FLODNode* node = new FLODNode();
            memset(node, 0, sizeof(FLODNode));
            node->Ranges[0] = -1.0f;
            node->MinSpecLOD = 1;
            return node;
        }

        // The state ComputeLODPickThis hands to ApplyArchLODRanges for each mesh.
        struct ArchLODContext
        {
            FLODNode* Head;
            float MaxDistance;    // written by the apply; returned as m_LODPick
            int SolarOrShip;      // 1 for a solar or ship; the root LOD selection of each level
            int MinSpecCap;       // the head's MinSpecLOD when the mute global is set
            float DistanceScale;
        };

        // The level_of_detail globals (mute flag and distance scale) and the latch of the
        // too-many-levels error.
        unsigned char s_ArchLODMute = 0;
        float s_ArchLODScale = 1.0f;
        unsigned char s_ArchLODWarned = 0;

        // The factor ReadLODValue multiplies each LODranges value with ([Graphics]
        // lod_range_scale of decomp_extended.ini).
        float s_LODRangeScale = 1.0f;

        const DecompExtended::Key ARCH_LOD_KEYS[] = {
            DecompExtended::Float("Graphics", "lod_range_scale", &s_LODRangeScale, 1.0f,
                                DecompExtended::SIDE_CLIENT, "factor",
                                "Factor on every LODranges distance of the ship, solar and "
                                "equipment archetypes as they are read: above 1 the detailed "
                                "models stay longer and objects are drawn farther away. The "
                                "level of detail option does not scale these ranges as a "
                                "whole: it scales only the distance at which a model's first "
                                "level begins, and the far cut-off. When the option times a "
                                "model's last range exceeds 15000 m while that range itself "
                                "is below 15000 m, every range whose product with the option "
                                "exceeds 15000 m is set to 15000 m, so the model is drawn out "
                                "to 15000 m.")
                .AtLeast(0.0),
        };

        DecompExtended::Registration s_ArchLODKeysRegistration(ARCH_LOD_KEYS);

        // The range scale is a double constant.
        static float const ARCH_LOD_FAR_CUTOFF = 15000.0f;
        static double const ARCH_LOD_RANGE_SCALE = 0.700208;

        // The LOD ranges of one mesh onto the renderer; returns 1 on every path.
        // EnumerateArchetypeChildren calls it with (parent, child, 0, context), and
        // ComputeLODPickThis directly with (-1, mesh, 0, context). Nothing is null-tested.
        // The range walks stop at the -1 after the last range, which lies within Ranges.
        int __cdecl ApplyArchLODRanges(ArchetypeIndex parentOrNeg1, ArchetypeIndex meshHandle, int /*Zero*/,
                                       void* contextRaw)
        {
            ArchLODContext* const ctx = static_cast<ArchLODContext*>(contextRaw);

            // The call's result is not read.
            int lodCount = 0;
            DALib::g_Renderer->GetArchetypeLODCount(meshHandle, &lodCount);
            if (lodCount == 0)
                return 1;

            // The part name is the child record's first member; none -> "Root".
            IEngine* const engine2 = reinterpret_cast<IEngine*>(DALib::g_Engine2);
            char const* partName =
                static_cast<char const*>(engine2->FindArchetypeChild(parentOrNeg1, meshHandle));
            if (partName == nullptr)
                partName = "Root";

            // More than eight levels: always formatted, reported once (s_ArchLODWarned latch).
            if (lodCount > MAX_LOD_RANGES)
            {
                char message[0x2000];
                _snprintf(message, sizeof(message),
                          "number of lods(%d) in mesh exceeded max lods(%d) for %s",
                          lodCount, MAX_LOD_RANGES, partName);
                if (s_ArchLODWarned == 0)
                {
                    s_ArchLODWarned = 1;
                    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
                          "E:\\FL\\Scratch\\Source\\Client\\cmn\\ArchLod.cpp", 0x6a, message);
                }
            }

            // The first node whose part CRC is 0 or matches; no list, or no match -> done.
            unsigned long const partCRC = DACOM_CRC::GetCRC32(partName);
            FLODNode* const head = ctx->Head;
            FLODNode* match = head;
            if (match == nullptr)
                return 1;
            while (match->ObjCRC != 0 && match->ObjCRC != partCRC)
            {
                match = match->Next;
                if (match == nullptr)
                    return 1;
            }
            float const* const raw = match->Ranges;

            // The first "previous" range is stored as a float; the cap is clamped (signed) to
            // the level count.
            head->Applied = 1;
            match->Applied = 1;
            float priorScaled = (float)((double)raw[0] *
                                                   (double)ctx->DistanceScale *
                                                   ARCH_LOD_RANGE_SCALE);
            int cap = ctx->MinSpecCap;
            if (cap > lodCount)
                cap = lodCount;

            // Both compares are false when unordered (x87). A mesh with more than eight levels (a
            // modded model) is tested on the last range slot, Ranges[8].
            int const farSlot = lodCount < MAX_LOD_RANGES ? lodCount : MAX_LOD_RANGES;
            bool farClamp = false;
            if ((double)raw[farSlot] < (double)ARCH_LOD_FAR_CUTOFF &&
                (double)s_ArchLODScale * (double)raw[farSlot] >
                    (double)ARCH_LOD_FAR_CUTOFF)
                farClamp = true;

            // The levels below the cap get the ranges (0, 0); an ordered negative next range
            // warns and stops there.
            int applied = 0;
            if (cap > 0)
            {
                int index = 0;
                for (; index < cap; ++index)
                {
                    if ((double)raw[index + 1] < 0.0)
                    {
                        g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s",
                              "E:\\FL\\Scratch\\Source\\Client\\cmn\\ArchLod.cpp", 0xa0,
                              "top lod specified more than the number of lods in the file???");
                        break;
                    }
                    DALib::g_Renderer->SetArchetypeLODRange(meshHandle, index, 0.0f, 0.0f);
                }
                applied = index;
            }

            if (applied >= lodCount)
                return 1;

            // Unordered is not greater; the maximum is copied as a dword.
            if ((double)raw[applied] > (double)ctx->MaxDistance)
                ctx->MaxDistance = raw[applied];

            // Every remaining level I takes the NEXT range, R = range[I + 1]; a negative or
            // unordered one ends the walk. With the far clamp, R becomes I + 15000 (kept in
            // double, as on the x87 stack). The current range is the next "previous".
            int index = applied;
            do
            {
                double range = (double)raw[index + 1];
                if (!(range >= 0.0))
                    return 1;
                if (farClamp &&
                    range * (double)ctx->DistanceScale >
                        (double)ARCH_LOD_FAR_CUTOFF)
                    range = (double)index + (double)ARCH_LOD_FAR_CUTOFF;
                float const currentScaled = (float)(ARCH_LOD_RANGE_SCALE * range);
                if (range > (double)ctx->MaxDistance)
                    ctx->MaxDistance = (float)range;
                DALib::g_Renderer->SetArchetypeLODRange(meshHandle, index, priorScaled, currentScaled);
                DALib::g_Renderer->SetArchetypeRootLODSelection(meshHandle, reinterpret_cast<void*>(-1),
                                        (unsigned long)ctx->SolarOrShip);
                priorScaled = currentScaled;
                ++index;
            } while (index < lodCount);

            return 1;
        }

        // Blends the optional source into every node, then applies the ranges with
        // ApplyArchLODRanges.
        // Retail: 0x004021b0
        float ComputeLODPickThis(FLODNode* lodHead, long engineIndex, float const* blendSource,
                                 bool solarOrShip)
        {
            float const result = -1.0f;

            // A blend source that is neither null nor the list itself, with a list: every node
            // takes the source's ranges up to the first negative or unordered one, at most
            // eight, copied as dwords, then -1.0f in the slot after the last copied one.
            if (blendSource != nullptr && lodHead != nullptr && blendSource != lodHead->Ranges)
            {
                FLODNode* node = lodHead;
                while (node != nullptr)
                {
                    int i = 0;
                    while (i < MAX_LOD_RANGES)
                    {
                        if (!((double)blendSource[i] >= 0.0))
                            break;
                        node->Ranges[i] = blendSource[i];
                        i += 1;
                    }
                    node->Ranges[i] = -1.0f;
                    node = node->Next;
                }
            }

            if (engineIndex == -1)
                return result;

            // With s_ArchLODMute set the cap is the head's MinSpecLOD (read without a null test).
            ArchLODContext ctx;
            ctx.Head = lodHead;
            ctx.MaxDistance = -1.0f;
            ctx.SolarOrShip = solarOrShip ? 1 : 0;
            ctx.MinSpecCap = 0;
            ctx.DistanceScale = s_ArchLODScale;
            if (s_ArchLODMute != 0)
                ctx.MinSpecCap = lodHead->MinSpecLOD;

            // A compound archetype runs ApplyArchLODRanges over its children; otherwise on itself. The
            // answer is the context's maximum.
            const ArchetypeIndex handle = engineIndex;
            if (DALib::g_Engine->IsCompoundArchetype(handle) != 0)
            {
                DALib::g_Engine->EnumerateArchetypeChildren(handle, ApplyArchLODRanges, &ctx);
                return ctx.MaxDistance;
            }
            ApplyArchLODRanges(-1, handle, 0, &ctx);
            return ctx.MaxDistance;
        }
    } // namespace

    void FreeLODList(FLODNode* head)
    {
        FLODNode* node = head;
        while (node != nullptr)
        {
            FLODNode* next = node->Next;
            delete node;
            node = next;
        }
    }

    // Only LODranges creates a node. Fewer than three ranges reset an earlier MinSpecLOD.
    // Retail: 0x00402310
    bool ReadLODValue(INIReader* reader, FLODNode** nodeSlot)
    {
        if (reader->IsValue("LODranges"))
        {
            if (*nodeSlot == nullptr)
                *nodeSlot = MakeLODNode();

            FLODNode* node = *nodeSlot;
            unsigned index = 0;
            while (!reader->IsValueEmpty(index) && index < MAX_LOD_RANGES)
            {
                node->Ranges[index] = reader->GetValueFloat(index) * s_LODRangeScale;
                index += 1;
            }
            node->Ranges[index] = -1.0f;
            if (index < 3)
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

    // The values of one [LOD] section into a new node at the front of *head.
    // Retail: 0x004023f0
    void ApplyLODSection(FLODNode** head, INIReader* reader)
    {
        FLODNode* node = nullptr;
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
    void SetArchLODGlobals(unsigned char mute, float scale)
    {
        s_ArchLODMute = mute;
        s_ArchLODScale = scale;
    }

    // Retail: 0x004022d0
    unsigned char GetArchLODGlobals(float* outScale)
    {
        if (outScale != nullptr)
            *outScale = s_ArchLODScale;
        return s_ArchLODMute;
    }

    // Forwards to ComputeLODPickThis.
    // Retail: 0x004022f0
    float ComputeLODPick(long engineIndex, FLODNode* lodHead, float const* blendSource,
                         bool solarOrShip)
    {
        return ComputeLODPickThis(lodHead, engineIndex, blendSource, solarOrShip);
    }

    // Called by every Redefine and by the base Inherit. Frees the list in *destSlot and leaves
    // the slot empty. The original then copies the source node by node but uses *destSlot
    // itself as the walking cursor: each pass stores the new node there, links it after the
    // previous one and overwrites *destSlot with the new node's Next (the source node's
    // Next). On return *destSlot holds the source tail's Next, null, and the copies are
    // leaked, so every caller sees an empty LOD list (m_LODPick -1). Here the same empty slot
    // results without building the copies.
    //
    // The base Inherit calls this after AssignRootMembers has given the recipient its own copy
    // of the source list, so the copy is freed and the slot left empty. A list that is also
    // the source (a companion that inherits from itself) is not freed.
    // Retail: 0x00402500
    void CopyLODChain(FLODNode** destSlot, FLODNode* source)
    {
        if (*destSlot != source)
            FreeLODList(*destSlot);
        *destSlot = nullptr;
    }
}
