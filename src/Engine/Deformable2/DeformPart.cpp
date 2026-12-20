// DeformPart, one drawable part of a character: LOD selection, bounding sphere and live drawing.
//
// Retail: Deformable2.dll, Src\Deformable2\DeformablePart.cpp.

#include "Deformable2Internal.h"
#include "DeformMath.h"
#include "Render/ICamera.h"

// Force the first draw to populate both buffers.
// Retail: 0x065f6720
void DeformPart::Construct()
{
    *this = DeformPart();
    Flags = DEFORM_PART_LOD_CHANGED;
}

// Release the two references to the LOD holder on either side of the mesh array.
// Retail: 0x065f6760
void DeformPart::Reset()
{
    g_VertexBuffer->DestroyVB(&VB.Listing.VertexBuffer);
    VB.Capacity = 0;
    g_IndexBuffer->DestroyIB(&IB.Scratch.IndexBuffer);
    IB.Capacity = 0;

    // Releases the holder.
    if (LOD != nullptr)
        LOD->Release();
    // The counted mesh array (its count stored in front of it), last to first.
    if (Meshes != nullptr)
    {
        int* header = (int*)Meshes - 1;
        int index = *header - 1;
        while (index >= 0)
        {
            if (Meshes[index] != nullptr)
            {
                Meshes[index]->Release();
                Meshes[index] = nullptr;
            }
            index -= 1;
        }
        delete[] (unsigned char*)header;
    }
    // The holder is released a second time when still set. It carries two references for the
    // part -- it is created with one and BindMeshes adds one -- so this is not a double free.
    if (LOD != nullptr)
    {
        LOD->Release();
        LOD = nullptr;
    }
}

// Take over the mesh references and reserve capacity for the largest LOD in each buffer.
// Retail: 0x065f67f0
unsigned char DeformPart::BindMeshes(FLODHolder* holder, CDeformMesh** meshes, int count)
{
    if (LOD != holder)
    {
        if (LOD != nullptr)
        {
            LOD->Release();
            LOD = nullptr;
        }
        LOD = holder;
        if (holder != nullptr)
            holder->AddRef();
    }

    MeshCount = count;
    int* block = (int*)new unsigned char[(size_t)count * sizeof(CDeformMesh*) + sizeof(int)];
    *block = count;
    CDeformMesh** array = reinterpret_cast<CDeformMesh**>((block + 1));
    int index = 0;
    while (index < count)
    {
        array[index] = nullptr;
        index += 1;
    }
    Meshes = array;

    int maxVertexCapacity = 0;
    int maxIndexCount = 0;
    index = 0;
    while (index < MeshCount)
    {
        Meshes[index] = meshes[index];
        const int vertexCapacity = Meshes[index]->GetVertexCapacity();
        if (vertexCapacity > maxVertexCapacity)
            maxVertexCapacity = vertexCapacity;
        const int indexCount = Meshes[index]->GetIndexCount();
        if (indexCount > maxIndexCount)
            maxIndexCount = indexCount;
        index += 1;
    }
    if (maxVertexCapacity > 0)
        VB.Capacity = maxVertexCapacity;
    if (maxIndexCount > 0)
        IB.Capacity = maxIndexCount;
    return 1;
}

// The first mesh's bound sphere, its center moved by the root bone's local transform.
// Retail: 0x065f68c0
unsigned char DeformPart::BoundSphere(float* outRadius, Vector* outCenter)
{
    const unsigned char ok = Meshes[0]->GetBoundSphere(outRadius, outCenter);
    if (ok == 0)
        return ok;

    CI3DMathEngine* math = AcquireMathEngine();
    const Transform* rootTransform = &LOD->GetBoneSlots()[0].LocalTransform;
    Vector transformed;
    math->TransformXform(transformed,
                         *rootTransform,
                         *outCenter);
    *outCenter = transformed;
    return ok;
}

// Report a change of mesh pointer. An out-of-range LOD hides the part.
// Retail: 0x065f6930
bool DeformPart::SelectLOD(int lodIndex)
{
    CDeformMesh* old = Current;
    if (lodIndex < 0 || MeshCount <= lodIndex)
    {
        Current = nullptr;
        this->LODIndex = lodIndex;
        return old != Current;
    }
    CDeformMesh* next = Meshes[lodIndex];
    Current = next;
    if ((Flags & DEFORM_PART_LOD_CHANGED) == 0 && old == next)
    {
        Flags = (unsigned char)(Flags & (unsigned char)(~DEFORM_PART_LOD_CHANGED));
        this->LODIndex = lodIndex;
        return old != Current;
    }
    Flags = (unsigned char)(Flags | DEFORM_PART_LOD_CHANGED);
    this->LODIndex = lodIndex;
    return old != Current;
}

// Retail: 0x065f69c0
void DeformPart::MarkSkinDirty()
{
    Flags = (unsigned char)(Flags | DEFORM_PART_SKIN_STALE);
}

// Rebuild lost buffers as needed. Failed skinning or selection leaves the flags set for retry.
// Retail: 0x065f69d0
unsigned char DeformPart::DrawLive(ICamera* camera, void* /*renderArg*/)
{
    if (Current == nullptr)
        return 1;
    const bool vbSelected = g_VertexBuffer->SelectVB(VB.Listing.VertexBuffer) >= 0;
    const unsigned char flags = this->Flags;
    const unsigned char rebuild = ((flags & DEFORM_PART_LOD_CHANGED) != 0 || !vbSelected) ? 1 : 0;
    if ((flags & DEFORM_PART_SKIN_STALE) != 0 || rebuild != 0)
    {
        if (Current->Skin(LOD, &VB, rebuild) == 0)
            return 0;
        if (g_VertexBuffer->SelectVB(VB.Listing.VertexBuffer) < 0)
            return 0;
    }
    const bool ibSelected =
        g_IndexBuffer->SelectIB(IB.Scratch.IndexBuffer,
                                (unsigned int)VB.Listing.BaseVertex, 0, 0) >= 0;
    if ((this->Flags & DEFORM_PART_LOD_CHANGED) != 0 || !ibSelected)
    {
        if (Current->FillIndexBuffer(&IB) == 0)
            return 0;
        if (g_IndexBuffer->SelectIB(IB.Scratch.IndexBuffer,
                                    (unsigned int)VB.Listing.BaseVertex, 0,
                                    0) < 0)
            return 0;
    }
    Current->Draw(camera, this);
    this->Flags = (unsigned char)(this->Flags & (unsigned char)~(DEFORM_PART_LOD_CHANGED | DEFORM_PART_SKIN_STALE));
    return 1;
}
