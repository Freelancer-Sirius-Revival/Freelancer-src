// The SphereMesh plugin for planets and suns: the sphere file, the instance with its faces and
// atmosphere, and the plugin.
//
// Retail: RendComp.dll, Src\RendComp\SphereMesh\SphereMeshArchetype.cpp.

#include "RendCompInternal.h"
#include "Decomp/BitCast.h"
#define ENGINE_SETTINGS_EXPORTS
#include "Decomp/EngineSettings.h"
#include "RenderPlugin.h"
#include "TriMeshArch.h"
#include "Decomp/MsvcrtCompat.h" // MsvcrtAtoi: MSVCRT.DLL wraps mod 2^32, the UCRT saturates
#include "Render/ICamera.h"
#include "Shading/Shading.h"
#include "X86Math/X86Math.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <new>
#include <string>
#include <vector>

// Constants local to this file.
namespace
{
    constexpr int ATMOSPHERE_MATERIAL_SLOT = 6;
    constexpr int ATMOSPHERE_SCALE_PARAMETER = 8;
    constexpr float NO_SPHERE_RADIUS = -1.0f;
    constexpr double SPHERE_CORNER_LIMIT = 0.57735026918962573;

    enum SphereFace : int
    {
        SPHERE_FACE_POSITIVE_Z = 0,
        SPHERE_FACE_POSITIVE_X = 1,
        SPHERE_FACE_NEGATIVE_Z = 2,
        SPHERE_FACE_NEGATIVE_X = 3,
        SPHERE_FACE_POSITIVE_Y = 4,
        SPHERE_FACE_NEGATIVE_Y = 5,
        SPHERE_FACE_COUNT = 6
    };
} // namespace

// Helpers local to this file.
namespace
{
    // False when the file is not exactly 4 bytes long.
    template <typename ValueType>
    bool SphereReadValue(IFileSystem* file, const char* name, ValueType* out)
    {
        static_assert(sizeof(ValueType) == 4, "a 4-byte leaf");
        FileSystemDesc desc;
        desc.Init(name, "FileSystem");
        const int handle = file->OpenByDesc(&desc);
        if (handle == (int)NO_FILE_HANDLE)
            return false;
        ValueType value = ValueType();
        unsigned long readCount = 0;
        const bool read =
            file->Read((unsigned long)handle, &value, sizeof(value), &readCount, 0) != 0 &&
            readCount == sizeof(value);
        if (read)
            *out = value;
        file->CloseFile((unsigned long)handle);
        return read;
    }

    // In lower case, at most 0x3F characters.
    bool SphereReadName(IFileSystem* file, const char* name, std::string* out)
    {
        FileSystemDesc desc;
        desc.Init(name, "FileSystem");
        const int handle = file->OpenByDesc(&desc);
        if (handle == (int)NO_FILE_HANDLE)
            return false;
        char buffer[0x40];
        unsigned long size = file->GetSize((unsigned long)handle, 0);
        if (size >= sizeof(buffer) - 1)
            size = sizeof(buffer) - 1;
        unsigned long readCount = 0;
        const bool read =
            file->Read((unsigned long)handle, buffer, size, &readCount, 0) != 0 && readCount == size;
        if (read)
        {
            buffer[readCount] = '\0';
            _strlwr(buffer);
            *out = buffer;
        }
        file->CloseFile((unsigned long)handle);
        return read;
    }
} // namespace

// What the sphere file contains.
class CSphereHandle : public IMatHookUp
{
private:
    float m_Radius;                 // -1 before the file is read
    // From the atmosphere material, or 1.
    float m_Scale;
    // One name and material for each side; empty or null when it is missing.
    std::vector<std::string> m_MaterialNames;
    std::vector<IMaterial*> m_Materials;
    IMaterialLibrary* m_Library;

public:
    // Retail: 0x06c2a950
    CSphereHandle()
        : m_Radius(NO_SPHERE_RADIUS)
        , m_Scale(1.0f)
        , m_Library(nullptr)
    {
    }

    // Retail: 0x06c2a970
    ~CSphereHandle()
    {
        Reset();
        if (m_Library != nullptr)
            m_Library->Release();
    }

    float Radius() const { return m_Radius; }
    float Scale() const { return m_Scale; }
    unsigned long MaterialCount() const { return (unsigned long)m_Materials.size(); }
    IMaterial* Material(unsigned long index) const { return m_Materials[index]; }

    // Retail: 0x06c2a9b0
    void Reset()
    {
        m_Radius = NO_SPHERE_RADIUS;
        for (IMaterial* material : m_Materials)
        {
            if (material != nullptr)
                material->Release();
        }
        m_Materials.clear();
        m_MaterialNames.clear();
    }

