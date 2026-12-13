// The runtime's V6 small-block heap (__sbh_*): groups, bitmaps and commit.
//
// Retail: movie.dll, the statically linked C runtime.

#include "RuntimeInternal.h"

#include <string.h>

unsigned int g_MovieSbhThreshold = 0;

MovieSbhGroup* g_MovieSbhGroups = nullptr;
int g_MovieSbhCount = 0;
// Helpers local to this file.
namespace
{
    int s_MovieSbhCapacity = 0;
    MovieSbhGroup* s_MovieSbhRover = nullptr;
    MovieSbhGroup* s_MovieSbhDecommit = nullptr;
    int s_MovieSbhDecommitRegion = 0;

    MovieSbhGroup* MovieSbhGrow();
    int MovieSbhCommit(MovieSbhGroup* group);

    // Each bitmap numbers its entries from the most significant bit.
    uint32_t MovieSbhMask(int index)
    {
        return 0x80000000 >> (index & 0x1F);
    }

    // Clear the group bit only when the last region runs out of blocks in this class.
    void MovieSbhClearBit(MovieSbhGroup* group, uint8_t* header, int region, int bit)
    {
        uint32_t clear = ~MovieSbhMask(bit);
        uint8_t* countByte = header + 4 + bit;
        if (bit < 0x20)
        {
            uint32_t* map = (uint32_t*)(header + 0x44 + region * 4);
            *map = *map & clear;
            *countByte = (uint8_t)(*countByte - 1);
            if (*countByte == 0)
            {
                group->BitmapLo = group->BitmapLo & clear;
            }
        }
        else
        {
            uint32_t* map = (uint32_t*)(header + 0xC4 + region * 4);
            *map = *map & clear;
            *countByte = (uint8_t)(*countByte - 1);
            if (*countByte == 0)
            {
                group->BitmapHi = group->BitmapHi & clear;
            }
        }
    }

    // Count regions with a nonempty free list for this size class.
    void MovieSbhSetBit(MovieSbhGroup* group, uint8_t* header, int region, int bit)
    {
        uint32_t set = MovieSbhMask(bit);
        uint8_t* countByte = header + 4 + bit;
        uint8_t previous = *countByte;
        *countByte = (uint8_t)(previous + 1);
        if (bit < 0x20)
        {
            if (previous == 0)
            {
                group->BitmapLo = group->BitmapLo | set;
            }
            uint32_t* map = (uint32_t*)(header + 0x44 + region * 4);
            *map = *map | set;
        }
        else
        {
            if (previous == 0)
            {
                group->BitmapHi = group->BitmapHi | set;
            }
            uint32_t* map = (uint32_t*)(header + 0xC4 + region * 4);
            *map = *map | set;
        }
    }
} // namespace

// Allocate the group table (16 groups) and set the threshold.
// Retail: 0x06ad4091
int MovieSbhInit(unsigned int threshold)
{
    g_MovieSbhGroups = static_cast<MovieSbhGroup*>(HeapAlloc(g_MovieCrtHeap, 0, 0x10 * sizeof(MovieSbhGroup)));
    if (g_MovieSbhGroups == nullptr)
    {
        return 0;
    }
    s_MovieSbhDecommit = nullptr;
    g_MovieSbhCount = 0;
    s_MovieSbhRover = g_MovieSbhGroups;
    g_MovieSbhThreshold = threshold;
    s_MovieSbhCapacity = 0x10;
    return 1;
}

// Helpers local to this file.
namespace
{
    // Grow the group vector and reserve a 1MB region.
    // Retail: 0x06ad4736
    MovieSbhGroup* MovieSbhGrow()
    {
        if (g_MovieSbhCount == s_MovieSbhCapacity)
        {
            uint32_t bytes = (uint32_t)((s_MovieSbhCapacity * 5 + 0x50) * 4);
            void* grown = HeapReAlloc(g_MovieCrtHeap, 0, g_MovieSbhGroups, bytes);
            if (grown == nullptr)
            {
                return nullptr;
            }
            s_MovieSbhCapacity = s_MovieSbhCapacity + 0x10;
            g_MovieSbhGroups = (MovieSbhGroup*)grown;
        }
        MovieSbhGroup* group = g_MovieSbhGroups + g_MovieSbhCount;
        group->Header = (uint8_t*)HeapAlloc(g_MovieCrtHeap, HEAP_ZERO_MEMORY, 0x41C4);
        if (group->Header == nullptr)
        {
            return nullptr;
        }
        group->Region = (uint8_t*)VirtualAlloc(nullptr, 0x100000, MEM_RESERVE, PAGE_READWRITE);
        if (group->Region == nullptr)
        {
            HeapFree(g_MovieCrtHeap, 0, group->Header);
            return nullptr;
        }
        group->CommitMap = 0xFFFFFFFF;
        group->BitmapLo = 0;
        group->BitmapHi = 0;
        ++g_MovieSbhCount;
        *(int32_t*)group->Header = -1;
        return group;
    }

