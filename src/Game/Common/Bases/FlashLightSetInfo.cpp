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
    for (Csys& frame : m_LightFrames)
        frame.SetIdentity();
    for (Csys& frame : m_FinalFrames)
        frame.SetIdentity();
}

// Retail: 0x06273d70
void FlashLightSetInfo::AddLightCsys(const Csys& lightFrame)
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
void FlashLightSetInfo::Fixup(const CHardpointSummary* hpSum, const RoomData* room)
{
    m_Cursor = 0;
    for (long index = 0; index < m_NumLights; ++index)
    {
        const char* const hardpointName = m_HardpointNames[index].c_str();
        if (!m_HardpointNames[index].empty())
        {
            const HardpointInfo* const info = hpSum->GetInfoByName(hardpointName);
            if (info != nullptr)
            {
                const long hpInstance = hpSum->FindNameInstance(hardpointName);
                Transform local;
                local.rotation = info->Orient;
                local.translation = info->Position;
                const Transform* const instanceXform =
                    DALib::g_Engine->GetInstanceTransform(hpInstance);
                const Transform world = MultiplyTransforms(*instanceXform, local);
                m_LightFrames[index].SetTransform(world);
            }
            else
            {
                g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Cannot find hardpoint %s in the ONE room object\n",
                      __FILE__, __LINE__, hardpointName);
            }
        }

        if (m_SetpointNames[index].empty())
            continue;
        const char* const setpointName = m_SetpointNames[index].c_str();

        // The last setpoint with the name wins.
        const SetpointInfo* found = nullptr;
        for (const SetpointInfo* setpoint : room->Setpoints)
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
                  __FILE__, __LINE__, "", setpointName, room->FilePath.c_str());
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
            const float t = m_NumLineLights > 1 ? (float)((double)step / (m_NumLineLights - 1)) : 0.0f;
            m_FinalFrames[m_Cursor] = CsysInterpolate(m_LightFrames[0], m_LightFrames[1], t);
            ++m_Cursor;
        }
    }
}
