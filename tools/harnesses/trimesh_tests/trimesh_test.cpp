// trimesh_test.exe: loads TriMesh .3db files through RendComp's TriMesh plugin and logs every
// face group through IMeshRead: the stream descriptors, the stream bytes, the corner indices of each
// channel and the edge arrays. Then it runs edit cycles on each mesh (strided and packed stream
// writes, reordered corner indices, added and removed channels, the compaction of CloseFaceGroup)
// and a clone, and logs the mesh after each.
//
// Usage: trimesh_test.exe <bin folder> <log file> <.3db file> [<.3db file> ...]
//        trimesh_test.exe <bin folder> <log file> --index-start <VMesh .3db file>
//        trimesh_test.exe <bin folder> <log file> --editor <TriMesh .3db file>
//
// The editor test also loads EngBase.dll to create a TriMesh instance. All tests
// run without a render pipeline or material library.

#include "DACOM/DACOM.h"
#include "DACOM/IIDs.h"
#include "EngBase/EngBase.h"
#include "Decomp/PluginBuild.h"
#include "ReadFile/ReadFile.h"
#include "Render/IMesh.h"
#include "RendComp/RendComp.h"
#include "TriMeshArch.h"

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <string>
#include <vector>

namespace
{
    // D3DPRIMITIVETYPE values of GetFaceGroupPrimitiveType and AddFaceGroup.
    const unsigned long PRIMITIVE_TRIANGLE_LIST = 4;

    FILE* s_Log = nullptr;

    void Log(const char* format, ...)
    {
        va_list args;
        va_start(args, format);
        std::vfprintf(s_Log, format, args);
        va_end(args);
    }

    // DACOM's log hook: every message the modules send, one line each. The runner removes the
    // source locations, which move with every edit of the module.
    void __cdecl CaptureFdump(int severity, const char* format, ...)
    {
        char text[2048];
        va_list args;
        va_start(args, format);
        std::vsnprintf(text, sizeof(text), format, args);
        va_end(args);
        text[sizeof(text) - 1] = '\0';
        size_t length = std::strlen(text);
        while (length > 0 && (text[length - 1] == '\n' || text[length - 1] == '\r'))
        {
            text[--length] = '\0';
        }
        Log("fdump %d: %s\n", severity, text);
    }

    // A component that answers nothing: the parent and engine the plugin descriptor must name.
    class CStubComponent : public IDAComponent
    {
    public:
        Genresult DACOM_API QueryInterface(const char* /*iid*/, void** out) override
        {
            *out = nullptr;
            return GR_INTERFACE_UNSUPPORTED;
        }
        unsigned long DACOM_API AddRef() override
        {
            return 1;
        }
        unsigned long DACOM_API Release() override
        {
            return 1;
        }
    };

    // RendComp's plugin creation descriptor (RenderPluginDesc).
    struct PluginDesc : ComponentDesc
    {
        IDAComponent* Parent;
        IDAComponent* Engine;
    };

    typedef ICOManager*(__cdecl* AcquireFn)();
    typedef void(__cdecl* FdumpFn)(int flags, const char* format, ...);

    ICOManager* StartDacom(const std::string& binFolder, bool editor)
    {
        SetDllDirectoryA(binFolder.c_str());
        HMODULE dacom = LoadLibraryA((binFolder + "\\dacom.dll").c_str());
        if (dacom == nullptr)
        {
            return nullptr;
        }
        AcquireFn acquire = reinterpret_cast<AcquireFn>(GetProcAddress(dacom, "DACOM_Acquire"));
        FdumpFn* fdump = reinterpret_cast<FdumpFn*>(GetProcAddress(dacom, "g_Fdump"));
        if (acquire == nullptr || fdump == nullptr)
        {
            return nullptr;
        }
        ICOManager* manager = acquire();
        if (manager == nullptr)
        {
            return nullptr;
        }
        *fdump = &CaptureFdump;
        std::string ini = "[DACOM]\r\nIgnoreDACOMEnv = true\r\nDllPath = " + binFolder +
                          "\r\n[Libraries]\r\nReadFile.dll\r\nRendComp.dll\r\n";
        if (editor)
            ini += "EngBase.dll\r\n[Engine]\r\nRenderManager\r\n[RenderManager]\r\nTriMesh\r\n";
        manager->SetINIConfig(ini.c_str(), 2);
        return manager;
    }

    // Give the TriMesh plugin a live engine for the instance extent call.
    IEngine* StartEngine(ICOManager* manager, IDAComponent* parent)
    {
        ComponentDesc desc = {sizeof(ComponentDesc), "Engine"};
        void* created = nullptr;
        if (manager->CreateInstance(&desc, &created) < 0 || created == nullptr)
            return nullptr;
        IEngine* engine = static_cast<IEngine*>(created);
        void* renderer = nullptr;
        if (engine->LoadEngineComponents(parent) < 0 ||
            engine->QueryInterface(IID_IRenderer2, &renderer) < 0 || renderer == nullptr)
        {
            engine->Release();
            return nullptr;
        }
        static_cast<IRenderer2*>(renderer)->Release();
        return engine;
    }

