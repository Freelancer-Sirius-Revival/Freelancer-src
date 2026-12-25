// Access to the face groups of a mesh.
//
// Retail: RendComp.dll.

#pragma once

#include "DACOM/DACOM.h"

struct IMaterial;

// OpenFaceGroupChannels, LockFaceGroupChannels, AddFaceGroupChannels and RemoveFaceGroupChannels
// take a mask, the other functions one channel. The first five channels are vertex data. Edge
// indices refer to the positions; edge angles are one float for each edge.
enum MeshChannel
{
    MESH_CHANNEL_POSITION = 0x1,
    MESH_CHANNEL_TEX0 = 0x2,
    MESH_CHANNEL_TEX1 = 0x4,
    MESH_CHANNEL_NORMAL = 0x8,
    MESH_CHANNEL_DIFFUSE = 0x10,
    MESH_CHANNEL_EDGE_INDICES = 0x80,
    MESH_CHANNEL_EDGE_ANGLES = 0x100,
    MESH_CHANNEL_EXTRA0 = 0x4000,
    MESH_CHANNEL_EXTRA1 = 0x8000,
    MESH_CHANNEL_EXTRA2 = 0x10000,
    MESH_CHANNEL_EXTRA3 = 0x20000
};

enum MeshIndexSelector : int
{
    MESH_INDICES_FACE = 1,
    MESH_INDICES_EDGE = 2
};

// Sizes in bytes. Data belongs to the mesh and is valid until the mesh changes.
struct MeshStreamView
{
    const unsigned char* Data;
    unsigned long Stride;
    unsigned long ElementSize;
    unsigned long Count;

    MeshStreamView() = default;
    MeshStreamView(const void* data, unsigned long stride, unsigned long elementSize, unsigned long count)
        : Data(static_cast<const unsigned char*>(data)), Stride(stride), ElementSize(elementSize), Count(count)
    {
    }

    const unsigned char* Element(unsigned long index) const { return Data + index * Stride; }
};

// Valid only while the channel is locked.
struct MeshIndexView
{
    const unsigned short* Data;
    unsigned long Count;
};

// All instances of a handle share the open face group and its locks.
struct IMeshRead : IDAComponent
{
    virtual int DACOM_API GetFaceGroupCount(int* out) = 0;
    virtual int DACOM_API OpenFaceGroup(int index) = 0;
    virtual int DACOM_API CloseFaceGroup() = 0;
    virtual int DACOM_API GetFaceGroupPrimitiveType(unsigned int* out) = 0;
    // The caller releases the material. It is null when the group has none.
    virtual int DACOM_API GetFaceGroupMaterial(IMaterial** out) = 0;
    virtual int DACOM_API OpenFaceGroupChannels(unsigned long flags) = 0;
    virtual int DACOM_API CloseFaceGroupChannels() = 0;
    virtual int DACOM_API LockFaceGroupChannels(unsigned long mask) = 0;
    virtual int DACOM_API UnlockFaceGroupChannels() = 0;
    virtual int DACOM_API GetFaceGroupData(MeshChannel channel, MeshStreamView* out) = 0;
    virtual int DACOM_API GetFaceGroupIndices(MeshChannel channel, MeshIndexView* out) = 0;
    virtual int DACOM_API GetFaceGroupIndexCount(MeshIndexSelector selector, unsigned long* out) = 0;
};

// Use OpenFaceGroupForEdit to change a group; CloseFaceGroup writes the changes back.
struct IMeshEdit : IMeshRead
{
    virtual int DACOM_API OpenFaceGroupForEdit(int index) = 0;
    virtual int DACOM_API ResetMesh() = 0;
    virtual int DACOM_API RefreshMaterials(unsigned long flags) = 0;
    virtual int DACOM_API AddFaceGroup(unsigned int primitiveType) = 0;
    virtual int DACOM_API RemoveFaceGroup(int index) = 0;
    virtual int DACOM_API SetFaceGroupMaterial(IMaterial* material) = 0;
    virtual int DACOM_API GetFaceGroupMaterialContext(void** out) const = 0;
    virtual int DACOM_API SetFaceGroupMaterialContext(void* context) = 0;
    virtual int DACOM_API SetFaceGroupData(MeshChannel channel, const MeshStreamView& source) = 0;
    virtual int DACOM_API SetFaceGroupIndices(MeshChannel channel, const unsigned short* indices, int count) = 0;
    virtual int DACOM_API SetFaceGroupIndexCount(MeshIndexSelector selector, int count) = 0;
    virtual int DACOM_API AddFaceGroupChannels(unsigned long flags) = 0;
    virtual int DACOM_API RemoveFaceGroupChannels(unsigned long flags) = 0;
};

#ifndef FREELANCER_IVMESHWIRE
#define FREELANCER_IVMESHWIRE
struct IVMeshWire : IDAComponent
{

    virtual void* DACOM_API GetWireData() const = 0;
    virtual int DACOM_API Draw() = 0;
    virtual void* DACOM_API GetMeshData() const = 0;
};
#endif
