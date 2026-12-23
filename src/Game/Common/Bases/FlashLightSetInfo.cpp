// FlashLightSetInfo, the flashlights of a room.
// Retail: Common.dll, Common\RoomData.cpp.

#include "Common/RoomData.h"
#include "Common/Csys.h"
#include "Common/CmnMisc.h"
#include "X86Math/X86Math.h"
#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "DACOM/DACOM.h"
#include "DACOM/CallDacomStricmp.h"

#include <cstring>

// Retail: 0x06273bb0
FlashLightSetInfo::FlashLightSetInfo()
{
    Clear();
}

// Retail: 0x06273bf0
FlashLightSetInfo::~FlashLightSetInfo()
{
    Destroy();
}

// Retail: 0x06273bf0
void FlashLightSetInfo::Destroy()
{
    for (int i = 0; i < LIGHT_SLOTS; ++i)
    {
        MallocStrfree(const_cast<char**>(&m_HardpointNames[i]));
        MallocStrfree(const_cast<char**>(&m_SetpointNames[i]));
    }
    Clear();
}

// Retail: 0x06273c30
void FlashLightSetInfo::Clear()
{
    m_Color.x = 1.0f;
    m_Color.y = 1.0f;
    m_Color.z = 1.0f;
    m_Scale = 2.0f;
    m_Gap = 0.1f;
    m_Blink = 0.2f;
    m_EndPause = 1.0f;
    m_Mode = 0;

    for (int i = 0; i < LIGHT_SLOTS; ++i)
    {
        m_HardpointNames[i] = nullptr;
        m_SetpointNames[i] = nullptr;
        m_LightFrames[i].SetIdentity();
    }

    m_NumLights = 0;
    m_NumLineLights = 0;
    m_Cursor = 0;

    for (int i = 0; i < LIGHT_SLOTS; ++i)
        m_FinalFrames[i].SetIdentity();
}

// Retail: 0x06273d70
void FlashLightSetInfo::AddLightCsys(Csys const& lightFrame)
{
    m_FinalFrames[m_Cursor] = lightFrame;
    ++m_Cursor;
}

// Retail: 0x06274120
void FlashLightSetInfo::Unfixup()
{
    m_Cursor = 0;
}

// Retail: 0x06273db0
void FlashLightSetInfo::Fixup(CHardpointSummary const* hpSum, RoomData const* room)
{
    m_Cursor = 0;
    for (long index = 0; index < m_NumLights; ++index)
    {
        char const* const hardpointName = m_HardpointNames[index];
        if (hardpointName != nullptr)
        {
            HardpointInfo const* const info = hpSum->GetInfoByName(hardpointName);
            if (info != nullptr)
            {
                long const hpInstance = hpSum->FindNameInstance(hardpointName);
                Transform local;
                local.rotation = info->Orient;
                local.translation = info->Position;
                Transform const* const instanceXform =
                    DALib::g_Engine->GetInstanceTransform(hpInstance);
                Transform const world = MultiplyTransforms(*instanceXform, local);
                m_LightFrames[index].SetTransform(world);
            }
            else
            {
                g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Cannot find hardpoint %s in the ONE room object\n",
                      __FILE__, __LINE__, hardpointName);
            }
        }

        char const* const setpointName = m_SetpointNames[index];
        if (setpointName == nullptr)
            continue;

        // The last setpoint with the name wins.
        SetpointInfo const* found = nullptr;
        for (SetpointInfo* setpoint : room->Setpoints)
        {
            if (CallDacomStricmp(setpointName, setpoint->Name.c_str()) == 0)
                found = setpoint;
        }

        if (found != nullptr)
        {
            m_LightFrames[index] = found->Frame;
        }
        else
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: script %s calls for setpoint %s which does not exist in room .ini = %s\n",
                  __FILE__, __LINE__, "", setpointName, room->FilePath);
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Cannot find setpoint %s\n",
                  __FILE__, __LINE__, setpointName);
        }
    }

    if (m_Mode == FLASH_LIGHT_MODE_SET)
    {
        for (long index = 0; index < m_NumLights; ++index)
        {
            m_FinalFrames[m_Cursor] = m_LightFrames[index];
            ++m_Cursor;
        }
    }
    else if (m_Mode == FLASH_LIGHT_MODE_LINE)
    {
        for (long step = 0; step < m_NumLineLights; ++step)
        {
            // A single light is at the start of the line, as the first of several.
            float const t = m_NumLineLights > 1 ? (float)((double)step / (m_NumLineLights - 1)) : 0.0f;
            m_FinalFrames[m_Cursor] = CsysInterpolate(m_LightFrames[0], m_LightFrames[1], t);
            ++m_Cursor;
        }
    }
}