    // Retail: 0x06c2aa50
    int Load(IFileSystem* file, IMaterialLibrary* library)
    {
        m_Scale = 1.0f;
        if (file->OpenNode("Sphere") == 0)
            return -1;
        if (!SphereReadValue(file, "Radius", &m_Radius))
            FdumpAt(FDUMP_WARNING, __FILE__, __LINE__,
                    "SphereMeshArchetype: load: no radius! invalid sphere file?");
        unsigned long sides = 0;
        if (!SphereReadValue(file, "Sides", &sides))
            FdumpAt(FDUMP_WARNING, __FILE__, __LINE__,
                    "SphereMeshArchetype: load: no sides! invalid sphere file?");
        if (sides != 0)
        {
            m_MaterialNames.resize(sides);
            m_Materials.assign(sides, nullptr);
            for (unsigned long index = 0; index < sides; ++index)
            {
                char nodeName[0x80];
                std::sprintf(nodeName, "M%d", (int)index);
                if (!SphereReadName(file, nodeName, &m_MaterialNames[index]))
                    FdumpAt(FDUMP_WARNING, __FILE__, __LINE__,
                            "SphereMeshArchetype: load: material name not found! invalid sphere file?");
            }
            if (m_Library != library)
            {
                if (m_Library != nullptr)
                    m_Library->Release();
                m_Library = library;
                if (library != nullptr)
                    library->AddRef();
            }
            HookUpMaterials();
            ReadAtmosphereScale();
        }
        file->OpenNode("..");
        return 0;
    }

    // The parameter 8 of an AtmosphereMaterial in the seventh place is the scale.
    void ReadAtmosphereScale()
    {
        if (m_Materials.size() <= ATMOSPHERE_MATERIAL_SLOT || m_Materials[ATMOSPHERE_MATERIAL_SLOT] == nullptr)
            return;
        IMaterial* candidate = m_Materials[ATMOSPHERE_MATERIAL_SLOT];
        char className[0x80];
        candidate->CopyClassName(className, sizeof(className));
        if (std::strcmp(className, "AtmosphereMaterial") != 0)
            return;
        unsigned long count = 0;
        candidate->GetParameterCount(&count);
        if (count <= ATMOSPHERE_SCALE_PARAMETER)
            return;
        ShadingPropertyValue value;
        value.Type = MATERIAL_PARAM_NONE;
        value.Integer = 0;
        candidate->GetParameterValue(ATMOSPHERE_SCALE_PARAMETER, &value);
        BitCopy(m_Scale, value.Floats[0]);
        if (value.Type == MATERIAL_PARAM_STRING || value.Type == MATERIAL_PARAM_TEXTURE_NAME)
        {
            if (value.Text != nullptr)
                HeapFree(GetProcessHeap(), 0, value.Text);
        }
        else if (value.Type == MATERIAL_PARAM_COMPONENT)
        {
            IDAComponent* component = value.Component;
            value.Component = nullptr;
            if (component != nullptr)
                component->Release();
        }
    }

    // The caller gets no reference.
    // Retail: 0x06c2b020
    Genresult DACOM_API QueryInterface(const char* iid, void** out) override
    {
        if (Iids::Equal(iid, IID_IMatHookUp))
        {
            *out = static_cast<IMatHookUp*>(this);
            return GR_OK;
        }
        return GR_GENERIC;
    }

    // Not reference counted.
    // Retail: 0x06c2b100
    unsigned long DACOM_API AddRef() override
    {
        return 1;
    }

    unsigned long DACOM_API Release() override
    {
        return 1;
    }

    int DACOM_API HookUpMaterials() override
    {
        if (m_Library == nullptr)
            return -1;
        bool failed = false;
        for (size_t index = 0; index < m_Materials.size(); ++index)
        {
            IMaterial* previous = m_Materials[index];
            NameKey query;
            query.Name = m_MaterialNames[index].c_str();
            query.CRC = DACOM_CRC::GetCRC32(query.Name);
            if (m_Library->FindMaterialByCRC(&query, &m_Materials[index]) != 0)
            {
                m_Materials[index] = nullptr;
                failed = true;
            }
            if (previous != nullptr)
                previous->Release();
        }
        return failed ? -1 : 0;
    }
};

