// The client's alchemy mesh factory and its mesh objects: creation of the factory and of one
// CFLFXMesh per mesh particle, and the global factory pointer.
//
// The classes are described in FLFXMesh.h.
//
// Retail: freelancer.exe, FLFxMeshFactory and FLFxMesh.

#include "FLFXMesh.h"

#include "Common/CliArch.h"
#include "MeshHolder.h"

#include "Alchemy/Alchemy.h"
#include "Common/Archetype.h"
#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "EngBase/EngBase.h"
#include "Render/IRenderPipeline.h"
#include "Common/DecompExtended.h"

#include <cstdarg>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <new>

IFxMeshFactory* g_FLFXMeshFactory = nullptr;

// Types and helpers local to this file.
namespace
{
    // The factory pointer is released at exit, as the original's smart pointer does; this
    // guard's destructor is that release.
    struct FXMeshFactoryAtExit
    {
        ~FXMeshFactoryAtExit()
        {
            if (g_FLFXMeshFactory != nullptr)
            {
                g_FLFXMeshFactory->Release();
                g_FLFXMeshFactory = nullptr;
            }
        }
    };
    FXMeshFactoryAtExit s_FXMeshFactoryAtExit;

    // FXMeshPathFormat's destination: a length and 32 characters.
    struct FXMeshPath
    {
        unsigned Length;
        char Text[32];
    };

    char const FX_MESH_PATH_FORMAT[] = "fx\\misc\\%s.3db";

    // The longest mesh name whose path, with its terminator, fits the 32 characters of
    // FXMeshPathFormat's buffer: 19.
    const size_t FX_MESH_NAME_MAX = sizeof(FXMeshPath::Text) - (sizeof(FX_MESH_PATH_FORMAT) - 2);

    // CreateMesh loads the mesh the appearance names ([Fixes] effect_mesh_name); off, it
    // formats the path with a null name, and every load fails.
    bool s_FixEffectMeshName = true;

    const DecompExtended::Key FX_MESH_KEYS[] = {
        DecompExtended::Bool("Fixes", "effect_mesh_name", &s_FixEffectMeshName, true,
                             DecompExtended::SIDE_CLIENT,
                             "The original never passes an effect's mesh name to the mesh "
                             "loader, so the mesh appearances of effects show nothing. On, the "
                             "named mesh is loaded (names of up to 19 characters). Nothing "
                             "changes in the stock game, whose only such effect is unused; "
                             "modded effects show their meshes."),
    };

    DecompExtended::Registration s_FxMeshKeysRegistration(FX_MESH_KEYS);

    // vsprintf into a 0x20-byte local (unbounded).
    // Retail: 0x004f6ac0
    void FXMeshPathFormat(FXMeshPath* out, char const* format, ...)
    {
        char buffer[sizeof(FXMeshPath::Text)];
        va_list args;
        va_start(args, format);
        vsprintf(buffer, format, args);
        va_end(args);
        size_t length = strlen(buffer);
        if (length >= sizeof(out->Text))
            length = sizeof(out->Text) - 1;
        memcpy(out->Text, buffer, length);
        out->Text[length] = '\0';
        out->Length = (unsigned)length;
    }

    // A render state saved on construction and restored on destruction; CFLFXMesh::Render
    // keeps two.
    struct FXMeshRenderState
    {
        IRenderPipeline* Pipe;
        D3DRENDERSTATETYPE State;
        int Saved;

        explicit FXMeshRenderState(D3DRENDERSTATETYPE inState)
            : Pipe(DALib::g_Pipeline), State(inState), Saved(0)
        {
            Pipe->GetRenderState(State, &Saved);
        }

        ~FXMeshRenderState()
        {
            Pipe->SetRenderState(State, Saved);
        }
    };

    struct CFLFXMesh : IFxMesh, CMeshHolder  // retail: FLFxMesh
    {
        ~CFLFXMesh() override;

        Genresult DACOM_API SetTransform(const Transform* xform) override;
        const Transform* DACOM_API GetTransform() override;
        Genresult DACOM_API Update(void* arg) override;
        Genresult DACOM_API Render(void* camera) override;
        Genresult DACOM_API Destroy() override;
        Genresult DACOM_API Slot8(void* arg) override;
    };