    struct ChannelName
    {
        MeshChannel Bit;
        const char* Name;
    };

    const ChannelName VERTEX_CHANNELS[] = {
        {MESH_CHANNEL_POSITION, "position"}, {MESH_CHANNEL_NORMAL, "normal"},
        {MESH_CHANNEL_TEX0, "tex0"},         {MESH_CHANNEL_TEX1, "tex1"},
        {MESH_CHANNEL_DIFFUSE, "diffuse"},   {MESH_CHANNEL_EXTRA0, "extra0"},
        {MESH_CHANNEL_EXTRA1, "extra1"},     {MESH_CHANNEL_EXTRA2, "extra2"},
        {MESH_CHANNEL_EXTRA3, "extra3"},
    };

    void LogBytes(const unsigned char* bytes, unsigned long count)
    {
        for (unsigned long index = 0; index < count; ++index)
        {
            Log("%02x", bytes[index]);
        }
    }

    // The stream of one channel as GetFaceGroupData describes it. A TriMesh stream holds
    // count * elementSize bytes, so an element that the stride places beyond them is not read.
    void LogStream(IMeshRead* mesh, const ChannelName& channel)
    {
        MeshStreamView stream;
        const int result = mesh->GetFaceGroupData(channel.Bit, &stream);
        if (result != 0)
        {
            Log("    %s: GetFaceGroupData %d\n", channel.Name, result);
            return;
        }
        const unsigned long strideBytes = stream.Stride;
        const unsigned long sizeBytes = stream.ElementSize;
        const unsigned long elements = stream.Count;
        Log("    %s: stride %lu size %lu count %lu data %s\n", channel.Name, strideBytes, sizeBytes,
            elements, stream.Data != nullptr ? "set" : "null");
        if (stream.Data == nullptr)
        {
            return;
        }
        const unsigned long available = elements * sizeBytes;
        for (unsigned long index = 0; index < elements; ++index)
        {
            const unsigned long offset = index * strideBytes;
            Log("      [%lu] ", index);
            if (offset + sizeBytes > available)
            {
                Log("beyond the data\n");
                continue;
            }
            LogBytes(stream.Element(index), sizeBytes);
            Log("\n");
        }
    }

    void LogShorts(const char* label, const unsigned short* values, unsigned long count)
    {
        Log("    %s (%lu):", label, count);
        for (unsigned long index = 0; index < count; ++index)
        {
            Log(" %u", (unsigned int)values[index]);
        }
        Log("\n");
    }

    // The corner indices of every present vertex channel, through a lock of all of them.
    void LogCornerIndices(IMeshRead* mesh)
    {
        unsigned long mask = 0;
        for (const ChannelName& channel : VERTEX_CHANNELS)
        {
            MeshStreamView stream;
            if (mesh->GetFaceGroupData(channel.Bit, &stream) == 0 &&
                stream.Data != nullptr && mesh->LockFaceGroupChannels(channel.Bit) == 0)
            {
                mask |= channel.Bit;
                mesh->UnlockFaceGroupChannels();
            }
        }
        Log("    lockable channels 0x%lx\n", mask);
        if (mask == 0)
        {
            return;
        }
        const int lockResult = mesh->LockFaceGroupChannels(mask);
        Log("    LockFaceGroupChannels %d\n", lockResult);
        for (const ChannelName& channel : VERTEX_CHANNELS)
        {
            if ((mask & channel.Bit) == 0)
            {
                continue;
            }
            MeshIndexView indices;
            if (mesh->GetFaceGroupIndices(channel.Bit, &indices) == 0 && indices.Data != nullptr)
            {
                LogShorts(channel.Name, indices.Data, indices.Count);
            }
        }
        mesh->UnlockFaceGroupChannels();
    }

    void LogGroup(IMeshRead* mesh, int group)
    {
        const int openResult = mesh->OpenFaceGroup(group);
        Log("  group %d: OpenFaceGroup %d\n", group, openResult);
        if (openResult != 0)
        {
            return;
        }
        unsigned int type = 0;
        mesh->GetFaceGroupPrimitiveType(&type);
        unsigned long indexCount = 0;
        unsigned long edgeCount = 0;
        mesh->GetFaceGroupIndexCount(MESH_INDICES_FACE, &indexCount);
        mesh->GetFaceGroupIndexCount(MESH_INDICES_EDGE, &edgeCount);
        Log("    type %u indices %lu edges %lu\n", type, indexCount, edgeCount);
        for (const ChannelName& channel : VERTEX_CHANNELS)
        {
            LogStream(mesh, channel);
        }
        MeshIndexView edges;
        if (mesh->GetFaceGroupIndices(MESH_CHANNEL_EDGE_INDICES, &edges) == 0 && edges.Data != nullptr)
        {
            LogShorts("edge indices", edges.Data, edges.Count);
        }
        MeshStreamView angles;
        if (mesh->GetFaceGroupData(MESH_CHANNEL_EDGE_ANGLES, &angles) == 0 && angles.Data != nullptr)
        {
            Log("    edge angles (%lu): ", angles.Count);
            LogBytes(angles.Data, angles.Count * sizeof(float));
            Log("\n");
        }
        LogCornerIndices(mesh);
        mesh->CloseFaceGroup();
    }