// Helpers local to this file.
namespace
{
    int const SPHERE_CORNER_COUNT = 8;
    // 1 / sqrt(3): a corner of the cube on the unit sphere.
    float const SPHERE_CORNER = 0.57735026f;
    int const SPHERE_FACE_CORNERS[SPHERE_FACE_COUNT][4] = {
        {0, 3, 4, 7}, {0, 1, 4, 5}, {1, 2, 5, 6}, {2, 3, 6, 7}, {0, 1, 2, 3}, {4, 5, 6, 7}};
    Vector const SPHERE_FACE_NORMALS[SPHERE_FACE_COUNT] = {
        {0.0f, 0.0f, 1.0f},  {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -1.0f},
        {-1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, -1.0f, 0.0f}};
    Vector const SPHERE_CORNERS[SPHERE_CORNER_COUNT] = {
        {SPHERE_CORNER, SPHERE_CORNER, SPHERE_CORNER},    {SPHERE_CORNER, SPHERE_CORNER, -SPHERE_CORNER},
        {-SPHERE_CORNER, SPHERE_CORNER, -SPHERE_CORNER},  {-SPHERE_CORNER, SPHERE_CORNER, SPHERE_CORNER},
        {SPHERE_CORNER, -SPHERE_CORNER, SPHERE_CORNER},   {SPHERE_CORNER, -SPHERE_CORNER, -SPHERE_CORNER},
        {-SPHERE_CORNER, -SPHERE_CORNER, -SPHERE_CORNER}, {-SPHERE_CORNER, -SPHERE_CORNER, SPHERE_CORNER}};

    // Turns the patch from the positive Z side of the cube to the face.
    Transform SphereFaceRotation(int face)
    {
        const float halfPi = (float)(PI_DOUBLE * 0.5);
        Transform out;
        TransformSetIdentity(out);
        double cosValue = 1.0;
        double sinValue = 0.0;
        bool aboutX = false;
        switch (face)
        {
        case SPHERE_FACE_POSITIVE_X:
            cosValue = std::cos((double)halfPi);
            sinValue = std::sin((double)halfPi);
            break;
        case SPHERE_FACE_NEGATIVE_Z:
            cosValue = std::cos(PI_DOUBLE);
            sinValue = std::sin((double)PI_FLOAT);
            break;
        case SPHERE_FACE_NEGATIVE_X:
            cosValue = std::cos((double)-halfPi);
            sinValue = std::sin((double)-halfPi);
            break;
        case SPHERE_FACE_POSITIVE_Y:
            cosValue = std::cos((double)-halfPi);
            sinValue = std::sin((double)-halfPi);
            aboutX = true;
            break;
        case SPHERE_FACE_NEGATIVE_Y:
            cosValue = std::cos((double)halfPi);
            sinValue = std::sin((double)halfPi);
            aboutX = true;
            break;
        default:
            return out;
        }
        const float c = (float)cosValue;
        const float s = (float)sinValue;
        if (!aboutX)
        {
            out.rotation.e[0][0] = c;
            out.rotation.e[0][2] = s;
            out.rotation.e[2][0] = -s;
            out.rotation.e[2][2] = c;
            return out;
        }
        out.rotation.e[1][1] = c;
        out.rotation.e[1][2] = -s;
        out.rotation.e[2][1] = s;
        out.rotation.e[2][2] = c;
        return out;
    }
} // namespace

// Helpers local to this file.
namespace
{
    Vector const SPHERE_PATCH_CORNERS[4] = {
        {-SPHERE_CORNER, -SPHERE_CORNER, SPHERE_CORNER}, {SPHERE_CORNER, -SPHERE_CORNER, SPHERE_CORNER},
        {-SPHERE_CORNER, SPHERE_CORNER, SPHERE_CORNER},  {SPHERE_CORNER, SPHERE_CORNER, SPHERE_CORNER}};

    Vector SphereLerpUnit(const Vector& from, const Vector& to, double t)
    {
        const double x = from.x * (1.0 - t) + to.x * t;
        const double y = from.y * (1.0 - t) + to.y * t;
        const double z = from.z * (1.0 - t) + to.z * t;
        const double inverse = 1.0 / std::sqrt(x * x + y * y + z * z);
        return {(float)(x * inverse), (float)(y * inverse), (float)(z * inverse)};
    }

    void SphereSetStream(RpVertexStream& stream, const void* base, unsigned int elementBytes,
                         unsigned long count)
    {
        stream.Base = static_cast<const unsigned char*>(base);
        stream.ByteSize = elementBytes;
        stream.Stride = elementBytes;
        stream.Count = count;
    }
} // namespace

// The positive Z side of a cube, moved out to the sphere. The other faces are drawn with the same
// patch, turned. The rows go from -y to +y, the vertices of a row from -x to +x.
struct SphereGeometry
{
    std::vector<Vector> Positions;
    std::vector<Vector> Normals;
    std::vector<float> TexCoords;
    std::vector<unsigned short> Indices;

    unsigned long VertexCount() const { return (unsigned long)Positions.size(); }
    unsigned long IndexCount() const { return (unsigned long)Indices.size(); }