    // Commit one 32KB page inside the reserved region.
    // Retail: 0x06ad47e7
    int MovieSbhCommit(MovieSbhGroup* group)
    {
        uint8_t* header = group->Header;
        int region = 0;
        int map = (int)group->CommitMap;
        for (; map >= 0; map = map << 1)
        {
            ++region;
        }
        uint8_t* desc = header + region * 0x204 + 0x144;
        uint8_t* list = desc;
        int left = 0x3F;
        do
        {
            *(int32_t*)(list + 8) = (int32_t)list;
            *(int32_t*)(list + 4) = (int32_t)list;
            list = list + 8;
            --left;
        } while (left != 0);

        uint8_t* page = group->Region + region * 0x8000;
        if (VirtualAlloc(page, 0x8000, MEM_COMMIT, PAGE_READWRITE) == nullptr)
        {
            return -1;
        }
        uint8_t* cursor = page + 0x10;
        uint8_t* limit = page + 0x7000;
        uint8_t* next = cursor;
        if (page <= limit)
        {
            do
            {
                *(int32_t*)(cursor - 8) |= -1;
                *(int32_t*)(cursor + 0xFEC) |= -1;
                *(int32_t*)(cursor - 4) = 0xFF0;
                *(int32_t*)cursor = (int32_t)(cursor + 0xFFC);
                *(int32_t*)(cursor + 4) = (int32_t)(cursor - 0x1004);
                *(int32_t*)(cursor + 0xFE8) = 0xFF0;
                next = cursor + 0xFF0;
                cursor = cursor + 0x1000;
                if (next > limit)
                {
                    break;
                }
            } while (next <= limit);
        }
        *(int32_t*)(desc + 0x1FC) = (int32_t)(page + 0x0C);
        *(int32_t*)(page + 0x14) = (int32_t)(desc + 0x1F8);
        *(int32_t*)(desc + 0x200) = (int32_t)(page + 0x700C);
        *(int32_t*)(page + 0x7010) = (int32_t)(desc + 0x1F8);
        *(uint32_t*)(header + 0x44 + region * 4) = 0;
        *(uint32_t*)(header + 0xC4 + region * 4) = 1;
        uint8_t count = *(header + 0x43);
        *(header + 0x43) = (uint8_t)(count + 1);
        if (count == 0)
        {
            group->BitmapHi = group->BitmapHi | 1;
        }
        group->CommitMap = group->CommitMap & ~MovieSbhMask(region);
        return region;
    }
} // namespace

