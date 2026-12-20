// The client mesh holder and the .3db load: CMeshHolder (the engine-instance holder) and
// CClientMeshHolder, which derives from it.
//
// HUD panels (steer, targetable, alerts, WinControl icons) embed a CClientMeshHolder and load a
// mesh by path with an optional material path. Its user floats are the context of the
// compound-instance analysis callback, which stores user data on the engine instance.
//
// Retail: freelancer.exe, class ObjectHandle and its load functions.

#pragma once

#include "EngBase/IEngineInstance.h"
#include <cstddef>
#include "Common/CliArch.h"
#include "Common/ColorRGBA8.h"

// An engine instance (-1 for none) and two material-cache slots. The destructor does NOT
// release the instance, so owners release explicitly (the star sphere, the ship). The
// first-person camera embeds one bare; CClientMeshHolder below derives from it.
struct CMeshHolder
{
    CMeshHolder() = default;
    virtual ~CMeshHolder();


    InstanceIndex EngineInstance = INVALID_INSTANCE_INDEX;
protected:
    Archetype::CliMaterialEntry* m_MaterialEntry = nullptr;
    Archetype::CliMaterialEntry* m_AuxMaterialEntry = nullptr;

public:
    // Reset the slots without releasing their previous contents.
    void Construct();

    // Instance bound?
    bool HasInstance() const;

    // Destroy the instance and release both material-cache slots.
    void Release();

    // Open path as a DALib::g_DataFileSystem FileSystem, resolve the material-cache entries for
    // path/auxPath into m_MaterialEntry/m_AuxMaterialEntry, Archetype::LoadMesh the FileSystem
    // and, on success, replace the bound instance with CreateInstance(handle, 0). Returns
    // Archetype::LoadMesh's result.
    bool Load(char const* path, char const* auxPath);

    // A non-null path resolves its material-cache entry into m_MaterialEntry
    // (ResolveMaterialEntry(path, true, DEFAULT_TEXTURE_SIZE_LIMIT)), a non-null auxPath into
    // m_AuxMaterialEntry. What was there before is not released.
    void SetMaterials(char const* path, char const* auxPath);

    // A bound instance is destroyed and BOTH material-cache slots released; then
    // CreateInstance(archHandle, 0). True when that is not -1.
    bool BindInstance(ArchetypeIndex archHandle);

    // IEngine::GetInstanceTransform.
    const Transform* GetTransform() const;

    // The instance's bounding sphere in world space (the centre through the instance
    // transform). The math engine is acquired once. Returns the radius.
    float GetBoundingSphere(Vector* outCenter) const;

    // IEngine::SetInstanceMatrix.
    void SetMatrix(const Transform* xform);

    // IRenderer2::RenderInstance at lod 1.0.
    void Render(void* camera, unsigned long flags);

    // IEngine::SetInstancePosition.
    void SetPosition(Vector const* position);

    // IEngine::GetInstancePosition.
    const Vector* GetPosition() const;

    // IEngine::GetInstanceOrientation: nine floats, row-major.
    const Matrix* GetOrientation() const;

    // IEngine::SetInstanceOrientation.
    void SetOrientation(Matrix const* orientation);

    // IEngine::UpdateInstance(instance, 0, 0).
    void Update();
};

// A mesh holder with an animation script and five user floats (the original's Object3D). The
// constructor is always inlined; the destructor closes the animation script and releases a
// bound instance, then runs ~CMeshHolder. Copying is deleted: two holders would release one
// instance twice.
struct ClientMeshAABB;

struct CClientMeshHolder : CMeshHolder
{
    CClientMeshHolder() = default;
    ~CClientMeshHolder() override;
    CClientMeshHolder(CClientMeshHolder const&) = delete;
    CClientMeshHolder& operator=(CClientMeshHolder const&) = delete;

    // The indices of the user floats: the colour the engine reads as instance user data.
    // SetColor does not write index 3; what reads it is not known.
    enum UserFloatIndex
    {
        USER_FLOAT_RED = 0,
        USER_FLOAT_GREEN = 1,
        USER_FLOAT_BLUE = 2,
        USER_FLOAT_ALPHA = 4,
        USER_FLOAT_COUNT = 5
    };

    // The animation-script index when no script is open.
    static const int NO_ANIM_SCRIPT = -1;

    void SetAnimOrArchIndex(int value) { m_AnimOrArchIndex = value; }
    void SetUserFloat(int index, float value) { m_UserFloats[index] = value; }
    // The engine keeps the address as the instance's user data; the nav map writes the colour
    // through it.
    float* GetMutableUserFloats() { return m_UserFloats; }

private:
    // m_UserFloats is the context.
    void AnalyzeBoundInstance();


    int m_AnimOrArchIndex = NO_ANIM_SCRIPT;
    float m_UserFloats[USER_FLOAT_COUNT] = {1.0f, 1.0f, 1.0f, 1.0f, 1.0f};

public:
    // CMeshHolder::Construct plus the derived part: construct an empty holder.
    void Construct();

    // Close the animation script, then release a bound mesh holder.
    void ReleaseWithAnim();

    // Red, green, blue and alpha of colour scaled by 1/255 into their user floats; index 3 is
    // left alone.
    void SetColor(ColorRGBA8 const& colour);

    // Bind relPath's archetype to the holder. FindArchetype hit: BindInstance +
    // CompoundInstanceAnalyze, then the handle is released. Miss: relPath is opened as a
    // DALib::g_DataFileSystem FileSystem, SetMaterials(relPath, materialPath) resolves both
    // material-cache entries (materialPath may be null), then Archetype::LoadMesh; with
    // registerCache the handle is kept in the Win3D model cache instead of being released.
    // Returns HasInstance().
    bool LoadFromPath(char const* relPath, char const* materialPath, bool registerCache);

    // False when the instance is -1, else IRenderer2::GetBounds into outAABB and true
    // whatever it answered. outAABB is not cleared on the false path.
    bool QueryAABB(ClientMeshAABB* outAABB);

    // depthTested non-zero: ZFUNC LESSEQUAL with z write off; zero: ZFUNC ALWAYS with z write
    // on (not restored).
    void SubmitWin3DEngineInstance(void* archAnchor, unsigned char depthTested, float scale,
                                   unsigned long flags);
};

// QueryAABB's output: 6 floats (AABB max/min XYZ).
struct ClientMeshAABB
{
    float Values[6] = {};
};


// An entry of the Win3D model cache. It keeps an archetype handle -- and for a preloaded
// model its two material-cache entries -- alive until the Win3D manager shuts down.
struct Win3DModelCacheEntry
{
    ArchetypeIndex ArchHandle;
    Archetype::CliMaterialEntry* MaterialEntry;
    Archetype::CliMaterialEntry* AuxMaterialEntry;
};

// Preload path into the model cache.
bool Win3DModelCachePreload(char const* path, char const* auxPath);

// Release every cached handle and both material-cache slots of each entry, then empty the
// vector.
void Win3DModelCacheClear();