    // Two levels double the number of cells in each direction. An odd level adds a vertex in the
    // centre of each cell and has four triangles for each cell instead of two.
    // Each vertex is calculated in double and rounded to float once. A coordinate can differ from
    // the original's by one rounding step.
    // Retail: 0x06c2c690
    void Tessellate(float radius, int level)
    {
        const int n = 1 << (level / 2);
        const int width = n + 1;
        const double step = 1.0 / (double)n;
        const bool odd = (level % 2) != 0;
        const int rows = odd ? 2 * width - 1 : width;
        const double rowStep = odd ? step * 0.5 : step;
        const size_t vertexCount = (size_t)width * width + (odd ? (size_t)n * n : 0);
        Positions.clear();
        Normals.clear();
        TexCoords.clear();
        Indices.clear();
        Positions.reserve(vertexCount);
        Normals.reserve(vertexCount);
        TexCoords.reserve(vertexCount * 2);
        Indices.reserve(((size_t)1 << level) * 6);
        for (int row = 0; row < rows; ++row)
        {
            const double t = row * rowStep;
            const Vector left = SphereLerpUnit(SPHERE_PATCH_CORNERS[0], SPHERE_PATCH_CORNERS[2], t);
            const Vector right = SphereLerpUnit(SPHERE_PATCH_CORNERS[1], SPHERE_PATCH_CORNERS[3], t);
            const bool centres = odd && (row % 2) != 0;
            const int columns = centres ? n : width;
            const double first = centres ? step * 0.5 : 0.0;
            for (int column = 0; column < columns; ++column)
            {
                const double s = first + column * step;
                AddVertex(SphereLerpUnit(left, right, s), radius, s, t);
            }
        }
        if (odd)
            AddCentredCells(n, width, rows);
        else
            AddGridCells(n, width);
    }

    void AddVertex(const Vector& unit, float radius, double s, double t)
    {
        Positions.push_back({unit.x * radius, unit.y * radius, unit.z * radius});
        Normals.push_back(unit);
        TexCoords.push_back((float)s);
        TexCoords.push_back((float)t);
    }

    void AddTriangle(int a, int b, int c)
    {
        Indices.push_back((unsigned short)a);
        Indices.push_back((unsigned short)b);
        Indices.push_back((unsigned short)c);
    }

    // Two triangles for each cell. The diagonal alternates like the fields of a chess board.
    void AddGridCells(int n, int width)
    {
        for (int row = 0; row < n; ++row)
        {
            for (int column = 0; column < n; ++column)
            {
                const int p = row * width + column;
                const int q = p + width;
                if (((row + column) % 2) != 0)
                {
                    AddTriangle(p, p + 1, q);
                    AddTriangle(p + 1, q + 1, q);
                }
                else
                {
                    AddTriangle(p, q + 1, q);
                    AddTriangle(p, p + 1, q + 1);
                }
            }
        }
    }

    // Four triangles around the centre of each cell. rows is the number of vertices in a row and
    // the centre row after it.
    void AddCentredCells(int n, int width, int rows)
    {
        for (int cellRow = 0; cellRow < n; ++cellRow)
        {
            for (int column = 0; column < n; ++column)
            {
                const int a = cellRow * rows + column;
                const int m = a + width;
                const int c = a + rows;
                AddTriangle(a, a + 1, m);
                AddTriangle(a + 1, c + 1, m);
                AddTriangle(c + 1, c, m);
                AddTriangle(c, a, m);
            }
        }
    }
};

class CSphereAnim : public ISphereMesh
{
public:
    class CHook : public IMatHookUp
    {
    private:
        CSphereAnim* m_Owner;

    public:
        explicit CHook(CSphereAnim* owner)
            : m_Owner(owner)
        {
        }

        // Retail: 0x06c2c600
        Genresult DACOM_API QueryInterface(const char* iid, void** out) override
        {
            return m_Owner->QueryInterface(iid, out);
        }

        // Not reference counted.
        // Retail: 0x06c27670
        unsigned long DACOM_API AddRef() override
        {
            return 1;
        }

        unsigned long DACOM_API Release() override
        {
            return 1;
        }

        // Retail: 0x06c2b350
        int DACOM_API HookUpMaterials() override
        {
            return m_Owner->HookUpMaterials();
        }
    };

private:
    // The sphere as the camera sees it. BestFace is the face turned most towards the camera, or
    // -1. Only its corners are turned by the rotation of the world.
    struct FaceView
    {
        Vector ToCamera;
        float InvDistance;
        int BestFace;
        Vector Corners[SPHERE_CORNER_COUNT];
    };

