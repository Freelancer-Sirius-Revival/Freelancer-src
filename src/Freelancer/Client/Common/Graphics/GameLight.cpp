// The game light (CGameLight): the gamelit enable list, the light block pool, construction and
// destruction, the free-motion and local-transform setters, the light animations of
// fx\lightanim.ini and their tick, and the walks over all game lights (tick, system leave,
// teardown).
//
// The class is described in GameLight.h; the CEngineLight base is in EngineLight.cpp.
//
// Retail: freelancer.exe, Client\space\gamelit.cpp.

#include "GameLight.h"

#include "Common/Csys.h"
#include "Common/Heap.h"
#include "Common/Hierarchy.h"
#include "Common/INIReader.h"
#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "DACOM/DACOM.h"
#include "Core/Globals.h"
#include "X86Math/X86Math.h"

#include <stdlib.h>
#include <string.h>
#include <new>

// Helpers local to this file.
namespace
{
    // The gamelit enable list: count, head, tail, chained through CGameLight::m_ListNext /
    // m_ListPrev.
    int s_GameLightCount = 0;
    CGameLight* s_GameLightHead = nullptr;
    CGameLight* s_GameLightTail = nullptr;

    // The virtual delete, Enable and Disable, as the original dispatches them.

    void GameLightCallDestroy(CGameLight* light)
    {
        delete light;
    }

    bool GameLightCallEnable(CGameLight* light)
    {
        return light->Enable();
    }

    void GameLightCallDisable(CGameLight* light)
    {
        light->Disable();
    }
} // namespace

// The CEngineLight base is at the start of a CGameLight; null remains null.
CEngineLight* EngineLightGameListHead()
{
    return s_GameLightHead;
}

CEngineLight* EngineLightGameListNext(CEngineLight* light)
{
    // m_ListNext of the CGameLight containing this CEngineLight base.
    return static_cast<CGameLight*>(light)->GetListNext();
}

// The enabled list holds one reference regardless of repeated Enable calls.
// Retail: 0x00537690
bool CGameLight::Enable()
{
    if ((GetFlags() & LIGHT_FLAG_ENABLED) != 0)
        return true;
    if (!CEngineLight::Enable())
        return false;
    // Append at the tail, count and reference.
    m_ListPrev = s_GameLightTail;
    if (s_GameLightTail != nullptr)
        s_GameLightTail->m_ListNext = this;
    else
        s_GameLightHead = this;
    s_GameLightTail = this;
    m_ListNext = nullptr;
    ++s_GameLightCount;
    ++m_RefCount;
    return true;
}

// Removing the light from the enabled list can release its last reference.
// Retail: 0x005376f0
void CGameLight::Disable()
{
    if ((GetFlags() & LIGHT_FLAG_ENABLED) == 0)
        return;
    CEngineLight::Disable();
    CGameLight* const prev = m_ListPrev;
    if (prev == nullptr)
    {
        s_GameLightHead = m_ListNext;
        if (s_GameLightHead != nullptr)
            s_GameLightHead->m_ListPrev = nullptr;
        else
            s_GameLightTail = nullptr;
    }
    else if (m_ListNext == nullptr)
    {
        s_GameLightTail = prev;
        prev->m_ListNext = nullptr;
    }
    else
    {
        prev->m_ListNext = m_ListNext;
        m_ListNext->m_ListPrev = m_ListPrev;
    }
    // Clear the links, count and reference; deleted at <= 0.
    m_ListPrev = nullptr;
    m_ListNext = nullptr;
    --s_GameLightCount;
    int const remaining = --m_RefCount;
    if (remaining <= 0)
        GameLightCallDestroy(this);
}

// Retail: 0x005377a0
void CGameLight::SetFreeMotionOffset(float const* offset)
{
    // The free-motion velocity Tick integrates. No null tests.
    m_VelocityX = offset[0];
    m_VelocityY = offset[1];
    m_VelocityZ = offset[2];
}

