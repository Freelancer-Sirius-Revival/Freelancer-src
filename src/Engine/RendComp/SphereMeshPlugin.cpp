// The SphereMesh render plugin: the sphere archetype with its material hooks (CSphereHandle),
// the animated instance (CSphereAnim), CSphereMeshPlugin, which creates and draws them, and the
// SphereMesh factory's CreateInstance.
//
// CSphereMeshPlugin's base classes are declared in RenderPlugin.h.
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

// ---------------------------------------------------------------------------------------
// SphereMesh (FDUMP path Src\RendComp\SphereMesh\SphereMeshArchetype.cpp).
// ---------------------------------------------------------------------------------------

// Helpers local to this file.
namespace
{
    // A 4-byte leaf; only an exact 4-byte read stores.
    template <typename ValueType>
    bool SphereReadValue(IFileSystem* file, const char* name, ValueType* out)
    {
        static_assert(sizeof(ValueType) == 4, "a 4-byte leaf");
        FileSystemDesc desc;
        desc.Init(name, "FileSystem");
        const int handle = file->OpenByDesc(&desc);
        if (handle == -1)
            return false;
        ValueType value = ValueType();
        unsigned long readCount = 0;
        const bool read =
            file->Read((unsigned long)handle, &value, 4, &readCount, 0) != 0 && readCount == 4;
        if (read)
            *out = value;
        file->CloseFile((unsigned long)handle);
        return read;
    }

    // A material name leaf: at most 0x3F bytes, lowercased. False when it does not read whole.
    bool SphereReadName(IFileSystem* file, const char* name, std::string* out)
    {
        FileSystemDesc desc;
        desc.Init(name, "FileSystem");
        const int handle = file->OpenByDesc(&desc);
        if (handle == -1)
            return false;
        char buffer[0x40];
        unsigned long size = file->GetSize((unsigned long)handle, 0);
        if (size >= 0x3F)
            size = 0x3F;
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

// Sphere archetype: the radius, the atmosphere scale and the materials the sphere file names.
class CSphereHandle : public IMatHookUp
{
private:
    float m_Radius;                 // "Radius"; -1.0f after a reset
    // 1.0f, or parameter 8 of an AtmosphereMaterial in the seventh material slot.
    float m_Scale;
    // One entry per "Sides": the lowercased "M%d" name (empty where it did not load) and the
    // material HookUpMaterials found for it (null on a miss).
    std::vector<std::string> m_MaterialNames;
    std::vector<IMaterial*> m_Materials;
    IMaterialLibrary* m_Library;    // the load's library, AddRef'd

public:
    // Retail: 0x06c2a950
    CSphereHandle()
        : m_Radius(-1.0f)
        , m_Scale(1.0f)
        , m_Library(nullptr)
    {
    }

    // The reset, then the library released.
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
        m_Radius = -1.0f;
        for (IMaterial* material : m_Materials)
        {
            if (material != nullptr)
                material->Release();
        }
        m_Materials.clear();
        m_MaterialNames.clear();
    }

    // Read the radius and material names, find the materials, then the atmosphere scale.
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

    // An AtmosphereMaterial in the seventh slot with more than eight parameters gives the scale
    // in parameter 8.
    void ReadAtmosphereScale()
    {
        if (m_Materials.size() <= 6 || m_Materials[6] == nullptr)
            return;
        IMaterial* candidate = m_Materials[6];
        char className[0x80];
        candidate->CopyClassName(className, sizeof(className));
        if (std::strcmp(className, "AtmosphereMaterial") != 0)
            return;
        unsigned long count = 0;
        candidate->GetParameterCount(&count);
        if (count <= 8)
            return;
        ShadingPropertyValue value;
        value.Type = 0;
        value.Integer = 0;
        candidate->GetParameterValue(8, &value);
        BitCopy(m_Scale, value.Floats[0]); // a pointer for types 5-7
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

    // No AddRef; *out is left untouched on a miss.
    // Retail: 0x06c2b020
    Genresult DACOM_API QueryInterface(const char* iid, void** out) override
    {
        if (Iids::Equal(iid, IID_IMatHookUp))
        {
            *out = static_cast<IMatHookUp*>(this);
            return GR_OK;
        }
        return (Genresult)-1;
    }

    // Returns 1.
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
    int const SPHERE_FACE_COUNT = 6;
    int const SPHERE_CORNER_COUNT = 8;
    // 1/sqrt(3): the cube corners lie at +-k on each axis.
    float const SPHERE_CORNER = 0.57735026f;
    // The corner indices of each cube face.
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

    // The turn of the positive-Z face patch onto a face (identity for face 0). Face 2 uses a float
    // angle for the sine and a double angle for the cosine.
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
        case 1:
            cosValue = std::cos((double)halfPi);
            sinValue = std::sin((double)halfPi);
            break;
        case 2:
            cosValue = std::cos(PI_DOUBLE);
            sinValue = std::sin((double)PI_FLOAT);
            break;
        case 3:
            cosValue = std::cos((double)-halfPi);
            sinValue = std::sin((double)-halfPi);
            break;
        case 4:
            cosValue = std::cos((double)-halfPi);
            sinValue = std::sin((double)-halfPi);
            aboutX = true;
            break;
        case 5:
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
            // [c 0 s; 0 1 0; -s 0 c]
            out.rotation.e[0][0] = c;
            out.rotation.e[0][2] = s;
            out.rotation.e[2][0] = -s;
            out.rotation.e[2][2] = c;
            return out;
        }
        // [1 0 0; 0 c -s; 0 s c]
        out.rotation.e[1][1] = c;
        out.rotation.e[1][2] = -s;
        out.rotation.e[2][1] = s;
        out.rotation.e[2][2] = c;
        return out;
    }
} // namespace

