// The g_FLAppearance component (IFLAppearance, an engine component): creates the override
// materials, and draws the backdrop, starsphere and shadows, and counts visible geometry for
// the engine.
//
// Retail: flmaterials.dll, FLMaterials\FLMaterials.cpp and shadows_inl.h.

#include "FLMaterialsInternal.h"
#include "Render/Slots.h"
#include "Render/ICamera.h"
#include "EngBase/EngBase.h"
#include "RendComp/RendComp.h"
#include "Shading/Shading.h"
#include "X86Math/X86Math.h"
#include "Math/VectorX87.h"

#include <cmath>
#include <cstddef>
#include <cstring>
#include <map>
#include <new>

// Types and helpers local to this file.
namespace
{
    const char* const OVERRIDE_NAMES[] = {
        "ColorizeMaterial",        // 0
        "WireMaterial",            // 1
        "WireMaterial2",           // 2
        "CloakMaterial",           // 3
        "EnvMapMaterial",          // 4
        "BackdropMaterial",        // 5
        "StarsphereMaterial",      // 6
        "ShadowMaterial",          // 7
        "VisibleCounterMaterial",  // 8
    };
    const int OVERRIDE_COUNT = 9;

    IMaterial* s_Overrides[OVERRIDE_COUNT] = {};

    // SetDirectionalLight and SetDirectionalLightEnabled write these; nothing in this module
    // reads them.
    float s_DirectionalLightDir[3] = {0.0f, -1.0f, 0.0f};
    float s_DirectionalLightColor[3] = {1.0f, 1.0f, 1.0f};
    unsigned char s_DirectionalLightEnabled = 0;

    // The values of SetInstanceValue, keyed by instance id.
    std::map<int, void*> s_InstanceValues;

    // Options of DrawFadingShadows and DrawFixedShadows; nothing changes them.
    unsigned char s_FadingShadowFadeAlpha = 1;
    unsigned char s_FadingShadowScaleQuad = 1;
    unsigned char s_FadingShadowAddExtent = 0;
    unsigned char s_FadingShadowUseBounds = 1;
    unsigned char s_FixedShadowFadeAlpha = 0;
    unsigned char s_FixedShadowScaleQuad = 0;
    unsigned char s_FixedShadowAddExtent = 1;
    unsigned char s_FixedShadowUseBounds = 0;

    const unsigned long SHADOW_DRAW_RS[] = {
        D3DRS_LIGHTING, FALSE, D3DRS_SPECULARENABLE, FALSE, D3DRS_ALPHABLENDENABLE, TRUE,
        D3DRS_SRCBLEND, D3DBLEND_SRCALPHA, D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA, 0};
    const unsigned long SHADOW_DRAW_TSS0[] = {
        D3DTSS_COLOROP, D3DTOP_MODULATE, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_CURRENT, D3DTSS_ALPHAOP, D3DTOP_MODULATE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_CURRENT, 0};
    const unsigned long SHADOW_DRAW_TSS1[] = {
        D3DTSS_COLOROP, D3DTOP_DISABLE, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_CURRENT, D3DTSS_ALPHAOP, D3DTOP_DISABLE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_CURRENT, 0};

    const float CAMERA_NEAR_CONST = 1.0f;
    const float CAMERA_FAR_CONST = 200000.0f;
    const float HALF = 0.5f;
    const float SHADOW_EXTENT_X = 0.28f;
    const float SHADOW_EXTENT_Z = 0.24f;
    const float SHADOW_EXTENT_ADD = 0.05f;
    const float SHADOW_Z_BIAS = -0.1f;
    const float SHADOW_FADE_RANGE = 50.0f;
    const float SHADOW_FADE_QUAD = 4.0f;
    const float SHADOW_ALPHA_SUB = 0.8f;
    const float SHADOW_ALPHA_CONST = 0.6f;
    const float SHADOW_COLOR_SCALE = 255.0f;
    const float SHADOW_FADE_FORCE = 10.0f;
    const double SHADOW_SCALE_BIAS = 0.8;
    const unsigned long SHADOW_FVF = D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1;
    // D3DRS_ZBIAS of the shadow quads.
    const unsigned long SHADOW_DEPTH_BIAS = 4;
    // A shadow quad has four corners; the vertex writer repeats two of them to make the second
    // triangle.
    const unsigned long SHADOW_QUAD_CORNERS = 4;
    const unsigned long SHADOW_QUAD_REPEATED_CORNERS = 2;
    // The FVF's two-bit texture coordinate size codes, one per set, from bit 16 up.
    const unsigned long TEXCOORD_SIZE_FIRST_BIT = 16;
    const unsigned long TEXCOORD_SIZE_BITS = 2;
    const unsigned long TEXCOORD_SIZE_MASK = 0x3;
    // ICamera::GetViewport: left, top, right, bottom.
    const int VIEWPORT_LEFT = 0;
    const int VIEWPORT_RIGHT = 2;
    float s_ShadowQuadScale = 1.0f;
    unsigned char s_ShadowFadeForce = 0;
    CI3DMathEngine* s_MathEngine = nullptr;

    // Camera wrapper borrows its inner camera and adjusts the projected scale.
    class CCameraBlob : public IDAComponent
    {
    public:
        CCameraBlob()
            : m_Inner(nullptr), m_BackdropClip(0), m_OwnTransform(0), m_RefCount(1)
        {
            TransformSetIdentity(m_CameraTransform);
            TransformSetIdentity(m_ViewTransform);
            m_SidePlaneX = {1.0f, 0.0f, 0.0f};
            m_SidePlaneY = {0.0f, 1.0f, 0.0f};
        }

        // Answers only the camera interface.
        // Retail: 0x066ff700
        Genresult DACOM_API QueryInterface(const char* iid, void** out) override
        {
            if (std::strcmp(iid, IID_ICamera) != 0)
            {
                *out = nullptr;
                return GR_INTERFACE_UNSUPPORTED;
            }
            AddRef();
            *out = static_cast<IDAComponent*>(this);
            return GR_OK;
        }

        unsigned long DACOM_API AddRef() override
        {
            m_RefCount += 1;
            return m_RefCount;
        }

        unsigned long DACOM_API Release() override
        {
            if (m_RefCount != 0)
                m_RefCount -= 1;
            const unsigned long next = m_RefCount;
            if (next == 0)
            {
                m_RefCount = 1;
                delete this;
            }
            return next;
        }