// Retail: 0x005377c0
void CGameLight::AttachLocalXform(int engineIndex, Transform const* localXform)
{
    // No null test inside: all eight call sites test the light first.
    m_EngineIndex = engineIndex;
    m_LocalXform = *localXform;

    Transform const* const instance =
        DALib::g_Engine->GetInstanceTransform(engineIndex);


    Transform world;
    MathEngineCached(g_GameLightMath)->MulTransform(world, *instance, m_LocalXform);

    // Copied to a second local first, as in the original.
    Transform const copy = world;
    SetTransform(&copy.rotation, &copy.translation);

    // The free-motion velocity = 0.
    m_VelocityX = 0.0f;
    m_VelocityY = 0.0f;
    m_VelocityZ = 0.0f;
}

// Variables local to this file.
namespace
{
    // The animations of fx\lightanim.ini.
    COwnerList<Light::CAnimationArch> s_LightAnimations;

    // The CGameLight block pool (element size 0x12C, no limit on free blocks).
    // GameLightHeapAlloc and CreatePoint allocate from it, CGameLight::operator delete returns
    // every deleted light to it, and GameLightHeapShrink shrinks it.
    Heap s_GameLightHeap(0x12c, -1);

} // namespace

// Retail: 0x005374e0
CGameLight* GameLightConstruct(CGameLight* light)
{
    return ::new (light) CGameLight;
}

CGameLight::CGameLight() : CEngineLight(LIGHT_NONE)
{
    // No null test; the list links are not written (CGameLight::Enable sets them).
    m_RefCount = 1;
    memset(&m_Anim, 0, sizeof(m_Anim));
    m_Anim.CurrentIndex = -1;
    m_Anim.Elapsed = -1.0f;
    m_EngineIndex = 0xffffffff;
    TransformSetIdentity(m_LocalXform);
    m_VelocityX = 0.0f;
    m_VelocityY = 0.0f;
    m_VelocityZ = 0.0f;
}

// Retail: 0x00537af0
CGameLight* CGameLight::CreatePoint(Vector const* pos3, unsigned char const rgb[3], float range)
{
    // The block comes straight from the pool (not through GameLightHeapAlloc).
    void* const mem = s_GameLightHeap.Malloc();
    // The original skips only the constructor on a null block and then calls the setters and
    // Enable on null. Here null is returned at once, as when the light cannot be enabled; the
    // caller (CLauncher muzzle flash, CliLauncher.cpp) tests for null.
    if (mem == nullptr)
        return nullptr;
    CGameLight* const light = GameLightConstruct(static_cast<CGameLight*>(mem));
    light->SetType(LIGHT_POINT, true);
    light->SetPosition(pos3);
    light->SetColorBytes(rgb);
    light->SetRadius(range);
    if (light->Enable())
        return light;

    int const remaining = --light->m_RefCount;
    if (remaining <= 0)
    {
        delete light;
    }
    // The original passes the range as a double for this %d; here it is an int (truncated).
    // Not reached: Enable always succeeds (CEngineLight::Enable).
    g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Could not load light of range %d",
          "E:\\FL\\Scratch\\Source\\Client\\space\\gamelit.cpp", 0x203,
          (int)range);
    return nullptr;
}

Light::CAnimationArch::CAnimationArch()
    : COwnerList<AnimFrame>(), NameLen(0), KeyBuffers(true)
{
    Name[0] = '\0';
}

// Retail: 0x00538560
Light::CAnimationArch::~CAnimationArch()
{
    // free() each spare copy and clear the slot; the member's and base's destructors then
    // run.
    for (MetaNode<void>* node = KeyBuffers.GetHead(); node != nullptr; node = node->Next)
    {
        ::free(node->Data);
        node->Data = nullptr;
    }
}