// The face patch: the tessellated positive-Z face that every face of the sphere draws, turned.
struct SphereGeometry
{
    unsigned long BaseVertex;   // Tessellate's base vertex argument; IMaterial::Submit Start
    unsigned long VertexCount;  // vertices written by Tessellate; Submit Count
    // Sized by Tessellate; the submit context's Indices.
    std::vector<unsigned short> Indices;
    unsigned long IndexCount;   // indices written by Tessellate; Submit IndexSpan

    SphereGeometry()
        : BaseVertex(0)
        , VertexCount(0)
        , IndexCount(0)
    {
    }

    // One index store of Tessellate: the value as a word at Indices[IndexCount], then
    // IndexCount + 1.
    void PushIndex(int value)
    {
        Indices[IndexCount] = (unsigned short)value;
        IndexCount += 1;
    }

    // One vertex store of Tessellate at BaseVertex + VertexCount: position = normal * radius
    // (each product rounded to float), the unit normal, texcoord (s, t) rounded to float.
    // Streams: Position (12 bytes), Normal (12), Tex[0] (8).
    void WriteVertex(RpVertexSrcDesc* desc, float nx, float ny, float nz, float radius, double s,
                     double t)
    {
        const unsigned long vertex = VertexCount + BaseVertex;
        float* position = (float*)(
            (unsigned char*)(desc->Position.Base) + vertex * 0xC);
        position[0] = nx * radius;
        position[1] = ny * radius;
        position[2] = nz * radius;
        float* normal =
            (float*)((unsigned char*)(desc->Normal.Base) + vertex * 0xC);
        normal[0] = nx;
        normal[1] = ny;
        normal[2] = nz;
        float* tex = (float*)((unsigned char*)(desc->Tex[0].Base));
        tex[vertex * 2] = (float)s;
        tex[vertex * 2 + 1] = (float)t;
    }