    void LogMesh(IMeshRead* mesh, const char* label)
    {
        int groups = 0;
        mesh->GetFaceGroupCount(&groups);
        Log("mesh %s: %d groups\n", label, groups);
        for (int group = 0; group < groups; ++group)
        {
            LogGroup(mesh, group);
        }
    }

    // The elements of a channel's stream, packed (count * size bytes).
    std::vector<unsigned char> ReadStream(IMeshRead* mesh, MeshChannel channel, unsigned long* size,
                                          unsigned long* count)
    {
        MeshStreamView stream;
        std::vector<unsigned char> bytes;
        *size = 0;
        *count = 0;
        if (mesh->GetFaceGroupData(channel, &stream) != 0 || stream.Data == nullptr)
        {
            return bytes;
        }
        *size = stream.ElementSize;
        *count = stream.Count;
        // As LogStream: an element that the stride places beyond count * size bytes reads as zeros.
        const unsigned long strideBytes = stream.Stride;
        const unsigned long available = *count * *size;
        bytes.assign(available, 0);
        for (unsigned long index = 0; index < *count; ++index)
        {
            const unsigned long offset = index * strideBytes;
            if (offset + *size <= available)
            {
                std::memcpy(&bytes[index * *size], stream.Element(index), *size);
            }
        }
        return bytes;
    }

    // The values of a channel's stream rewritten with every float increased by delta, passed at
    // srcStride bytes per element.
    int WriteShifted(IMeshEdit* mesh, MeshChannel channel, float delta, unsigned long srcStride)
    {
        unsigned long size = 0;
        unsigned long count = 0;
        std::vector<unsigned char> packed = ReadStream(mesh, channel, &size, &count);
        if (count == 0)
        {
            return -100;
        }
        std::vector<unsigned char> source(srcStride * count, 0xCD);
        for (unsigned long index = 0; index < count; ++index)
        {
            float values[8] = {};
            std::memcpy(values, &packed[index * size], size);
            for (unsigned long component = 0; component < size / 4; ++component)
            {
                values[component] += delta;
            }
            std::memcpy(&source[index * srcStride], values, size);
        }
        return mesh->SetFaceGroupData(channel, {source.data(), srcStride, size, count});
    }

    bool HasNoFaceIndices(IMeshRead* mesh)
    {
        unsigned long count = 0;
        return mesh->GetFaceGroupIndexCount(MESH_INDICES_FACE, &count) == 0 && count == 0;
    }

    // Set the corner indices of a channel: value(corner) for every corner.
    template <typename Value>
    int SetCornerIndices(IMeshEdit* mesh, MeshChannel channel, Value value)
    {
        const int lockResult = mesh->LockFaceGroupChannels(channel);
        if (lockResult != 0)
        {
            return lockResult;
        }
        MeshIndexView indices = {};
        mesh->GetFaceGroupIndices(channel, &indices);
        const unsigned long corners = indices.Count;
        std::vector<unsigned short> values(corners);
        const unsigned short* current = indices.Data;
        for (unsigned long corner = 0; corner < corners; ++corner)
        {
            values[corner] = value(corner, current, corners);
        }
        const int setResult = mesh->SetFaceGroupIndices(channel, values.data(), (int)corners);
        mesh->UnlockFaceGroupChannels();
        return setResult;
    }

