// Holders of an engine instance of a .3db mesh with the material-cache entries it uses, and the
// cache of preloaded models.
//
// Retail: freelancer.exe, class ObjectHandle and its load functions.

#pragma once

#include "EngBase/IEngineInstance.h"
#include "Render/IMaterial.h"
#include <cstddef>
#include "Common/CliArch.h"
#include "Common/ColorRGBA8.h"

struct ICamera;

// The destructor does not release the instance; the owner calls Release.
struct CMeshHolder
{
    CMeshHolder() = default;
    virtual ~CMeshHolder();


    InstanceIndex EngineInstance = INVALID_INSTANCE_INDEX;
protected:
    Archetype::CliMaterialEntry* m_MaterialEntry = nullptr;
    Archetype::CliMaterialEntry* m_AuxMaterialEntry = nullptr;

public:
    // Empties the holder without releasing what it held.
    void Construct();

    bool HasInstance() const;

    void Release();

    // Loads a .3db with the materials of path and auxPath and replaces the instance. A missing file
    // leaves the holder as it is. Returns the result of Archetype::LoadMesh.
    bool Load(const char* path, const char* auxPath);

    // Null paths are skipped. The previous entries are not released.
    void SetMaterials(const char* path, const char* auxPath);

    // Releases the current instance and both material entries, then creates an instance of
    // archHandle.
    bool BindInstance(ArchetypeIndex archHandle);

    const Transform* GetTransform() const;

    // In world space. Returns the radius.
    float GetBoundingSphere(Vector* outCenter) const;

    void SetMatrix(const Transform* xform);

    void Render(ICamera* camera, unsigned long flags);

    void SetPosition(const Vector* position);

    const Vector* GetPosition() const;

    const Matrix* GetOrientation() const;

    void SetOrientation(const Matrix* orientation);

    void Update();

    // These move the instance and update it at once. They do nothing without an instance.
    void PlaceAt(const Vector& position);
    void PlaceAt(const Transform& transform);
    void TurnTo(const Matrix& orientation);
};

// A mesh holder with an animation script and an instance colour. The destructor releases both the
// script and the instance.
struct ClientMeshAABB;

struct CClientMeshHolder : CMeshHolder
{
    CClientMeshHolder() = default;
    ~CClientMeshHolder() override;
    CClientMeshHolder(const CClientMeshHolder&) = delete;
    CClientMeshHolder& operator=(const CClientMeshHolder&) = delete;

    static const int NO_ANIM_SCRIPT = -1;

    void SetAnimOrArchIndex(int value) { m_AnimOrArchIndex = value; }
    // The engine keeps the address of this colour as the instance's user data.
    MaterialInstanceColor& GetInstanceColor() { return m_InstanceColor; }

private:
    void AnalyzeBoundInstance();

    int m_AnimOrArchIndex = NO_ANIM_SCRIPT;
    MaterialInstanceColor m_InstanceColor = {{1.0f, 1.0f, 1.0f, 1.0f}, 1.0f};

public:
    // Empties the holder without releasing what it held.
    void Construct();

    void ReleaseWithAnim();

    // Ambient alpha stays unchanged.
    void SetColor(const ColorRGBA8& colour);

    // Uses the loaded archetype of relPath when there is one, otherwise loads the file;
    // materialPath may be null. With registerCache a newly loaded archetype stays in the model
    // cache. Returns whether an instance is bound.
    bool LoadFromPath(const char* relPath, const char* materialPath, bool registerCache);

    // False without an instance; outAABB is not set then.
    bool QueryAABB(ClientMeshAABB* outAABB);

    // Without depthTested the mesh is drawn over everything and written to the depth buffer. The
    // depth states are not restored.
    void SubmitWin3DEngineInstance(ICamera* camera, bool depthTested, float scale,
                                   unsigned long flags);
};

// Maximum x, y, z, then minimum x, y, z.
struct ClientMeshAABB
{
    float Values[6] = {};
};


// Keeps an archetype and the materials of a preloaded model until Win3DModelCacheClear.
struct Win3DModelCacheEntry
{
    ArchetypeIndex ArchHandle;
    Archetype::CliMaterialEntry* MaterialEntry;
    Archetype::CliMaterialEntry* AuxMaterialEntry;
};

bool Win3DModelCachePreload(const char* path, const char* auxPath);

void Win3DModelCacheClear();