        // With m_OwnTransform set, the translation of m_CameraTransform; else the inner
        // camera's position.
        // Retail: 0x066fdc60
        virtual const Vector* DACOM_API GetPosition()
        {
            if (m_OwnTransform != 0)
                return &m_CameraTransform.translation;
            return m_Inner->GetPosition();
        }

        // With m_OwnTransform set, the rotation of m_CameraTransform; else the inner camera's
        // orientation.
        // Retail: 0x066fdc80
        virtual const Matrix* DACOM_API GetOrientation()
        {
            if (m_OwnTransform != 0)
                return &m_CameraTransform.rotation;
            return m_Inner->GetOrientation();
        }

        // Retail: 0x066fdcc0
        virtual int const* DACOM_API GetViewport() { return m_Inner->GetViewport(); }

        // Retail: 0x066fdcd0
        virtual float DACOM_API GetHalfFovXDeg() { return m_Inner->GetHalfFovXDeg(); }

        // Retail: 0x066fdce0
        virtual float DACOM_API GetFovYDeg() { return m_Inner->GetFovYDeg(); }

        // With m_BackdropClip set, the fixed near plane 1; else the inner camera's.
        // Retail: 0x066fdcf0
        virtual float DACOM_API GetZNear()
        {
            if (m_BackdropClip != 0)
                return CAMERA_NEAR_CONST;
            return m_Inner->GetZNear();
        }

        // With m_BackdropClip set, the fixed far plane 200000; else the inner camera's.
        // Retail: 0x066fdd10
        virtual float DACOM_API GetZFar()
        {
            if (m_BackdropClip != 0)
                return CAMERA_FAR_CONST;
            return m_Inner->GetZFar();
        }

        // Retail: 0x066fdd30
        virtual float DACOM_API GetAspect() { return m_Inner->GetAspect(); }

        // Rounds the inner scale to float; with m_BackdropClip set, multiplies it by the inner
        // camera's near plane.
        virtual double DACOM_API GetXScaleOverNear()
        {
            const float first = (float)(m_Inner->GetXScaleOverNear());
            if (m_BackdropClip == 0)
                return first;
            return (double)(m_Inner->GetZNear()) * first;
        }

        // Same as GetXScaleOverNear, on the Y scale.
        // Retail: 0x066fdd80
        virtual double DACOM_API GetYScaleOverNear()
        {
            const float first = (float)(m_Inner->GetYScaleOverNear());
            if (m_BackdropClip == 0)
                return first;
            return (double)(m_Inner->GetZNear()) * first;
        }

        // Retail: 0x066fddc0
        virtual int DACOM_API Project(float* outX, float* outY, float* outZ, const Vector* world)
        {
            return m_Inner->Project(outX, outY, outZ, world);
        }

        // Retail: 0x066fddd0
        virtual void DACOM_API Unproject(Vector* outWorld3, float screenX, float screenY)
        {
            m_Inner->Unproject(outWorld3, screenX, screenY);
        }

        // With m_BackdropClip clear, forwards to the inner camera. With it set, classifies
        // against this camera's near and far planes and m_SidePlaneX / m_SidePlaneY.
        // Retail: 0x066fddf0
        virtual int DACOM_API ClassifySphere(const Vector* center, float radius)
        {
            if (m_BackdropClip == 0)
                return m_Inner->ClassifySphere(center, radius);

            const float zNear = GetZNear();
            const float zFar = GetZFar();
            const float cx = center->x;
            const float cy = center->y;
            const float cz = center->z;

            if (((double)radius - zNear) < cz)
                return SPHERE_OUTSIDE;

            int rank = SPHERE_INSIDE;
            if (!(((double)radius + cz) < -(double)zNear))
                rank = SPHERE_STRADDLING;
            if (((double)radius + cz) < -(double)zFar)
                return SPHERE_OUTSIDE;
            if (!(((double)radius - zFar) < cz))
                rank = SPHERE_STRADDLING;

            const double sumX = std::fabs((double)cx) * m_SidePlaneX.x
                + (double)cz * m_SidePlaneX.z;
            if (sumX > radius)
                return SPHERE_OUTSIDE;
            if (!(sumX < -radius))
                rank = SPHERE_STRADDLING;

            const double sumY = std::fabs((double)cy) * m_SidePlaneY.y
                + (double)cz * m_SidePlaneY.z;
            if (sumY > radius)
                return SPHERE_OUTSIDE;
            if (sumY < -radius)
                return rank;
            return SPHERE_STRADDLING;
        }

        // With m_OwnTransform set, m_ViewTransform; else the inner camera's view transform.
        // Retail: 0x066fdca0
        virtual const Transform* DACOM_API GetViewTransform()
        {
            if (m_OwnTransform != 0)
                return &m_ViewTransform;
            return m_Inner->GetViewTransform();
        }

        void BindArg(void* camera, unsigned char backdropClip, unsigned char ownTransform)
        {
            m_Inner = static_cast<ICamera*>(camera);
            m_BackdropClip = backdropClip;
            m_OwnTransform = ownTransform;
        }

        void ClearArg()
        {
            m_Inner = nullptr;
            m_OwnTransform = 0;
        }

        void SetBackdropClip(unsigned char value) { m_BackdropClip = value; }
        unsigned char BackdropClip() const { return m_BackdropClip; }
        unsigned char OwnTransform() const { return m_OwnTransform; }
        Transform* ViewTransform() { return &m_ViewTransform; }
        Vector* SidePlaneX() { return &m_SidePlaneX; }
        Vector* SidePlaneY() { return &m_SidePlaneY; }
        ICamera* Inner() const { return m_Inner; }

        // Retail: 0x066fe700
        void SetOrientationAndTranslation(const Matrix* orientation, const Vector* translation)
        {
            m_CameraTransform.rotation = *orientation;
            m_CameraTransform.translation = *translation;
        }