    // Edit cycle 1 on group 0: the strided write (12-byte source elements for 8-byte texture
    // coordinates), logged while the group is open; a packed rewrite; the texture corner
    // indices reversed per vertex; a new diffuse channel with three colours; a new extra
    // channel. CloseFaceGroup compacts the streams.
    void EditCycleOne(IMeshEdit* mesh)
    {
        Log("edit 1: OpenFaceGroup %d\n", mesh->OpenFaceGroupForEdit(0));
        Log("  strided tex0 write %d\n", WriteShifted(mesh, MESH_CHANNEL_TEX0, 0.5f, 12));
        LogStream(mesh, VERTEX_CHANNELS[2]);
        Log("  packed tex0 write %d\n", WriteShifted(mesh, MESH_CHANNEL_TEX0, 0.25f, 8));
        LogStream(mesh, VERTEX_CHANNELS[2]);
        Log("  packed normal write %d\n", WriteShifted(mesh, MESH_CHANNEL_NORMAL, 0.0f, 12));

        unsigned long texSize = 0;
        unsigned long texCount = 0;
        ReadStream(mesh, MESH_CHANNEL_TEX0, &texSize, &texCount);
        Log("  tex0 corner indices reversed %d\n",
            SetCornerIndices(mesh, MESH_CHANNEL_TEX0,
                             [texCount](unsigned long corner, const unsigned short* current, unsigned long /*corners*/) {
                                 return (unsigned short)(texCount - 1 - current[corner] % texCount);
                             }));

        Log("  AddFaceGroupChannels(diffuse) %d\n", mesh->AddFaceGroupChannels(MESH_CHANNEL_DIFFUSE));
        const unsigned long colours[3] = {0xFF102030, 0x80405060, 0x40708090};
        Log("  diffuse write %d\n",
            mesh->SetFaceGroupData(MESH_CHANNEL_DIFFUSE,
                                   {colours, sizeof(*colours), sizeof(*colours), std::size(colours)}));
        Log("  diffuse corner indices %d\n",
            SetCornerIndices(mesh, MESH_CHANNEL_DIFFUSE,
                             [](unsigned long corner, const unsigned short* /*current*/, unsigned long /*corners*/) {
                                 return (unsigned short)(corner % 3);
                             }));

        Log("  AddFaceGroupChannels(extra0) %d\n", mesh->AddFaceGroupChannels(MESH_CHANNEL_EXTRA0));
        const float extra[2] = {1.5f, -2.25f};
        Log("  extra0 write %d\n",
            mesh->SetFaceGroupData(MESH_CHANNEL_EXTRA0,
                                   {extra, sizeof(*extra), sizeof(*extra), std::size(extra)}));
        Log("  extra0 corner indices %d\n",
            SetCornerIndices(mesh, MESH_CHANNEL_EXTRA0,
                             [](unsigned long corner, const unsigned short* /*current*/, unsigned long /*corners*/) {
                                 return (unsigned short)(corner & 1);
                             }));
        Log("  AddFaceGroupChannels(edge indices) %d\n", mesh->AddFaceGroupChannels(MESH_CHANNEL_EDGE_INDICES));
        Log("  CloseFaceGroup %d\n", mesh->CloseFaceGroup());
    }

    // Edit cycle 2 on group 0: the added channels removed again, positions moved by 1.
    void EditCycleTwo(IMeshEdit* mesh)
    {
        Log("edit 2: OpenFaceGroup %d\n", mesh->OpenFaceGroupForEdit(0));
        Log("  RemoveFaceGroupChannels(diffuse | extra0) %d\n",
            mesh->RemoveFaceGroupChannels(MESH_CHANNEL_DIFFUSE | MESH_CHANNEL_EXTRA0));
        Log("  position write %d\n", WriteShifted(mesh, MESH_CHANNEL_POSITION, 1.0f, 12));
        Log("  CloseFaceGroup %d\n", mesh->CloseFaceGroup());
    }

    // Edit cycle 3 on the last group of a mesh with several: its texture coordinates rewritten
    // packed while the others still share the archetype's streams.
    void EditCycleLastGroup(IMeshEdit* mesh)
    {
        int groups = 0;
        mesh->GetFaceGroupCount(&groups);
        if (groups < 2)
        {
            Log("edit 3: skipped, %d group\n", groups);
            return;
        }
        Log("edit 3: OpenFaceGroup %d\n", mesh->OpenFaceGroupForEdit(groups - 1));
        Log("  packed tex0 write %d\n", WriteShifted(mesh, MESH_CHANNEL_TEX0, 0.125f, 8));
        Log("  CloseFaceGroup %d\n", mesh->CloseFaceGroup());
    }

    // A group added and removed again; the operations a read-mode group refuses.
    void EditCycleGroups(IMeshEdit* mesh)
    {
        Log("groups: AddFaceGroup %d\n", mesh->AddFaceGroup(PRIMITIVE_TRIANGLE_LIST));
        int groups = 0;
        mesh->GetFaceGroupCount(&groups);
        Log("  count %d\n", groups);
        Log("  RemoveFaceGroup %d\n", mesh->RemoveFaceGroup(groups - 1));
        mesh->GetFaceGroupCount(&groups);
        Log("  count %d\n", groups);
        Log("read mode: OpenFaceGroup %d\n", mesh->OpenFaceGroup(0));
        Log("  SetFaceGroupData %d\n", WriteShifted(mesh, MESH_CHANNEL_TEX0, 1.0f, 8));
        Log("  AddFaceGroupChannels %d\n", mesh->AddFaceGroupChannels(MESH_CHANNEL_DIFFUSE));
        Log("  RemoveFaceGroupChannels %d\n", mesh->RemoveFaceGroupChannels(MESH_CHANNEL_TEX0));
        Log("  CloseFaceGroup %d\n", mesh->CloseFaceGroup());
    }

    IMeshEdit* QueryEditor(IRenderComponent* plugin, void* handle)
    {
        void* editor = nullptr;
        if (plugin->QueryHandle(handle, IID_IMeshEdit, &editor) < 0)
            return nullptr;
        return static_cast<IMeshEdit*>(editor);
    }

    // The old table includes edits and a different method order.
    const char OLD_MESH_IID[] = "1.11_IMesh";