// Retail: 0x00538b20
void LightAnimationLoad(char const* path)
{
    INIReader reader;
    if (!reader.Open(path, false) || !reader.ReadHeader())
        return;

    do
    {
        if (!reader.IsHeader("LightAnim"))
            continue;

        Light::CAnimationArch* const anim = new Light::CAnimationArch();
        Light::AnimFrame* lastFrame = nullptr; // cleared per section
        while (reader.ReadValue())
        {
            if (reader.IsValue("name"))
            {
                char const* const value = reader.GetValueString();
                if (value == nullptr)
                {
                    anim->NameLen = 0;
                    anim->Name[0] = '\0';
                }
                else
                {
                    anim->NameLen = CopyBoundedString(anim->Name, sizeof(anim->Name), value);
                }
            }
            else if (reader.IsValue("frame"))
            {
                lastFrame = new Light::AnimFrame;
                lastFrame->Time = reader.GetValueFloat(0);
                lastFrame->Color[0] = (unsigned char)(
                    (int)reader.GetValueFloat(1));
                lastFrame->Color[1] = (unsigned char)(
                    (int)reader.GetValueFloat(2));
                lastFrame->Color[2] = (unsigned char)(
                    (int)reader.GetValueFloat(3));
                lastFrame->Intensity = reader.GetValueFloat(4);
                // Only a positive (or unordered) intensity is kept.
                if (lastFrame->Intensity <= 0.0f)
                    lastFrame->Intensity = 0.01f;
                lastFrame->EndMarker = 0;
                anim->Append(lastFrame);
            }
        }

        if (lastFrame != nullptr)
            lastFrame->EndMarker = -1;
        s_LightAnimations.Append(anim);
    } while (reader.ReadHeader());
}

// Retail: 0x00538ab0
void LightAnimationFreeAll()
{
    s_LightAnimations.Free();
}

// Retail: 0x00538e80
Light::CAnimationArch* GameLightFindAnimByName(char const* name)
{
    for (MetaNode<Light::CAnimationArch>* node = s_LightAnimations.GetHead(); node != nullptr;
         node = node->Next)
    {
        if (_stricmp(node->Data->Name, name) == 0)
            return node->Data;
    }
    return nullptr;
}

// Recycle the previous key buffer and scale a private copy for this light.
// Retail: 0x005388e0
void GameLightAnimSlot::BindAnimKeys(Light::CAnimationArch* anim, float newRangeScale,
                                      float intensityScale, float timeScale, float startTime)
{
    if (Def != nullptr)
    {
        Def->KeyBuffers.Append(static_cast<void*>(this->Keys));
        this->Keys = nullptr;
        Def = nullptr;
    }

    Def = anim;
    MetaNode<void>* spare = anim->KeyBuffers.GetHead();
    Light::AnimFrame* buffer;
    if (spare != nullptr)
        buffer = static_cast<Light::AnimFrame*>(spare->Data);
    else
        buffer = static_cast<Light::AnimFrame*>(malloc(anim->Count() * sizeof(Light::AnimFrame)));
    anim->KeyBuffers.Remove(spare); // a null node is a no-op
    this->Keys = buffer;
    KeyCount = (int)Def->Count();

    int index = 0;
    for (MetaNode<Light::AnimFrame>* node = Def->GetHead(); node != nullptr;
         node = node->Next)
    {
        this->Keys[index] = *node->Data;
        this->Keys[index].Time *= timeScale;
        this->Keys[index].Intensity *= intensityScale;
        ++index;
    }

    Elapsed = startTime;
    this->RangeScale = newRangeScale;
    CurrentIndex = 0;

    int const count = KeyCount;
    Light::AnimFrame const* const animKeys = this->Keys;
    // A last key at or before the start time (ordered) ends it here.
    if (animKeys[count - 1].Time <= startTime)
    {
        CurrentIndex = -1;
        return;
    }
    for (int key = 0; key < count; ++key)
    {
        // Keys at or after the start time (and unordered ones) are skipped.
        if (animKeys[key].Time < startTime)
            CurrentIndex = key;
    }
}

// Retail: 0x00537960
bool CGameLight::AttachAnim(Light::CAnimationArch* anim, float intensityScale, float timeScale,
                            float startTime)
{
    this->m_Anim.BindAnimKeys(anim, GetD3d().Range, intensityScale, timeScale,
                            startTime);
    bool const bound = this->m_Anim.Keys != nullptr;
    if (bound)
        ++m_RefCount;
    return bound;
}

