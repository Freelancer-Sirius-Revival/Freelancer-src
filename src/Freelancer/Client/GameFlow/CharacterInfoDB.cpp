// The animation scripts of characters.
//
// Retail: freelancer.exe, Client\gf\CharacterInfo.cpp.

#include "CharacterInfoDB.h"

#include "DALib/DALib.h"
#include "Common/FLIDMaker.h"
#include "Common/Reputation.h"
#include "Common/Costume.h"
#include "Common/CmnMisc.h"
#include "DACOM/DACOM.h"
#include "EngBase/EngBase.h"
#include "ReadFile/ReadFile.h"

#include <cstdint>
#include <string.h>

namespace
{
    char const FAILED_TO_OPEN[] = "%s(%d) : *** WARNING: Failed to open %s\n";

    // The value of m_AnimScript when there is none.
    void* NoAnimScript()
    {
        return reinterpret_cast<void*>((intptr_t)(-1));
    }

    struct ScriptEnumContext
    {
        CharacterInfoDB* DB;
        std::string const* File;
    };

    // Retail: 0x00434f20
    void __cdecl AddEnumeratedScript(char const* name, void* context)
    {
        ScriptEnumContext* const ctx = static_cast<ScriptEnumContext*>(context);
        ctx->DB->AddScript(name, ctx->File);
    }

    CharacterInfoDB s_CharacterInfoDB;
} // namespace

// Retail: 0x004349f0
CharacterInfoDB::CharacterInfoDB()
    : m_AnimScript(NoAnimScript())
{
}

// Retail: 0x00434b90
CharacterInfoDB::~CharacterInfoDB()
{
    m_ScriptFiles.clear();
    m_Scripts.clear();
    m_Queued.clear();
    if (m_AnimScript != NoAnimScript())
    {
        DALib::g_Anim->CloseScript(m_AnimScript);
        m_AnimScript = NoAnimScript();
    }
}

// Retail: 0x00434d10
void* CharacterInfoDB::AcquireScript(unsigned id)
{
    std::map<unsigned, CharacterScript>::iterator const it = m_Scripts.find(id);
    if (it == m_Scripts.end())
    {
        return NoAnimScript();
    }
    CharacterScript& script = it->second;
    if (script.RefCount == 0)
    {
        char const* const path = script.File->c_str();
        IFileSystem* file = nullptr;
        DAEngineCreateFilesystem(path, &file, nullptr);
        if (file != nullptr)
        {
            char const* names[1];
            names[0] = script.Name.c_str();
            DALib::g_Anim->AddScriptNames(m_AnimScript, file, names, 1);
            DAEngineReleaseFilesystem(&file);
        }
        else
        {
            g_Fdump(FDUMP_WARNING, FAILED_TO_OPEN, __FILE__, __LINE__, path);
        }
    }
    ++script.RefCount;
    return m_AnimScript;
}

// Retail: 0x00434e20
void CharacterInfoDB::ReleaseScript(unsigned id)
{
    std::map<unsigned, CharacterScript>::iterator const it = m_Scripts.find(id);
    if (it == m_Scripts.end())
    {
        return;
    }
    CharacterScript& script = it->second;
    --script.RefCount;
    if (script.RefCount != 0)
    {
        return;
    }
    char const* names[1];
    names[0] = script.Name.c_str();
    DALib::g_Anim->RemoveScriptNames(m_AnimScript, names, 1);
}

// Retail: 0x00434e90
void* CharacterInfoDB::AcquireScriptByName(char const* name)
{
    return AcquireScript(CreateID(name));
}

// Retail: 0x00434eb0
void CharacterInfoDB::ReleaseScriptByName(char const* name)
{
    ReleaseScript(CreateID(name));
}

// Retail: 0x00434f40
void CharacterInfoDB::AddScript(char const* name, std::string const* file)
{
    unsigned const id = CreateID(name);
    CharacterScript script;
    script.Name = name;
    script.ID = id;
    script.RefCount = 0;
    script.File = file;
    m_Scripts.insert(std::map<unsigned, CharacterScript>::value_type(id, script));
}