// Split a free block from its high end. The low bit in both size words marks it in use.
// Retail: 0x06ad442d
void* MovieSbhAlloc(unsigned int size)
{
    MovieSbhGroup* end = g_MovieSbhGroups + g_MovieSbhCount;
    uint32_t rounded = (size + 0x17) & 0xFFFFFFF0;
    int index = (int)(rounded >> 4) - 1;
    uint32_t maskLo;
    uint32_t maskHi;
    if (index < 0x20)
    {
        maskLo = 0xFFFFFFFF >> (index & 0x1F);
        maskHi = 0xFFFFFFFF;
    }
    else
    {
        maskHi = 0xFFFFFFFF >> ((index - 0x20) & 0x1F);
        maskLo = 0;
    }

    MovieSbhGroup* group = s_MovieSbhRover;
    while (group < end && (group->BitmapHi & maskHi) == 0 && (group->BitmapLo & maskLo) == 0)
    {
        group = group + 1;
    }
    if (group == end)
    {
        MovieSbhGroup* rover = s_MovieSbhRover;
        group = g_MovieSbhGroups;
        while (group < rover && (group->BitmapHi & maskHi) == 0 && (group->BitmapLo & maskLo) == 0)
        {
            group = group + 1;
        }
        if (group == rover)
        {
            group = g_MovieSbhGroups;
            while (group < end && group->CommitMap == 0)
            {
                group = group + 1;
            }
            if (group == end)
            {
                group = g_MovieSbhGroups;
                while (group < rover && group->CommitMap == 0)
                {
                    group = group + 1;
                }
                if (group == rover)
                {
                    group = MovieSbhGrow();
                    if (group == nullptr)
                    {
                        return nullptr;
                    }
                }
            }
            int region = MovieSbhCommit(group);
            *(int32_t*)group->Header = region;
            if (*(int32_t*)group->Header == -1)
            {
                return nullptr;
            }
        }
    }

    uint8_t* header = group->Header;
    int region = *(int32_t*)header;
    uint32_t* loMaps = (uint32_t*)(header + 0x44);
    uint32_t* hiMaps = (uint32_t*)(header + 0xC4);
    if (region == -1 || ((hiMaps[region] & maskHi) == 0 && (loMaps[region] & maskLo) == 0))
    {
        region = 0;
        if ((hiMaps[0] & maskHi) == 0 && (loMaps[0] & maskLo) == 0)
        {
            do
            {
                ++region;
            } while ((hiMaps[region] & maskHi) == 0 && (loMaps[region] & maskLo) == 0);
        }
    }

    int32_t* desc = (int32_t*)(header + 0x144 + region * 0x204);
    int bit = 0;
    uint32_t bits = loMaps[region] & maskLo;
    if (bits == 0)
    {
        bits = hiMaps[region] & maskHi;
        bit = 0x20;
    }
    while ((int32_t)bits >= 0)
    {
        bits = bits << 1;
        ++bit;
    }

    int32_t* block = (int32_t*)desc[bit * 2 + 1];
    int remain = *block - (int)rounded;
    int newIndex = (remain >> 4) - 1;
    if (newIndex > 0x3F)
    {
        newIndex = 0x3F;
    }
    s_MovieSbhRover = group;
    if (newIndex != bit)
    {
        if (block[1] == block[2])
        {
            MovieSbhClearBit(group, header, region, bit);
        }
        *(int32_t*)(block[2] + 4) = block[1];
        *(int32_t*)(block[1] + 8) = block[2];
        if (remain != 0)
        {
            int32_t* head = desc + newIndex * 2;
            block[1] = head[1];
            block[2] = (int32_t)head;
            head[1] = (int32_t)block;
            *(int32_t*)(block[1] + 8) = (int32_t)block;
            if (block[1] == block[2])
            {
                MovieSbhSetBit(group, header, region, newIndex);
            }
        }
    }
    if (remain != 0)
    {
        *block = remain;
        *(int32_t*)((uint8_t*)block + remain - 4) = remain;
    }
    int32_t* user = (int32_t*)((uint8_t*)block + remain);
    *user = (int32_t)rounded + 1;
    *(int32_t*)((uint8_t*)user + rounded - 4) = (int32_t)rounded + 1;
    int32_t count = *desc;
    *desc = count + 1;
    if (count == 0 && group == s_MovieSbhDecommit && region == s_MovieSbhDecommitRegion)
    {
        s_MovieSbhDecommit = nullptr;
    }
    *(int32_t*)header = region;
    return user + 1;
}

// Group whose 1MB region contains the pointer, or null.
// Retail: 0x06ad40d9
MovieSbhGroup* MovieSbhFind(void* block)
{
    MovieSbhGroup* group = g_MovieSbhGroups;
    MovieSbhGroup* end = g_MovieSbhGroups + g_MovieSbhCount;
    while (group < end)
    {
        uint32_t delta = (uint32_t)((uint8_t*)block - group->Region);
        if (delta < 0x100000)
        {
            return group;
        }
        group = group + 1;
    }
    return nullptr;
}

