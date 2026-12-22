// CGameLight, the animations of fx\lightanim.ini, and the grid of the lights.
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

namespace
{
    // The lights that are on, linked by m_ListNext and m_ListPrev.
    CGameLight* s_GameLightHead = nullptr;
    CGameLight* s_GameLightTail = nullptr;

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

CEngineLight* EngineLightGameListHead()
{
    return s_GameLightHead;
}

CEngineLight* EngineLightGameListNext(CEngineLight* light)
{
    return static_cast<CGameLight*>(light)->GetListNext();
}

// The list holds one reference.
// Retail: 0x00537690
bool CGameLight::Enable()
{
    if ((GetFlags() & LIGHT_FLAG_ENABLED) != 0)
        return true;
    if (!CEngineLight::Enable())
        return false;
    m_ListPrev = s_GameLightTail;
    if (s_GameLightTail != nullptr)
        s_GameLightTail->m_ListNext = this;
    else
        s_GameLightHead = this;
    s_GameLightTail = this;
    m_ListNext = nullptr;
    ++m_RefCount;
    return true;
}

// Can delete the light.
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
    m_ListPrev = nullptr;
    m_ListNext = nullptr;
    int const remaining = --m_RefCount;
    if (remaining <= 0)
        GameLightCallDestroy(this);
}

// Retail: 0x005377a0
void CGameLight::SetFreeMotionOffset(float const* offset)
{
    m_VelocityX = offset[0];
    m_VelocityY = offset[1];
    m_VelocityZ = offset[2];
}

// Retail: 0x005377c0
void CGameLight::AttachLocalXform(int engineIndex, Transform const* localXform)
{
    m_EngineIndex = engineIndex;
    m_LocalXform = *localXform;

    Transform const* const instance =
        DALib::g_Engine->GetInstanceTransform(engineIndex);


    Transform world = MultiplyTransforms(*instance, m_LocalXform);
    SetTransform(&world.rotation, &world.translation);

    m_VelocityX = 0.0f;
    m_VelocityY = 0.0f;
    m_VelocityZ = 0.0f;
}

namespace
{
    COwnerList<Light::CAnimationArch> s_LightAnimations;

    const int HEAP_NO_FREE_LIMIT = -1;

    const float UNBOUND_ANIM_ELAPSED = -1.0f;

    // For a frame whose intensity is zero or negative.
    const float MIN_ANIM_INTENSITY = 0.01f;

    // The memory of all game lights.
    Heap s_GameLightHeap(sizeof(CGameLight), HEAP_NO_FREE_LIMIT);

} // namespace

// Retail: 0x005374e0
CGameLight* GameLightConstruct(CGameLight* light)
{
    return ::new (light) CGameLight;
}

CGameLight::CGameLight() : CEngineLight(LIGHT_NONE)
{
    // m_ListNext and m_ListPrev are set by Enable.
    m_RefCount = 1;
    memset(&m_Anim, 0, sizeof(m_Anim));
    m_Anim.CurrentIndex = GameLightAnimSlot::ANIM_PAST_END;
    m_Anim.Elapsed = UNBOUND_ANIM_ELAPSED;
    m_EngineIndex = NO_ENGINE_INSTANCE;
    TransformSetIdentity(m_LocalXform);
    m_VelocityX = 0.0f;
    m_VelocityY = 0.0f;
    m_VelocityZ = 0.0f;
}

// Retail: 0x00537af0
CGameLight* CGameLight::CreatePoint(Vector const* pos3, unsigned char const rgb[3], float range)
{
    void* const mem = s_GameLightHeap.Malloc();
    if (mem == nullptr)
        return nullptr;
    CGameLight* const light = GameLightConstruct(static_cast<CGameLight*>(mem));
    light->SetType(LIGHT_POINT, true);
    light->SetPosition(pos3);
    light->SetColorBytes(rgb);
    light->SetRadius(range);
    light->Enable();
    return light;
}

Light::CAnimationArch::CAnimationArch()
    : COwnerList<AnimFrame>(), KeyBuffers(true)
{
    Name[0] = '\0';
}