    // A VMesh instance queries the shared part directly, without an animation object.
    bool CheckPartQueries(IRenderComponent* plugin, void* handle, IMeshRead* mesh)
    {
        void* read = nullptr;
        void* missing = nullptr;
        const bool passed =
            plugin->QueryHandle(handle, IID_IMeshEdit, &missing) < 0 &&
            plugin->QueryHandle(handle, OLD_MESH_IID, &missing) < 0 &&
            mesh->QueryInterface(IID_IMeshEdit, &missing) < 0 &&
            plugin->QueryMeshInstance(INVALID_INSTANCE_INDEX, handle, IID_IMeshEdit, &missing) < 0 &&
            plugin->QueryMeshInstance(INVALID_INSTANCE_INDEX, handle, OLD_MESH_IID, &missing) < 0 &&
            plugin->QueryMeshInstance(INVALID_INSTANCE_INDEX, handle, IID_IMeshRead, &read) == GR_OK &&
            read == mesh;
        if (read != nullptr)
            static_cast<IMeshRead*>(read)->Release();
        Log("VMesh handle and instance queries %s\n", passed ? "passed" : "failed");
        return passed;
    }

    bool CheckIndices(const char* label, const unsigned short* actual, unsigned long count,
                      const unsigned short* expected, unsigned long expectedCount)
    {
        if (actual != nullptr && count == expectedCount &&
            std::memcmp(actual, expected, count * sizeof(*actual)) == 0)
        {
            Log("%s matched %lu indices\n", label, count);
            return true;
        }
        Log("%s failed\n", label);
        LogShorts("expected", expected, expectedCount);
        if (actual != nullptr && count == expectedCount)
            LogShorts("actual", actual, count);
        else
            Log("    %lu indices, data %s\n", count, actual != nullptr ? "set" : "null");
        return false;
    }

    // The part skips a six-index group. Its next group starts six indices into the part.
    int CheckIndexStart(IMeshRead* mesh, IRenderableMesh* renderable)
    {
        const unsigned short expected[] = {0, 3, 4, 0, 4, 5, 0, 5, 6};
        const int total = (int)std::size(expected);
        int groupCount = 0;
        int indexCount = 0;
        if (mesh->GetFaceGroupCount(&groupCount) != 0 || groupCount != 2 ||
            renderable->GetIndexCount(&indexCount) != 0 || indexCount != total)
        {
            Log("expected 2 groups and %d indices, got %d and %d\n", total, groupCount, indexCount);
            return 2;
        }

        bool passed = true;
        for (int group = 0; group < groupCount; ++group)
        {
            if (mesh->OpenFaceGroup(group) != 0)
            {
                Log("cannot open VMesh group %d\n", group);
                return 2;
            }
            const float last[] = {-1.0f, -1.0f, 0.0f};
            const float normal[] = {0.0f, 0.0f, 1.0f};
            MeshStreamView stream;
            MeshStreamView normals;
            if (mesh->OpenFaceGroupChannels(MESH_CHANNEL_EDGE_INDICES | MESH_CHANNEL_EDGE_ANGLES) != GR_NOT_FOUND ||
                mesh->GetFaceGroupData(MESH_CHANNEL_POSITION, &stream) != 0 || stream.Data == nullptr ||
                stream.Stride != sizeof(last) + sizeof(normal) || stream.ElementSize != sizeof(last) ||
                stream.Count != 7 || std::memcmp(stream.Element(6), last, sizeof(last)) != 0 ||
                mesh->GetFaceGroupData(MESH_CHANNEL_NORMAL, &normals) != 0 || normals.Data == nullptr ||
                normals.Stride != stream.Stride || normals.ElementSize != sizeof(normal) ||
                normals.Count != stream.Count || std::memcmp(normals.Element(6), normal, sizeof(normal)) != 0)
            {
                Log("VMesh group %d returned unexpected channels or positions\n", group);
                passed = false;
            }
            MeshIndexView indices;
            if (mesh->GetFaceGroupIndices(MESH_CHANNEL_POSITION, &indices) != 0)
            {
                Log("GetFaceGroupIndices failed on group %d\n", group);
                passed = false;
            }
            else if (!CheckIndices(group == 0 ? "GetFaceGroupIndices(0)" : "GetFaceGroupIndices(1)",
                                   indices.Data, indices.Count,
                                   group == 0 ? expected : expected + 6, group == 0 ? 6 : 3))
                passed = false;
            mesh->CloseFaceGroup();
        }

        unsigned short copy[total] = {};
        unsigned short* dest = copy;
        if (renderable->CopyIndices(&dest, total) != 0)
        {
            Log("CopyIndices failed\n");
            return 1;
        }
        if (!CheckIndices("CopyIndices", copy, total, expected, total))
            passed = false;
        return passed ? 0 : 1;
    }

    // Keep this one library load for the lifetime of the test process. Unloading the last
    // mesh destroys GPU buffers through a render pipeline that the offline test does not have.
    bool LoadVMeshLibrary(ICOManager* manager, IFileSystem* file)
    {
        AggregatedComponentDesc desc = {};
        desc.Size = sizeof(desc);
        desc.InterfaceName = NAME_VMESH_LIBRARY;
        IAggregateComponent* aggregate = nullptr;
        if (manager->CreateInstance(&desc, (void**)&aggregate) < 0 || aggregate == nullptr)
            return false;
        IVMeshLibrary* library = nullptr;
        if (aggregate->Initialize() >= 0)
            aggregate->QueryInterface(IID_IVMeshLibrary, (void**)&library);
        aggregate->Release();
        if (library == nullptr)
            return false;
        void* loaded = library->Load(file, -1);
        library->Release();
        return loaded != nullptr;
    }