// Interpolate colour and radius until the last key. A one-shot then detaches the light.
// Retail: 0x005386d0
void GameLightAnimSlot::TickAnim(float dt, CGameLight* light)
{
    Light::AnimFrame* const animKeys = this->Keys;
    if (animKeys == nullptr)
        return;
    if (CurrentIndex < 0)
        return;

    int const count = KeyCount;
    Light::AnimFrame const* const last = &animKeys[count - 1];
    // The sum stays unrounded on the x87 stack for the compares.
    double const newElapsed = (double)dt + this->Elapsed;
    this->Elapsed = (float)newElapsed;

    // Before the last key (or unordered) scans forward.
    if (!(newElapsed >= last->Time))
    {
        for (int index = CurrentIndex; index < count; ++index)
        {
            // Only a key strictly before Elapsed moves the index.
            if (newElapsed > animKeys[index].Time)
                CurrentIndex = index;
        }
    }
    else
    {
        CurrentIndex = -1;
    }

    int const current = CurrentIndex;
    if (current != -1)
    {
        Light::AnimFrame const& from = animKeys[current];
        Light::AnimFrame const& to = animKeys[current + 1];
        // Round the interpolated value to float before use.
        float const blend = (float)((newElapsed - from.Time) /
                                               ((double)to.Time - from.Time));

        // Per channel in double, truncated, low byte kept.
        unsigned char rgb[3];
        for (int channel = 0; channel < 3; ++channel)
        {
            int const delta =
                (int)to.Color[channel] - (int)from.Color[channel];
            rgb[channel] = (unsigned char)(
                (int)(delta * (double)blend + from.Color[channel]));
        }
        light->SetColorBytes(rgb);

        double const intensity =
            ((double)to.Intensity - from.Intensity) * blend + from.Intensity;
        light->SetRadius((float)(intensity * RangeScale));
        return;
    }

    if (last->EndMarker == -1)
    {
        light->AnimDetach();
        return;
    }

    light->SetColorBytes(last->Color);
    light->SetRadius(last->Intensity * RangeScale);
}

CI3DMathEngine* g_GameLightMath = nullptr;

// Move the light before ticking its animation, which may delete it.
// Retail: 0x00537860
void CGameLight::Tick(float dt)
{
    // No null test on the light: both callers (the list walk GameLightTickAll and the equip
    // light's tick) hand a live one.
    if ((GetFlags() & LIGHT_FLAG_ENABLED) == 0)
        return;
    if (m_EngineIndex == 0xffffffff)
    {
        // x87 precision: the z product is rounded to a float before its add; x and y are
        // rounded once, after theirs.
        double const xv = (double)dt * (double)m_VelocityX;
        double const yv = (double)dt * (double)m_VelocityY;
        float const zv = (float)((double)dt * (double)m_VelocityZ);
        Vector pos;
        pos.x = (float)(xv + (double)GetPosition().x);
        pos.y = (float)(yv + (double)GetPosition().y);
        pos.z = (float)((double)zv + (double)GetPosition().z);
        this->SetPosition(&pos);
    }
    else
    {
        // No null test on the engine or the result.
        Transform const* const instance = DALib::g_Engine->GetInstanceTransform(
            m_EngineIndex);
        Transform world;
        MathEngineCached(g_GameLightMath)->MulTransform(world, *instance, m_LocalXform);
        Transform const copy = world;
        SetTransform(&copy.rotation, &copy.translation);
    }
    if (m_Anim.Keys != nullptr)
        m_Anim.TickAnim(dt, this);
}

// Retail: 0x00538390
void GameLightTickAll(float dt)
{
    // Each light's next is read before its Tick runs.
    CGameLight* light = s_GameLightHead;
    while (light != nullptr)
    {
        CGameLight* const next = light->GetListNext();
        light->Tick(dt);
        light = next;
    }
}

