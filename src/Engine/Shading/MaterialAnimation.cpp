// The material animation service: loads UV animation data from the MaterialAnim nodes of a
// file, creates instances and advances them on the tick. Declared in MaterialAnimation.h.
//
// Retail: Shading.dll, MaterialAnimation.

#include "MaterialAnimation.h"

// Variables local to this file.
namespace
{
    CImaInstance* s_ImaHead = nullptr;
    CImaInstance* s_ImaTail = nullptr;
    unsigned long s_ImaCount = 0;
} // namespace

struct MatAnimLoadEntry
{
    unsigned long CRC;
    CImaData* Data;
};

struct MatAnimLoadGroup
{
    std::vector<MatAnimLoadEntry> Entries;
};

void CImaInstance::LinkInstance()
{
    m_Next = nullptr;
    m_Prev = s_ImaTail;
    if (s_ImaTail != nullptr)
        s_ImaTail->m_Next = this;
    else
        s_ImaHead = this;
    s_ImaTail = this;
    ++s_ImaCount;
}

void CImaInstance::UnlinkInstance()
{
    if (m_Prev != nullptr)
        m_Prev->m_Next = m_Next;
    else
        s_ImaHead = m_Next;
    if (m_Next != nullptr)
        m_Next->m_Prev = m_Prev;
    else
        s_ImaTail = m_Prev;
    // The dying instance's own links stay intact through m_Data->Release.
    --s_ImaCount;
}

// Helpers local to this file.
namespace
{
    // The first frame has an implicit zero key, so MAKeys has one fewer record than MADeltas.
    // Retail: 0x06ec6a60
    void ParseMaKeys(IFileSystem* fs, MaKeyBlock* block)
    {
        // A scalar read is stored only when it succeeds with four bytes; an array keeps its
        // allocation in the block whatever the read result or size.
        FileSystemDesc desc;
        unsigned long bytesRead;
        unsigned long scalar;
        desc.Init("MACount", "FileSystem");
        int handle = fs->OpenByDesc(&desc);
        if (handle != NO_FILE_HANDLE)
        {
            const int readResult = fs->Read(handle, &scalar, sizeof(scalar), &bytesRead, 0);
            if (readResult != 0 && bytesRead == sizeof(scalar))
                block->Count = scalar;
            fs->CloseFile(handle);
        }
        if (block->Count == 0)
            return;

        desc.Init("MAFlags", "FileSystem");
        handle = fs->OpenByDesc(&desc);
        if (handle != NO_FILE_HANDLE)
        {
            const int readResult = fs->Read(handle, &scalar, sizeof(scalar), &bytesRead, 0);
            if (readResult != 0 && bytesRead == sizeof(scalar))
                block->Flags = scalar;
            fs->CloseFile(handle);
        }

        unsigned long deltaCount = block->Count;
        desc.Init("MADeltas", "FileSystem");
        handle = fs->OpenByDesc(&desc);
        if (handle != NO_FILE_HANDLE)
        {
            if (deltaCount == 0)
                deltaCount = fs->GetSize(handle, 0) / sizeof(MaDelta);
            const unsigned long deltaBytes = deltaCount * sizeof(MaDelta);
            // The wrapped byte size may be smaller than a whole array of records.
            MaDelta* deltas = static_cast<MaDelta*>(operator new(deltaBytes));
            if (deltas != nullptr)
            {
                block->Deltas = deltas;
                fs->Read(handle, deltas, deltaBytes, &bytesRead, 0);
            }
            fs->CloseFile(handle);
        }

        // The MAKeys branch is independent of MADeltas open/allocation/read success.
        if (block->Count <= 1)
            return;
        unsigned long keyCount = block->Count - 1;
        desc.Init("MAKeys", "FileSystem");
        handle = fs->OpenByDesc(&desc);
        if (handle == NO_FILE_HANDLE)
            return;

        if (keyCount == 0)
            keyCount = fs->GetSize(handle, 0) / sizeof(MaKey);
        const unsigned long keyBytes = keyCount * sizeof(MaKey);
        MaKey* keys = static_cast<MaKey*>(operator new(keyBytes));
        if (keys != nullptr)
        {
            block->Keys = keys;
            fs->Read(handle, keys, keyBytes, &bytesRead, 0);
        }
        fs->CloseFile(handle);
    }
} // namespace

CImaData::CImaData() : NameCRC(0), m_RefCount(1)
{
    m_Keys.Count = 0;
    m_Keys.Flags = 0;
    m_Keys.Deltas = nullptr;
    m_Keys.Keys = nullptr;
}