// Retail: 0x00435100
void CharacterInfoDB::Load(CostumeDescriptions const* descs)
{
    m_AnimScript = DALib::g_Anim->CreateEmptyScript();

    for (std::string const& animationName : descs->AnimationNames)
    {
        char const* const fileName = animationName.c_str();

        bool known = false;
        for (std::string const& scriptFile : m_ScriptFiles)
        {
            if (strcmp(fileName, scriptFile.c_str()) == 0)
            {
                known = true;
                break;
            }
        }
        if (known)
        {
            continue;
        }

        // The scripts keep a pointer to this element.
        m_ScriptFiles.push_back(std::string(fileName));
        std::string const* const stored = &m_ScriptFiles.back();

        IFileSystem* file = nullptr;
        DAEngineCreateFilesystem(fileName, &file, nullptr);
        if (file != nullptr)
        {
            ScriptEnumContext context;
            context.DB = this;
            context.File = stored;
            DALib::g_Anim->EnumFsScripts(&AddEnumeratedScript, file,
                                       &context);
            DAEngineReleaseFilesystem(&file);
        }
        else
        {
            g_Fdump(FDUMP_WARNING, FAILED_TO_OPEN, __FILE__, __LINE__, fileName);
        }
    }
}

// Retail: 0x00435320
void CharacterInfoDB::QueueScript(char const* name)
{
    std::map<unsigned, CharacterScript>::iterator const it = m_Scripts.find(CreateID(name));
    if (it == m_Scripts.end())
    {
        return;
    }
    m_Queued.push_back(&it->second);
}

// Retail: 0x004353a0
void CharacterInfoDB::FlushQueuedScripts()
{
    for (;;)
    {
        if (m_Queued.empty())
        {
            return;
        }

        int const MAX_NEW_NAMES = 256;
        std::string const* file = nullptr;
        char const* names[MAX_NEW_NAMES];
        int count = 0;
        std::list<CharacterScript*>::iterator it = m_Queued.begin();
        while (it != m_Queued.end())
        {
            CharacterScript* const script = *it;
            if (file == nullptr)
            {
                file = script->File;
            }
            if (file != script->File)
            {
                ++it;
                continue;
            }
            if (count >= MAX_NEW_NAMES)
            {
                break;
            }
            if (script->RefCount == 0)
            {
                names[count] = script->Name.c_str();
                ++count;
            }
            ++script->RefCount;
            it = m_Queued.erase(it);
        }

        if (count <= 0)
        {
            continue;
        }

        char const* const path = file->c_str();
        IFileSystem* fs = nullptr;
        DAEngineCreateFilesystem(path, &fs, nullptr);
        if (fs != nullptr)
        {
            DALib::g_Anim->AddScriptNames(m_AnimScript, fs, names, count);
            DAEngineReleaseFilesystem(&fs);
        }
        else
        {
            g_Fdump(FDUMP_WARNING, FAILED_TO_OPEN, __FILE__, __LINE__, path);
        }
    }
}

// Retail: 0x004356c0
CharacterInfoDB* GetCharacterInfoDB()
{
    return &s_CharacterInfoDB;
}

// Retail: 0x004354e0
void LoadCharacterInfo()
{
    s_CharacterInfoDB.Load(GetCostumeDescriptions());
}

// Retail: 0x00435500
void CharacterInfoDB::Shutdown()
{
    s_CharacterInfoDB.m_ScriptFiles.clear();
    s_CharacterInfoDB.m_Scripts.clear();
    s_CharacterInfoDB.m_Queued.clear();
    if (s_CharacterInfoDB.m_AnimScript != NoAnimScript())
    {
        DALib::g_Anim->CloseScript(s_CharacterInfoDB.m_AnimScript);
        s_CharacterInfoDB.m_AnimScript = NoAnimScript();
    }
}

// Retail: 0x004355e0
void PreloadCharacterScripts()
{
    CostumeDescriptions const* const descs = GetCostumeDescriptions();
    for (std::string const& preloadName : descs->PreloadNames)
    {
        s_CharacterInfoDB.AcquireScript(CreateID(preloadName.c_str()));
    }
}

// Retail: 0x00435630
void CharacterInfoDB::ResetScripts()
{
    for (auto& [id, script] : s_CharacterInfoDB.m_Scripts)
    {
        script.RefCount = 0;
    }
    if (DALib::g_Anim == nullptr)
    {
        return;
    }
    if (s_CharacterInfoDB.m_AnimScript != NoAnimScript())
    {
        DALib::g_Anim->CloseScript(s_CharacterInfoDB.m_AnimScript);
        s_CharacterInfoDB.m_AnimScript = NoAnimScript();
    }
    s_CharacterInfoDB.m_AnimScript = DALib::g_Anim->CreateEmptyScript();
}