// Detach animations and disable all lights before re-enabling those still referenced.
// Retail: 0x005383c0
void CGameLight::LeaveSystem()
{
    CGameLight* localHead = nullptr;
    CGameLight* localTail = nullptr;
    int localCount = 0;              // never read
    CGameLight* light = s_GameLightHead;
    while (light != nullptr)
    {
        CGameLight* const next = light->m_ListNext;
        ++light->m_RefCount;
        if (light->m_Anim.Keys != nullptr)
        {
            if (light->m_Anim.Def != nullptr)
            {
                light->m_Anim.Def->KeyBuffers.Append(static_cast<void*>(light->m_Anim.Keys));
                light->m_Anim.Keys = nullptr;
                light->m_Anim.Def = nullptr;
            }
            GameLightCallDisable(light);
            int const afterDetach = --light->m_RefCount;
            if (afterDetach <= 0)
            {
                GameLightCallDestroy(light);
                // The original goes on with the destroyed light: it disables it again,
                // releases it a second time and may relink and re-enable it. Here the walk
                // moves on to the next light.
                light = next;
                continue;
            }
        }
        GameLightCallDisable(light);
        int const remaining = --light->m_RefCount;
        if (remaining <= 0)
        {
            GameLightCallDestroy(light);
            // The original skips the relink only for exactly 0 and relinks a light whose count
            // went negative after destroying it. Here no destroyed light is relinked.
            light = next;
            continue;
        }
        light->m_ListPrev = localTail;
        if (localTail != nullptr)
            localTail->m_ListNext = light;
        else
            localHead = light;
        ++localCount;
        localTail = light;
        light->m_ListNext = nullptr;
        light = next;
    }
    (void)localCount;

    // Each local entry unlinked from its neighbours, its links cleared, then re-enabled.
    light = localHead;
    while (light != nullptr)
    {
        CGameLight* const prev = light->m_ListPrev;
        CGameLight* const next = light->m_ListNext;
        if (prev == nullptr)
        {
            if (next != nullptr)
                next->m_ListPrev = nullptr;
        }
        else if (next == nullptr)
        {
            prev->m_ListNext = nullptr;
        }
        else
        {
            prev->m_ListNext = next;
            next->m_ListPrev = light->m_ListPrev;
        }
        light->m_ListPrev = nullptr;
        light->m_ListNext = nullptr;
        GameLightCallEnable(light);
        light = next;
    }
}

// Retail: 0x00538520
void CGameLight::ReleaseAll()
{
    // The list itself is not touched.
    CGameLight* light = s_GameLightHead;
    while (light != nullptr)
    {
        CGameLight* const next = light->m_ListNext;
        int const remaining = --light->m_RefCount;
        if (remaining <= 0)
            GameLightCallDestroy(light);
        light = next;
    }
}

void CGameLight::DetachInstance(long instance)
{
    // Each light's next is read first: AnimDetach and Disable unlink the light and may delete
    // it, never another one.
    CGameLight* light = s_GameLightHead;
    while (light != nullptr)
    {
        CGameLight* const next = light->m_ListNext;
        long const attached = (long)light->m_EngineIndex;
        if (attached != -1 && (attached == instance || IsDescendant(instance, attached)))
        {
            light->m_EngineIndex = 0xffffffff;
            // AnimDetach disables the light as well.
            if (light->m_Anim.Keys != nullptr)
                light->AnimDetach();
            else
                light->Disable();
        }
        light = next;
    }
}

// Retail: 0x00537a90
void* GameLightHeapAlloc(size_t size)
{
    // CGameLight's operator new.
    if (size != 0x12c)
        return malloc(size);
    return s_GameLightHeap.Malloc();
}

// Retail: 0x00537ab0
void GameLightHeapShrink()
{
    s_GameLightHeap.Shrink();
}

// Retail: 0x00537ac0
void CGameLight::AddRef()
{
    // No null test (every caller tests or dereferences the light first).
    ++m_RefCount;
}

// Retail: 0x00537ad0
int CGameLight::Release()
{
    // At <= 0 the light is deleted; the new count returned. No null test.
    int const next = m_RefCount - 1;
    m_RefCount = next;
    if (next <= 0)
    {
        delete this;
    }
    return next;
}

// Hand the key buffer back before dropping the list and animation references.
// Retail: 0x005379b0
void CGameLight::AnimDetach()
{
    if (m_Anim.Keys == nullptr)
        return;
    if (m_Anim.Def != nullptr)
    {
        m_Anim.Def->KeyBuffers.Append(static_cast<void*>(m_Anim.Keys));
        m_Anim.Keys = nullptr;
        m_Anim.Def = nullptr;
    }

    Disable();
    int const remaining = --m_RefCount;
    if (remaining <= 0)
        delete this;
}