// Retail: 0x00538560
Light::CAnimationArch::~CAnimationArch()
{
    // The base class deletes the frames.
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
        Light::AnimFrame* lastFrame = nullptr;
        while (reader.ReadValue())
        {
            if (reader.IsValue("name"))
            {
                char const* const value = reader.GetValueString();
                if (value == nullptr)
                    anim->Name[0] = '\0';
                else
                    CopyBoundedString(anim->Name, sizeof(anim->Name), value);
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
                if (lastFrame->Intensity <= 0.0f)
                    lastFrame->Intensity = MIN_ANIM_INTENSITY;
                lastFrame->EndMarker = Light::AnimFrame::END_MARKER_NONE;
                anim->Append(lastFrame);
            }
        }

        // The light changes from one frame to the next. A single frame at time 0 ends the animation
        // at once.
        if (lastFrame == nullptr || (anim->Count() == 1 && lastFrame->Time > 0.0f))
        {
            g_Fdump(FDUMP_ERROR,
                    "%s(%d) : *** ERROR: %s: [LightAnim] %s has fewer than two lines \"frame\"; "
                    "the animation is left out\n",
                    __FILE__, __LINE__, path, anim->Name);
            delete anim;
            continue;
        }

        lastFrame->EndMarker = Light::AnimFrame::END_MARKER_ONE_SHOT;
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

// Retail: 0x005388e0
void GameLightAnimSlot::BindAnimKeys(Light::CAnimationArch* anim, float newRangeScale,
                                      float intensityScale, float timeScale, float startTime)
{
    if (Def != nullptr)
        Def->KeyBuffers.Append(static_cast<void*>(this->Keys));

    Def = anim;
    MetaNode<void>* spare = anim->KeyBuffers.GetHead();
    Light::AnimFrame* buffer;
    if (spare != nullptr)
        buffer = static_cast<Light::AnimFrame*>(spare->Data);
    else
        buffer = static_cast<Light::AnimFrame*>(malloc(anim->Count() * sizeof(Light::AnimFrame)));
    anim->KeyBuffers.Remove(spare); // does nothing for null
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
    if (animKeys[count - 1].Time <= startTime)
    {
        CurrentIndex = ANIM_PAST_END;
        return;
    }
    for (int key = 0; key < count; ++key)
    {
        if (animKeys[key].Time < startTime)
            CurrentIndex = key;
    }
}

// False without an animation, for example when fx\lightanim.ini does not have the name.
// Retail: 0x00537960
bool CGameLight::AttachAnim(Light::CAnimationArch* anim, float intensityScale, float timeScale,
                            float startTime)
{
    if (anim == nullptr)
        return false;
    this->m_Anim.BindAnimKeys(anim, GetD3d().Range, intensityScale, timeScale,
                            startTime);
    bool const bound = this->m_Anim.Keys != nullptr;
    if (bound)
        ++m_RefCount;
    return bound;
}

// Can delete light.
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
    this->Elapsed += dt;

    if (this->Elapsed < last->Time)
    {
        for (int index = CurrentIndex; index < count; ++index)
        {
            if (this->Elapsed > animKeys[index].Time)
                CurrentIndex = index;
        }
    }
    else
    {
        CurrentIndex = ANIM_PAST_END;
    }

    int const current = CurrentIndex;
    if (current != ANIM_PAST_END)
    {
        Light::AnimFrame const& from = animKeys[current];
        Light::AnimFrame const& to = animKeys[current + 1];
        float const blend = (this->Elapsed - from.Time) / (to.Time - from.Time);

        unsigned char rgb[3];
        for (int channel = 0; channel < 3; ++channel)
        {
            int const delta = to.Color[channel] - from.Color[channel];
            rgb[channel] = (unsigned char)(int)(from.Color[channel] + delta * blend);
        }
        light->SetColorBytes(rgb);

        float const intensity = from.Intensity + (to.Intensity - from.Intensity) * blend;
        light->SetRadius(intensity * RangeScale);
        return;
    }

    if (last->EndMarker == Light::AnimFrame::END_MARKER_ONE_SHOT)
    {
        light->AnimDetach();
        return;
    }

    light->SetColorBytes(last->Color);
    light->SetRadius(last->Intensity * RangeScale);
}