    CHook m_Hook;
    enum SphereFlag : unsigned long { SPHERE_REBUILD_REQUESTED = 2 };
    unsigned long m_Flags;
    float m_Radius;
    CSphereHandle* m_Arch;
    InstanceIndex m_InstID;
    // Set by the client's option level_of_detail, without effect.
    float m_LODDistanceScale;
    int m_LevelMax;                 // the tessellation level
    int m_CachedLevel;              // of the present patch, or -1
    // The instance holds references. The last place is for the atmosphere.
    std::vector<IMaterial*> m_Materials;
    SphereGeometry m_Geometry;
    RpVertexSrcDesc m_Desc;

public:
    // Retail: 0x06c2b110
    CSphereAnim()
        : m_Hook(this)
    {
        Init(nullptr, INVALID_INSTANCE_INDEX);
    }

    // Retail: 0x06c2b190
    ~CSphereAnim()
    {
        Reset();
    }

    // Retail: 0x06c2b3c0
    void Reset()
    {
        m_Flags = 0;
        m_Arch = nullptr;
        m_InstID = INVALID_INSTANCE_INDEX;
        for (IMaterial* material : m_Materials)
        {
            if (material != nullptr)
                material->Release();
        }
        m_Materials.clear();
        m_Geometry = SphereGeometry();
        m_Desc.Position.Base = nullptr;
        m_Desc.Normal.Base = nullptr;
        m_Desc.Tex[0].Base = nullptr;
    }

    // arch is borrowed; each material gets a reference.
    // Retail: 0x06c2b230
    void Init(CSphereHandle* arch, InstanceIndex instID)
    {
        Reset();
        m_Arch = arch;
        m_InstID = instID;
        m_LODDistanceScale = 1.5f;
        m_CachedLevel = -1;
        m_LevelMax = 9;
        std::memset(&m_Desc, 0, sizeof(m_Desc));
        m_Desc.SrcFvf = D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1;
        m_Radius = 1.0f;
        if (m_Arch == nullptr)
            return;
        m_Radius = m_Arch->Radius();
        for (unsigned long index = 0; index < m_Arch->MaterialCount(); ++index)
        {
            IMaterial* material = m_Arch->Material(index);
            if (material != nullptr)
                material->AddRef();
            m_Materials.push_back(material);
        }
    }

    int HookUpMaterials()
    {
        if (m_Arch == nullptr)
            return -1;
        m_Arch->HookUpMaterials();
        for (size_t index = 0; index < m_Materials.size(); ++index)
        {
            IMaterial* previous = m_Materials[index];
            m_Materials[index] = m_Arch->Material((unsigned long)index);
            if (m_Materials[index] != nullptr)
                m_Materials[index]->AddRef();
            if (previous != nullptr)
                previous->Release();
        }
        return 0;
    }

    // The seventh material is the atmosphere.
    bool HasAtmosphere() const
    {
        return m_Materials.size() > ATMOSPHERE_MATERIAL_SLOT;
    }

    // Freelancer 1.1 lowers the level with the distance; here it is always the finest.
    // Retail: 0x06c2c430
    void UpdateLevel()
    {
        const int level = m_LevelMax;
        if (m_CachedLevel == level && (m_Flags & SPHERE_REBUILD_REQUESTED) == 0)
            return;

        m_CachedLevel = level;
        m_Geometry.Tessellate(m_Radius, level);
        const unsigned long count = m_Geometry.VertexCount();
        m_Desc.SrcCount = count;
        SphereSetStream(m_Desc.Position, m_Geometry.Positions.data(), sizeof(Vector), count);
        SphereSetStream(m_Desc.Normal, m_Geometry.Normals.data(), sizeof(Vector), count);
        SphereSetStream(m_Desc.Tex[0], m_Geometry.TexCoords.data(), 2 * sizeof(float), count);
        m_Flags &= ~SPHERE_REBUILD_REQUESTED;
    }