Genresult DACOM_API CImaData::QueryInterface(const char* iid, void** out)
{
    if (std::strcmp(iid, IID_IMA_DATA) != 0)
    {
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }
    AddRef();
    *out = static_cast<IImaData*>(this);
    return GR_OK;
}

unsigned long DACOM_API CImaData::AddRef()
{
    return ++m_RefCount;
}

// The last release frees the object alone and leaves both key buffers allocated.
unsigned long DACOM_API CImaData::Release()
{
    if (m_RefCount != 0)
        --m_RefCount;
    const unsigned long next = m_RefCount;
    if (next == 0)
    {
        m_RefCount = 1;
        operator delete(this);
    }
    return next;
}

MaKeyBlock* DACOM_API CImaData::KeyBlock()
{
    return &m_Keys;
}

void DACOM_API CImaData::CRCOut(unsigned long* out)
{
    *out = NameCRC;
}

CImaInstance::CImaInstance()
    : m_Data(nullptr), m_Time(0.0f), m_Frame(0), m_Next(nullptr), m_Prev(nullptr), m_RefCount(1)
{
    LinkInstance();
}

CImaInstance::~CImaInstance()
{
    UnlinkInstance();
    if (m_Data != nullptr)
    {
        m_Data->Release();
        m_Data = nullptr;
    }
}

Genresult DACOM_API CImaInstance::QueryInterface(const char* iid, void** out)
{
    if (std::strcmp(iid, IID_IMA_INSTANCE) != 0)
    {
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }
    AddRef();
    *out = static_cast<IImaInstance*>(this);
    return GR_OK;
}

unsigned long DACOM_API CImaInstance::AddRef()
{
    return ++m_RefCount;
}

unsigned long DACOM_API CImaInstance::Release()
{
    if (m_RefCount != 0)
        --m_RefCount;
    const unsigned long next = m_RefCount;
    if (next == 0)
    {
        m_RefCount = 1;
        delete this;
    }
    return next;
}

void CImaInstance::AttachData(CImaData* newData)
{
    if (m_Data != nullptr)
    {
        m_Data->Release();
        m_Data = nullptr;
    }
    m_Data = newData;
    if (m_Data != nullptr)
        m_Data->AddRef();
}

MaKeyBlock* DACOM_API CImaInstance::GetKeyBlock()
{
    return m_Data->KeyBlock();
}

void DACOM_API CImaInstance::ResetTime()
{
    m_Frame = 0;
    m_Time = 0.0f;
}

// Advance in seconds and wrap at the last frame. An exact endpoint stays in the current frame.
void DACOM_API CImaInstance::Tick(float dt)
{
    // A NaN dt returns too.
    if (m_Data == nullptr || !(dt > 0.0f))
        return;
    MaKeyBlock* block = GetKeyBlock();
    if (block->Count == 0)
        return;
    double comparisonTime = (double)dt + m_Time;
    m_Time = (float)comparisonTime; // the first compare uses the unrounded sum
    while (comparisonTime > block->Deltas[m_Frame].Duration)
    {
        const double remainingTime = (double)m_Time - block->Deltas[m_Frame].Duration;
        ++m_Frame;
        m_Time = (float)remainingTime; // later compares use the rounded float
        if (m_Frame >= block->Count)
            m_Frame = 0;
        comparisonTime = m_Time;
    }
}

// Interpolate offsets and scale changes from the frame's start key and rates per second.
// Retail: 0x06ec7330
unsigned char DACOM_API CImaInstance::FillUVMatrix(float* out)
{
    // Only a null out returns early.
    if (out == nullptr)
        return 0;
    std::memset(out, 0, UV_MATRIX_ELEMENTS * sizeof(float));
    out[UV_MATRIX_U_SCALE] = 1.0f;
    out[UV_MATRIX_V_SCALE] = 1.0f;
    out[UV_MATRIX_Z_SCALE] = 1.0f;
    out[UV_MATRIX_W_SCALE] = 1.0f;
    MaKeyBlock* block = m_Data->KeyBlock();

    // Frame 0 starts all four key values at zero.
    float uOffsetKey = 0.0f;
    float vOffsetKey = 0.0f;
    float uScaleKey = 0.0f;
    float vScaleKey = 0.0f;
    if (m_Frame != 0)
    {
        const MaKey& key = block->Keys[m_Frame - 1];
        uOffsetKey = key.a;
        vOffsetKey = key.b;
        uScaleKey = key.c;
        vScaleKey = key.d;
    }
    const MaDelta& delta = block->Deltas[m_Frame];
    // Round the V terms to float here. Both U terms stay in double precision.
    const float vOffset = (float)((double)delta.VOffsetRate * m_Time + vOffsetKey);
    const double uScaleDelta = (double)delta.UScaleRate * m_Time + uScaleKey;
    const float vScaleDelta = (float)((double)delta.VScaleRate * m_Time + vScaleKey);
    const double uOffsetDelta = (double)delta.UOffsetRate * m_Time;
    out[UV_MATRIX_V_OFFSET] = vOffset;
    out[UV_MATRIX_U_OFFSET] = (float)(uOffsetDelta + uOffsetKey);
    out[UV_MATRIX_U_SCALE] = (float)(uScaleDelta + 1.0);
    out[UV_MATRIX_V_SCALE] = (float)((double)vScaleDelta + 1.0);
    return 1;
}