// Retail: 0x00537a40
void CGameLight::Load(INIReader* reader)
{
    // Every value of the [LightSource] section goes to ReadValue (value string fetched before
    // the key name, as in the original), then Enable.
    while (reader->ReadValue())
    {
        char const* const value = reader->GetValueString();
        char const* const name = reader->GetNamePtr();
        this->ReadValue(name, value);
    }
    Enable();
}

CGameLight::~CGameLight()
{
    Light::CAnimationArch* const def = m_Anim.Def;
    if (def != nullptr)
    {
        def->KeyBuffers.Append(static_cast<void*>(m_Anim.Keys));
        m_Anim.Keys = nullptr;
        m_Anim.Def = nullptr;
    }
}

// Retail: 0x005375a0
void CGameLight::operator delete(void* memory)
{
    s_GameLightHeap.Free(memory);
}

// The grid's root node.
FLightGridNode g_LightGridRoot = {};

// Variables and helpers local to this file.
namespace
{
    int const LIGHT_GRID_POOL_SIZE = 256;

    // Payload pool and free list.
    FLightGridPayload s_LightPayloadPool[LIGHT_GRID_POOL_SIZE] = {};
    FLightGridPayload* s_LightPayloadFree = nullptr;

    // Tree node pool and free list.
    FLightGridNode s_LightTreePool[LIGHT_GRID_POOL_SIZE] = {};
    FLightGridNode* s_LightTreeFree = nullptr;

    // The body shared by LightGridStaticInit, LightGridRebuild and LightGridReset: the root's
    // children, payload and cell zeroed, HalfSize set, and each pool rethreaded through its
    // first member only (element i -> element i-1, the head the last element).
    void LightGridResetPools(int rootHalfSize)
    {
        g_LightGridRoot.Child[0] = nullptr;
        g_LightGridRoot.Child[1] = nullptr;
        g_LightGridRoot.Child[2] = nullptr;
        g_LightGridRoot.Child[3] = nullptr;
        g_LightGridRoot.Payload = nullptr;
        g_LightGridRoot.CellX = 0;
        g_LightGridRoot.CellZ = 0;
        g_LightGridRoot.HalfSize = rootHalfSize;

        FLightGridPayload* payloadPrev = nullptr;
        for (int i = 0; i < LIGHT_GRID_POOL_SIZE; ++i)
        {
            s_LightPayloadPool[i].Next = payloadPrev;
            payloadPrev = &s_LightPayloadPool[i];
        }
        s_LightPayloadFree = payloadPrev;

        FLightGridNode* treePrev = nullptr;
        for (int i = 0; i < LIGHT_GRID_POOL_SIZE; ++i)
        {
            s_LightTreePool[i].Child[0] = treePrev;
            treePrev = &s_LightTreePool[i];
        }
        s_LightTreeFree = treePrev;
    }

    // The grid's side length in world units: the static initializer's, then the one
    // LightGridRebuild sets. The root's HalfSize is half of it.
    int const LIGHT_GRID_INITIAL_EXTENT = 36000;
    int const LIGHT_GRID_EXTENT = 200000;

    // The grid extent: LIGHT_GRID_INITIAL_EXTENT from the static initializer, LIGHT_GRID_EXTENT
    // once LightGridRebuild has run. LightGridReset halves it into the root's HalfSize.
    int s_LightGridExtent = 0;

    FLightGridNode* LightGridAllocTreeNode()
    {
        FLightGridNode* node = s_LightTreeFree;
        if (node == nullptr)
            return nullptr;
        s_LightTreeFree = node->Child[0];
        node->Child[0] = nullptr;
        node->Child[1] = nullptr;
        node->Child[2] = nullptr;
        node->Child[3] = nullptr;
        node->Payload = nullptr;
        return node;
    }

    FLightGridPayload* LightGridAllocPayload()
    {
        FLightGridPayload* node = s_LightPayloadFree;
        if (node == nullptr)
            return nullptr;
        s_LightPayloadFree = node->Next;
        node->Next = nullptr;
        return node;
    }

