// The meshes of effects.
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
#include "RendComp/RendComp.h"
#include "Common/DecompExtended.h"

#include <cstdarg>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <new>

IFxMeshFactory* g_FLFXMeshFactory = nullptr;

namespace
{
    // Releases the factory at the end of the program.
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

    constexpr size_t FX_MESH_PATH_SIZE = 32;

    char const FX_MESH_PATH_FORMAT[] = "fx\\misc\\%s.3db";

    // The longest mesh name whose path fits.
    const size_t FX_MESH_NAME_MAX = FX_MESH_PATH_SIZE - (sizeof(FX_MESH_PATH_FORMAT) - 2);

    // The caller limits the length of the name.
    // Retail: 0x004f6ac0
    void FXMeshPathFormat(char (&out)[FX_MESH_PATH_SIZE], char const* format, ...)
    {
        char buffer[FX_MESH_PATH_SIZE];
        va_list args;
        va_start(args, format);
        vsprintf(buffer, format, args);
        va_end(args);
        size_t length = strlen(buffer);
        if (length >= sizeof(out))
            length = sizeof(out) - 1;
        memcpy(out, buffer, length);
        out[length] = '\0';
    }

    // Restores a render state at the end of the scope.
    struct FXMeshRenderState
    {
        IRenderPipeline* Pipe;
        D3DRENDERSTATETYPE State;
        int Saved;

        explicit FXMeshRenderState(D3DRENDERSTATETYPE state)
            : Pipe(DALib::g_Pipeline), State(state), Saved(0)
        {
            Pipe->GetRenderState(State, &Saved);
        }

        ~FXMeshRenderState()
        {
            Pipe->SetRenderState(State, Saved);
        }
    };

    struct CFLFXMesh : IFxMesh, CMeshHolder
    {
        ~CFLFXMesh() override;

        Genresult DACOM_API SetTransform(const Transform* xform) override;
        const Transform* DACOM_API GetTransform() override;
        Genresult DACOM_API Update(void* deltaBits) override;
        Genresult DACOM_API Render(void* camera) override;
        Genresult DACOM_API Destroy() override;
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
        Destroy();
    }

    // Retail: 0x004f6c20
    Genresult DACOM_API CFLFXMeshComponent::QueryInterface(const char* iid, void** out)
    {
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
    Genresult DACOM_API CFLFXMesh::Update(void* deltaBits)
    {
        DALib::g_Engine->UpdateInstance(EngineInstance, 0, FloatFromOpaqueDword(deltaBits));
        return GR_OK;
    }

    // Tested against the depth buffer, but not written to it.
    // Retail: 0x004f6970
    Genresult DACOM_API CFLFXMesh::Render(void* camera)
    {
        FXMeshRenderState zWrite(D3DRS_ZWRITEENABLE);
        zWrite.Pipe->SetRenderState(zWrite.State, FALSE);

        FXMeshRenderState zFunc(D3DRS_ZFUNC);
        zFunc.Pipe->SetRenderState(zFunc.State, D3DCMP_LESSEQUAL);

        CMeshHolder::Render(camera, DRAW_NO_CULL);

        return GR_OK;
    }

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

    struct CFLFXMeshFactory : IFxMeshFactory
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
        if (m_RefCount > 0)
            m_RefCount -= 1;
        if (m_RefCount != 0)
            return m_RefCount;
        m_RefCount = 1;
        delete this;
        return 0;
    }

    // Returns GR_OK in every case; *out stays unchanged when the mesh cannot be loaded.
    // Retail: 0x004f6810
    Genresult DACOM_API CFLFXMeshFactory::CreateMesh(void* /*meshID*/, void* meshName,
                                               Vector const* position, IFxMesh** out)
    {
        // meshName is the text of the appearance's MeshApp_MeshName (CB-176).
        CFLFXMeshComponent* const mesh = new (std::nothrow) CFLFXMeshComponent;
        if (mesh == nullptr)
            return GR_OK;

        char path[FX_MESH_PATH_SIZE];
        // A missing or too long name gives a path that does not exist.
        char const* name = static_cast<char const*>(meshName);
        if (name != nullptr && strlen(name) > FX_MESH_NAME_MAX)
            name = nullptr;
        FXMeshPathFormat(path, FX_MESH_PATH_FORMAT, name);

        if (!mesh->Load(path, nullptr) || !mesh->HasInstance())
        {
            mesh->Release();
            return GR_OK;
        }

        *out = mesh;
        mesh->SetPosition(position);
        return GR_OK;
    }
} // namespace

// Retail: 0x004f67e0
bool FLFXMeshFactoryCreate(IFxMeshFactory** out)
{
    CFLFXMeshFactoryComponent* const factory = new (std::nothrow) CFLFXMeshFactoryComponent;
    *out = factory;
    return true;
}