CMatAnimAggregate::CMatAnimAggregate() : m_Owner(nullptr) {}

Genresult DACOM_API CMatAnimAggregate::QueryInterface(const char* iid, void** out)
{
    return m_Owner->QueryInterface(iid, out);
}

unsigned long DACOM_API CMatAnimAggregate::AddRef()
{
    return m_Owner->AddRef();
}

unsigned long DACOM_API CMatAnimAggregate::Release()
{
    return m_Owner->Release();
}

Genresult DACOM_API CMatAnimAggregate::Initialize()
{
    return GR_OK;
}

CMaterialAnimationController::CMaterialAnimationController(CMaterialAnimation* owner)
    : m_Owner(owner)
{
}

// Retail: 0x06ec8020
Genresult DACOM_API CMaterialAnimationController::QueryInterface(const char* iid, void** out)
{
    IDAComponent* face;
    if (std::strcmp(iid, IID_IMatAnimLibrary) == 0)
        face = static_cast<IMatAnimLibrary*>(m_Owner);
    else if (std::strcmp(iid, IID_IAggregateComponent) == 0)
        face = static_cast<IAggregateComponent*>(&m_Owner->m_Aggregate);
    else
    {
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }
    face->AddRef();
    *out = face;
    return GR_OK;
}

unsigned long DACOM_API CMaterialAnimationController::AddRef()
{
    return ++m_Owner->m_RefCount;
}

// Retail: 0x06ec80e0
unsigned long DACOM_API CMaterialAnimationController::Release()
{
    if (m_Owner->m_RefCount != 0)
        --m_Owner->m_RefCount;
    const unsigned long next = m_Owner->m_RefCount;
    if (next == 0)
    {
        CMaterialAnimation* deleteOwner = m_Owner;
        deleteOwner->m_RefCount = 1;
        // The owner pointer is held in a local through the teardown.
        delete deleteOwner;
    }
    return next;
}

void CMaterialAnimation::AttachOuter(IDAComponent* outer, IDAComponent** innerOut)
{
    m_Outer = outer;
    if (m_Outer != nullptr)
        *innerOut = static_cast<IDAComponent*>(&m_Controller);
}

CMaterialAnimation::CMaterialAnimation() : m_RefCount(1), m_Outer(nullptr), m_Controller(this)
{
    m_Aggregate.SetOwner(this);
}

CMaterialAnimation::~CMaterialAnimation()
{
    for (size_t index = 0; index < m_CRCMap.size(); ++index)
    {
        if (m_CRCMap[index].Data != nullptr)
        {
            m_CRCMap[index].Data->Release();
            m_CRCMap[index].Data = nullptr;
        }
    }
    m_CRCMap.clear();
}

Genresult DACOM_API CMaterialAnimation::QueryInterface(const char* iid, void** out)
{
    IDAComponent* controlling = m_Outer != nullptr ? m_Outer : &m_Controller;
    return controlling->QueryInterface(iid, out);
}

unsigned long DACOM_API CMaterialAnimation::AddRef()
{
    IDAComponent* controlling = m_Outer != nullptr ? m_Outer : &m_Controller;
    return controlling->AddRef();
}

unsigned long DACOM_API CMaterialAnimation::Release()
{
    IDAComponent* controlling = m_Outer != nullptr ? m_Outer : &m_Controller;
    return controlling->Release();
}

void CMaterialAnimation::StoreData(unsigned long crc, CImaData* data)
{
    size_t index = 0;
    while (index < m_CRCMap.size() && m_CRCMap[index].CRC != crc)
        ++index;
    if (index == m_CRCMap.size())
    {
        CRCAnimSlot slot;
        slot.CRC = crc;
        slot.Data = nullptr;
        m_CRCMap.push_back(slot);
    }
    if (m_CRCMap[index].Data == data)
        return;
    if (m_CRCMap[index].Data != nullptr)
    {
        m_CRCMap[index].Data->Release();
        m_CRCMap[index].Data = nullptr;
    }
    m_CRCMap[index].Data = data;
    if (data != nullptr)
        data->AddRef();
}