        // Preserve source; write inverse to the separate output transform.
        // Retail: 0x066fe4b0
        void BuildInverseTransform(Transform* outTransform)
        {
            CI3DMathEngine* math = MathEngineCached(s_MathEngine);
            Vector dest;
            math->TransposeTransform(dest,
                                     m_CameraTransform.rotation,
                                     m_CameraTransform.translation);
            const Matrix& rotation = m_CameraTransform.rotation;
            Transform transposed;
            transposed.rotation.e[0][0] = rotation.e[0][0];
            transposed.rotation.e[0][1] = rotation.e[1][0];
            transposed.rotation.e[0][2] = rotation.e[2][0];
            transposed.rotation.e[1][0] = rotation.e[0][1];
            transposed.rotation.e[1][1] = rotation.e[1][1];
            transposed.rotation.e[1][2] = rotation.e[2][1];
            transposed.rotation.e[2][0] = rotation.e[0][2];
            transposed.rotation.e[2][1] = rotation.e[1][2];
            transposed.rotation.e[2][2] = rotation.e[2][2];
            transposed.translation.x = -dest.x;
            transposed.translation.y = -dest.y;
            transposed.translation.z = -dest.z;
            *outTransform = transposed;
        }

    private:
        ICamera* m_Inner;
        // Backdrop draw: fixed near 1 / far 200000, scales times ZNear, own frustum test.
        unsigned char m_BackdropClip;
        // Starsphere draw: position / orientation / view come from the transforms below.
        unsigned char m_OwnTransform;
        Transform m_CameraTransform;
        Transform m_ViewTransform;   // inverse of m_CameraTransform
        Vector m_SidePlaneX;         // unit normal of the left/right frustum planes
        Vector m_SidePlaneY;         // unit normal of the top/bottom frustum planes
        unsigned long m_RefCount;
    };

    void CopyVec3(float* dest, const float* source)
    {
        dest[0] = source[0];
        dest[1] = source[1];
        dest[2] = source[2];
    }

    void ReleaseOverrides()
    {
        for (int index = 0; index < OVERRIDE_COUNT; ++index)
        {
            if (s_Overrides[index] != nullptr)
            {
                s_Overrides[index]->Release();
                s_Overrides[index] = nullptr;
            }
        }
    }

