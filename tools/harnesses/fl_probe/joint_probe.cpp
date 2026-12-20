// Dump the joint blocks of every .cmp file under the game's DATA folder through IEngine: the
// archetype's constraint records, then each part of an instance with its joint block and its
// transform after one update. Blocks and transforms are written as hex bytes, so two dumps
// compare bit for bit. No object addresses appear in the trace.
#include "EngBase/EngBase.h"
#include "ReadFile/ReadFile.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {

typedef void (*EmitFunction)(const char*);

// Every .cmp file below root, as paths relative to root, sorted.
void CollectCmpFiles(const std::string& root, const std::string& relative,
                     std::vector<std::string>& out) {
    WIN32_FIND_DATAA findData;
    const std::string pattern = root + relative + "*";
    HANDLE find = FindFirstFileA(pattern.c_str(), &findData);
    if (find == INVALID_HANDLE_VALUE) return;
    do {
        const std::string name = findData.cFileName;
        if (name == "." || name == "..") continue;
        if ((findData.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
            CollectCmpFiles(root, relative + name + "\\", out);
        } else if (name.size() > 4 && _stricmp(name.c_str() + name.size() - 4, ".cmp") == 0) {
            out.push_back(relative + name);
        }
    } while (FindNextFileA(find, &findData));
    FindClose(find);
    std::sort(out.begin(), out.end());
}

std::string Hex(const void* data, size_t size) {
    static const char DIGITS[] = "0123456789abcdef";
    const unsigned char* bytes = static_cast<const unsigned char*>(data);
    std::string text;
    text.reserve(size * 2);
    for (size_t i = 0; i < size; ++i) {
        text += DIGITS[bytes[i] >> 4];
        text += DIGITS[bytes[i] & 0xF];
    }
    return text;
}

// Forward slashes and no quotes, so names go into JSON as they are.
std::string JsonName(const char* name) {
    std::string text = name != nullptr ? name : "";
    for (char& c : text) {
        if (c == '\\') c = '/';
        else if (c == '"' || (unsigned char)c < 0x20) c = '?';
    }
    return text;
}

// A CRC no file system path has, so the dump makes archetypes of its own.
unsigned long DumpCrc(const std::string& path) {
    unsigned long hash = 2166136261u;
    for (char c : "joint_dump:" + path) {
        hash ^= (unsigned char)c;
        hash *= 16777619u;
    }
    return hash | 1;
}

struct ConstraintContext {
    IEngine* engine;
    ArchetypeIndex archetype;
    const std::string* file;
    EmitFunction emit;
    int index;
};

std::string PartName(IEngine* engine, ArchetypeIndex archetype, ArchetypeIndex part) {
    const char* child = static_cast<const char*>(engine->FindArchetypeChild(archetype, part));
    return JsonName(child);
}

int __cdecl DumpConstraint(ArchetypeIndex parent, ArchetypeIndex child, void* block,
                           void* context) {
    ConstraintContext* dump = static_cast<ConstraintContext*>(context);
    const std::string line = "\"event\":\"joint_cons\",\"file\":\"" + *dump->file +
                             "\",\"i\":" + std::to_string(dump->index) + ",\"parent\":\"" +
                             PartName(dump->engine, dump->archetype, parent) + "\",\"child\":\"" +
                             PartName(dump->engine, dump->archetype, child) + "\",\"block\":\"" +
                             Hex(block, sizeof(EngineJointBlock)) + "\"";
    dump->emit(line.c_str());
    ++dump->index;
    return 1;
}

// The instance's parts in depth-first order: name, joint block, transform after the update.
int DumpInstance(IEngine* engine, ArchetypeIndex archetype, const std::string& file,
                 EmitFunction emit) {
    const InstanceIndex root = engine->CreateInstance(archetype, nullptr);
    if (root == INVALID_INSTANCE_INDEX) {
        const std::string line = "\"event\":\"joint_error\",\"file\":\"" + file +
                                 "\",\"reason\":\"instance\"";
        emit(line.c_str());
        return 0;
    }
    engine->UpdateInstance(root, 0, nullptr);
    int parts = 0;
    for (InstanceIndex part = engine->GetRelatedInstance(root, RELATED_DESCENDANTS,
                                                         INVALID_INSTANCE_INDEX);
         part != INVALID_INSTANCE_INDEX;
         part = engine->GetRelatedInstance(root, RELATED_DESCENDANTS, part)) {
        NameKey name = {};
        engine->GetInstanceName(&name, part);
        const EngineJointBlock* block = engine->GetInstanceRelative(part);
        const Transform* transform = engine->GetInstanceTransform(part);
        const std::string line =
            "\"event\":\"joint_part\",\"file\":\"" + file + "\",\"name\":\"" +
            JsonName(name.Name) + "\",\"block\":\"" +
            (block != nullptr ? Hex(block, sizeof(EngineJointBlock)) : std::string()) +
            "\",\"transform\":\"" +
            (transform != nullptr ? Hex(transform, sizeof(Transform)) : std::string()) + "\"";
        emit(line.c_str());
        ++parts;
    }
    engine->DestroyInstance(root);
    return parts;
}

}  // namespace