// The animation comes last, because it can delete the light.
// Retail: 0x00537860
void CGameLight::Tick(float dt)
{
    if ((GetFlags() & LIGHT_FLAG_ENABLED) == 0)
        return;
    if (m_EngineIndex == NO_ENGINE_INSTANCE)
    {
        Vector pos = GetPosition();
        pos.x += m_VelocityX * dt;
        pos.y += m_VelocityY * dt;
        pos.z += m_VelocityZ * dt;
        this->SetPosition(&pos);
    }
    else
    {
        Transform const* const instance = DALib::g_Engine->GetInstanceTransform(
            m_EngineIndex);
        Transform world = MultiplyTransforms(*instance, m_LocalXform);
        SetTransform(&world.rotation, &world.translation);
    }
    if (m_Anim.Keys != nullptr)
        m_Anim.TickAnim(dt, this);
}

// Retail: 0x00538390
void GameLightTickAll(float dt)
{
    // Tick can delete the light.
    CGameLight* light = s_GameLightHead;
    while (light != nullptr)
    {
        CGameLight* const next = light->GetListNext();
        light->Tick(dt);
        light = next;
    }
}

// The reference keeps each light alive while it is switched off.
// Retail: 0x005383c0
void CGameLight::LeaveSystem()
{
    CGameLight* localHead = nullptr;
    CGameLight* localTail = nullptr;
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
                light = next;
                continue;
            }
        }
        GameLightCallDisable(light);
        int const remaining = --light->m_RefCount;
        if (remaining <= 0)
        {
            GameLightCallDestroy(light);
            light = next;
            continue;
        }
        light->m_ListPrev = localTail;
        if (localTail != nullptr)
            localTail->m_ListNext = light;
        else
            localHead = light;
        localTail = light;
        light->m_ListNext = nullptr;
        light = next;
    }

    // Switch the remaining lights on again.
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
    // Can delete light, but no other one.
    CGameLight* light = s_GameLightHead;
    while (light != nullptr)
    {
        CGameLight* const next = light->m_ListNext;
        long const attached = (long)light->m_EngineIndex;
        if (attached != INVALID_INSTANCE_INDEX && (attached == instance || IsDescendant(instance, attached)))
        {
            light->m_EngineIndex = NO_ENGINE_INSTANCE;
            // AnimDetach also switches the light off.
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
    if (size != sizeof(CGameLight))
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
    ++m_RefCount;
}

// Retail: 0x00537ad0
int CGameLight::Release()
{
    int const next = m_RefCount - 1;
    m_RefCount = next;
    if (next <= 0)
    {
        delete this;
    }
    return next;
}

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
        def->KeyBuffers.Append(static_cast<void*>(m_Anim.Keys));
}

// Retail: 0x005375a0
void CGameLight::operator delete(void* memory)
{
    s_GameLightHeap.Free(memory);
}

LightGridNode g_LightGridRoot = {};

namespace
{
    int const LIGHT_GRID_POOL_SIZE = 256;

    LightGridPayload s_LightPayloadPool[LIGHT_GRID_POOL_SIZE] = {};
    LightGridPayload* s_LightPayloadFree = nullptr;

    LightGridNode s_LightTreePool[LIGHT_GRID_POOL_SIZE] = {};
    LightGridNode* s_LightTreeFree = nullptr;

    // Empty the tree and put all nodes into the free lists.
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

        LightGridPayload* payloadPrev = nullptr;
        for (int i = 0; i < LIGHT_GRID_POOL_SIZE; ++i)
        {
            s_LightPayloadPool[i].Next = payloadPrev;
            payloadPrev = &s_LightPayloadPool[i];
        }
        s_LightPayloadFree = payloadPrev;