    // Keep the reference returned by FindOrCreate but remove the name from the library.
    void CreateOneOverride(IDAComponent* library, int index)
    {
        const char* name = OVERRIDE_NAMES[index];
        s_Overrides[index] = nullptr;
        IMaterialLibrary* materials = static_cast<IMaterialLibrary*>(library);
        const Genresult found = materials->FindOrCreate(name, name, 0, &s_Overrides[index]);
        if (found != GR_OK)
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:FLMaterials: couldnt create override material %s",
                  __FILE__, __LINE__ + index, name);
            return;
        }

        NameKey crcStruct;
        crcStruct.Name = name;
        crcStruct.CRC = DACOM_CRC::GetCRC32(name);
        materials->RemoveMaterial(0, &crcStruct);
    }

    void CreateOverrides(IDAComponent* library)
    {
        for (int index = 0; index < OVERRIDE_COUNT; ++index)
            CreateOneOverride(library, index);

        unsigned long reserve[2];
        reserve[0] = 1;
        reserve[1] = 0;
        (static_cast<IMaterialLibrary*>(library))->SetGlobalRecord(4, reserve);
    }

    class CFLAppearanceBase : public IFLAppearance
    {
    public:
        class CEngineFace final : public IEngineComponent
        {
        public:
            explicit CEngineFace(CFLAppearanceBase* owner) : m_Owner(owner) {}

            Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
            unsigned long DACOM_API AddRef() override;
            unsigned long DACOM_API Release() override;
            int DACOM_API Initialize() override;
            int DACOM_API CreateArchetype(ArchetypeIndex archetype,
                                          IFileSystem* fileSystem) override
            {
                (void)archetype;
                (void)fileSystem;
                return GR_OK;
            }
            int DACOM_API DuplicateArchetype(ArchetypeIndex newArchetype,
                                             ArchetypeIndex oldArchetype) override
            {
                (void)newArchetype;
                (void)oldArchetype;
                return GR_OK;
            }
            int DACOM_API DestroyArchetype(ArchetypeIndex archetype) override
            {
                (void)archetype;
                return GR_OK;
            }
            int DACOM_API QueryArchetype(ArchetypeIndex archetype, const char* name,
                                         void** out) override
            {
                (void)archetype;
                (void)name;
                (void)out;
                return GR_GENERIC;
            }
            int DACOM_API CreateInstance(InstanceIndex instance, ArchetypeIndex archetype) override
            {
                (void)instance;
                (void)archetype;
                return GR_OK;
            }
            int DACOM_API DestroyInstance(InstanceIndex instance) override;
            int DACOM_API UpdateInstance(InstanceIndex instance, void* deltaBits) override
            {
                (void)instance;
                (void)deltaBits;
                return GR_OK;
            }
            int DACOM_API QueryInstance(InstanceIndex instance, const char* iid,
                                        void** out) override
            {
                (void)instance;
                (void)iid;
                (void)out;
                return GR_GENERIC;
            }
            int DACOM_API Notify(void* deltaBits) override { (void)deltaBits; return GR_OK; }

        private:
            CFLAppearanceBase* m_Owner; // the appearance that holds this face
        };

        class CInner final : public IDAComponent
        {
        public:
            Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
            unsigned long DACOM_API AddRef() override;
            unsigned long DACOM_API Release() override;

            void Init(CFLAppearanceBase* owner)
            {
                m_RefCount = 1;
                m_Owner = owner;
            }

        private:
            unsigned long m_RefCount;
            CFLAppearanceBase* m_Owner;
        };

        CFLAppearanceBase();
        virtual ~CFLAppearanceBase() noexcept(false);

        Genresult DACOM_API QueryInterface(const char* iid, void** out) override = 0;
        unsigned long DACOM_API AddRef() override = 0;
        unsigned long DACOM_API Release() override = 0;
        Genresult DACOM_API SetInstanceValue(int id, void* value) override;
        Genresult DACOM_API GetInstanceValue(int id, void** out) override;
        Genresult DACOM_API RemoveInstanceValue(int key) override;
        Genresult DACOM_API SetDirectionalLight(const float* direction, const float* color) override;
        Genresult DACOM_API SetDirectionalLightEnabled(unsigned char flag) override;
        Genresult DACOM_API GetOverrideMaterial(unsigned long index, void** out) override;
        Genresult DACOM_API DrawBackdrop(void* camera, InstanceIndex extra) override;
        Genresult DACOM_API DrawStarsphere(void* camera, InstanceIndex extra) override;
        Genresult DACOM_API DrawFadingShadows(void* camera, void* instances, void* instanceCount,
                                              void* param4) override;
        Genresult DACOM_API DrawFixedShadows(void* camera, void* instances, void* instanceCount,
                                             void* param4) override;
        Genresult DACOM_API CountVisibleGeometry(void* camera, InstanceIndex instance,
                                                 void* outCount) override;

        Genresult FinishCreate(EngineComponentDesc* desc, void** instance);
        Genresult EngineInitialize();

        IDAComponent* GetOuter() const { return m_Outer; }
        Genresult DrawShadowLike(unsigned char fadeAlpha, unsigned char scaleQuad,
                                 unsigned char addExtent, unsigned char useBounds, void* camera,
                                 void* shadowInstances, void* shadowCount, void* param8);

    private:
        CEngineFace m_EngineFace;
        IEngine* m_Engine;
        IDAComponent* m_System;
        IRenderer2* m_Renderer;
        IRenderPipeline* m_Pipeline;
        IVertexBufferManager* m_VertexBuffers;
        ITextureLibrary2* m_TextureLibrary;
        CCameraBlob* m_Camera;
        IDAComponent* m_Outer;
        CInner m_Inner;
    };

    // The appearance object; QueryInterface, AddRef and Release go to the outer object.
    class CFLAppearance final : public CFLAppearanceBase
    {
    public:
        Genresult DACOM_API QueryInterface(const char* iid, void** out) override
        {
            return GetOuter()->QueryInterface(iid, out);
        }
        unsigned long DACOM_API AddRef() override { return GetOuter()->AddRef(); }
        unsigned long DACOM_API Release() override { return GetOuter()->Release(); }
    };

    CFLAppearanceBase::CFLAppearanceBase()
        : m_EngineFace(this),
          m_Engine(nullptr),
          m_System(nullptr),
          m_Renderer(nullptr),
          m_Pipeline(nullptr),
          m_VertexBuffers(nullptr),
          m_TextureLibrary(nullptr),
          m_Camera(nullptr),
          m_Outer(nullptr)
    {
        m_Inner.Init(this);
    }

    CFLAppearanceBase::~CFLAppearanceBase() noexcept(false)
    {
        ReleaseOverrides();
        delete m_Camera;
    }

    Genresult DACOM_API CFLAppearanceBase::CEngineFace::QueryInterface(const char* iid, void** out)
    {
        return m_Owner->QueryInterface(iid, out);
    }

    unsigned long DACOM_API CFLAppearanceBase::CEngineFace::AddRef()
    {
        return m_Owner->AddRef();
    }

    unsigned long DACOM_API CFLAppearanceBase::CEngineFace::Release()
    {
        return m_Owner->Release();
    }

    int DACOM_API CFLAppearanceBase::CEngineFace::Initialize()
    {
        return m_Owner->EngineInitialize();
    }

    // Forwards to the appearance's RemoveInstanceValue.
    // Retail: 0x066fda20
    int DACOM_API CFLAppearanceBase::CEngineFace::DestroyInstance(InstanceIndex instance)
    {
        return m_Owner->RemoveInstanceValue((int)((unsigned long)instance));
    }

    // Answers IFLAppearance, the aggregate component and the engine component only.
    // Retail: 0x066ff810
    Genresult DACOM_API CFLAppearanceBase::CInner::QueryInterface(const char* iid, void** out)
    {
        IDAComponent* face;
        if (std::strcmp(iid, IID_IFLAppearance) == 0)
            face = static_cast<IFLAppearance*>(m_Owner);
        else if (std::strcmp(iid, IID_IAggregateComponent) == 0 ||
                 std::strcmp(iid, IID_IEngineComponent) == 0)
            face = static_cast<IEngineComponent*>(&m_Owner->m_EngineFace);
        else
        {
            *out = nullptr;
            return GR_INTERFACE_UNSUPPORTED;
        }
        face->AddRef();
        *out = face;
        return GR_OK;
    }

    unsigned long DACOM_API CFLAppearanceBase::CInner::AddRef()
    {
        m_RefCount += 1;
        return m_RefCount;
    }

    // A count of zero is not decremented and still deletes the owner.
    // Retail: 0x066ff8d0
    unsigned long DACOM_API CFLAppearanceBase::CInner::Release()
    {
        if (m_RefCount != 0)
            m_RefCount -= 1;
        const unsigned long next = m_RefCount;
        if (next == 0)
        {
            m_RefCount = 1;
            delete m_Owner;
        }
        return next;
    }

    // Publish the inner interface before querying the controlling outer for the engine.
    Genresult CFLAppearanceBase::FinishCreate(EngineComponentDesc* desc, void** instance)
    {
        if (desc->Outer != nullptr)
        {
            m_Outer = desc->Outer;
            *desc->InnerOut = static_cast<IDAComponent*>(&m_Inner);
        }
        else
        {
            m_Outer = &m_Inner;
        }

        const Genresult engineQi =
            QueryInterface(IID_IEngine, (void**)(&m_Engine));
        if (engineQi < 0)
        {
            FlmFdump(FDUMP_ERROR, __FILE__, __LINE__, "ERROR",
                     "FLAppearance: Initialize: Unable to acquire IID_IEngine, unable to continue.");
            return GR_GENERIC;
        }
        m_Engine->Release();

        m_System = desc->SystemContainer;
        if (m_System == nullptr)
        {
            FlmFdump(FDUMP_ERROR, __FILE__, __LINE__, "ERROR",
                     "FLAppearance: Initialize: Unable to acquire IID_ISystem, unable to continue.");
            return GR_GENERIC;
        }

        *instance = this;
        return GR_OK;
    }

    // Borrow the rendering interfaces and create the overrides while the library is held.
    Genresult CFLAppearanceBase::EngineInitialize()
    {
        if (m_System == nullptr)
            return GR_GENERIC;

        // Holds the material library until the function returns, on every path.
        struct MaterialLibraryReference
        {
            IDAComponent* Library = nullptr;
            ~MaterialLibraryReference() noexcept(false)
            {
                if (Library != nullptr)
                {
                    Library->Release();
                    Library = nullptr;
                }
            }
        } reference;
        Genresult result =
            m_System->QueryInterface(IID_IMaterialLibrary, (void**)(&reference.Library));
        if (result < 0)
        {
            FlmFdump(FDUMP_ERROR, __FILE__, __LINE__, "ERROR",
                     "FLAppearance: Initialize: Unable to acquire IID_IMaterialLibrary, unable to continue.");
            return GR_GENERIC;
        }

        result = m_System->QueryInterface(IID_IRenderPipeline8B, (void**)(&m_Pipeline));
        if (result < 0)
        {
            FlmFdump(FDUMP_ERROR, __FILE__, __LINE__, "ERROR",
                     "FLAppearance: Initialize: Unable to acquire IID_IRenderPipeline, unable to continue.");
            return GR_GENERIC;
        }
        // Released right after the successful QI; the raw pointer is kept.
        m_Pipeline->Release();

        result =
            m_System->QueryInterface(IID_IVertexBufferManager, (void**)&m_VertexBuffers);
        if (result < 0)
        {
            FlmFdump(FDUMP_ERROR, __FILE__, __LINE__, "ERROR",
                     "FLAppearance: Initialize: Unable to acquire IID_IVertexBufferManager, unable to continue.");
            return GR_GENERIC;
        }
        m_VertexBuffers->Release();

        result =
            m_System->QueryInterface(IID_ITextureLibraryA, (void**)(&m_TextureLibrary));
        if (result < 0)
        {
            FlmFdump(FDUMP_ERROR, __FILE__, __LINE__, "ERROR",
                     "FLAppearance: Initialize: Unable to acquire IID_ITextureLibrary, unable to continue.");
            return GR_GENERIC;
        }
        m_TextureLibrary->Release();

        result = m_Engine->QueryInterface(IID_IRenderer, (void**)&m_Renderer);
        if (result < 0)
        {
            FlmFdump(FDUMP_ERROR, __FILE__, __LINE__, "ERROR",
                     "FLAppearance: Initialize: Unable to acquire IID_IRenderer, unable to continue.");
            return GR_GENERIC;
        }
        m_Renderer->Release();

        // The materials reach the engine through g_FlmEngineOuter; see FLMaterialsInternal.h.
        g_FlmEngineOuter = m_Engine;
        CreateOverrides(reference.Library);

        CCameraBlob* camera = new (std::nothrow) CCameraBlob();
        m_Camera = camera;
        return GR_OK;
    }

    // Retail: 0x066fdf20
    Genresult DACOM_API CFLAppearanceBase::SetInstanceValue(int id, void* value)
    {
        if (id == INVALID_INSTANCE_INDEX)
            return GR_GENERIC;
        s_InstanceValues[id] = value;
        return GR_OK;
    }

    Genresult DACOM_API CFLAppearanceBase::GetInstanceValue(int id, void** out)
    {
        return FlmLookupInstanceValue(id, out) ? GR_OK : GR_GENERIC;
    }

    Genresult DACOM_API CFLAppearanceBase::RemoveInstanceValue(int key)
    {
        if (key == INVALID_INSTANCE_INDEX)
            return GR_GENERIC;
        s_InstanceValues.erase(key);
        return GR_OK;
    }

    // Sets the flag before reading either vector; neither pointer is tested for null.
    // Retail: 0x066fe1f0
    Genresult DACOM_API CFLAppearanceBase::SetDirectionalLight(const float* direction, const float* color)
    {
        s_DirectionalLightEnabled = 1;
        CopyVec3(s_DirectionalLightDir, direction);
        CopyVec3(s_DirectionalLightColor, color);
        return GR_OK;
    }

    Genresult DACOM_API CFLAppearanceBase::SetDirectionalLightEnabled(unsigned char flag)
    {
        s_DirectionalLightEnabled = flag;
        return GR_OK;
    }

    // The caller borrows the override until ReleaseOverrides.
    Genresult DACOM_API CFLAppearanceBase::GetOverrideMaterial(unsigned long index, void** out)
    {
        *out = s_Overrides[index];
        if (*out != nullptr)
            return GR_OK;
        return GR_GENERIC;
    }

    void CallSetPerspective(IRenderPipeline* pipeline, CCameraBlob* camera)
    {
        // The calls run in this order, and each result is rounded to float.
        const float farPlane = camera->GetZFar();
        const float nearPlane = camera->GetZNear();
        const float aspect = camera->GetAspect();
        const float fov = camera->GetFovYDeg();
        PipelineSetPerspective(pipeline, fov, aspect, nearPlane, farPlane);
    }

    // Build the side plane normals for the backdrop camera's sphere test.
    void FillLocalAxes(CCameraBlob* camera)
    {
        const int* viewport = camera->Inner()->GetViewport();
        const long width = (long)viewport[VIEWPORT_RIGHT] - (long)viewport[VIEWPORT_LEFT];
        const float halfWidth = (float)((double)width * HALF);
        const float horizontal = (float)((double)halfWidth / camera->GetXScaleOverNear());
        const float vertical = (float)((double)horizontal / camera->GetAspect());
        Vector* right = camera->SidePlaneX();
        *right = {1.0f, 0.0f, horizontal};
        const double rightScale = 1.0 / LengthX87(*right);
        right->x = (float)(rightScale * right->x);
        right->y = (float)(rightScale * right->y);
        right->z = (float)(rightScale * right->z);
        Vector* up = camera->SidePlaneY();
        *up = {0.0f, 1.0f, vertical};
        const double upScale = 1.0 / LengthX87(*up);
        up->x = (float)(upScale * up->x);
        up->y = (float)(upScale * up->y);
        up->z = (float)(upScale * up->z);
    }

    class AppearanceRenderStateScope
    {
    public:
        explicit AppearanceRenderStateScope(IRenderPipeline* pipeline)
            : m_Pipeline(pipeline)
        {
            PipelineGetRenderState(pipeline, D3DRS_AMBIENT, &m_SavedAmbient);
            PipelineSetRenderState(pipeline, D3DRS_AMBIENT, COLOR_OPAQUE_WHITE);
        }
        ~AppearanceRenderStateScope() noexcept(false) { PipelineSetRenderState(m_Pipeline, D3DRS_AMBIENT, m_SavedAmbient); }
    private:
        IRenderPipeline* m_Pipeline;
        unsigned long m_SavedAmbient;
    };

    struct ShadowTextureScope
    {
        explicit ShadowTextureScope(ITextureLibrary2* library) : Library(library), Record(nullptr) {}
        ~ShadowTextureScope() noexcept(false)
        {
            if (Record != nullptr)
            {
                Library->ReleaseTextureRecord(Record);
                Record = nullptr;
            }
        }
        ITextureLibrary2* Library;
        void* Record;
    };

    struct ShadowRenderStateScope
    {
        ShadowRenderStateScope(IRenderPipeline* pipeline, D3DRENDERSTATETYPE state, unsigned long value)
            : Pipeline(pipeline), State(state)
        {
            PipelineGetRenderState(pipeline, state, &Saved);
            PipelineSetRenderState(pipeline, state, value);
        }
        ~ShadowRenderStateScope() noexcept(false) { PipelineSetRenderState(Pipeline, State, Saved); }
        IRenderPipeline* Pipeline;
        D3DRENDERSTATETYPE State;
        unsigned long Saved;
    };

    struct ShadowInterfacesScope
    {
        ShadowInterfacesScope(IRenderPipeline* pipeline, IVertexBufferManager* manager)
            : Pipeline(pipeline), Manager(manager)
        {
            if (pipeline != nullptr)
                pipeline->AddRef();
            if (manager != nullptr)
                manager->AddRef();
        }
        ~ShadowInterfacesScope() noexcept(false)
        {
            if (Pipeline != nullptr)
            {
                Pipeline->Release();
                Pipeline = nullptr;
            }
            if (Manager != nullptr)
            {
                Manager->Release();
                Manager = nullptr;
            }
        }
        IRenderPipeline* Pipeline;
        IVertexBufferManager* Manager;
    };

    struct ShadowInstance
    {
        InstanceIndex ID;
        float Radius;
    };

    struct ShadowCorner
    {
        float x;
        float y;
        float z;
        unsigned long Color;
        float u;
        float v;
    };

    struct ShadowVertWriter
    {
        char* Xyz;
        char* Color;
        char* UV;
        int Stride;
        int Written;
        int MaxVerts;
        unsigned long ColorValue;
        float u;
        float v;
        unsigned long ExpanderCount;
        ShadowCorner Saved[SHADOW_QUAD_REPEATED_CORNERS];

        void Reset(char* dest, int vertexLimit, unsigned long fvf);
        void WriteRaw(const ShadowCorner* corner);
        void Emit(float x, float y, float z);
    };

    // Use the granted vertex format to locate each channel in the locked buffer.
    void ShadowVertWriter::Reset(char* dest, int vertexLimit, unsigned long fvf)
    {
        Xyz = dest;
        // The sizes FvfPositionSize, FvfNormalSize, FvfColorSize and FvfTexSize give.
        const unsigned long positionBytes = (fvf & D3DFVF_XYZB4) == D3DFVF_XYZB4 ? 7 * sizeof(float) :
            ((fvf & D3DFVF_XYZRHW) != 0 ? 4 * sizeof(float) : ((fvf & D3DFVF_XYZ) != 0 ? 3 * sizeof(float) : 0));
        const unsigned long normalBytes = (fvf & D3DFVF_NORMAL) != 0 ? 3 * sizeof(float) : 0;
        const unsigned long colorBytes = ((fvf & D3DFVF_DIFFUSE) != 0 ? sizeof(D3DCOLOR) : 0) +
                                         ((fvf & D3DFVF_SPECULAR) != 0 ? sizeof(D3DCOLOR) : 0);
        unsigned long textureBytes = 0;
        for (unsigned long index = 0; index < (fvf & D3DFVF_TEXCOUNT_MASK) >> D3DFVF_TEXCOUNT_SHIFT; ++index)
        {
            const unsigned long lane = (fvf >> ((TEXCOORD_SIZE_FIRST_BIT + index * TEXCOORD_SIZE_BITS) & 31)) &
                                       TEXCOORD_SIZE_MASK;
            textureBytes += lane == D3DFVF_TEXTUREFORMAT2 ? 2 * sizeof(float)
                          : (lane == D3DFVF_TEXTUREFORMAT3 ? 3 * sizeof(float)
                          : (lane == D3DFVF_TEXTUREFORMAT4 ? 4 * sizeof(float) : sizeof(float)));
        }
        Color = dest + positionBytes + normalBytes;
        UV = dest + positionBytes + normalBytes + colorBytes;
        Stride = (int)(positionBytes + normalBytes + colorBytes + textureBytes);
        Written = 0;
        MaxVerts = vertexLimit;
        ColorValue = COLOR_OPAQUE_WHITE;
        u = 0.0f;
        v = 0.0f;
        ExpanderCount = 0;
    }

    void ShadowVertWriter::WriteRaw(const ShadowCorner* corner)
    {
        float* position = (float*)Xyz;
        position[0] = corner->x;
        position[1] = corner->y;
        position[2] = corner->z;
        Xyz += Stride;
        *(unsigned long*)Color = corner->Color;
        Color += Stride;
        float* texture = (float*)UV;
        texture[0] = corner->u;
        texture[1] = corner->v;
        UV += Stride;
        Written += 1;
    }

    // Writes one corner. After every fourth corner it repeats corners 0 and 2, so each quad
    // becomes the triangles (0,1,2) and (3,0,2).
    // Retail: 0x066ff460
    void ShadowVertWriter::Emit(float x, float y, float z)
    {
        ShadowCorner corner;
        corner.x = x;
        corner.y = y;
        corner.z = z;
        corner.Color = ColorValue;
        corner.u = u;
        corner.v = v;
        WriteRaw(&corner);
        const unsigned long index = ExpanderCount;
        if ((index & 1) == 0)
            Saved[index >> 1] = corner;
        ExpanderCount = index + 1;
        if (ExpanderCount > SHADOW_QUAD_CORNERS - 1)
        {
            ExpanderCount = 0;
            WriteRaw(&Saved[0]);
            WriteRaw(&Saved[1]);
        }
    }

    // Shadow quads use depth bias with depth writes disabled. A device without bias support fails
    // this pass even for an empty instance list.
    Genresult CFLAppearanceBase::DrawShadowLike(unsigned char fadeAlpha, unsigned char scaleQuad,
                                                unsigned char addExtent, unsigned char useBounds,
                                                void* camera, void* shadowInstances,
                                                void* shadowCount, void* param8)
    {
        (void)param8;
        unsigned long ability = 0;
        PipelineQueryDeviceAbility(m_Pipeline, Render::DEVICE_ABILITY_DEPTH_BIAS, &ability);
        if (ability == 0)
            return GR_GENERIC;
        const int instanceCount = (int)((unsigned long)shadowCount);
        if (instanceCount == 0)
            return GR_OK;

        ShadowTextureScope texture(m_TextureLibrary);
        unsigned long handle = 0;
        NameKey query = {"efxshadow", DACOM_CRC::GetCRC32("efxshadow")};
        const Genresult found = texture.Library->FindTextureByCRC(&query, &texture.Record);
        if (found < 0)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s",
                  __FILE__, __LINE__,
                  "couldnt find texture 'efxshadow' (from efx.txm?)");
        }
        else
        {
            TextureFrame frame;
            if (texture.Library->GetTextureFrame(texture.Record, 0, &frame) >= 0)
                handle = frame.Handle;
        }
        if (handle == 0)
            return GR_GENERIC;

        PipelineApplyRsTable(m_Pipeline, SHADOW_DRAW_RS);
        PipelineSetModelview(m_Pipeline, static_cast<ICamera*>(camera)->GetViewTransform());
        ShadowRenderStateScope depthFunction(m_Pipeline, D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
        ShadowRenderStateScope cullMode(m_Pipeline, D3DRS_CULLMODE, D3DCULL_NONE);
        ShadowRenderStateScope depthBias(m_Pipeline, D3DRS_ZBIAS, SHADOW_DEPTH_BIAS);
        ShadowRenderStateScope depthWrite(m_Pipeline, D3DRS_ZWRITEENABLE, FALSE);
        PipelineSetTextureStageState(m_Pipeline, 0, D3DTSS_TEXCOORDINDEX, 0);
        PipelineSetTextureStageTexture(m_Pipeline, 0, handle);
        PipelineApplyTssTable(m_Pipeline, 0, SHADOW_DRAW_TSS0);
        PipelineApplyTssTable(m_Pipeline, 1, SHADOW_DRAW_TSS1);

        ShadowInterfacesScope interfaces(m_Pipeline, m_VertexBuffers);
        const unsigned long quadVertsBits = (unsigned long)instanceCount * SHADOW_QUAD_CORNERS;
        const int quadVerts = (int)quadVertsBits;
        const unsigned long lockCount =
            quadVertsBits + (unsigned long)(quadVerts / (int)SHADOW_QUAD_CORNERS) * SHADOW_QUAD_REPEATED_CORNERS;
        if (quadVerts == 0)
            return GR_OK;

        VertexMemoryLock lockOut = {{nullptr, SHADOW_FVF, 0}, nullptr};
        if (interfaces.Manager->LockVertexMemory(SHADOW_FVF, lockCount, &lockOut) == GR_OK)
        {
            ShadowVertWriter writer;
            writer.Reset((char*)lockOut.Vertices, (int)lockCount, lockOut.Listing.Fvf);
            const ShadowInstance* instances = static_cast<const ShadowInstance*>(shadowInstances);
            for (int index = 0; index < instanceCount; ++index)
            {
                IEngine* engine = m_Engine;
                const Transform* transform = engine->GetInstanceTransform(instances[index].ID);
                float posX = transform->translation.x;
                float posY = transform->translation.y;
                float posZ = transform->translation.z;
                ArchetypeIndex archetype = engine->GetInstanceArchetype(instances[index].ID);
                engine->ReleaseHandle(archetype);
                float extents[6];
                bool usedFallback = true;
                if (useBounds != 0 && archetype != INVALID_ARCHETYPE_INDEX)
                    usedFallback = m_Renderer->GetBounds(archetype, 1.0f, extents) < 0;
                if (usedFallback)
                {
                    extents[0] = SHADOW_EXTENT_X;
                    extents[1] = -SHADOW_EXTENT_X;
                    extents[2] = 0.0f;
                    extents[3] = SHADOW_EXTENT_ADD;
                    extents[4] = SHADOW_EXTENT_Z;
                    extents[5] = -SHADOW_EXTENT_Z;
                    const float offsetX = (float)((double)SHADOW_Z_BIAS * transform->rotation.e[0][2]);
                    const float offsetY = (float)((double)SHADOW_Z_BIAS * transform->rotation.e[1][2]);
                    const float offsetZ = (float)((double)SHADOW_Z_BIAS * transform->rotation.e[2][2]);
                    posX = (float)((double)offsetX + posX);
                    posY = (float)((double)offsetY + posY);
                    posZ = (float)((double)offsetZ + posZ);
                }
                float radius = instances[index].Radius;
                if (addExtent != 0)
                    radius = (float)((double)radius + extents[3]);
                double fade = (double)posY - radius;
                // Unordered is kept; only negative becomes zero.
                if (fade < 0.0)
                    fade = 0.0;
                if (s_ShadowFadeForce != 0)
                    fade = SHADOW_FADE_FORCE;
                // Skips only ordered-greater values.
                if (fade > SHADOW_FADE_RANGE)
                    continue;
                fade /= SHADOW_FADE_RANGE;
                if (scaleQuad != 0)
                    s_ShadowQuadScale = (float)((fade * fade) * SHADOW_FADE_QUAD + SHADOW_SCALE_BIAS);
                double alpha = SHADOW_ALPHA_CONST;
                if (fadeAlpha != 0)
                {
                    alpha = (double)SHADOW_ALPHA_SUB - fade;
                    // Negative skips; <= 1 and unordered are kept.
                    if (alpha < 0.0)
                        continue;
                    if (alpha > 1.0)
                        alpha = 1.0;
                }
                // Skips <= 0 and unordered.
                if (!(alpha > 0.0))
                    continue;
                const int colorByte = (int)((alpha * alpha) * SHADOW_COLOR_SCALE);
                writer.ColorValue = ((unsigned long)colorByte << COLOR_ALPHA_SHIFT) | COLOR_RGB_WHITE;
                const double angle = std::atan2((double)transform->rotation.e[0][2], (double)transform->rotation.e[2][2]);
                const double sinA = std::sin(angle) * s_ShadowQuadScale;
                const double cosA = std::cos(angle) * s_ShadowQuadScale;
                const double widthX = (double)extents[0] - extents[1];
                const float widthZ = (float)((double)extents[4] - extents[5]);
                const float centerX = (float)((0.5 * widthX + extents[1]) + posX);
                const float centerZ = (float)(((double)widthZ * 0.5 + extents[5]) + posZ);
                const float hx = (float)(widthX * cosA);
                const float hy = (float)(widthX * sinA);
                const float zx = (float)((double)widthZ * cosA);
                const float zy = (float)((double)widthZ * sinA);
                const float left = (float)((double)centerX - hx);
                writer.u = 0.0f;
                writer.v = 0.0f;
                writer.Emit((float)((double)left + zy), radius,
                    (float)(((double)zx + hy) + centerZ));
                writer.u = 0.0f;
                writer.v = 1.0f;
                writer.Emit((float)((double)left - zy), radius,
                    (float)(((double)hy + centerZ) - zx));
                const double back = (double)centerZ - hy;
                const float backStored = (float)back;
                writer.u = 1.0f;
                writer.v = 1.0f;
                writer.Emit((float)(((double)hx + centerX) - zy), radius,
                    (float)(back - zx));
                writer.u = 1.0f;
                writer.v = 0.0f;
                writer.Emit((float)(((double)zy + hx) + centerX), radius,
                    (float)((double)backStored + zx));
            }
            interfaces.Manager->UnlockVertexMemory(&lockOut);
            if (writer.Written != 0)
                PipelineDrawPrimitiveVB(interfaces.Pipeline, D3DPT_TRIANGLELIST, lockOut.Listing.VertexBuffer, lockOut.Listing.BaseVertex,
                    (unsigned long)writer.Written, nullptr);
        }
        return GR_OK;
    }

    // Use the backdrop clip planes for this draw, then restore the camera projection.
    Genresult DACOM_API CFLAppearanceBase::DrawBackdrop(void* camera, InstanceIndex extra)
    {
        if (m_Renderer == nullptr)
            return GR_OK;
        CCameraBlob* blob = m_Camera;
        IDAComponent* const override = s_Overrides[5];
        blob->BindArg(camera, 1, 0);
        CallSetPerspective(m_Pipeline, blob);
        FillLocalAxes(blob);
        if (blob->OwnTransform() != 0)
        {
            const Vector translation = {};
            blob->SetOrientationAndTranslation(static_cast<ICamera*>(camera)->GetOrientation(),
                                               &translation);
            Transform inverse;
            blob->BuildInverseTransform(&inverse);
            *blob->ViewTransform() = inverse;
        }
        // Draws the instance with the backdrop override material.
        IRenderer2* const renderer = m_Renderer;
        blob = m_Camera;
        renderer->RenderInstance(blob, extra, 1.0f, 0, nullptr, override);
        blob = m_Camera;
        if (blob->BackdropClip() != 0)
        {
            blob->SetBackdropClip(0);
            CallSetPerspective(m_Pipeline, blob);
        }
        blob->ClearArg();
        return GR_OK;
    }

    // Keep the camera rotation and discard its translation so the stars stay at infinity.
    Genresult DACOM_API CFLAppearanceBase::DrawStarsphere(void* camera, InstanceIndex extra)
    {
        if (m_Renderer == nullptr)
            return GR_OK;
        AppearanceRenderStateScope savedState(m_Pipeline);
        IDAComponent* const override = s_Overrides[6];
        CCameraBlob* blob = m_Camera;
        blob->BindArg(camera, 0, 1);
        {
            const Matrix* orientation = static_cast<ICamera*>(camera)->GetOrientation();
            Vector translation = {};
            blob->SetOrientationAndTranslation(orientation, &translation);
            Transform inverse;
            blob->BuildInverseTransform(&inverse);
            *blob->ViewTransform() = inverse;
        }
        // Draws the instance with the starsphere override material.
        IRenderer2* const renderer = m_Renderer;
        blob = m_Camera;
        renderer->RenderInstance(blob, extra, 1.0f, DRAW_KEEP_CURRENT, nullptr, override);
        blob = m_Camera;
        if (blob->BackdropClip() != 0)
        {
            blob->SetBackdropClip(0);
            CallSetPerspective(m_Pipeline, blob);
        }
        blob->ClearArg();
        return GR_OK;
    }

    // Update the shared quad scale with height and ignore the draw result.
    Genresult DACOM_API CFLAppearanceBase::DrawFadingShadows(void* camera, void* instances,
                                                             void* instanceCount, void* param4)
    {
        DrawShadowLike(s_FadingShadowFadeAlpha, s_FadingShadowScaleQuad, s_FadingShadowAddExtent,
                       s_FadingShadowUseBounds, camera, instances, instanceCount, param4);
        return GR_OK;
    }

    // Keep the last quad scale and ignore the draw result.
    Genresult DACOM_API CFLAppearanceBase::DrawFixedShadows(void* camera, void* instances,
                                                            void* instanceCount, void* param4)
    {
        DrawShadowLike(s_FixedShadowFadeAlpha, s_FixedShadowScaleQuad, s_FixedShadowAddExtent,
                       s_FixedShadowUseBounds, camera, instances, instanceCount, param4);
        return GR_OK;
    }

    // The override counts submissions, indices and vertices in that order. A missing
    // override leaves the output untouched.
    // Retail: 0x066ff620
    Genresult DACOM_API CFLAppearanceBase::CountVisibleGeometry(void* camera,
                                                                InstanceIndex instance,
                                                                void* outCount)
    {
        void* visible = nullptr;
        const Genresult got = GetOverrideMaterial(8, &visible);
        if (got < 0)
            return GR_OK;
        FlmVisibleCounterReset();
        // Neither m_Renderer nor the result pointer is tested for null.
        m_Renderer->RenderInstance(camera, instance, 1.0f, DRAW_KEEP_CURRENT, nullptr, visible);
        FlmVisibleCounterCopy((unsigned long*)outCount);
        return GR_OK;
    }
} // namespace

IEngine* g_FlmEngineOuter = nullptr;

bool FlmLookupInstanceValue(int id, void** out)
{
    if (id == INVALID_INSTANCE_INDEX)
        return false;
    std::map<int, void*>::const_iterator found = s_InstanceValues.find(id);
    if (found == s_InstanceValues.end())
        return false;
    *out = found->second;
    return true;
}

Genresult FlmCreateAppearanceInstance(EngineComponentDesc* desc, void** instance)
{
    CFLAppearance* appearance = new (std::nothrow) CFLAppearance();
    if (appearance == nullptr)
    {
        *instance = nullptr;
        return GR_OUT_OF_MEMORY;
    }
    const Genresult result = appearance->FinishCreate(desc, instance);
    if (result >= 0)
        return result;

    // Clears the published inner pointer before the object is deleted.
    if (desc->InnerOut != nullptr)
        *desc->InnerOut = nullptr;
    delete appearance;
    *instance = nullptr;
    return result;
}