void ProbeJointDump(void (*emit)(const char*)) {
    HMODULE dalib = GetModuleHandleA("DALib.dll");
    if (!dalib) {
        emit("\"event\":\"joint_error\",\"reason\":\"dalib\"");
        return;
    }
    auto engines = reinterpret_cast<IEngine**>(GetProcAddress(dalib, "?g_Engine@DALib@@3PAUIEngine@@A"));
    auto data = reinterpret_cast<IFileSystem**>(
        GetProcAddress(dalib, "?g_DataFileSystem@DALib@@3PAUIFileSystem@@A"));
    if (!engines || !*engines || !data || !*data) {
        emit("\"event\":\"joint_error\",\"reason\":\"interfaces\"");
        return;
    }
    IEngine* engine = *engines;
    IFileSystem* dataFs = *data;

    char rootPath[MAX_PATH] = {};
    dataFs->GetFileSysPath(rootPath, sizeof(rootPath));
    std::string root = rootPath;
    if (!root.empty() && root.back() != '\\' && root.back() != '/') root += '\\';
    std::vector<std::string> files;
    CollectCmpFiles(root, "", files);

    int failures = 0, constraints = 0, parts = 0;
    for (const std::string& relative : files) {
        const std::string file = JsonName(relative.c_str());
        FileSystemDesc desc;
        desc.Init(relative.c_str(), "FileSystem");
        IFileSystem* fs = nullptr;
        if (dataFs->CreateInstance(&desc, reinterpret_cast<void**>(&fs)) != 0 || fs == nullptr) {
            const std::string line = "\"event\":\"joint_error\",\"file\":\"" + file +
                                     "\",\"reason\":\"open\"";
            emit(line.c_str());
            ++failures;
            continue;
        }
        NameKey name = {relative.c_str(), DumpCrc(relative)};
        const ArchetypeIndex archetype = engine->CreateArchetypeHandle(&name, fs);
        fs->Release();
        if (archetype == INVALID_ARCHETYPE_INDEX) {
            const std::string line = "\"event\":\"joint_error\",\"file\":\"" + file +
                                     "\",\"reason\":\"archetype\"";
            emit(line.c_str());
            ++failures;
            continue;
        }
        ConstraintContext context = {engine, archetype, &file, emit, 0};
        engine->EnumerateArchetypeConstraints(archetype, DumpConstraint, &context);
        constraints += context.index;
        parts += DumpInstance(engine, archetype, file, emit);
        engine->ReleaseHandle(archetype);
    }

    char line[200];
    std::snprintf(line, sizeof(line),
                  "\"event\":\"joint_dump_done\",\"files\":%u,\"failures\":%d,"
                  "\"constraints\":%d,\"parts\":%d",
                  (unsigned)files.size(), failures, constraints, parts);
    emit(line);
}