    FaceView ViewOf(ICamera* camera, const Transform* world) const
    {
        FaceView view;
        const Matrix worldRotation = world->rotation;
        const Vector* cameraPos = camera->GetPosition();
        Vector toCamera;
        toCamera.x = cameraPos->x - world->translation.x;
        toCamera.y = cameraPos->y - world->translation.y;
        toCamera.z = cameraPos->z - world->translation.z;
        const float distance = (float)(std::sqrt(
            (double)toCamera.x * toCamera.x + (double)toCamera.z * toCamera.z +
            (double)toCamera.y * toCamera.y));
        view.InvDistance = 1.0f / distance;
        toCamera.x *= view.InvDistance;
        toCamera.y *= view.InvDistance;
        toCamera.z *= view.InvDistance;
        view.ToCamera = toCamera;

        float best = -1.0f;
        view.BestFace = -1;
        for (int face = 0; face < SPHERE_FACE_COUNT; ++face)
        {
            Vector const normal = RotateVector(worldRotation, SPHERE_FACE_NORMALS[face]);
            const float dot = toCamera.x * normal.x + toCamera.z * normal.z + toCamera.y * normal.y;
            if (dot > best)
            {
                best = dot;
                view.BestFace = face;
            }
        }
        for (int corner = 0; corner < SPHERE_CORNER_COUNT; ++corner)
            view.Corners[corner] = SPHERE_CORNERS[corner];
        if (view.BestFace < 0)
            return view;
        for (int index = 0; index < 4; ++index)
        {
            const int corner = SPHERE_FACE_CORNERS[view.BestFace][index];
            view.Corners[corner] = RotateVector(worldRotation, SPHERE_CORNERS[corner]);
        }
        return view;
    }

    // Only for the corners of the best face. limit is the radius divided by the distance.
    template <typename Real>
    static void MarkVisibleCorners(const FaceView& view, double limit, bool visible[SPHERE_CORNER_COUNT])
    {
        Real threshold = (Real)limit;
        if (limit > SPHERE_CORNER_LIMIT)
            threshold = SPHERE_CORNER;
        for (int index = 0; index < 4; ++index)
        {
            const int corner = SPHERE_FACE_CORNERS[view.BestFace][index];
            const Vector& point = view.Corners[corner];
            const Real dot = (Real)view.ToCamera.z * point.z + (Real)view.ToCamera.y * point.y +
                             (Real)view.ToCamera.x * point.x;
            visible[corner] = dot > threshold;
        }
    }

    static bool FaceDrawn(int face, int bestFace, const bool visible[SPHERE_CORNER_COUNT])
    {
        if (face == bestFace)
            return true;
        for (int index = 0; index < 4; ++index)
        {
            if (visible[SPHERE_FACE_CORNERS[face][index]])
                return true;
        }
        return false;
    }

    // The listing has no buffer when the lock fails.
    VBListing CopyVerticesToPipeline()
    {
        VertexMemoryLock lock;
        if (g_Services.VBManager->LockVertexMemory(m_Desc.SrcFvf, m_Desc.SrcCount, &lock) >= 0)
        {
            g_Services.VBManager->CopyVertexData(lock.Vertices, lock.Listing.Fvf, &m_Desc, 0, m_Desc.SrcCount);
            g_Services.VBManager->UnlockVertexMemory(&lock);
        }
        else
            lock.Listing.VertexBuffer = nullptr;
        return lock.Listing;
    }

    // With an override the material of the face becomes the replaced one.
    void SubmitSurfaceFace(int face, const Transform* world, const Transform* view,
                           IMaterial* override, MaterialSubmitContext& context)
    {
        IMaterial* material = m_Materials[(size_t)face % m_Materials.size()];
        context.ReplacedMaterial = nullptr;
        if (override != nullptr)
        {
            context.ReplacedMaterial = material;
            material = override;
        }
        Transform faceWorld = MultiplyTransforms(*world, SphereFaceRotation(face));
        int state = 1;
        g_Services.Pipeline->GetPipelineState(Render::PIPELINE_STATE_VIEWSPACE_LIGHTS, &state);
        Transform modelview;
        if (state != 0)
        {
            modelview = MultiplyTransforms(*view, faceWorld);
            g_Services.Pipeline->SetModelview(&modelview);
        }
        else
            g_Services.Pipeline->SetWorld(&faceWorld);
        context.World = &faceWorld;
        if (material != nullptr)
        {
            material->Bind(&context);
            material->Submit(&context, D3DPT_TRIANGLELIST, 0, m_Geometry.VertexCount(), 0,
                             m_Geometry.IndexCount(), 0);
            material->Teardown(&context);
        }
        context.World = nullptr;
    }

    // The atmosphere is larger than the surface, so it can have more visible faces.
    void SubmitAtmosphere(const FaceView& view, const Transform* world, MaterialSubmitContext& context)
    {
        IMaterial* atmosphere = m_Materials[ATMOSPHERE_MATERIAL_SLOT];
        if (atmosphere == nullptr)
            return;
        const float scaledRadius = m_Arch->Scale() * m_Arch->Radius();
        bool visible[SPHERE_CORNER_COUNT] = {};
        MarkVisibleCorners<double>(view, (double)view.InvDistance * scaledRadius, visible);
        context.ReplacedMaterial = nullptr;
        context.MaterialContext = g_Services.Engine;
        for (int face = 0; face < SPHERE_FACE_COUNT; ++face)
        {
            if (!FaceDrawn(face, view.BestFace, visible))
                continue;
            Transform faceWorld = MultiplyTransforms(*world, SphereFaceRotation(face));
            context.World = &faceWorld;
            atmosphere->Bind(&context);
            atmosphere->Submit(&context, D3DPT_TRIANGLELIST, 0, m_Geometry.VertexCount(), 0,
                               m_Geometry.IndexCount(), 0);
            atmosphere->Teardown(&context);
        }
        context.World = nullptr;
    }

