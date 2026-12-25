// The records of a room.
//
// Retail: Common.dll, Common\SetpointProperties.cpp and Common\RoomData.cpp.

#include "Common/RoomData.h"
#include "Common/CmnMisc.h"
#include "DACOM/DACOM.h"
#include "DACOM/CallDacomStricmp.h"

#include <cstdio>
#include <cstring>
#include <string>

// Retail: 0x0627b250
void SetpointProperties::SetSegment(char const* newSegment)
{
    size_t length = strlen(newSegment);
    if (length >= sizeof(NameBuffer))
    {
        g_Fdump(FDUMP_WARNING,
              "%s(%d) : *** WARNING: setpoint name %s is longer than %u characters and is cut\n",
              __FILE__, __LINE__, newSegment, (unsigned)(sizeof(NameBuffer) - 1));
        length = sizeof(NameBuffer) - 1;
    }
    memcpy(NameBuffer, newSegment, length);
    NameBuffer[length] = '\0';
    for (size_t index = 0; index < length; ++index)
        NameBuffer[index] = (char)toupper((unsigned char)NameBuffer[index]);
}

// Helpers local to this file.
namespace
{
    char s_SetpointNameBuffer[0x400];
} // namespace

// Retail: 0x0627b2b0
void SetpointProperties::ExtractFromName(char const* fullName)
{
    std::string work = fullName;
    for (char& character : work)
        character = (char)tolower((unsigned char)character);

    char const* prefixToken = strtok(work.data(), "/");
    char const* charTypeToken = strtok(nullptr, "/");
    char const* segmentToken = strtok(nullptr, "/");
    char const* zoneToken = strtok(nullptr, "/");
    char const* nameToken = strtok(nullptr, "/");
    char const* postureToken = strtok(nullptr, "/");

    // An empty name has no prefix.
    if (prefixToken == nullptr || (strcmp(prefixToken, "zs") != 0 && strcmp(prefixToken, "zg") != 0))
    {
        Valid = false;
        return;
    }

    if (charTypeToken == nullptr || segmentToken == nullptr || zoneToken == nullptr ||
        nameToken == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: setpoint name %s does not match naming convention\n",
              __FILE__, __LINE__, fullName);
        Valid = false;
        return;
    }

    if (postureToken == nullptr)
        postureToken = "";
    Valid = true;
    ZoneScript = strcmp(prefixToken, "zs") == 0 ? 1 : 0;

    if (strcmp(charTypeToken, "pc") == 0)
        CharType = SETPOINT_CHAR_PC;
    else if (strcmp(charTypeToken, "npc") == 0)
        CharType = SETPOINT_CHAR_NPC;
    else if (strcmp(charTypeToken, "none") == 0)
        CharType = SETPOINT_CHAR_NONE;
    else if (strcmp(charTypeToken, "rpc") == 0)
        CharType = SETPOINT_CHAR_RPC;
    else
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: setpoint character type %s (of %s) is not pc, npc, none, or rpc\n",
              __FILE__, __LINE__, charTypeToken, fullName);

    Segment = segmentToken;

    char* zoneEnd = nullptr;
    Zone = strtol(zoneToken, &zoneEnd, 10);
    if (zoneEnd != nullptr && *zoneEnd != '\0')
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: setpoint zone number %s (of %s) is not a number\n",
              __FILE__, __LINE__, zoneToken, fullName);

    SetSegment(nameToken);

    if (strcmp(postureToken, "stand") == 0)
        Posture = SETPOINT_POSTURE_STAND;
    else if (strcmp(postureToken, "sitlow") == 0)
        Posture = SETPOINT_POSTURE_SIT_LOW;
    else if (strcmp(postureToken, "sithigh") == 0)
        Posture = SETPOINT_POSTURE_SIT_HIGH;
    else
    {
        if (ZoneScript == 0)
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: invalid posture %s in setpoint marker %s - if this is a special "
                  "relocation marker, mark it with Zs\n",
                  __FILE__, __LINE__, postureToken, fullName);
        Posture = SETPOINT_POSTURE_SPECIAL;
    }
}

// The result is valid until the next call.
// Retail: 0x0627b660
char const* SetpointProperties::CombineToName() const
{
    if (!Valid)
        return nullptr;

    s_SetpointNameBuffer[0] = '\0';
    strcat(s_SetpointNameBuffer, ZoneScript != 0 ? "Zs/" : "Zg/");

    if (CharType == SETPOINT_CHAR_PC)
        strcat(s_SetpointNameBuffer, "pc/");
    else if (CharType == SETPOINT_CHAR_RPC)
        strcat(s_SetpointNameBuffer, "rpc/");
    else if (CharType == SETPOINT_CHAR_NPC)
        strcat(s_SetpointNameBuffer, "npc/");
    else
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", __FILE__, __LINE__,
              "Invalid occupancy value for setpoint\n");

    strcat(s_SetpointNameBuffer, Segment.c_str());
    strcat(s_SetpointNameBuffer, "/");

    char zoneText[0x40];
    sprintf(zoneText, "%02d/", Zone);
    strcat(s_SetpointNameBuffer, zoneText);

    strcat(s_SetpointNameBuffer, NameBuffer);
    strcat(s_SetpointNameBuffer, "/");

    if (Posture == SETPOINT_POSTURE_STAND)
        strcat(s_SetpointNameBuffer, "stand");
    else if (Posture == SETPOINT_POSTURE_SIT_LOW)
        strcat(s_SetpointNameBuffer, "sitlow");
    else if (Posture == SETPOINT_POSTURE_SIT_HIGH)
        strcat(s_SetpointNameBuffer, "sithigh");
    else if (Posture == SETPOINT_POSTURE_SPECIAL)
        strcat(s_SetpointNameBuffer, "special");
    else
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", __FILE__, __LINE__,
              "Invalid posture value for setpoint\n");

    return s_SetpointNameBuffer;
}

// Retail: 0x06273960
bool CharPlaceInfo::IsNamed(char const* testName) const
{
    return !Name.empty() && CallDacomStricmp(Name.c_str(), testName) == 0;
}

ExhaustNozzleInfo::ExhaustNozzleInfo()
    : SubObjID(SUBOBJ_ID_NONE)
    , Index(0)
    , ParentInstance(0)
{
    memset(&Offset, 0, sizeof(Offset));
}

// Retail: 0x06295bf0
bool ExhaustNozzleInfo::GetHardpointOffsetNS(Transform& out) const
{
    if (SubObjID == SUBOBJ_ID_NONE)
    {
        return false;
    }
    out = Offset;
    return true;
}
