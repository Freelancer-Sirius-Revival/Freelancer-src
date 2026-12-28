// The archetype of a VMesh part.
//
// Retail: RendComp.dll, Src\RendComp\VMesh\VMPartArch.cpp.

#pragma once

#include "RendCompInternal.h"
#include "Render/IMesh.h"
#include "Render/ICamera.h"
#include "Shading/Shading.h"

#include <memory>

class CFVMeshPart;

class CFVMeshPartMesh : public IMeshRead
{
public:
    void SetOwner(CFVMeshPart* value) { m_Owner = value; }

private:
    CFVMeshPart* m_Owner = nullptr;

public:
    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;
    int DACOM_API GetFaceGroupCount(int* out) override;
    int DACOM_API OpenFaceGroup(int index) override;
    int DACOM_API CloseFaceGroup() override;
    int DACOM_API GetFaceGroupPrimitiveType(unsigned int* out) override;
    int DACOM_API GetFaceGroupMaterial(IMaterial** out) override;
    int DACOM_API OpenFaceGroupChannels(unsigned long flags) override;
    int DACOM_API CloseFaceGroupChannels() override;
    int DACOM_API LockFaceGroupChannels(unsigned long mask) override;
    int DACOM_API UnlockFaceGroupChannels() override;
    int DACOM_API GetFaceGroupData(MeshChannel channel, MeshStreamView* out) override;
    int DACOM_API GetFaceGroupIndices(MeshChannel channel, MeshIndexView* out) override;
    int DACOM_API GetFaceGroupIndexCount(MeshIndexSelector selector, unsigned long* out) override;
};

class CFVMeshPartHook : public IMatHookUp
{
public:
    void SetOwner(CFVMeshPart* value) { m_Owner = value; }

private:
    CFVMeshPart* m_Owner = nullptr;

public:
    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;
    int DACOM_API HookUpMaterials() override;
};

class CFVMeshPartRenderable : public IRenderableMesh
{
public:
    void SetOwner(CFVMeshPart* value) { m_Owner = value; }

private:
    CFVMeshPart* m_Owner = nullptr;

public:
    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;
    int DACOM_API GetVertexCount(int* out) override;
    int DACOM_API CopyVertexData(void* dest, unsigned int fvf, unsigned int startVertex, unsigned int vertexCount) override;
    int DACOM_API GetIndexCount(int* out) override;
    int DACOM_API CopyIndices(unsigned short** dest, int count) override;
};

// The plugin uses its address as the handle.
class CFVMeshPart : public IVMeshPart
{
public:
    int GetUseCount() const { return m_UseCount; }
    void IncrementUseCount() { m_UseCount += 1; }
    void DecrementUseCount() { m_UseCount -= 1; }
    VmeshData* GetData() const { return m_Data; }
    const VmeshRef* Ref() const { return m_Ref.get(); }
    const RpVertexSrcDesc* VertexDesc() const { return &m_VertexDesc; }

    bool HasSelection() const { return m_Cursor >= 0; }
    int SelectFacegroup(int index);
    static constexpr int NO_FACE_GROUP = -1;
    void ClearSelection() { m_Cursor = NO_FACE_GROUP; }
    unsigned int SelectedGroupIndex() const;
    const VmeshFacegroup& SelectedFacegroup() const;
    IMaterial* SelectedMaterial() const;

private:
    CFVMeshPartMesh m_Mesh;
    CFVMeshPartHook m_Hook;
    CFVMeshPartRenderable m_Renderable;
    int m_Cursor;                 // the open face group, or NO_FACE_GROUP
    int m_UseCount;               // number of instances
    VmeshData* m_Data;
    VmeshDataID m_DataID;
    std::unique_ptr<VmeshRef> m_Ref;
    RpVertexSrcDesc m_VertexDesc = {};

public:
    CFVMeshPart();
    ~CFVMeshPart();

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;
    bool DACOM_API Draw(ICamera* camera, InstanceIndex inst, unsigned long flags, const Transform* xform,
                        IMaterial* override) override;
    bool DACOM_API Prepare(VBListing* listing, IBScratch* scratch) override;
    VmeshRef* DACOM_API GetRef() const override;
    VmeshDataHeader* DACOM_API GetHeader() const override;

    int Claim(IFileSystem* file);
    int HookUp();
    bool ChannelPresent(unsigned int channelID) const;
    const VmeshFacegroup* Facegroups() const;
    int TriangleCount() const;
};