    int TestIndexStart(ICOManager* manager, IRenderComponent* plugin, const char* path)
    {
        FileSystemDesc desc;
        desc.Init(path, "FileSystem");
        IFileSystem* file = nullptr;
        if (manager->CreateInstance(&desc, (void**)&file) < 0 || file == nullptr)
        {
            Log("cannot open %s\n", path);
            return 2;
        }
        void* handle = LoadVMeshLibrary(manager, file) ? plugin->Claim(file) : nullptr;
        file->Release();
        if (handle == nullptr)
        {
            Log("cannot load VMesh library and part\n");
            return 2;
        }
        void* read = nullptr;
        plugin->QueryHandle(handle, IID_IMeshRead, &read);
        IMeshRead* mesh = static_cast<IMeshRead*>(read);
        IRenderableMesh* renderable = nullptr;
        plugin->QueryHandle(handle, IID_IRenderableMesh, (void**)&renderable);
        int result = 2;
        if (mesh != nullptr && renderable != nullptr)
            result = CheckPartQueries(plugin, handle, mesh) ? CheckIndexStart(mesh, renderable) : 1;
        else
            Log("missing IMeshRead or IRenderableMesh\n");
        if (renderable != nullptr)
            renderable->Release();
        if (mesh != nullptr)
            mesh->Release();
        plugin->DestroyHandle(handle);
        return result;
    }

    bool CheckReset(IMeshEdit* mesh)
    {
        int count = 0;
        if (mesh->GetFaceGroupCount(&count) != 0 || count == 0 || mesh->ResetMesh() != 0 ||
            mesh->GetFaceGroupCount(&count) != 0 || count != 0)
        {
            Log("ResetMesh did not empty a populated mesh\n");
            return false;
        }
        const int added = mesh->AddFaceGroup(PRIMITIVE_TRIANGLE_LIST);
        if (added != 0 || mesh->GetFaceGroupCount(&count) != 0 || count != 1)
        {
            Log("AddFaceGroup after ResetMesh returned %d, expected one group\n", added);
            return false;
        }
        Log("ResetMesh allowed a new first group\n");
        return true;
    }

    std::vector<unsigned char> FirstPositions(IMeshRead* mesh)
    {
        if (mesh->OpenFaceGroup(0) != 0)
            return {};
        unsigned long size = 0;
        unsigned long count = 0;
        auto data = ReadStream(mesh, MESH_CHANNEL_POSITION, &size, &count);
        mesh->CloseFaceGroup();
        return data;
    }

    bool CheckNewGroup(IMeshEdit* mesh, const CTriMeshArch* arch)
    {
        const auto original = FirstPositions(mesh);
        const auto& groups = arch->GetGroups();
        int group = 0;
        if (original.empty() || mesh->GetFaceGroupCount(&group) != 0 || group == 0 ||
            groups.size() != (size_t)group || groups.front() == nullptr)
        {
            Log("missing original group or positions\n");
            return false;
        }
        const auto* first = groups.front().get();
        const auto* vertices = first->Vertices;
        if (mesh->AddFaceGroup(PRIMITIVE_TRIANGLE_LIST) != 0)
        {
            Log("cannot append a group to the loaded mesh\n");
            return false;
        }
        // Check the storage before invoking any method that needs the vertex descriptor.
        if (groups.size() != (size_t)group + 1 || groups.back() == nullptr)
        {
            Log("group %d missing from the archetype after append\n", group);
            return false;
        }
        if (groups.back()->Vertices == nullptr)
        {
            Log("new group %d has no vertex descriptor, skipped channel edit\n", group);
            return false;
        }

        if (groups.back()->Vertices == vertices)
        {
            Log("new group %d shares the first group's vertices before editing\n", group);
            return false;
        }

        // A position pool can be filled before there are any triangle corners.
        float positions[][3] = {{0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}};
        if (mesh->OpenFaceGroupForEdit(group) != 0 || !HasNoFaceIndices(mesh) ||
            mesh->AddFaceGroupChannels(MESH_CHANNEL_POSITION) != 0 ||
            mesh->SetFaceGroupData(MESH_CHANNEL_POSITION,
                                   {positions, sizeof(*positions), sizeof(*positions), std::size(positions)}) != 0 ||
            mesh->CloseFaceGroup() != 0 || mesh->OpenFaceGroup(group) != 0)
        {
            Log("cannot edit and reopen new group %d\n", group);
            return false;
        }
        unsigned long size = 0;
        unsigned long count = 0;
        const auto read = ReadStream(mesh, MESH_CHANNEL_POSITION, &size, &count);
        if (mesh->CloseFaceGroup() != 0 || size != sizeof(positions[0]) ||
            count != std::size(positions) || read.size() != sizeof(positions) ||
            std::memcmp(read.data(), positions, sizeof(positions)) != 0)
        {
            Log("new group %d did not keep its positions\n", group);
            return false;
        }
        if (mesh->RemoveFaceGroup(group) != 0 || groups.size() != (size_t)group ||
            groups.front().get() != first || first->Vertices != vertices || FirstPositions(mesh) != original)
        {
            Log("removing the edited group failed or changed the first group's positions\n");
            return false;
        }
        Log("new group %d retained three positions and left the first group intact\n", group);
        return true;
    }