    // Odd levels insert a shorter row halfway between each pair of full rows. Its vertices form
    // the cell centres for the extra subdivision.
    // Retail: 0x06c2c690
    void Tessellate(float radius, int face, int level, unsigned long baseVertex,
                    unsigned long /*Count*/, RpVertexSrcDesc* desc)
    {
        const float k = (float)(1.0 / std::sqrt(3.0));
        BaseVertex = baseVertex;
        VertexCount = 0;
        IndexCount = 0;

        float corner[4][3];
        for (int row = 0; row < 4; ++row)
        {
            corner[row][0] = k;
            corner[row][1] = k;
            corner[row][2] = k;
        }
        switch (face)
        {
        case 0:
            corner[0][0] *= -1.0f;
            corner[0][1] *= -1.0f;
            corner[1][1] *= -1.0f;
            corner[2][0] *= -1.0f;
            break;
        case 1:
            corner[0][1] *= -1.0f;
            corner[1][1] *= -1.0f;
            corner[1][2] *= -1.0f;
            corner[3][2] *= -1.0f;
            break;
        case 2:
            corner[0][1] *= -1.0f;
            corner[0][2] *= -1.0f;
            corner[1][0] *= -1.0f;
            corner[1][1] *= -1.0f;
            corner[1][2] *= -1.0f;
            corner[2][2] *= -1.0f;
            corner[3][0] *= -1.0f;
            corner[3][2] *= -1.0f;
            break;
        case 3:
            corner[0][0] *= -1.0f;
            corner[0][1] *= -1.0f;
            corner[0][2] *= -1.0f;
            corner[1][0] *= -1.0f;
            corner[1][1] *= -1.0f;
            corner[2][0] *= -1.0f;
            corner[2][2] *= -1.0f;
            corner[3][0] *= -1.0f;
            break;
        case 4:
            corner[0][0] *= -1.0f;
            corner[2][2] *= -1.0f;
            corner[2][0] *= -1.0f;
            corner[3][2] *= -1.0f;
            break;
        case 5:
            corner[0][0] *= -1.0f;
            corner[0][1] *= -1.0f;
            corner[0][2] *= -1.0f;
            corner[1][1] *= -1.0f;
            corner[1][2] *= -1.0f;
            corner[2][0] *= -1.0f;
            corner[2][1] *= -1.0f;
            corner[3][1] *= -1.0f;
            break;
        default:
            break;
        }

        Indices.resize((size_t)(1u << level) * 6);
        const int half = (int)((float)level * 0.5f);
        const int n = 1 << half;
        const float step = (float)(1.0 / (double)n);
        const int width = n + 1;
        double t = 0.0;

        if ((level % 2) != 0)
        {
            const float halfStep = (float)((double)step * 0.5);
            const int rows = width + width - 1;
            for (int row = 0; row < rows; ++row)
            {
                const double oneMinusT = 1.0 - t;
                const float c2X = (float)(corner[2][0] * t);
                const float c2Y = (float)(corner[2][1] * t);
                const float c2Z = (float)(corner[2][2] * t);
                const float c0Y = (float)(corner[0][1] * oneMinusT);
                const float c0Z = (float)(corner[0][2] * oneMinusT);
                const double ax = corner[0][0] * oneMinusT + c2X;
                const float ay = (float)((double)c0Y + c2Y);
                const float az = (float)((double)c0Z + c2Z);
                const double c3X = t * corner[3][0];
                const double c3Y = t * corner[3][1];
                const float c3Z = (float)(t * corner[3][2]);
                const double c1X = corner[1][0] * oneMinusT;
                const float c1Y = (float)(oneMinusT * corner[1][1]);
                const float c1Z = (float)(oneMinusT * corner[1][2]);
                float bx = (float)(c1X + c3X);
                float by = (float)(c1Y + c3Y);
                float bz = (float)((double)c1Z + c3Z);

                const float invA = (float)(
                    1.0 / std::sqrt(ax * ax + (double)az * az +
                                    (double)ay * ay));
                const float anx = (float)(ax * invA);
                const float any = (float)((double)ay * invA);
                const float anz = (float)((double)az * invA);
                const double invB = 1.0 / std::sqrt((double)bz * bz +
                                                    (double)by * by +
                                                    (double)bx * bx);
                bx = (float)(bx * invB);
                by = (float)(by * invB);
                bz = (float)(bz * invB);

                double s = 0.0;
                int columns = width;
                if ((row % 2) != 0)
                {
                    s = halfStep;
                    columns = width - 1;
                }
                for (int column = 0; column < columns; ++column)
                {
                    const double bsX = bx * s;
                    const double bsY = by * s;
                    const float bsZ = (float)(bz * s);
                    const double oneMinusS = 1.0 - s;
                    const float asY = (float)(any * oneMinusS);
                    const float asZ = (float)(anz * oneMinusS);
                    const float px = (float)(anx * oneMinusS + bsX);
                    const double py = asY + bsY;
                    const double pz = (double)asZ + bsZ;
                    const double inv =
                        1.0 / std::sqrt(pz * pz + py * py + (double)px * px);
                    WriteVertex(desc, (float)(px * inv), (float)(py * inv),
                                (float)(pz * inv), radius, s, t);
                    s += step;
                    if (s > 1.0)
                        s = 1.0;
                    VertexCount += 1;
                }
                t += halfStep;
                if (t > 1.0)
                    t = 1.0;
            }

            if (n <= 0)
                return;
            // Per cell of the even rows, four triangles round the odd-row centre M:
            // (A0, A1, M), (A1, C+1, M), (C+1, C, M), (C, A0, M).
            int base = 0;
            for (int outer = n; outer != 0; --outer)
            {
                for (int column = 0; column < n; ++column)
                {
                    const int a0 = base + column;
                    const int a1 = a0 + 1;
                    const int m = base + column + width;
                    const int c = base + column + rows;
                    PushIndex(a0);
                    PushIndex(a1);
                    PushIndex(m);
                    PushIndex(a1);
                    PushIndex(c + 1);
                    PushIndex(m);
                    PushIndex(c + 1);
                    PushIndex(c);
                    PushIndex(m);
                    PushIndex(c);
                    PushIndex(a0);
                    PushIndex(m);
                }
                base += rows;
            }
            return;
        }

        for (int row = 0; row < width; ++row)
        {
            const double oneMinusT = 1.0 - t;
            const float c2X = (float)(corner[2][0] * t);
            const float c2Y = (float)(corner[2][1] * t);
            const float c2Z = (float)(corner[2][2] * t);
            const float c0Y = (float)(corner[0][1] * oneMinusT);
            const float c0Z = (float)(corner[0][2] * oneMinusT);
            const double ax = corner[0][0] * oneMinusT + c2X;
            const float ay = (float)((double)c0Y + c2Y);
            const float az = (float)((double)c0Z + c2Z);
            const double c3X = t * corner[3][0];
            const double c3Y = t * corner[3][1];
            const float c3Z = (float)(t * corner[3][2]);
            const double c1X = corner[1][0] * oneMinusT;
            const float c1Y = (float)(oneMinusT * corner[1][1]);
            const float c1Z = (float)(oneMinusT * corner[1][2]);
            float bx = (float)(c1X + c3X);
            float by = (float)(c1Y + c3Y);
            float bz = (float)((double)c1Z + c3Z);

            // The even branch sums the squares z, y, x and keeps the normalised A.x on the
            // x87 stack.
            const float invA = (float)(
                1.0 / std::sqrt((double)az * az + (double)ay * ay +
                                ax * ax));
            const double anx = ax * invA;
            const float any = (float)((double)ay * invA);
            const float anz = (float)((double)az * invA);
            const double invB = 1.0 / std::sqrt((double)bz * bz +
                                                (double)by * by +
                                                (double)bx * bx);
            bx = (float)(bx * invB);
            by = (float)(by * invB);
            bz = (float)(bz * invB);

            double s = 0.0;
            for (int column = 0; column < width; ++column)
            {
                const double bsX = bx * s;
                const double bsY = by * s;
                const float bsZ = (float)(bz * s);
                const double oneMinusS = 1.0 - s;
                const float asY = (float)(any * oneMinusS);
                const float asZ = (float)(anz * oneMinusS);
                const float px = (float)(anx * oneMinusS + bsX);
                const double py = asY + bsY;
                const double pz = (double)asZ + bsZ;
                const double inv =
                    1.0 / std::sqrt(pz * pz + py * py + (double)px * px);
                WriteVertex(desc, (float)(px * inv), (float)(py * inv),
                            (float)(pz * inv), radius, s, t);
                s += step;
                if (s > 1.0)
                    s = 1.0;
                VertexCount += 1;
            }
            t += step;
            if (t > 1.0)
                t = 1.0;
        }

        if (n <= 0)
            return;
        // Per cell P (row, column) with Q = P + Width below it, two triangles:
        // odd (row + column) -> (P, P+1, Q), (P+1, Q+1, Q); even -> (P, Q+1, Q), (P, P+1, Q+1).
        int base = 0;
        for (int row = 0; row < n; ++row)
        {
            for (int column = 0; column < n; ++column)
            {
                const int p = base + column;
                const int q = width + column + base;
                if (((row + column) % 2) != 0)
                {
                    PushIndex(p);
                    PushIndex(p + 1);
                    PushIndex(q);
                    PushIndex(p + 1);
                    PushIndex(q + 1);
                    PushIndex(q);
                }
                else
                {
                    PushIndex(p);
                    PushIndex(q + 1);
                    PushIndex(q);
                    PushIndex(p);
                    PushIndex(p + 1);
                    PushIndex(q + 1);
                }
            }
            base += width;
        }
    }
};