    // An override replaces all materials of the faces and leaves the atmosphere out.
    bool Draw(ICamera* camera, IMaterial* override)
    {
        if (m_Arch == nullptr || m_InstID == INVALID_INSTANCE_INDEX || m_Materials.empty())
            return false;
        const Transform* view = camera->GetViewTransform();
        const Transform* world =
            static_cast<const Transform*>(g_Services.Engine->GetInstanceTransform(m_InstID));
        const FaceView faces = ViewOf(camera, world);
        // The camera is in the centre of the sphere.
        if (faces.BestFace < 0)
            return false;
        bool visible[SPHERE_CORNER_COUNT] = {};
        MarkVisibleCorners<float>(faces, (double)faces.InvDistance * m_Arch->Radius(), visible);

        UpdateLevel();
        VBListing listing = CopyVerticesToPipeline();
        MaterialSubmitContext context;
        context.Inst = m_InstID;
        context.World = nullptr;
        context.View = view;
        context.SourceVertices = &m_Desc;
        context.Indices = m_Geometry.Indices.data();
        context.VertexListing = &listing;
        context.IndexScratch = nullptr;
        context.ReplacedMaterial = nullptr;
        context.MaterialContext = nullptr;
        for (int face = 0; face < SPHERE_FACE_COUNT; ++face)
        {
            if (FaceDrawn(face, faces.BestFace, visible))
                SubmitSurfaceFace(face, world, view, override, context);
        }
        if (HasAtmosphere() && override == nullptr)
            SubmitAtmosphere(faces, world, context);
        return true;
    }

    // The caller gets no reference.
    // Retail: 0x06c2c230
    Genresult DACOM_API QueryInterface(const char* iid, void** out) override
    {
        if (Iids::Equal(iid, IID_ISphereMesh))
        {
            *out = static_cast<ISphereMesh*>(this);
            return GR_OK;
        }
        if (Iids::Equal(iid, IID_IMatHookUp))
        {
            *out = static_cast<IMatHookUp*>(&m_Hook);
            return GR_OK;
        }
        return GR_GENERIC;
    }

    // The plugin owns the object.
    // Retail: 0x06c2b100
    unsigned long DACOM_API AddRef() override
    {
        return 1;
    }

    unsigned long DACOM_API Release() override
    {
        return 1;
    }

    // Retail: 0x06c2c2a0
    int DACOM_API SetLODDistanceScale(float value) override
    {
        m_LODDistanceScale = value;
        return 0;
    }

    // Retail: 0x06c2c2b0
    int DACOM_API GetLODDistanceScale(float* out) override
    {
        *out = m_LODDistanceScale;
        return 0;
    }

    // Retail: 0x06c2c2e0
    int DACOM_API SetMaxTessellationLevel(int value) override
    {
        m_LevelMax = value;
        m_Flags |= SPHERE_REBUILD_REQUESTED;
        return 0;
    }

    // Retail: 0x06c2c300
    int DACOM_API GetMaxTessellationLevel(int* out) override
    {
        *out = m_LevelMax;
        return 0;
    }

    // Retail: 0x06c2c320
    int DACOM_API SetRadius(float value) override
    {
        m_Radius = value;
        m_Flags |= SPHERE_REBUILD_REQUESTED;
        return 0;
    }

    // Retail: 0x06c2c340
    int DACOM_API GetRadius(float* out) override
    {
        *out = m_Radius;
        return 0;
    }

    // Returns -1 although the patch is rebuilt with the next draw.
    // Retail: 0x06c2c360
    int DACOM_API RequestRebuild(void* /*unused*/) override
    {
        m_Flags |= SPHERE_REBUILD_REQUESTED;
        return -1;
    }

    // Retail: 0x06c2c370
    int DACOM_API GetMaterialCount(int* outCount) override
    {
        *outCount = (int)(m_Materials.size());
        return 0;
    }

    // Retail: 0x06c2c390
    int DACOM_API SetMaterial(int index, IMaterial* material) override
    {
        if (index < 0 || (size_t)index >= m_Materials.size())
            return -1;
        IMaterial* previous = m_Materials[index];
        m_Materials[index] = material;
        if (material != nullptr)
            material->AddRef();
        if (previous != nullptr)
            previous->Release();
        return 0;
    }