    // A mask with an unknown bit fails after acquiring the position lock.
    bool CheckReadLocks(IMeshRead* mesh)
    {
        constexpr unsigned long UNUSED_BIT = 0x20;
        if (mesh->OpenFaceGroup(0) != 0)
            return false;
        MeshStreamView positions;
        MeshIndexView indices;
        const bool locked =
            mesh->OpenFaceGroup(0) < 0 &&
            mesh->OpenFaceGroupChannels(MESH_CHANNEL_EXTRA3) == GR_NOT_FOUND &&
            mesh->GetFaceGroupData(MESH_CHANNEL_POSITION, &positions) == 0 &&
            positions.Data != nullptr && positions.Count > 0 &&
            mesh->LockFaceGroupChannels(MESH_CHANNEL_POSITION | UNUSED_BIT) == -1 &&
            mesh->GetFaceGroupIndices(MESH_CHANNEL_POSITION, &indices) == 0 &&
            indices.Data != nullptr && indices.Count > 0;
        if (mesh->CloseFaceGroup() != 0 || !locked || mesh->OpenFaceGroup(0) != 0)
            return false;

        MeshStreamView reopened;
        const bool released = mesh->GetFaceGroupIndices(MESH_CHANNEL_POSITION, &indices) == 0 &&
                              indices.Data == nullptr &&
                              mesh->GetFaceGroupData(MESH_CHANNEL_POSITION, &reopened) == 0 &&
                              positions.Data == reopened.Data;
        return mesh->CloseFaceGroup() == 0 && released;
    }

    // The isolated plugin uses the instance id as a map key. EngBase ignores the
    // extent update for INVALID_INSTANCE_INDEX, so no scene object is needed.
    bool CheckTriMeshQueries(IRenderComponent* plugin, void* handle, void* empty, IMeshEdit* editor)
    {
        const InstanceIndex instance = INVALID_INSTANCE_INDEX;
        if (!plugin->CreateMeshInstance(instance, handle))
            return false;
        void* read = nullptr;
        void* edit = nullptr;
        void* original = nullptr;
        void* extension = nullptr;
        void* missing = nullptr;
        const bool queried = plugin->QueryHandle(handle, OLD_MESH_IID, &missing) < 0 &&
                             plugin->QueryHandle(handle, IID_IMeshRead, &original) == GR_OK &&
                             original == static_cast<IMeshRead*>(editor) &&
                             plugin->QueryMeshInstance(instance, handle, OLD_MESH_IID, &missing) < 0 &&
                             plugin->QueryMeshInstance(instance, handle, IID_IMeshRead, &read) == GR_OK &&
                             plugin->QueryMeshInstance(instance, handle, IID_IMeshEdit, &edit) == GR_OK;
        IMeshRead* mesh = static_cast<IMeshRead*>(read);
        IMeshEdit* animation = static_cast<IMeshEdit*>(edit);
        const bool passed = queried && mesh != nullptr && mesh == animation && mesh != original &&
                            mesh->QueryInterface(IID_IMeshEdit, &extension) == GR_OK &&
                            extension == animation && CheckReadLocks(mesh) &&
                            plugin->BindMeshInstance(instance, empty) &&
                            animation->OpenFaceGroupForEdit(0) == 0 &&
                            HasNoFaceIndices(mesh) && animation->CloseFaceGroup() == 0 &&
                            plugin->BindMeshInstance(instance, handle) && CheckReadLocks(mesh);
        if (extension != nullptr)
            static_cast<IMeshEdit*>(extension)->Release();
        if (original != nullptr)
            static_cast<IMeshRead*>(original)->Release();
        if (animation != nullptr)
            animation->Release();
        if (mesh != nullptr)
            mesh->Release();
        plugin->DestroyMeshInstance(instance, handle);
        Log("TriMesh handle, instance, locks and LOD rebind %s\n", passed ? "passed" : "failed");
        return passed;
    }

