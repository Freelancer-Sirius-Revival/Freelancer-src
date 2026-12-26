// The grid of the lights that are on.
//
// Retail: freelancer.exe, Client\space\gamelit.cpp.

#include "LightGrid.h"

#include "GameLight.h"

namespace
{
    LightGridNode s_LightGridRoot = {};

    const int LIGHT_GRID_POOL_SIZE = LIGHT_GRID_MAX_NODES - 1; // the root is not in the pool

    LightGridPayload s_LightPayloadPool[LIGHT_GRID_POOL_SIZE] = {};
    LightGridPayload* s_LightPayloadFree = nullptr;

    LightGridNode s_LightTreePool[LIGHT_GRID_POOL_SIZE] = {};
    LightGridNode* s_LightTreeFree = nullptr;

    // Empty the tree and put all nodes into the free lists.
    void LightGridResetPools(int rootHalfSize)
    {
        s_LightGridRoot.Child[0] = nullptr;
        s_LightGridRoot.Child[1] = nullptr;
        s_LightGridRoot.Child[2] = nullptr;
        s_LightGridRoot.Child[3] = nullptr;
        s_LightGridRoot.Payload = nullptr;
        s_LightGridRoot.CellX = 0;
        s_LightGridRoot.CellZ = 0;
        s_LightGridRoot.HalfSize = rootHalfSize;

        LightGridPayload* payloadPrev = nullptr;
        for (int i = 0; i < LIGHT_GRID_POOL_SIZE; ++i)
        {
            s_LightPayloadPool[i].Next = payloadPrev;
            payloadPrev = &s_LightPayloadPool[i];
        }
        s_LightPayloadFree = payloadPrev;

        LightGridNode* treePrev = nullptr;
        for (int i = 0; i < LIGHT_GRID_POOL_SIZE; ++i)
        {
            s_LightTreePool[i].Child[0] = treePrev;
            treePrev = &s_LightTreePool[i];
        }
        s_LightTreeFree = treePrev;
    }

    // The side of the grid in units, before and after the first LightGridRebuild.
    const int LIGHT_GRID_INITIAL_EXTENT = 36000;
    const int LIGHT_GRID_EXTENT = 200000;

    int s_LightGridExtent = 0;

    LightGridNode* LightGridAllocTreeNode()
    {
        LightGridNode* node = s_LightTreeFree;
        if (node == nullptr)
            return nullptr;
        s_LightTreeFree = node->Child[0];
        node->Child[0] = nullptr;
        node->Child[1] = nullptr;
        node->Child[2] = nullptr;
        node->Child[3] = nullptr;
        node->Payload = nullptr;
        return node;
    }

    LightGridPayload* LightGridAllocPayload()
    {
        LightGridPayload* node = s_LightPayloadFree;
        if (node == nullptr)
            return nullptr;
        s_LightPayloadFree = node->Next;
        return node;
    }

    // Null when the pool of the nodes is empty.
    LightGridNode* EnsureChild(LightGridNode& node, LightGridQuadrant quadrant)
    {
        if (node.Child[quadrant] != nullptr)
            return node.Child[quadrant];
        LightGridNode* const child = LightGridAllocTreeNode();
        if (child == nullptr)
            return nullptr;

        const bool plusX = quadrant == LIGHT_GRID_PLUS_X_MINUS_Z || quadrant == LIGHT_GRID_PLUS_X_PLUS_Z;
        const bool plusZ = quadrant == LIGHT_GRID_PLUS_X_PLUS_Z || quadrant == LIGHT_GRID_MINUS_X_PLUS_Z;
        const int half = node.HalfSize / 2;
        child->HalfSize = half;
        child->CellX = node.CellX + (plusX ? half : -half);
        child->CellZ = node.CellZ + (plusZ ? half : -half);
        node.Child[quadrant] = child;
        return child;
    }