    // A light can reach several quadrants. SceneObjDraw removes duplicates by light pointer.
    // Retail: 0x00537d20
    void LightGridInsert(FLightGridNode* node, FLightGridPayload const* record)
    {
        if (node == nullptr || record == nullptr)
            return;

        int radius = record->Range;
        FLightGridNode* cur = node;
        while (radius <= cur->HalfSize)
        {
            int relX = record->Ix - cur->CellX;
            int relZ = record->Iz - cur->CellZ;

            if (relX < radius)
            {
                if (relZ < radius)
                {
                    FLightGridNode* child = cur->Child[1];
                    if (child == nullptr)
                    {
                        child = LightGridAllocTreeNode();
                        if (child == nullptr)
                            goto AfterChild1;
                        int half = cur->HalfSize / 2;
                        child->HalfSize = half;
                        child->CellX = cur->CellX - half;
                        child->CellZ = cur->CellZ - half;
                        cur->Child[1] = child;
                    }
                    LightGridInsert(child, record);
                }
            AfterChild1:
                if (-relZ < radius)
                {
                    FLightGridNode* child = cur->Child[3];
                    if (child == nullptr)
                    {
                        child = LightGridAllocTreeNode();
                        if (child == nullptr)
                            goto AfterChild3;
                        int half = cur->HalfSize / 2;
                        child->HalfSize = half;
                        child->CellX = cur->CellX - half;
                        child->CellZ = cur->CellZ + half;
                        cur->Child[3] = child;
                    }
                    LightGridInsert(child, record);
                }
            }
        AfterChild3:
            if (radius <= -relX)
                return;
            if (relZ < radius)
            {
                FLightGridNode* child = cur->Child[0];
                if (child == nullptr)
                {
                    child = LightGridAllocTreeNode();
                    if (child == nullptr)
                        goto AfterChild0;
                    int half = cur->HalfSize / 2;
                    child->HalfSize = half;
                    child->CellX = cur->CellX + half;
                    child->CellZ = cur->CellZ - half;
                    cur->Child[0] = child;
                }
                LightGridInsert(child, record);
            }
        AfterChild0:
            if (radius <= -relZ)
                return;
            {
                FLightGridNode* child = cur->Child[2];
                if (child == nullptr)
                {
                    child = LightGridAllocTreeNode();
                    if (child == nullptr)
                        return;
                    int half = cur->HalfSize / 2;
                    child->HalfSize = half;
                    child->CellX = cur->CellX + half;
                    child->CellZ = cur->CellZ + half;
                    cur->Child[2] = child;
                }
                radius = record->Range;
                cur = child;
            }
        }

        FLightGridPayload* payload = LightGridAllocPayload();
        if (payload == nullptr)
            return;
        payload->Next = cur->Payload;
        payload->Light = record->Light;
        payload->Ix = record->Ix;
        payload->Iz = record->Iz;
        payload->Range = record->Range;
        cur->Payload = payload;
    }

    // Reset the pools and insert every enabled light of the gamelit list.
    // Retail: 0x00537c30
    void LightGridRebuildImpl()
    {
        s_LightGridExtent = LIGHT_GRID_EXTENT;
        LightGridResetPools(LIGHT_GRID_EXTENT / 2);

        for (CEngineLight* light = EngineLightGameListHead(); light != nullptr;
             light = EngineLightGameListNext(light))
        {
            if ((light->GetFlags() & LIGHT_FLAG_ENABLED) == 0)
                continue;
            FLightGridPayload record;
            record.Next = nullptr;
            record.Light = light;
            record.Ix = (int)light->GetPosition().x;
            record.Iz = (int)light->GetPosition().z;
            record.Range = (int)light->GetD3d().Range;
            LightGridInsert(&g_LightGridRoot, &record);
        }
    }
} // namespace

// The static initializer: the initial extent, half of it as the root's HalfSize, pools
// threaded.
// Retail: 0x00537ba0
bool LightGridStaticInit()
{
    s_LightGridExtent = LIGHT_GRID_INITIAL_EXTENT;
    LightGridResetPools(LIGHT_GRID_INITIAL_EXTENT / 2);
    return true;
}

void LightGridRebuild()
{
    LightGridRebuildImpl();
}

// Retail: 0x005382f0
void LightGridReset()
{
    // halfSize = s_LightGridExtent / 2 (signed, rounds toward zero), then the same root/pool
    // reset.
    LightGridResetPools(s_LightGridExtent / 2);
}