    struct CFLFXMeshComponent : CFLFXMesh
    {
    private:
        unsigned long m_RefCount;

    public:
        CFLFXMeshComponent() : m_RefCount(1) {}

        Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
        unsigned long DACOM_API AddRef() override;
        unsigned long DACOM_API Release() override;
    };

    // Retail: 0x004f6b50
    CFLFXMesh::~CFLFXMesh()
    {
        // Destroy, then the CMeshHolder destructor.
        Destroy();
    }

    // Retail: 0x004f6c20
    Genresult DACOM_API CFLFXMeshComponent::QueryInterface(const char* iid, void** out)
    {
        // One interface: IFxMesh.
        if (strcmp(IID_IFxMesh, iid) == 0)
        {
            AddRef();
            *out = static_cast<IFxMesh*>(this);
            return GR_OK;
        }
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }

    // Retail: 0x004f6cd0
    unsigned long DACOM_API CFLFXMeshComponent::AddRef()
    {
        m_RefCount += 1;
        return m_RefCount;
    }

    // Retail: 0x004f6ce0
    unsigned long DACOM_API CFLFXMeshComponent::Release()
    {
        // At zero the count is set back to 1 before the object is deleted.
        if (m_RefCount > 0)
            m_RefCount -= 1;
        if (m_RefCount != 0)
            return m_RefCount;
        m_RefCount = 1;
        delete this;
        return 0;
    }

    // Retail: 0x004f6910
    Genresult DACOM_API CFLFXMesh::SetTransform(const Transform* xform)
    {
        SetMatrix(xform);
        return GR_OK;
    }

    // Retail: 0x004f6930
    const Transform* DACOM_API CFLFXMesh::GetTransform()
    {
        return CMeshHolder::GetTransform();
    }

    // Retail: 0x004f6940
    Genresult DACOM_API CFLFXMesh::Update(void* arg)
    {
        DALib::g_Engine->UpdateInstance(EngineInstance, 0, arg);
        return GR_OK;
    }

    // Test the particle against the depth buffer without writing to it.
    // Retail: 0x004f6970
    Genresult DACOM_API CFLFXMesh::Render(void* camera)
    {
        // Depth writes off, depth test less-or-equal.
        FXMeshRenderState zWrite(D3DRS_ZWRITEENABLE);
        zWrite.Pipe->SetRenderState(zWrite.State, FALSE);

        FXMeshRenderState zFunc(D3DRS_ZFUNC);
        zFunc.Pipe->SetRenderState(zFunc.State, D3DCMP_LESSEQUAL);

        CMeshHolder::Render(camera, 0x100);

        // The guards restore ZFUNC, then ZWRITEENABLE.
        return GR_OK;
    }

    // Release the primary material and engine instance. The holder keeps the auxiliary material.
    // Retail: 0x004f6a70
    Genresult DACOM_API CFLFXMesh::Destroy()
    {
        Archetype::ReleaseMaterialEntrySlot(&m_MaterialEntry);
        if (EngineInstance != INVALID_INSTANCE_INDEX)
        {
            DALib::g_Engine->DestroyInstance(EngineInstance);
            EngineInstance = INVALID_INSTANCE_INDEX;
        }
        return GR_OK;
    }

    // Retail: 0x004f6ab0
    Genresult DACOM_API CFLFXMesh::Slot8(void* /*Arg*/)
    {
        return GR_GENERIC;
    }

    struct CFLFXMeshFactory : IFxMeshFactory  // retail: FLFxMeshFactory
    {
        // Retail: 0x004f6bf0
        virtual ~CFLFXMeshFactory() {}

        Genresult DACOM_API CreateMesh(void* meshID, void* meshName, Vector const* position,
                                  IFxMesh** out) override;
    };

    struct CFLFXMeshFactoryComponent : CFLFXMeshFactory
    {
    private:
        unsigned long m_RefCount;

    public:
        CFLFXMeshFactoryComponent() : m_RefCount(1) {}

        Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
        unsigned long DACOM_API AddRef() override;
        unsigned long DACOM_API Release() override;
    };