        LightGridNode* treePrev = nullptr;
        for (int i = 0; i < LIGHT_GRID_POOL_SIZE; ++i)
        {
            s_LightTreePool[i].Child[0] = treePrev;
            treePrev = &s_LightTreePool[i];
        }
        s_LightTreeFree = treePrev;
    }

    // The side of the grid in units, before and after the first LightGridRebuild.
    int const LIGHT_GRID_INITIAL_EXTENT = 36000;
    int const LIGHT_GRID_EXTENT = 200000;

    int s_LightGridExtent = 0;

    LightGridNode* LightGridAllocTreeNode()
    {
        LightGridNode* node = s_LightTreeFree;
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

    LightGridPayload* LightGridAllocPayload()
    {
        LightGridPayload* node = s_LightPayloadFree;
        if (node == nullptr)
            return nullptr;
        s_LightPayloadFree = node->Next;
        return node;
    }

    // The user of the grid must remove duplicates.
    // Retail: 0x00537d20
    void LightGridInsert(LightGridNode* node, LightGridPayload const* record)
    {
        if (node == nullptr || record == nullptr)
            return;

        int radius = record->Range;
        LightGridNode* cur = node;
        while (radius <= cur->HalfSize)
        {
            int relX = record->Ix - cur->CellX;
            int relZ = record->Iz - cur->CellZ;

            if (relX < radius)
            {
                if (relZ < radius)
                {
                    LightGridNode* child = cur->Child[LIGHT_GRID_MINUS_X_MINUS_Z];
                    if (child == nullptr)
                    {
                        child = LightGridAllocTreeNode();
                        if (child == nullptr)
                            goto AfterChild1;
                        int half = cur->HalfSize / 2;
                        child->HalfSize = half;
                        child->CellX = cur->CellX - half;
                        child->CellZ = cur->CellZ - half;
                        cur->Child[LIGHT_GRID_MINUS_X_MINUS_Z] = child;
                    }
                    LightGridInsert(child, record);
                }
            AfterChild1:
                if (-relZ < radius)
                {
                    LightGridNode* child = cur->Child[LIGHT_GRID_MINUS_X_PLUS_Z];
                    if (child == nullptr)
                    {
                        child = LightGridAllocTreeNode();
                        if (child == nullptr)
                            goto AfterChild3;
                        int half = cur->HalfSize / 2;
                        child->HalfSize = half;
                        child->CellX = cur->CellX - half;
                        child->CellZ = cur->CellZ + half;
                        cur->Child[LIGHT_GRID_MINUS_X_PLUS_Z] = child;
                    }
                    LightGridInsert(child, record);
                }
            }
        AfterChild3:
            if (radius <= -relX)
                return;
            if (relZ < radius)
            {
                LightGridNode* child = cur->Child[LIGHT_GRID_PLUS_X_MINUS_Z];
                if (child == nullptr)
                {
                    child = LightGridAllocTreeNode();
                    if (child == nullptr)
                        goto AfterChild0;
                    int half = cur->HalfSize / 2;
                    child->HalfSize = half;
                    child->CellX = cur->CellX + half;
                    child->CellZ = cur->CellZ - half;
                    cur->Child[LIGHT_GRID_PLUS_X_MINUS_Z] = child;
                }
                LightGridInsert(child, record);
            }
        AfterChild0:
            if (radius <= -relZ)
                return;
            {
                LightGridNode* child = cur->Child[LIGHT_GRID_PLUS_X_PLUS_Z];
                if (child == nullptr)
                {
                    child = LightGridAllocTreeNode();
                    if (child == nullptr)
                        return;
                    int half = cur->HalfSize / 2;
                    child->HalfSize = half;
                    child->CellX = cur->CellX + half;
                    child->CellZ = cur->CellZ + half;
                    cur->Child[LIGHT_GRID_PLUS_X_PLUS_Z] = child;
                }
                radius = record->Range;
                cur = child;
            }
        }

        LightGridPayload* payload = LightGridAllocPayload();
        if (payload == nullptr)
            return;
        payload->Next = cur->Payload;
        payload->Light = record->Light;
        payload->Ix = record->Ix;
        payload->Iz = record->Iz;
        payload->Range = record->Range;
        cur->Payload = payload;
    }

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
            LightGridPayload record;
            record.Light = light;
            record.Ix = (int)light->GetPosition().x;
            record.Iz = (int)light->GetPosition().z;
            record.Range = (int)light->GetD3d().Range;
            LightGridInsert(&g_LightGridRoot, &record);
        }
    }
} // namespace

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
    LightGridResetPools(s_LightGridExtent / 2);
}
