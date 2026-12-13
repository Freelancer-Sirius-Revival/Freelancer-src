// The mesh interfaces shared by RendComp and the materials: the face-group channel bits of IMesh,
// IMesh and IVMeshWire.
//
// Retail: RendComp.dll.

#pragma once

#include "DACOM/DACOM.h"

// Mesh interfaces shared by RendComp and materials.

struct IMaterial;

// Face group channel bits of IMesh (OpenFaceGroupChannels / LockFaceGroupChannels /
// Get/SetFaceGroupData / Get/SetFaceGroupIndices / Add/RemoveFaceGroupChannels). Position,
// normal, the two texture sets and diffuse are the
// streams of the group's RpVertexSrcDesc; the edge channels are the "Edge_indices" /
// "Edge_angles" leaves; the extra channels are the group's four ExtraStreams.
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

// Mode of IMesh::OpenFaceGroup. Every caller outside RendComp reads (1); the Set* / Add* /
// Remove* operations of CTriMeshArch require 2 (the edited group is made private).
enum MeshOpenMode
{
    MESH_OPEN_READ = 1,
    MESH_OPEN_EDIT = 2
};

#ifndef FREELANCER_IMESH
#define FREELANCER_IMESH
struct IMesh : IDAComponent
{
    virtual int DACOM_API ResetMesh() = 0;
    virtual int DACOM_API NoOp() = 0;
    virtual int DACOM_API RefreshMaterials(unsigned long flags) = 0;
    virtual int DACOM_API RejectOperation(void* a) = 0;
    virtual int DACOM_API RejectOperation() = 0;
    virtual int DACOM_API GetFaceGroupCount(int* out) = 0;
    virtual int DACOM_API OpenFaceGroup(int index, int mode) = 0;
    virtual int DACOM_API CloseFaceGroup() = 0;
    virtual int DACOM_API AddFaceGroup(void* primitiveType) = 0;
    virtual int DACOM_API RemoveFaceGroup(int index) = 0;
    virtual int DACOM_API GetFaceGroupPrimitiveType(unsigned int* out) = 0;
    // The caller receives a reference when the selected group has a material.
    virtual int DACOM_API GetFaceGroupMaterial(IMaterial** out) = 0;
    virtual int DACOM_API SetFaceGroupMaterial(IMaterial* material) = 0;
    virtual int DACOM_API GetFaceGroupMaterialContext(void** out) = 0;
    virtual int DACOM_API SetFaceGroupMaterialContext(void* context) = 0;
    virtual int DACOM_API OpenFaceGroupChannels(unsigned long flags) = 0;
    virtual int DACOM_API CloseFaceGroupChannels() = 0;
    virtual int DACOM_API LockFaceGroupChannels(unsigned long mask) = 0;
    virtual int DACOM_API UnlockFaceGroupChannels() = 0;
    // Return the channel data with its byte stride, element size and count.
    virtual int DACOM_API GetFaceGroupData(int channel, void** outData, void** outStride,
                                           void** outElementSize, void** outCount) = 0;
    virtual int DACOM_API SetFaceGroupData(int channel, void* data, void* dataStride,
                                           void* elementSize, void* elementCount) = 0;
    virtual int DACOM_API GetFaceGroupIndices(int channel, void** outIndices, void** outCount) = 0;
    virtual int DACOM_API SetFaceGroupIndices(int channel, void* src, int count) = 0;
    virtual int DACOM_API GetFaceGroupIndexCount(int selector, void** out) = 0;
    virtual int DACOM_API SetFaceGroupIndexCount(int selector, int count) = 0;
    virtual int DACOM_API AddFaceGroupChannels(unsigned long flags) = 0;
    virtual int DACOM_API RemoveFaceGroupChannels(unsigned long flags) = 0;
};
#endif

#ifndef FREELANCER_IVMESHWIRE
#define FREELANCER_IVMESHWIRE
struct IVMeshWire : IDAComponent
{

    virtual void* DACOM_API GetWireData() = 0;
    virtual int DACOM_API Draw() = 0;
    virtual void* DACOM_API GetMeshData() = 0;
};
#endif