// Sphere instance with a material-hook facet.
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

        // Returns 1.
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
    // What the draw finds from the camera: the unit direction from the centre to the camera, the
    // inverse distance, the face turned most towards the camera (-1 when none is) and the cube
    // corners, of which the best face's four are turned by the world rotation.
    struct FaceView
    {
        Vector ToCamera;
        float InvDistance;
        int BestFace;
        Vector Corners[SPHERE_CORNER_COUNT];
    };

    CHook m_Hook;
    enum SphereFlag : unsigned long { SPHERE_TESSELLATED = 1, SPHERE_REBUILD_REQUESTED = 2 };
    unsigned long m_Flags;
    // Archetype radius (Set/GetRadius); the tessellation radius.
    float m_Radius;
    CSphereHandle* m_Arch;
    InstanceIndex m_InstID;
    // 1.5f (Set/GetLODDistanceScale); the exe's level_of_detail option writes it. The level does
    // not depend on the distance, so nothing else reads it.
    float m_LODDistanceScale;
    // m_LevelMin: removed, the level does not depend on the distance.
    int m_LevelMax;                 // 9, the tessellation level (Set/GetMaxTessellationLevel)
    // The original has a dword here that Init zeroes; nothing reads it.
    int m_CachedLevel;              // -1, level of the current tessellation (UpdateLevel)
    // References to the archetype's materials: face f draws with m_Materials[f % size], the
    // atmosphere with m_Materials[6].
    std::vector<IMaterial*> m_Materials;
    // The original has a second list here that only the constructor and destructor touch.
    SphereGeometry m_Geometry;      // the face patch every face draws
    RpVertexSrcDesc m_Desc;        // zeroed by the constructor
    // The tessellated vertex streams, sized by UpdateLevel; m_Desc points into them.
    std::vector<Vector> m_Positions;
    std::vector<Vector> m_Normals;
    std::vector<float> m_TexCoords; // two per vertex
    unsigned long m_VertexCount;    // vertices the streams are sized for (UpdateLevel)