    // Retail: 0x004f6d10
    Genresult DACOM_API CFLFXMeshFactoryComponent::QueryInterface(const char* iid, void** out)
    {
        // One interface: IFxMeshFactory.
        if (strcmp(IID_IFxMeshFactory, iid) == 0)
        {
            AddRef();
            *out = static_cast<IFxMeshFactory*>(this);
            return GR_OK;
        }
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }

    // Retail: 0x0051e8e0
    unsigned long DACOM_API CFLFXMeshFactoryComponent::AddRef()
    {
        m_RefCount += 1;
        return m_RefCount;
    }

    // Retail: 0x004f6dc0
    unsigned long DACOM_API CFLFXMeshFactoryComponent::Release()
    {
        // As CFLFXMeshComponent::Release.
        if (m_RefCount > 0)
            m_RefCount -= 1;
        if (m_RefCount != 0)
            return m_RefCount;
        m_RefCount = 1;
        delete this;
        return 0;
    }

    // Allocation and load failures return GR_OK and leave the caller's mesh pointer untouched.
    // Retail: 0x004f6810
    Genresult DACOM_API CFLFXMeshFactory::CreateMesh(void* /*meshID*/, void* meshName,
                                               Vector const* position, IFxMesh** out)
    {
        // meshID and meshName are the appearance's MeshApp_MeshId and the text of its
        // MeshApp_MeshName. meshID is never read; meshName only with [Fixes] effect_mesh_name.
        // The mesh is missing when memory is exhausted; that returns as a failed load does.
        CFLFXMeshComponent* const mesh = new (std::nothrow) CFLFXMeshComponent;
        if (mesh == nullptr)
            return GR_OK;

        FXMeshPath path;
        path.Length = 0;
        path.Text[0] = '\0';
        if (s_FixEffectMeshName)
        {
            // "fx\misc\%s.3db" is formatted with the appearance's mesh name: "TLRtube" gives
            // "fx\misc\TLRtube.3db". A null name, or one longer than FX_MESH_NAME_MAX
            // characters, formats as a null pointer, "(null)", and its load fails.
            char const* name = static_cast<char const*>(meshName);
            if (name != nullptr && strlen(name) > FX_MESH_NAME_MAX)
                name = nullptr;
            FXMeshPathFormat(&path, FX_MESH_PATH_FORMAT, name);

            // CMeshHolder::Load resolves the file's material library before it creates the mesh
            // archetype: an old-format mesh (Mesh and Face_groups nodes, as in tlrtube.3db) looks
            // up its face groups' materials once, while it loads. A file that does not open, or
            // one that gives no instance, returns 0 with *out untouched; the new mesh is released.
            if (!mesh->Load(path.Text, nullptr) || !mesh->HasInstance())
            {
                mesh->Release();
                return GR_OK;
            }

            *out = mesh;
            mesh->SetPosition(position);
            return GR_OK;
        }

        // As in the original, "fx\misc\%s.3db" is formatted with the empty path object itself
        // copied by value as the variadic argument, so %s reads its first dword, 0: the name is
        // always "(null)".
        FXMeshPathFormat(&path, FX_MESH_PATH_FORMAT, path);

        // The load fails on every call; it returns 0 with *out untouched, and the new mesh is
        // released.
        long archHandle = 0;
        if (!Archetype::LoadMesh(path.Text, &archHandle, nullptr))
        {
            mesh->Release();
            return GR_OK;
        }

        *out = mesh;
        const ArchetypeIndex loaded = archHandle;
        mesh->SetMaterials(path.Text, nullptr);
        mesh->BindInstance(loaded);
        mesh->SetPosition(position);
        DALib::g_Engine->ReleaseHandle(loaded);
        return GR_OK;
    }
} // namespace

// Retail: 0x004f67e0
bool FLFXMeshFactoryCreate(IFxMeshFactory** out)
{
    // True even when the allocation fails.
    CFLFXMeshFactoryComponent* const factory = new (std::nothrow) CFLFXMeshFactoryComponent;
    *out = factory;
    return true;
}