    // The light goes into the smallest cells that are not smaller than its range.
    // Retail: 0x00537d20
    void LightGridInsert(LightGridNode* node, const LightGridPayload& record)
    {
        if (node == nullptr)
            return;

        const int radius = record.Range;
        if (radius > node->HalfSize)
        {
            LightGridPayload* const payload = LightGridAllocPayload();
            if (payload == nullptr)
                return;
            *payload = record;
            payload->Next = node->Payload;
            node->Payload = payload;
            return;
        }

        // The order decides which lights are left out when a pool is empty.
        const int relX = record.Ix - node->CellX;
        const int relZ = record.Iz - node->CellZ;
        if (relX < radius && relZ < radius)
            LightGridInsert(EnsureChild(*node, LIGHT_GRID_MINUS_X_MINUS_Z), record);
        if (relX < radius && -relZ < radius)
            LightGridInsert(EnsureChild(*node, LIGHT_GRID_MINUS_X_PLUS_Z), record);
        if (-relX < radius && relZ < radius)
            LightGridInsert(EnsureChild(*node, LIGHT_GRID_PLUS_X_MINUS_Z), record);
        if (-relX < radius && -relZ < radius)
            LightGridInsert(EnsureChild(*node, LIGHT_GRID_PLUS_X_PLUS_Z), record);
    }

    // Adds the cells with a light to outNodes from count on.
    // Retail: 0x00538200
    void CollectNodes(LightGridNode* node, int x, int z, int radius, LightGridNode** outNodes, int& count)
    {
        if (node == nullptr)
            return;
        if (node->Payload != nullptr)
            outNodes[count++] = node;

        const int relX = x - node->CellX;
        const int relZ = z - node->CellZ;
        if (relX < radius && relZ < radius)
            CollectNodes(node->Child[LIGHT_GRID_MINUS_X_MINUS_Z], x, z, radius, outNodes, count);
        if (relX < radius && -relZ < radius)
            CollectNodes(node->Child[LIGHT_GRID_MINUS_X_PLUS_Z], x, z, radius, outNodes, count);
        if (-relX < radius && relZ < radius)
            CollectNodes(node->Child[LIGHT_GRID_PLUS_X_MINUS_Z], x, z, radius, outNodes, count);
        if (-relX < radius && -relZ < radius)
            CollectNodes(node->Child[LIGHT_GRID_PLUS_X_PLUS_Z], x, z, radius, outNodes, count);
    }

    // The grid is empty but usable before the first LightGridRebuild.
    // Retail: 0x00537ba0
    bool LightGridStaticInit()
    {
        s_LightGridExtent = LIGHT_GRID_INITIAL_EXTENT;
        LightGridResetPools(LIGHT_GRID_INITIAL_EXTENT / 2);
        return true;
    }

    const bool LIGHT_GRID_STATIC_INIT = LightGridStaticInit();
} // namespace

// Retail: 0x00537c30
void LightGridRebuild()
{
    s_LightGridExtent = LIGHT_GRID_EXTENT;
    LightGridResetPools(LIGHT_GRID_EXTENT / 2);

    for (CGameLight* const light : GetGameLights())
    {
        if ((light->GetFlags() & LIGHT_FLAG_ENABLED) == 0)
            continue;
        LightGridPayload record = {};
        record.Light = light;
        record.Ix = (int)light->GetPosition().x;
        record.Iz = (int)light->GetPosition().z;
        record.Range = (int)light->GetD3d().Range;
        // No cell is small enough for a range of 0: LightGridInsert can divide until all nodes are
        // used. The light of a gun flash ends with such a range.
        if (record.Range < 1)
            continue;
        LightGridInsert(&s_LightGridRoot, record);
    }
}

// Retail: 0x005382f0
void LightGridReset()
{
    LightGridResetPools(s_LightGridExtent / 2);
}

int LightGridFindNodes(int x, int z, int radius, LightGridNode** outNodes)
{
    int count = 0;
    CollectNodes(&s_LightGridRoot, x, z, radius, outNodes, count);
    return count;
}