public:
    // Ends with Init(nullptr, -1).
    // Retail: 0x06c2b110
    CSphereAnim()
        : m_Hook(this)
        , m_Flags(0)
        , m_Radius(1.0f)
        , m_Arch(nullptr)
        , m_InstID(INVALID_INSTANCE_INDEX)
        , m_LODDistanceScale(1.5f)
        , m_LevelMax(9)
        , m_CachedLevel(-1)
        , m_VertexCount(0)
    {
        std::memset(&m_Desc, 0, sizeof(m_Desc));
        Init(nullptr, (intptr_t)-1);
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
        m_VertexCount = 0;
        m_Positions.clear();
        m_Normals.clear();
        m_TexCoords.clear();
        m_Desc.Position.Base = nullptr;
        m_Desc.Normal.Base = nullptr;
        m_Desc.Tex[0].Base = nullptr;
    }

    // Borrow the archetype and hold a reference to each of its materials.
    // Retail: 0x06c2b230
    void Init(CSphereHandle* arch, InstanceIndex instID)
    {
        Reset();
        m_Arch = arch;
        m_InstID = instID;
        m_Flags = 0;
        m_LODDistanceScale = 1.5f;
        m_CachedLevel = -1;
        m_LevelMax = 9;
        m_VertexCount = 0;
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

    // Refresh the instance's materials from the archetype even after a failed material lookup.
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

    // A seventh material is the atmosphere.
    bool HasAtmosphere() const
    {
        return m_Materials.size() > 6;
    }

    // Always use the finest subdivision level (the original lowers it with distance). Rebuild
    // the face patch when the level changed or a rebuild was requested.
    // Retail: 0x06c2c430
    void UpdateLevel()
    {
        const int level = m_LevelMax;
        if (m_CachedLevel == level && (m_Flags & SPHERE_REBUILD_REQUESTED) == 0)
            return;

        m_CachedLevel = level;
        const int half = (int)((float)level * 0.5f);
        const unsigned long n = 1u << half;
        unsigned long count = (n + 1) * (n + 1);
        if ((level % 2) != 0)
            count += n * n;
        m_VertexCount = count;
        m_Positions.resize(m_VertexCount);
        m_Normals.resize(m_VertexCount);
        m_TexCoords.resize(m_VertexCount * 2);
        m_Desc.Position.Base = reinterpret_cast<const unsigned char*>(m_Positions.data());
        m_Desc.Normal.Base = reinterpret_cast<const unsigned char*>(m_Normals.data());
        m_Desc.Tex[0].Base = reinterpret_cast<const unsigned char*>(m_TexCoords.data());
        m_Desc.SrcCount = 0;
        m_Geometry.Tessellate(m_Radius, 0, level, 0, m_VertexCount, &m_Desc);
        m_Desc.SrcCount = m_Geometry.VertexCount;
        m_Desc.Position.Count = m_Desc.SrcCount;
        m_Desc.Position.Stride = 0xC;
        m_Desc.Position.ByteSize = 0xC;
        m_Desc.Normal.Stride = 0xC;
        m_Desc.Normal.ByteSize = 0xC;
        m_Desc.Tex[0].Stride = 8;
        m_Desc.Tex[0].ByteSize = 8;
        m_Flags = (m_Flags & ~SPHERE_REBUILD_REQUESTED) | SPHERE_TESSELLATED;
        m_Desc.Normal.Count = m_Desc.SrcCount;
        m_Desc.Tex[0].Count = m_Desc.SrcCount;
    }

    // The camera's direction and inverse distance, the face turned most towards the camera, and
    // that face's corners turned by the world rotation.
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
            Vector normal;
            MathEngineCached(g_MathSphere)->TransformMatrix(normal, worldRotation, SPHERE_FACE_NORMALS[face]);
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
            MathEngineCached(g_MathSphere)->TransformMatrix(view.Corners[corner], worldRotation,
                                                            SPHERE_CORNERS[corner]);
        }
        return view;
    }

    // Marks the best face's corners that lie more than the threshold towards the camera; the
    // threshold is limit, at most k. The surface tests in float, the atmosphere in double.
    template <typename Real>
    static void MarkVisibleCorners(const FaceView& view, double limit, bool visible[SPHERE_CORNER_COUNT])
    {
        Real threshold = (Real)limit;
        if (limit > 0.57735026918962573)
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

    // The best face is drawn, and every face with a visible corner.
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

    // Copy the patch vertices into vertex memory; a failed lock gives a listing without a buffer.
    VBListing CopyVerticesToPipeline()
    {
        VertexMemoryLock lock;
        if (g_VBManager->LockVertexMemory(m_Desc.SrcFvf, m_Desc.SrcCount, &lock) >= 0)
        {
            g_VBManager->CopyVertexData(lock.Vertices, lock.Listing.Fvf, &m_Desc, 0, m_Desc.SrcCount);
            g_VBManager->UnlockVertexMemory(&lock);
        }
        else
            lock.Listing.VertexBuffer = nullptr;
        return lock.Listing;
    }

    // Submit the face patch turned onto a face with the face's material. An override draws in its
    // place and the face's material becomes the replaced one.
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
        Transform faceWorld;
        MathEngineCached(g_MathSphere)->MulTransform(faceWorld, *world, SphereFaceRotation(face));
        int state = 1;
        g_Pipeline->GetPipelineState(Render::PIPELINE_STATE_VIEWSPACE_LIGHTS, &state);
        Transform modelview;
        if (state != 0)
        {
            MathEngineCached(g_MathSphere)->MulTransform(modelview, *view, faceWorld);
            g_Pipeline->SetModelview(&modelview);
        }
        else
            g_Pipeline->SetWorld(&faceWorld);
        context.World = &faceWorld;
        if (material != nullptr)
        {
            material->Bind(&context);
            material->Submit(&context, D3DPT_TRIANGLELIST, m_Geometry.BaseVertex, m_Geometry.VertexCount, 0,
                             m_Geometry.IndexCount, 0);
            material->Teardown(&context);
        }
        context.World = nullptr;
    }

    // The atmosphere material over the faces its own visibility test (in double, against the
    // scaled radius) passes. The face transform reaches the material only through the context.
    void SubmitAtmosphere(const FaceView& view, const Transform* world, MaterialSubmitContext& context)
    {
        IMaterial* atmosphere = m_Materials[6];
        if (atmosphere == nullptr)
            return;
        const float scaledRadius = m_Arch->Scale() * m_Arch->Radius();
        bool visible[SPHERE_CORNER_COUNT] = {};
        MarkVisibleCorners<double>(view, (double)view.InvDistance * scaledRadius, visible);
        context.ReplacedMaterial = nullptr;
        context.MaterialContext = g_Engine;
        for (int face = 0; face < SPHERE_FACE_COUNT; ++face)
        {
            if (!FaceDrawn(face, view.BestFace, visible))
                continue;
            Transform faceWorld;
            MathEngineCached(g_MathSphere)->MulTransform(faceWorld, *world, SphereFaceRotation(face));
            context.World = &faceWorld;
            atmosphere->Bind(&context);
            atmosphere->Submit(&context, D3DPT_TRIANGLELIST, m_Geometry.BaseVertex, m_Geometry.VertexCount, 0,
                               m_Geometry.IndexCount, 0);
            atmosphere->Teardown(&context);
        }
        context.World = nullptr;
    }

    // Draw the face turned most towards the camera and its neighbours with a visible corner, then
    // the atmosphere. A material override replaces every face material and suppresses the
    // atmosphere. A sphere without material slots (no "Sides") is not drawn.
    bool Draw(ICamera* camera, IMaterial* override)
    {
        if (m_Arch == nullptr || m_InstID == INVALID_INSTANCE_INDEX || m_Materials.empty())
            return false;
        const Transform* view = camera->GetViewTransform();
        const Transform* world =
            static_cast<const Transform*>(g_Engine->GetInstanceTransform(m_InstID));
        const FaceView faces = ViewOf(camera, world);
        // A camera at the centre (or a transform that is not a number) faces no face.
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

    // No AddRef; *out is left untouched on a miss.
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
        return (Genresult)-1;
    }

    // Returns 1 -- the plugin's instance map owns the object.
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

    // Retail: 0x06c2c2d0
    int DACOM_API NoOp05(void* /*param1*/) override
    {
        return 0;
    }

    // Retail: 0x06c2c2d0
    int DACOM_API NoOp06(void* /*param1*/) override
    {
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

    // Schedule a rebuild on the next draw even though the result is -1.
    // Retail: 0x06c2c360
    int DACOM_API RequestRebuild(void* /*param1*/) override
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

    // An index outside the materials fails (-1).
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

    // A valid empty slot succeeds with null. The caller releases any returned material.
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
    int DACOM_API QueryMeshInstance(InstanceIndex instID, void* /*Handle*/, const char* iid, void** out) override
    {
        CSphereAnim* anim = FindInstance(instID);
        if (anim == nullptr)
            return -1;
        return (anim->QueryInterface(iid, out) >= 0) ? 0 : -1;
    }

    // At refcount 0 only the map nodes are erased and the plugin freed; the instances in the
    // map are not released or freed, and nothing is reported.
    // Set the scaled bounds before checking for another LOD that already owns this instance.
    int DACOM_API CreateMeshInstance(InstanceIndex instID, void* handle) override
    {
        if (!IsValidHandle(handle))
            return 0;
        CSphereHandle* sphere = static_cast<CSphereHandle*>(handle);
        CSphereAnim* anim = new (std::nothrow) CSphereAnim();
        if (anim == nullptr)
            return 0;
        anim->Init(sphere, instID);
        // Radius < 0.0f (unordered included) -> extent = Radius, else Scale * Radius.
        Vector center = {0.0f, 0.0f, 0.0f};
        float extent = sphere->Radius();
        if (0.0f <= sphere->Radius())
            extent = sphere->Scale() * sphere->Radius();
        g_Engine->SetInstanceExtent(instID, INSTANCE_EXTENT_SELF, extent, &center);
        // An instID already mapped (a model whose LOD levels name the sphere plugin twice) keeps
        // its old instance, and the new one is freed.
        if (AddInstance(instID, anim) != anim)
            delete anim;
        return 1;
    }

    int DACOM_API Claim(IFileSystem* file) override
    {
        CSphereHandle* handle = new (std::nothrow) CSphereHandle();
        if (handle == nullptr)
            return -1;
        if (handle->Load(file, g_MaterialLibrary) >= 0)
            return (int)((intptr_t)handle);
        delete handle;
        return -1;
    }

    // Deletes the archetype; there is no reference count. Returns 0.
    // Retail: 0x06c29b90
    int DACOM_API DestroyHandle(void* handle) override
    {
        if (!IsValidHandle(handle))
            return 0;
        delete static_cast<CSphereHandle*>(handle);
        return 0;
    }

    // The archetype reports zero geometry. Tessellation belongs to the instance.
    int DACOM_API QueryGeometry(void* handle, int /*Lod*/, void* queryMode, void* flags,
                                void* /*param5*/, int* out, void* /*param7*/) override
    {
        if (!IsValidHandle(handle))
            return 0;
        const int mode = (int)((intptr_t)queryMode);
        const unsigned long flagBits = (unsigned long)((uintptr_t)flags);
        if (!QueryGeometryCanWrite(mode, flagBits, out))
            return 0;
        *out = 0;
        return 1;
    }

    // Include the atmosphere scale. A negative or unordered radius gives an empty box.
    int DACOM_API GetBounds(void* handle, float /*Lod*/, float* out) override
    {
        if (!IsValidHandle(handle))
            return 0;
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
        return 1;
    }

    // Zeroes the three floats.
    // Retail: 0x06c29f40
    int DACOM_API GetCentroid(void* handle, float /*Lod*/, void* out) override
    {
        if (!IsValidHandle(handle))
            return 0;
        Vector* centerOut = static_cast<Vector*>(out);
        centerOut->z = 0.0f;
        centerOut->y = 0.0f;
        centerOut->x = 0.0f;
        return 1;
    }

    // The sphere draws at its instance transform; the extra transform is not used.
    int DACOM_API RenderInstance(ICamera* camera, void* /*Handle*/, InstanceIndex inst, unsigned long /*Flags*/,
                                 const Transform* /*xform*/, void* extra) override
    {
        CSphereAnim* anim = FindInstance(inst);
        if (anim == nullptr)
            return 0;
        return anim->Draw(camera, static_cast<IMaterial*>(extra)) ? 1 : 0;
    }

    // The sphere plugin binds nothing.
    // Retail: 0x06c29ff0
    int DACOM_API BindMeshInstance(InstanceIndex /*Inst*/, void* /*Handle*/) override
    {
        return -1;
    }
};

// Only a 0x10 creation descriptor whose name matches the factory's (else *out = 0, -3); then
// the plugin is created and the descriptor's Parent and Engine must be set, else -2.
// Retail: 0x06c2a3d0
Genresult DACOM_API CSphereMeshFactory::CreateInstance(ComponentDesc* desc, void** out)
{
    if (desc->Size != 0x10 || std::strcmp(desc->InterfaceName, Name) != 0)
    {
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }
    RenderPluginDesc* extended = static_cast<RenderPluginDesc*>(desc);
    CSphereMeshPlugin* plugin = new (std::nothrow) CSphereMeshPlugin();
    if (plugin == nullptr)
    {
        *out = nullptr;
        return GR_OUT_OF_MEMORY;
    }
    Genresult result = GR_OK;
    if (extended->Parent == nullptr || extended->Engine == nullptr)
        result = GR_INVALID_PARMS;
    if (result != GR_OK)
    {
        delete plugin;
        *out = nullptr;
        return result;
    }
    *out = static_cast<IRenderComponent*>(plugin);
    return result;
}