    // The caller releases the material. An empty place gives null and is no error.
    // Retail: 0x06c2c3e0
    int DACOM_API GetMaterial(int index, IMaterial** out) override
    {
        *out = nullptr;
        if (index < 0 || (size_t)index >= m_Materials.size())
            return -1;
        *out = m_Materials[index];
        if (*out != nullptr)
            (*out)->AddRef();
        return 0;
    }
};

class CSphereMeshPlugin : public CMeshPlugin<CSphereAnim>
{
public:
    // Retail: 0x06c29f70
    Genresult DACOM_API QueryMeshInstance(InstanceIndex instID, void* /*handle*/, const char* iid,
                                          void** out) override
    {
        CSphereAnim* anim = FindInstance(instID);
        if (anim == nullptr)
            return GR_GENERIC;
        return (anim->QueryInterface(iid, out) >= 0) ? GR_OK : GR_GENERIC;
    }

    bool DACOM_API CreateMeshInstance(InstanceIndex instID, void* handle) override
    {
        if (!IsValidHandle(handle))
            return false;
        CSphereHandle* sphere = static_cast<CSphereHandle*>(handle);
        CSphereAnim* anim = new (std::nothrow) CSphereAnim();
        if (anim == nullptr)
            return false;
        anim->Init(sphere, instID);
        // A negative radius is not scaled.
        Vector center = {0.0f, 0.0f, 0.0f};
        float extent = sphere->Radius();
        if (0.0f <= sphere->Radius())
            extent = sphere->Scale() * sphere->Radius();
        g_Services.Engine->SetInstanceExtent(instID, INSTANCE_EXTENT_SELF, extent, &center);
        // A model can name the sphere in several levels of detail. The first one keeps the
        // instance.
        if (AddInstance(instID, anim) != anim)
            delete anim;
        return true;
    }

    void* DACOM_API Claim(IFileSystem* file) override
    {
        CSphereHandle* handle = new (std::nothrow) CSphereHandle();
        if (handle == nullptr)
            return nullptr;
        if (handle->Load(file, g_Services.MaterialLibrary) >= 0)
            return handle;
        delete handle;
        return nullptr;
    }

    // Retail: 0x06c29b90
    void DACOM_API DestroyHandle(void* handle) override
    {
        if (IsValidHandle(handle))
            delete static_cast<CSphereHandle*>(handle);
    }

    // Always 0.
    bool DACOM_API QueryGeometry(void* handle, int query, unsigned long flags, int* out) override
    {
        if (!IsValidHandle(handle))
            return false;
        if (!QueryGeometryCanWrite(query, flags, out))
            return false;
        *out = 0;
        return true;
    }

    // With the atmosphere. A negative radius gives an empty box.
    bool DACOM_API GetBounds(void* handle, float* out) override
    {
        if (!IsValidHandle(handle))
            return false;
        CSphereHandle* sphere = static_cast<CSphereHandle*>(handle);
        float* box = out;
        if (sphere->Radius() >= 0.0f)
        {
            const float extent = sphere->Scale() * sphere->Radius();
            const float neg = -extent;
            box[MESH_BOX_MAX_X] = extent;
            box[MESH_BOX_MIN_X] = neg;
            box[MESH_BOX_MAX_Y] = extent;
            box[MESH_BOX_MIN_Y] = neg;
            box[MESH_BOX_MAX_Z] = extent;
            box[MESH_BOX_MIN_Z] = neg;
        }
        else
        {
            for (int index = 0; index < MESH_BOX_COUNT; ++index)
                box[index] = 0.0f;
        }
        return true;
    }

    // Retail: 0x06c29f40
    bool DACOM_API GetCentroid(void* handle, Vector* out) override
    {
        if (!IsValidHandle(handle))
            return false;
        *out = {0.0f, 0.0f, 0.0f};
        return true;
    }

    // The extra transform is ignored.
    bool DACOM_API RenderInstance(ICamera* camera, InstanceIndex inst, unsigned long /*flags*/,
                                  const Transform* /*xform*/, IMaterial* override) override
    {
        CSphereAnim* anim = FindInstance(inst);
        if (anim == nullptr)
            return false;
        return anim->Draw(camera, override);
    }

    // Retail: 0x06c29ff0
    bool DACOM_API BindMeshInstance(InstanceIndex /*inst*/, void* /*handle*/) override
    {
        return false;
    }
};

// Retail: 0x06c2a000
void RegisterSphereMesh()
{
    RegisterComponentFactory<CComponentFactoryOf<CSphereMeshPlugin, IRenderComponent, RenderPluginDesc>>(
        NAME_SPHERE_MESH, DACOM_REGISTER_PRIORITY_HIGHER);
}