// The group and the CRC lookup each keep a reference to every animation they store.
// Retail: 0x06ec6e40
void* DACOM_API CMaterialAnimation::LoadAnimationGroup(IFileSystem* fileSystem)
{
    // Each subdirectory is read through a child filesystem.
    IFileSystem* fs = fileSystem;
    if (fs->OpenNode("MaterialAnim") == 0)
        return nullptr;

    MatAnimLoadGroup* group = nullptr;
    WIN32_FIND_DATAA findData;
    const int find = fileSystem->FindFirst("*.*", &findData);
    if (find != NO_FILE_HANDLE)
    {
        do
        {
            const char* childName = findData.cFileName;
            if ((findData.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0 || childName[0] == '.')
                continue;

            const unsigned long crc = DACOM_CRC::GetCRC32(childName);
            CImaData* data = new CImaData();
            data->NameCRC = crc;
            FileSystemDesc desc;
            desc.Init(childName, "FileSystem");
            desc.FindHandle = (unsigned long)find;
            IFileSystem* childFs = nullptr;
            const Genresult result = fs->CreateInstance(
                &desc, (void**)&childFs);
            if (result >= 0)
            {
                // ParseMaKeys always succeeds, including for missing key files.
                ParseMaKeys(childFs, data->KeyBlock());
                if (group == nullptr)
                    group = new MatAnimLoadGroup();
                StoreData(data->NameCRC, data);
                MatAnimLoadEntry entry;
                entry.CRC = data->NameCRC;
                entry.Data = data;
                data->AddRef(); // temporary smart-pointer copy
                group->Entries.push_back(entry);
                data->AddRef(); // the copy stored in the group
                data->Release(); // the temporary copy
            }
            data->Release();
            if (childFs != nullptr)
                childFs->Release();
        } while (fileSystem->FindNext((unsigned long)find, &findData) != 0);
    }
    // OpenNode("..") after enumeration; there is no FindClose call.
    fs->OpenNode("..");
    return group;
}

// Remove matches by CRC even if a later load has replaced the animation for that name.
// Retail: 0x06ec70c0
Genresult DACOM_API CMaterialAnimation::UnloadAnimationGroup(void* groupHandle)
{
    if (groupHandle == nullptr || groupHandle == (void*)(uintptr_t)-1)
        return GR_OK;

    MatAnimLoadGroup* group = static_cast<MatAnimLoadGroup*>(groupHandle);
    // Remove every live CRC before releasing any group reference.
    for (size_t entryIndex = 0; entryIndex < group->Entries.size(); ++entryIndex)
    {
        unsigned long crc;
        group->Entries[entryIndex].Data->CRCOut(&crc);
        size_t mapIndex = 0;
        while (mapIndex < m_CRCMap.size())
        {
            if (m_CRCMap[mapIndex].CRC != crc)
            {
                ++mapIndex;
                continue;
            }
            CImaData* data = m_CRCMap[mapIndex].Data;
            m_CRCMap.erase(m_CRCMap.begin() + mapIndex);
            if (data != nullptr)
                data->Release();
        }
    }
    // Each group node is unlinked before its payload is released.
    while (!group->Entries.empty())
    {
        CImaData* data = group->Entries.front().Data;
        group->Entries.erase(group->Entries.begin());
        if (data != nullptr)
            data->Release();
    }
    delete group;
    return GR_OK;
}

// A successful lookup gives the caller a new instance that retains its animation data.
// Retail: 0x06ec7190
Genresult DACOM_API CMaterialAnimation::CreateAnimationInstance(int /*param1*/,
                                                                const NameKey* query,
                                                                IImaInstance** outInstance)
{
    // A lookup miss leaves *outInstance untouched.
    const unsigned long crc = query->CRC;
    size_t mapIndex = 0;
    while (mapIndex < m_CRCMap.size() && m_CRCMap[mapIndex].CRC != crc)
        ++mapIndex;
    if (mapIndex == m_CRCMap.size())
        return GR_GENERIC;
    CImaInstance* inst = new CImaInstance();
    // Reload the map payload after construction.
    inst->AttachData(m_CRCMap[mapIndex].Data);
    *outInstance = inst;
    return GR_OK;
}

// Only filter -1 advances the shared list of live instances.
// Retail: 0x06ec7430
Genresult DACOM_API CMaterialAnimation::TickAnimationInstances(int filter, float dt)
{
    if (filter != -1)
        return GR_OK;
    CImaInstance* inst = s_ImaHead;
    while (inst != nullptr)
    {
        inst->Tick(dt);
        inst = inst->GetNext();
    }
    return GR_OK;
}