// Merge adjacent free blocks. Keep the latest empty region committed for reuse.
// Retail: 0x06ad4104
void MovieSbhFree(MovieSbhGroup* group, void* block)
{
    uint8_t* header = group->Header;
    int32_t* front = (int32_t*)((uint8_t*)block - 4);
    int region = (int)(((uint8_t*)block - group->Region) >> 15);
    int32_t* desc = (int32_t*)(header + region * 0x204 + 0x144);
    uint32_t headerWord = (uint32_t)*front;
    uint32_t size = headerWord - 1;
    if ((size & 1) != 0)
    {
        return;
    }
    uint32_t nextWord = *(uint32_t*)((uint8_t*)front + size);
    uint32_t prevWord = *(uint32_t*)((uint8_t*)block - 8);
    int32_t* chunk = front;
    int nextIndex = 0;
    if ((nextWord & 1) == 0)
    {
        int classIndex = ((int)nextWord >> 4) - 1;
        if (classIndex > 0x3F)
        {
            classIndex = 0x3F;
        }
        int32_t* nextBlock = (int32_t*)((uint8_t*)front + size);
        if (nextBlock[1] == nextBlock[2])
        {
            MovieSbhClearBit(group, header, region, classIndex);
        }
        size = size + nextWord;
        *(int32_t*)(nextBlock[2] + 4) = nextBlock[1];
        *(int32_t*)(nextBlock[1] + 8) = nextBlock[2];
        nextIndex = ((int)size >> 4) - 1;
    }
    else
    {
        nextIndex = ((int)size >> 4) - 1;
    }
    if (nextIndex > 0x3F)
    {
        nextIndex = 0x3F;
    }
    int prevIndex = nextIndex;
    if ((prevWord & 1) == 0)
    {
        chunk = (int32_t*)((uint8_t*)front - prevWord);
        prevIndex = ((int)prevWord >> 4) - 1;
        if (prevIndex > 0x3F)
        {
            prevIndex = 0x3F;
        }
        size = size + prevWord;
        nextIndex = ((int)size >> 4) - 1;
        if (nextIndex > 0x3F)
        {
            nextIndex = 0x3F;
        }
        if (prevIndex != nextIndex)
        {
            if (chunk[1] == chunk[2])
            {
                MovieSbhClearBit(group, header, region, prevIndex);
            }
            *(int32_t*)(chunk[2] + 4) = chunk[1];
            *(int32_t*)(chunk[1] + 8) = chunk[2];
        }
    }
    if (((prevWord & 1) != 0) || (prevIndex != nextIndex))
    {
        int32_t* head = desc + nextIndex * 2;
        chunk[1] = head[1];
        chunk[2] = (int32_t)head;
        head[1] = (int32_t)chunk;
        *(int32_t*)(chunk[1] + 8) = (int32_t)chunk;
        if (chunk[1] == chunk[2])
        {
            MovieSbhSetBit(group, header, region, nextIndex);
        }
    }
    *chunk = (int32_t)size;
    *(int32_t*)((uint8_t*)chunk + size - 4) = (int32_t)size;
    *desc = *desc - 1;
    if (*desc != 0)
        return;

    if (s_MovieSbhDecommit != nullptr)
    {
        VirtualFree(s_MovieSbhDecommit->Region + s_MovieSbhDecommitRegion * 0x8000, 0x8000,
                    MEM_DECOMMIT);
        s_MovieSbhDecommit->CommitMap = s_MovieSbhDecommit->CommitMap | MovieSbhMask(s_MovieSbhDecommitRegion);
        *(uint32_t*)(s_MovieSbhDecommit->Header + 0xC4 + s_MovieSbhDecommitRegion * 4) = 0;
        uint8_t hiCount = *(s_MovieSbhDecommit->Header + 0x43);
        *(s_MovieSbhDecommit->Header + 0x43) = (uint8_t)(hiCount - 1);
        if (*(s_MovieSbhDecommit->Header + 0x43) == 0)
        {
            s_MovieSbhDecommit->BitmapHi = s_MovieSbhDecommit->BitmapHi & 0xFFFFFFFE;
        }
        if (s_MovieSbhDecommit->CommitMap == 0xFFFFFFFF)
        {
            VirtualFree(s_MovieSbhDecommit->Region, 0, MEM_RELEASE);
            HeapFree(g_MovieCrtHeap, 0, s_MovieSbhDecommit->Header);
            MovieSbhGroup* next = s_MovieSbhDecommit + 1;
            int tailBytes = (int)((g_MovieSbhGroups + g_MovieSbhCount) - next) * (int)sizeof(MovieSbhGroup);
            if (tailBytes > 0)
            {
                memmove(s_MovieSbhDecommit, next, (size_t)tailBytes);
            }
            --g_MovieSbhCount;
            if (s_MovieSbhDecommit < group)
            {
                group = group - 1;
            }
            s_MovieSbhRover = g_MovieSbhGroups;
        }
    }
    s_MovieSbhDecommit = group;
    s_MovieSbhDecommitRegion = region;
}
