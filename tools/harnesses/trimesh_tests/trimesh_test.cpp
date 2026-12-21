// trimesh_test.exe: loads TriMesh .3db files through RendComp's TriMesh plugin and logs every
// face group through IMesh: the stream descriptors, the stream bytes, the corner indices of each
// channel and the edge arrays. Then it runs edit cycles on each mesh (strided and packed stream
// writes, reordered corner indices, added and removed channels, the compaction of CloseFaceGroup)
// and a clone, and logs the mesh after each.
//
// Usage: trimesh_test.exe <bin folder> <log file> <.3db file> [<.3db file> ...]
//        trimesh_test.exe <bin folder> <log file> --index-start <VMesh .3db file>
//        trimesh_test.exe <bin folder> <log file> --editor <TriMesh .3db file>
//
// The program loads dacom.dll, ReadFile.dll and RendComp.dll from <bin folder>. It needs no
// renderer: the plugin's Claim loads the geometry without a pipeline or material library.

#include "DACOM/DACOM.h"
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
    // D3DPRIMITIVETYPE values of IMesh::GetFaceGroupPrimitiveType and AddFaceGroup.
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

    ICOManager* StartDacom(const std::string& binFolder)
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
        const std::string ini = "[DACOM]\r\nIgnoreDACOMEnv = true\r\nDllPath = " + binFolder +
                                "\r\n[Libraries]\r\nReadFile.dll\r\nRendComp.dll\r\n";
        manager->SetINIConfig(ini.c_str(), 2);
        return manager;
    }

    struct ChannelName
    {
        unsigned long Bit;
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
    void LogStream(IMesh* mesh, const ChannelName& channel)
    {
        void* data = nullptr;
        void* stride = nullptr;
        void* elementSize = nullptr;
        void* count = nullptr;
        const int result = mesh->GetFaceGroupData((int)channel.Bit, &data, &stride, &elementSize, &count);
        if (result != 0)
        {
            Log("    %s: GetFaceGroupData %d\n", channel.Name, result);
            return;
        }
        const unsigned long strideBytes = (unsigned long)(uintptr_t)stride;
        const unsigned long sizeBytes = (unsigned long)(uintptr_t)elementSize;
        const unsigned long elements = (unsigned long)(uintptr_t)count;
        Log("    %s: stride %lu size %lu count %lu data %s\n", channel.Name, strideBytes, sizeBytes,
            elements, data != nullptr ? "set" : "null");
        if (data == nullptr)
        {
            return;
        }
        const unsigned char* base = static_cast<const unsigned char*>(data);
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
            LogBytes(base + offset, sizeBytes);
            Log("\n");
        }
    }

    void LogShorts(const char* label, const void* values, unsigned long count)
    {
        Log("    %s (%lu):", label, count);
        const unsigned short* shorts = static_cast<const unsigned short*>(values);
        for (unsigned long index = 0; index < count; ++index)
        {
            Log(" %u", (unsigned int)shorts[index]);
        }
        Log("\n");
    }

    // The corner indices of every present vertex channel, through a lock of all of them.
    void LogCornerIndices(IMesh* mesh)
    {
        unsigned long mask = 0;
        for (const ChannelName& channel : VERTEX_CHANNELS)
        {
            void* data = nullptr;
            void* stride = nullptr;
            void* size = nullptr;
            void* count = nullptr;
            if (mesh->GetFaceGroupData((int)channel.Bit, &data, &stride, &size, &count) == 0 &&
                data != nullptr && mesh->LockFaceGroupChannels(channel.Bit) == 0)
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
            void* indices = nullptr;
            void* count = nullptr;
            if (mesh->GetFaceGroupIndices((int)channel.Bit, &indices, &count) == 0 && indices != nullptr)
            {
                LogShorts(channel.Name, indices, (unsigned long)(uintptr_t)count);
            }
        }
        mesh->UnlockFaceGroupChannels();
    }

    void LogGroup(IMesh* mesh, int group)
    {
        const int openResult = mesh->OpenFaceGroup(group, MESH_OPEN_READ);
        Log("  group %d: OpenFaceGroup %d\n", group, openResult);
        if (openResult != 0)
        {
            return;
        }
        unsigned int type = 0;
        mesh->GetFaceGroupPrimitiveType(&type);
        unsigned long indexCount = 0;
        unsigned long edgeCount = 0;
        mesh->GetFaceGroupIndexCount(1, (void**)&indexCount);
        mesh->GetFaceGroupIndexCount(2, (void**)&edgeCount);
        Log("    type %u indices %lu edges %lu\n", type, indexCount, edgeCount);
        for (const ChannelName& channel : VERTEX_CHANNELS)
        {
            LogStream(mesh, channel);
        }
        void* edges = nullptr;
        void* edgeTotal = nullptr;
        if (mesh->GetFaceGroupIndices(MESH_CHANNEL_EDGE_INDICES, &edges, &edgeTotal) == 0 && edges != nullptr)
        {
            LogShorts("edge indices", edges, (unsigned long)(uintptr_t)edgeTotal);
        }
        void* angles = nullptr;
        void* angleStride = nullptr;
        void* angleSize = nullptr;
        void* angleCount = nullptr;
        if (mesh->GetFaceGroupData(MESH_CHANNEL_EDGE_ANGLES, &angles, &angleStride, &angleSize, &angleCount) == 0 &&
            angles != nullptr)
        {
            Log("    edge angles (%lu): ", (unsigned long)(uintptr_t)angleCount);
            LogBytes(static_cast<const unsigned char*>(angles), (unsigned long)(uintptr_t)angleCount * 4);
            Log("\n");
        }
        LogCornerIndices(mesh);
        mesh->CloseFaceGroup();
    }

    void LogMesh(IMesh* mesh, const char* label)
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
    std::vector<unsigned char> ReadStream(IMesh* mesh, unsigned long channel, unsigned long* size,
                                          unsigned long* count)
    {
        void* data = nullptr;
        void* stride = nullptr;
        void* elementSize = nullptr;
        void* elementCount = nullptr;
        std::vector<unsigned char> bytes;
        *size = 0;
        *count = 0;
        if (mesh->GetFaceGroupData((int)channel, &data, &stride, &elementSize, &elementCount) != 0 ||
            data == nullptr)
        {
            return bytes;
        }
        *size = (unsigned long)(uintptr_t)elementSize;
        *count = (unsigned long)(uintptr_t)elementCount;
        // As LogStream: an element that the stride places beyond count * size bytes reads as zeros.
        const unsigned long strideBytes = (unsigned long)(uintptr_t)stride;
        const unsigned long available = *count * *size;
        bytes.assign(available, 0);
        for (unsigned long index = 0; index < *count; ++index)
        {
            const unsigned long offset = index * strideBytes;
            if (offset + *size <= available)
            {
                std::memcpy(&bytes[index * *size], static_cast<const unsigned char*>(data) + offset, *size);
            }
        }
        return bytes;
    }

    // The values of a channel's stream rewritten with every float increased by delta, passed at
    // srcStride bytes per element.
    int WriteShifted(IMesh* mesh, unsigned long channel, float delta, unsigned long srcStride)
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
        return mesh->SetFaceGroupData((int)channel, source.data(), (void*)(uintptr_t)srcStride,
                                      (void*)(uintptr_t)size, (void*)(uintptr_t)count);
    }

    unsigned long GroupIndexCount(IMesh* mesh)
    {
        unsigned long count = 0;
        mesh->GetFaceGroupIndexCount(1, (void**)&count);
        return count;
    }

    // Set the corner indices of a channel: value(corner) for every corner.
    template <typename Value>
    int SetCornerIndices(IMesh* mesh, unsigned long channel, Value value)
    {
        const int lockResult = mesh->LockFaceGroupChannels(channel);
        if (lockResult != 0)
        {
            return lockResult;
        }
        void* indices = nullptr;
        void* count = nullptr;
        mesh->GetFaceGroupIndices((int)channel, &indices, &count);
        const unsigned long corners = (unsigned long)(uintptr_t)count;
        std::vector<unsigned short> values(corners);
        const unsigned short* current = static_cast<const unsigned short*>(indices);
        for (unsigned long corner = 0; corner < corners; ++corner)
        {
            values[corner] = value(corner, current, corners);
        }
        const int setResult = mesh->SetFaceGroupIndices((int)channel, values.data(), (int)corners);
        mesh->UnlockFaceGroupChannels();
        return setResult;
    }

    // Edit cycle 1 on group 0: the strided write (12-byte source elements for 8-byte texture
    // coordinates), logged while the group is open; a packed rewrite; the texture corner
    // indices reversed per vertex; a new diffuse channel with three colours; a new extra
    // channel. CloseFaceGroup compacts the streams.
    void EditCycleOne(IMesh* mesh)
    {
        Log("edit 1: OpenFaceGroup %d\n", mesh->OpenFaceGroup(0, MESH_OPEN_EDIT));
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
            mesh->SetFaceGroupData(MESH_CHANNEL_DIFFUSE, (void*)colours, (void*)4, (void*)4, (void*)3));
        Log("  diffuse corner indices %d\n",
            SetCornerIndices(mesh, MESH_CHANNEL_DIFFUSE,
                             [](unsigned long corner, const unsigned short* /*current*/, unsigned long /*corners*/) {
                                 return (unsigned short)(corner % 3);
                             }));

        Log("  AddFaceGroupChannels(extra0) %d\n", mesh->AddFaceGroupChannels(MESH_CHANNEL_EXTRA0));
        const float extra[2] = {1.5f, -2.25f};
        Log("  extra0 write %d\n",
            mesh->SetFaceGroupData(MESH_CHANNEL_EXTRA0, (void*)extra, (void*)4, (void*)4, (void*)2));
        Log("  extra0 corner indices %d\n",
            SetCornerIndices(mesh, MESH_CHANNEL_EXTRA0,
                             [](unsigned long corner, const unsigned short* /*current*/, unsigned long /*corners*/) {
                                 return (unsigned short)(corner & 1);
                             }));
        Log("  AddFaceGroupChannels(edge indices) %d\n", mesh->AddFaceGroupChannels(MESH_CHANNEL_EDGE_INDICES));
        Log("  CloseFaceGroup %d\n", mesh->CloseFaceGroup());
    }

    // Edit cycle 2 on group 0: the added channels removed again, positions moved by 1.
    void EditCycleTwo(IMesh* mesh)
    {
        Log("edit 2: OpenFaceGroup %d\n", mesh->OpenFaceGroup(0, MESH_OPEN_EDIT));
        Log("  RemoveFaceGroupChannels(diffuse | extra0) %d\n",
            mesh->RemoveFaceGroupChannels(MESH_CHANNEL_DIFFUSE | MESH_CHANNEL_EXTRA0));
        Log("  position write %d\n", WriteShifted(mesh, MESH_CHANNEL_POSITION, 1.0f, 12));
        Log("  CloseFaceGroup %d\n", mesh->CloseFaceGroup());
    }

    // Edit cycle 3 on the last group of a mesh with several: its texture coordinates rewritten
    // packed while the others still share the archetype's streams.
    void EditCycleLastGroup(IMesh* mesh)
    {
        int groups = 0;
        mesh->GetFaceGroupCount(&groups);
        if (groups < 2)
        {
            Log("edit 3: skipped, %d group\n", groups);
            return;
        }
        Log("edit 3: OpenFaceGroup %d\n", mesh->OpenFaceGroup(groups - 1, MESH_OPEN_EDIT));
        Log("  packed tex0 write %d\n", WriteShifted(mesh, MESH_CHANNEL_TEX0, 0.125f, 8));
        Log("  CloseFaceGroup %d\n", mesh->CloseFaceGroup());
    }

    // A group added and removed again; the operations a read-mode group refuses.
    void EditCycleGroups(IMesh* mesh)
    {
        Log("groups: AddFaceGroup %d\n", mesh->AddFaceGroup((void*)(uintptr_t)PRIMITIVE_TRIANGLE_LIST));
        int groups = 0;
        mesh->GetFaceGroupCount(&groups);
        Log("  count %d\n", groups);
        Log("  RemoveFaceGroup %d\n", mesh->RemoveFaceGroup(groups - 1));
        mesh->GetFaceGroupCount(&groups);
        Log("  count %d\n", groups);
        Log("read mode: OpenFaceGroup %d\n", mesh->OpenFaceGroup(0, MESH_OPEN_READ));
        Log("  SetFaceGroupData %d\n", WriteShifted(mesh, MESH_CHANNEL_TEX0, 1.0f, 8));
        Log("  AddFaceGroupChannels %d\n", mesh->AddFaceGroupChannels(MESH_CHANNEL_DIFFUSE));
        Log("  RemoveFaceGroupChannels %d\n", mesh->RemoveFaceGroupChannels(MESH_CHANNEL_TEX0));
        Log("  CloseFaceGroup %d\n", mesh->CloseFaceGroup());
    }

    IMesh* QueryMesh(IRenderComponent* plugin, void* handle)
    {
        IMesh* mesh = nullptr;
        if (plugin->QueryHandle(handle, IID_IMesh, (void**)&mesh) < 0)
        {
            return nullptr;
        }
        return mesh;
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
    int CheckIndexStart(IMesh* mesh, IRenderableMesh* renderable)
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
            if (mesh->OpenFaceGroup(group, MESH_OPEN_READ) != 0)
            {
                Log("cannot open VMesh group %d\n", group);
                return 2;
            }
            void* data = nullptr;
            void* count = nullptr;
            if (mesh->GetFaceGroupIndices(MESH_CHANNEL_POSITION, &data, &count) != 0)
            {
                Log("GetFaceGroupIndices failed on group %d\n", group);
                passed = false;
            }
            else if (!CheckIndices(group == 0 ? "GetFaceGroupIndices(0)" : "GetFaceGroupIndices(1)",
                                   static_cast<const unsigned short*>(data), (unsigned long)(uintptr_t)count,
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
        IMesh* mesh = QueryMesh(plugin, handle);
        IRenderableMesh* renderable = nullptr;
        plugin->QueryHandle(handle, IID_IRenderableMesh, (void**)&renderable);
        int result = 2;
        if (mesh != nullptr && renderable != nullptr)
            result = CheckIndexStart(mesh, renderable);
        else
            Log("missing IMesh or IRenderableMesh\n");
        if (renderable != nullptr)
            renderable->Release();
        if (mesh != nullptr)
            mesh->Release();
        plugin->DestroyHandle(handle);
        return result;
    }

    bool CheckReset(IMesh* mesh)
    {
        int count = 0;
        if (mesh->GetFaceGroupCount(&count) != 0 || count == 0 || mesh->ResetMesh() != 0 ||
            mesh->GetFaceGroupCount(&count) != 0 || count != 0)
        {
            Log("ResetMesh did not empty a populated mesh\n");
            return false;
        }
        const int added = mesh->AddFaceGroup((void*)(uintptr_t)PRIMITIVE_TRIANGLE_LIST);
        if (added != 0 || mesh->GetFaceGroupCount(&count) != 0 || count != 1)
        {
            Log("AddFaceGroup after ResetMesh returned %d, expected one group\n", added);
            return false;
        }
        Log("ResetMesh allowed a new first group\n");
        return true;
    }

    std::vector<unsigned char> FirstPositions(IMesh* mesh)
    {
        if (mesh->OpenFaceGroup(0, MESH_OPEN_READ) != 0)
            return {};
        unsigned long size = 0;
        unsigned long count = 0;
        auto data = ReadStream(mesh, MESH_CHANNEL_POSITION, &size, &count);
        mesh->CloseFaceGroup();
        return data;
    }

    bool CheckNewGroup(IMesh* mesh, const CTriMeshArch* arch)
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
        const auto* first = groups.front();
        const auto* vertices = first->Vertices;
        if (mesh->AddFaceGroup((void*)(uintptr_t)PRIMITIVE_TRIANGLE_LIST) != 0)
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
        if (mesh->OpenFaceGroup(group, MESH_OPEN_EDIT) != 0 || GroupIndexCount(mesh) != 0 ||
            mesh->AddFaceGroupChannels(MESH_CHANNEL_POSITION) != 0 ||
            mesh->SetFaceGroupData(MESH_CHANNEL_POSITION, positions, (void*)sizeof(positions[0]),
                                   (void*)sizeof(positions[0]), (void*)std::size(positions)) != 0 ||
            mesh->CloseFaceGroup() != 0 || mesh->OpenFaceGroup(group, MESH_OPEN_READ) != 0)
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
            groups.front() != first || first->Vertices != vertices || FirstPositions(mesh) != original)
        {
            Log("removing the edited group failed or changed the first group's positions\n");
            return false;
        }
        Log("new group %d retained three positions and left the first group intact\n", group);
        return true;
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
        IMesh* mesh = handle != nullptr ? QueryMesh(plugin, handle) : nullptr;
        IMesh* copy = clone != nullptr ? QueryMesh(plugin, clone) : nullptr;
        int result = 2;
        if (mesh != nullptr && copy != nullptr)
        {
            const bool reset = CheckReset(copy);
            const bool added = CheckNewGroup(mesh, static_cast<const CTriMeshArch*>(handle));
            result = reset && added ? 0 : 1;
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
        IMesh* mesh = QueryMesh(plugin, handle);
        if (mesh == nullptr)
        {
            Log("no IMesh\n");
            plugin->DestroyHandle(handle);
            return;
        }
        LogMesh(mesh, "loaded");

        void* clone = plugin->CloneHandle(handle);
        IMesh* cloneMesh = (clone != nullptr) ? QueryMesh(plugin, clone) : nullptr;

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

    ICOManager* manager = StartDacom(argv[1]);
    if (manager == nullptr)
    {
        std::fprintf(stderr, "DACOM start-up failed in %s\n", argv[1]);
        return 2;
    }
    CStubComponent parent;
    CStubComponent engine;
    PluginDesc desc = {};
    desc.Size = sizeof(PluginDesc);
    const bool indexStart = argc == 5 && std::strcmp(argv[3], "--index-start") == 0;
    desc.InterfaceName = indexStart ? NAME_VMESH : NAME_TRI_MESH;
    desc.Parent = &parent;
    desc.Engine = &engine;
    IRenderComponent* plugin = nullptr;
    if (manager->CreateInstance(&desc, (void**)&plugin) < 0 || plugin == nullptr)
    {
        std::fprintf(stderr, "no %s plugin\n", desc.InterfaceName);
        return 2;
    }
    const bool editor = argc == 5 && std::strcmp(argv[3], "--editor") == 0;
    if (indexStart || editor)
    {
        const int result = editor ? TestEditor(manager, plugin, argv[4])
                                  : TestIndexStart(manager, plugin, argv[4]);
        plugin->Release();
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