    int TestEditor(ICOManager* manager, IRenderComponent* plugin, const char* path)
    {
        FileSystemDesc desc;
        desc.Init(path, "FileSystem");
        IFileSystem* file = nullptr;
        if (manager->CreateInstance(&desc, (void**)&file) < 0 || file == nullptr)
        {
            Log("cannot open %s\n", path);
            return 2;
        }
        void* handle = plugin->Claim(file);
        file->Release();
        void* clone = handle != nullptr ? plugin->CloneHandle(handle) : nullptr;
        IMeshEdit* mesh = handle != nullptr ? QueryEditor(plugin, handle) : nullptr;
        IMeshEdit* copy = clone != nullptr ? QueryEditor(plugin, clone) : nullptr;
        int result = 2;
        if (mesh != nullptr && copy != nullptr)
        {
            const bool reset = CheckReset(copy);
            const bool added = CheckNewGroup(mesh, static_cast<const CTriMeshArch*>(handle));
            result = reset && added && CheckTriMeshQueries(plugin, handle, clone, mesh) ? 0 : 1;
        }
        else
            Log("cannot query both TriMesh handles\n");
        if (copy != nullptr)
            copy->Release();
        if (mesh != nullptr)
            mesh->Release();
        if (clone != nullptr)
            plugin->DestroyHandle(clone);
        if (handle != nullptr)
            plugin->DestroyHandle(handle);
        return result;
    }

    void TestFile(ICOManager* manager, IRenderComponent* plugin, const char* path)
    {
        Log("== %s\n", path);
        FileSystemDesc desc;
        desc.Init(path, "FileSystem");
        IFileSystem* file = nullptr;
        if (manager->CreateInstance(&desc, (void**)&file) < 0 || file == nullptr)
        {
            Log("cannot open\n");
            return;
        }
        void* handle = plugin->Claim(file);
        file->Release();
        if (handle == nullptr)
        {
            Log("Claim failed\n");
            return;
        }
        IMeshEdit* mesh = QueryEditor(plugin, handle);
        if (mesh == nullptr)
        {
            Log("no IMeshEdit\n");
            plugin->DestroyHandle(handle);
            return;
        }
        LogMesh(mesh, "loaded");

        void* clone = plugin->CloneHandle(handle);
        IMeshEdit* cloneMesh = (clone != nullptr) ? QueryEditor(plugin, clone) : nullptr;

        EditCycleOne(mesh);
        LogMesh(mesh, "after edit 1");
        EditCycleTwo(mesh);
        LogMesh(mesh, "after edit 2");
        EditCycleLastGroup(mesh);
        LogMesh(mesh, "after edit 3");
        EditCycleGroups(mesh);
        mesh->Release();

        if (cloneMesh != nullptr)
        {
            LogMesh(cloneMesh, "clone of the loaded mesh");
            EditCycleLastGroup(cloneMesh);
            LogMesh(cloneMesh, "clone after edit 3");
            cloneMesh->Release();
        }
        else
        {
            Log("no clone\n");
        }
        if (clone != nullptr)
        {
            plugin->DestroyHandle(clone);
        }
        plugin->DestroyHandle(handle);
    }
} // namespace

int main(int argc, char** argv)
{
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
    if (argc < 4)
    {
        std::fprintf(stderr, "usage: trimesh_test.exe <bin folder> <log file> <.3db file> ...\n");
        return 2;
    }
    s_Log = std::fopen(argv[2], "wb");
    if (s_Log == nullptr)
    {
        std::fprintf(stderr, "cannot write %s\n", argv[2]);
        return 2;
    }
    // The client's x87 state: 24-bit precision.
    unsigned int control = 0;
    _controlfp_s(&control, _PC_24, _MCW_PC);

    const bool editor = argc == 5 && std::strcmp(argv[3], "--editor") == 0;
    ICOManager* manager = StartDacom(argv[1], editor);
    if (manager == nullptr)
    {
        std::fprintf(stderr, "DACOM start-up failed in %s\n", argv[1]);
        return 2;
    }
    CStubComponent parent;
    CStubComponent stub;
    IEngine* engine = editor ? StartEngine(manager, &parent) : nullptr;
    if (editor && engine == nullptr)
    {
        std::fprintf(stderr, "cannot start the headless engine\n");
        return 2;
    }
    PluginDesc desc = {};
    desc.Size = sizeof(PluginDesc);
    const bool indexStart = argc == 5 && std::strcmp(argv[3], "--index-start") == 0;
    desc.InterfaceName = indexStart ? NAME_VMESH : NAME_TRI_MESH;
    desc.Parent = &parent;
    desc.Engine = engine != nullptr ? static_cast<IDAComponent*>(engine) : &stub;
    IRenderComponent* plugin = nullptr;
    if (manager->CreateInstance(&desc, (void**)&plugin) < 0 || plugin == nullptr)
    {
        if (engine != nullptr)
            engine->Release();
        std::fprintf(stderr, "no %s plugin\n", desc.InterfaceName);
        return 2;
    }
    if (indexStart || editor)
    {
        const int result = editor ? TestEditor(manager, plugin, argv[4])
                                  : TestIndexStart(manager, plugin, argv[4]);
        plugin->Release();
        if (engine != nullptr)
            engine->Release();
        std::fclose(s_Log);
        return result;
    }
    for (int index = 3; index < argc; ++index)
    {
        TestFile(manager, plugin, argv[index]);
    }
    plugin->Release();
    Log("done\n");
    std::fclose(s_Log);
    return 0;
}
