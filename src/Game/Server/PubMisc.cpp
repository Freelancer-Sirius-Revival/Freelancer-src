// The other pub functions: ids and names, properties of goods and ships, readers for the files of
// systems and bases, server time, timers and pub::Audio.
//
// Retail: Server.dll, Server\pubMisc.cpp.

#include "Server/Pub.h"
#include "Common/Hierarchy.h"
#include "Server/PlayerDB.h"
#include "Common/FLIDMaker.h"
#include "Common/GoodList.h"
#include "Common/Loadout.h"
#include "Common/Universe.h"
#include "Common/Archetype.h"
#include "Common/Reputation.h"
#include "Common/IObjDB.h"
#include "Common/Csys.h"
#include "Common/Object.h"
#include "Server/PlayerData.h"
#include "Server/Exports.h"
#include "GF/BaseDB.h"
#include "Common/PhySys.h"
#include "Space/SrvGameObject.h"
#include "Server/StarSystem.h"
#include "Common/CmnMisc.h"
#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "ReadFile/ReadFile.h"
#include "RPC/IClient.h"
#include "Common/AsteroidSystem.h"
#include "ServerInternal.h"
#include <windows.h>
#include <new>
#include <cstring>
#include <cstdlib>
#include <list>
#include "Server/IServerImpl.h"
#include "Common/INIReader.h"
#include "Server/Controller.h"

using pub::Controller::Message;
using pub::Controller::SendTo;

// Constants and variables local to this file.
namespace
{
    constexpr unsigned int SAVE_AUTOMATIC = 1;
    constexpr int LOADOUT_NAME_BUFFER_MISSING = -2;

    // See pub::SetTimer.
    struct Timer
    {
        ContentControllerID ControllerID;
        pub::Controller::TimerExpired Expired;
        float RemainingTime;                   // seconds
    };

    std::list<Timer> s_Timers;
} // namespace

// At most 128 timers expire in one tick. A timer that is set by a receiver waits for the next
// tick.
// Retail: 0x06d5df60
void Server_ExpireTimers(float dt)
{
    unsigned int const MAX_EXPIRED_PER_TICK = 128;
    std::list<Timer> expired;

    // All timers advance. A timer expires when its time is below 0.
    std::list<Timer>::iterator next = s_Timers.begin();
    while (next != s_Timers.end())
    {
        std::list<Timer>::iterator const timer = next++;
        timer->RemainingTime -= dt;
        if (expired.size() < MAX_EXPIRED_PER_TICK && timer->RemainingTime < 0.0f)
        {
            expired.splice(expired.end(), s_Timers, timer);
            if (expired.size() == MAX_EXPIRED_PER_TICK)
            {
                g_Fdump(FDUMP_WARNING,
                        "%s(%d) : *** WARNING: %u timers are trying to fire on the same frame.  "
                        "Only %u will fire now.  The next ones will fire on the next frame.",
                        __FILE__, __LINE__, (unsigned int)(s_Timers.size() + expired.size()),
                        MAX_EXPIRED_PER_TICK);
            }
        }
    }

    for (Timer const& timer : expired)
        SendTo<Message::TIMER_EXPIRED>(timer.ControllerID, timer.Expired);
}

namespace pub
{

// The prefix can be empty.
// Retail: 0x06d5e050
SERVER_API int __cdecl TranslateGoodToMsgIDPrefix(TradeGoodID goodID,
                                                   FixedString<64>& outPrefix)
{
    CGoodInfo const* info = GoodList::FindByID(goodID);
    if (info == nullptr)
        return PUB_RESULT_INVALID_ARGUMENT;

    outPrefix = info->GetMsgIDPrefix().Data;
    return 0;
}

// The prefix can be empty.
// Retail: 0x06d5e0d0
SERVER_API int __cdecl TranslateShipToMsgIDPrefix(GameArchetypeID shipArchID,
                                                   FixedString<64>& outPrefix)
{
    Archetype::CShipArchetype* shipArch = Archetype::GetShip(shipArchID);
    if (shipArch == nullptr)
        return PUB_RESULT_INVALID_ARGUMENT;

    outPrefix = shipArch->GetMsgIDPrefix().Data;
    return 0;
}

// The prefix can be empty.
// Retail: 0x06d5e160
SERVER_API int __cdecl TranslateSystemToMsgIDPrefix(StarSystemID systemID, FixedString<64>& outPrefix)
{
    Universe::ISystem const* sys = Universe::GetSystem(systemID);
    if (sys == nullptr)
    {
        return PUB_RESULT_INVALID_ARGUMENT;
    }
    outPrefix = sys->GetMsgIDPrefix().Data;
    return 0;
}

// Retail: 0x06d5e1e0
SERVER_API bool __cdecl SinglePlayer()
{
    return ::SinglePlayer();
}

// Truncated.
// Retail: 0x06d5e1f0
SERVER_API int __cdecl GetFullHealth(const GameArchetypeID& shipArchID, unsigned int& outHealth)
{
    if (!IsSetID(shipArchID))
        return PUB_RESULT_INVALID_ARGUMENT;
    Archetype::CShipArchetype const* shipArch = Archetype::GetShip(shipArchID);
    if (shipArch == nullptr)
        return PUB_RESULT_NOT_FOUND;
    outHealth = (unsigned int)(long long)shipArch->HitPts;
    return 0;
}

// Retail: 0x06d5e230
SERVER_API int __cdecl GetShipArchSTRID(const GameArchetypeID& shipArchID, unsigned int& outStrid)
{
    if (!IsSetID(shipArchID))
        return PUB_RESULT_INVALID_ARGUMENT;
    Archetype::CShipArchetype const* shipArch = Archetype::GetShip(shipArchID);
    if (shipArch == nullptr)
        return PUB_RESULT_NOT_FOUND;
    unsigned int stridValue = (unsigned int)shipArch->IDsName;
    outStrid = stridValue;
    return IsSetID(stridValue) ? 0 : PUB_RESULT_NOT_FOUND;
}

// -3 when the ship has no such hardpoint.
// Retail: 0x06d5e270
SERVER_API int __cdecl FindHardpoint(char const* name, GameArchetypeID shipArchID,
                                     Vector& outPos, Matrix& outRot)
{
    Archetype::CShipArchetype const* shipArch = Archetype::GetShip(shipArchID);
    if (shipArch == nullptr)
        return PUB_RESULT_NOT_FOUND;
    char const* daPath = shipArch->DAArchetype.Value;
    long engineIndex = (long)shipArchID;
    bool loaded = Archetype::LoadMesh(daPath, &engineIndex, nullptr);
    if (!loaded)
        return PUB_RESULT_NOT_FOUND;

    bool found = HardpointPositionLocal(engineIndex, name, &outPos, &outRot);
    DALib::g_Engine->ReleaseHandle(engineIndex);
    return found ? 0 : -3;
}

// Retail: 0x06d5e2e0
SERVER_API int __cdecl GetShipID(GameArchetypeID& outShipArch, char const* shipName)
{
    if (shipName == nullptr || shipName[0] == '\0')
        return PUB_RESULT_INVALID_ARGUMENT;

    unsigned int nicknameID = CreateID(shipName);
    IDString name;
    name.ID = nicknameID;
    GameArchetypeID shipArchID = Archetype::GetShipID(name);
    outShipArch = shipArchID;
    if (IsSetID(shipArchID))
        return 0;
    return PUB_RESULT_NOT_FOUND;
}

// Retail: 0x06d5e330
SERVER_API int __cdecl GetType(const GameArchetypeID& shipArchID, unsigned int& outType)
{
    if (!IsSetID(shipArchID))
        return PUB_RESULT_INVALID_ARGUMENT;
    Archetype::CShipArchetype const* shipArch = Archetype::GetShip(shipArchID);
    if (shipArch == nullptr)
        return PUB_RESULT_NOT_FOUND;
    outType = shipArch->ObjectType;
    return 0;
}

// Retail: 0x06d5e370
SERVER_API int __cdecl GetSolarType(const GameArchetypeID& solarArchID, unsigned int& outType)
{
    if (!IsSetID(solarArchID))
        return PUB_RESULT_INVALID_ARGUMENT;
    Archetype::CSolarArchetype const* solarArch = Archetype::GetSolar(solarArchID);
    if (solarArch == nullptr)
        return PUB_RESULT_NOT_FOUND;
    outType = solarArch->ObjectType;
    return 0;
}

// Truncated.
// Retail: 0x06d5e3b0
SERVER_API int __cdecl GetMaxHitPoints(const GameArchetypeID& solarArchID, int& outHP)
{
    if (!IsSetID(solarArchID))
        return PUB_RESULT_INVALID_ARGUMENT;
    Archetype::CSolarArchetype const* solarArch = Archetype::GetSolar(solarArchID);
    if (solarArch == nullptr)
        return PUB_RESULT_NOT_FOUND;
    outHP = (int)(long long)solarArch->HitPts;
    return 0;
}

// Retail: 0x06d5e3f0
SERVER_API int __cdecl GetGoodProperties(const TradeGoodID& goodID, float& outVolume, float& outMass)
{
    if (!IsSetID(goodID))
        return PUB_RESULT_INVALID_ARGUMENT;
    GameArchetypeID archID = Good2Arch(goodID);
    Archetype::CEquipmentArchetype const* equip = Archetype::GetEquipment(archID);
    if (equip == nullptr)
        return PUB_RESULT_NOT_FOUND;
    outVolume = equip->Volume;
    outMass = equip->Mass;
    return 0;
}

// Retail: 0x06d5e440
SERVER_API int __cdecl IsCommodity(const TradeGoodID& goodID, bool& outCommodity)
{
    CGoodInfo const* info = GoodList::FindByID(goodID);
    if (info == nullptr)
        return PUB_RESULT_INVALID_ARGUMENT;
    outCommodity = (info->Category == GOOD_CATEGORY_COMMODITY);
    return 0;
}

// Truncated.
// Retail: 0x06d5e480
SERVER_API int __cdecl GetCargoHoldSize(const GameArchetypeID& shipArchID, unsigned int& outSize)
{
    outSize = 0;
    if (!IsSetID(shipArchID))
        return PUB_RESULT_INVALID_ARGUMENT;
    Archetype::CShipArchetype const* shipArch = Archetype::GetShip(shipArchID);
    if (shipArch == nullptr)
        return PUB_RESULT_NOT_FOUND;
    outSize = (unsigned int)(long long)shipArch->HoldSize;
    return 0;
}

// outBuffer must not start with '\0', and the result can lack the terminator.
// Retail: 0x06d5e4d0
SERVER_API int __cdecl GetLoadoutName(const unsigned int& loadoutID, char* outBuffer, int maxLen)
{
    if (outBuffer == nullptr || outBuffer[0] == '\0')
        return LOADOUT_NAME_BUFFER_MISSING;
    Loadout::Map const* loadoutMap = Loadout::Get(loadoutID);
    if (loadoutMap == nullptr)
        return PUB_RESULT_NOT_FOUND;
    IDString name;
    name.ID = loadoutMap->NicknameID;
    char const* str = name.GetString();
    if (str == nullptr)
        return PUB_RESULT_NOT_FOUND;
    strncpy(outBuffer, str, (size_t)maxLen);
    return 0;
}

// Retail: 0x06d5e520
SERVER_API int __cdecl GetLoadoutID(unsigned int& outID, const char* nickname)
{
    if (nickname == nullptr || nickname[0] == '\0')
        return PUB_RESULT_INVALID_ARGUMENT;
    unsigned int id = Loadout::GetID(nickname);
    if (id == 0)
        return PUB_RESULT_NOT_FOUND;
    outID = id;
    return 0;
}

// Retail: 0x06d5e560
SERVER_API int __cdecl GetLoadout(EquipDescVector& outLoadout, const unsigned int& loadoutID)
{
    if (loadoutID == 0)
    {
        return PUB_RESULT_INVALID_ARGUMENT;
    }
    Loadout::Map const* loadoutMap = Loadout::Get(loadoutID);
    if (loadoutMap == nullptr)
    {
        return PUB_RESULT_NOT_FOUND;
    }
    outLoadout = loadoutMap->Items;
    return 0;
}

// Retail: 0x06d5e740
SERVER_API int __cdecl GetEquipmentID(GameArchetypeID& outID, const char* nickname)
{
    if (nickname == nullptr || nickname[0] == '\0')
        return PUB_RESULT_INVALID_ARGUMENT;
    IDString name;
    name.ID = CreateID(nickname);
    GameArchetypeID id = Archetype::GetEquipmentID(name);
    outID = id;
    return IsSetID(id) ? 0 : PUB_RESULT_NOT_FOUND;
}

// Retail: 0x06d5e790
SERVER_API int __cdecl GetGoodID(TradeGoodID& outID, const char* nickname)
{
    if (nickname == nullptr || nickname[0] == '\0')
        return PUB_RESULT_INVALID_ARGUMENT;
    CGoodInfo const* info = GoodList::FindByNickname(nickname);
    if (info == nullptr)
        return PUB_RESULT_NOT_FOUND;
    TradeGoodID id = info->ID;
    outID = id;
    return IsSetID(id) ? 0 : PUB_RESULT_NOT_FOUND;
}

// Retail: 0x06d5e7d0
SERVER_API int __cdecl TranslateArchToGood(const GameArchetypeID& archID, TradeGoodID& outGoodID)
{
    if (archID == NO_ARCHETYPE_ID)
        return PUB_RESULT_INVALID_ARGUMENT;
    TradeGoodID goodID = Arch2Good(archID);
    outGoodID = goodID;
    return IsSetID(goodID) ? 0 : PUB_RESULT_NOT_FOUND;
}

// Does not test whether the voice exists.
// Retail: 0x06d5e800
SERVER_API int __cdecl GetVoiceID(VoiceProfileID& outID, const char* nickname)
{
    if (nickname == nullptr || nickname[0] == '\0')
        return PUB_RESULT_INVALID_ARGUMENT;
    outID = (VoiceProfileID)CreateID(nickname);
    return 0;
}

// 0 in outID for an unknown costume.
// Retail: 0x06d5e830
SERVER_API int __cdecl GetCostumeID(int& outID, const char* nickname)
{
    if (nickname == nullptr || nickname[0] == '\0')
        return PUB_RESULT_INVALID_ARGUMENT;
    CostumeEntry const* found = GetCostumeDescriptions()->FindCostume(nickname);
    int id = 0;
    if (found != nullptr)
        id = (int)found->ID;
    outID = id;
    return (id != 0) ? 0 : PUB_RESULT_NOT_FOUND;
}

// Retail: 0x06d5e880
SERVER_API IFileSystem* __cdecl GetDataPath()
{
    return DALib::g_DataFileSystem;
}

// In game days.
// Retail: 0x06d5e890
SERVER_API int __cdecl GetTime(double& outTime)
{
    outTime = Universe::SecondsToDays(Server_GetTime());
    return 0;
}

// In seconds.
// Retail: 0x06d5e8b0
SERVER_API int __cdecl GetRwTime(double& outTime)
{
    outTime = Server_GetTime();
    return 0;
}

// The system after outID; 0 gives the first. Changes the position of Universe::GetNextSystem.
// Retail: 0x06d5e8c0
SERVER_API bool __cdecl NextSystemID(StarSystemID& outID)
{
    Universe::ISystem const* sys = Universe::GetFirstSystem();
    if (outID != NO_SYSTEM_ID)
    {
        while (sys != nullptr)
        {
            bool const match = (sys->NicknameID == outID);
            sys = Universe::GetNextSystem();
            if (match)
                break;
        }
    }
    if (sys == nullptr)
        return false;
    outID = sys->NicknameID;
    return true;
}

// The base after outID; 0 gives the first. Changes the position of Universe::GetNextBase.
// Retail: 0x06d5e910
SERVER_API bool __cdecl NextBaseID(UniverseBaseID& outID)
{
    Universe::IBase const* base = Universe::GetFirstBase();
    if (outID != NO_BASE_ID)
    {
        while (base != nullptr)
        {
            bool const match = (base->NicknameID == outID);
            base = Universe::GetNextBase();
            if (match)
                break;
        }
    }
    if (base == nullptr)
        return false;
    outID = base->NicknameID;
    return true;
}

// Retail: 0x06d5e960
SERVER_API int __cdecl GetSystemID(StarSystemID& outID, const char* nickname)
{
    if (nickname == nullptr || nickname[0] == '\0')
        return PUB_RESULT_INVALID_ARGUMENT;
    StarSystemID const id = Universe::GetSystemID(nickname);
    if (!IsSetID(id))
        return PUB_RESULT_NOT_FOUND;
    outID = id;
    return 0;
}

SERVER_API int __cdecl GetSystemGateConnection(const WorldObjectID& gateID, StarSystemID& outConnectedSystemID)
{
    StarSystemID sysID = Universe::GetGateSystem(gateID);
    outConnectedSystemID = sysID;
    if (IsSetID(sysID))
    {
        return 0;
    }
    return PUB_RESULT_NOT_FOUND;
}

// Retail: 0x06d5e9d0
SERVER_API int __cdecl GetBaseID(UniverseBaseID& outID, const char* nickname)
{
    outID = NO_BASE_ID;
    if (nickname == nullptr || nickname[0] == '\0')
        return PUB_RESULT_INVALID_ARGUMENT;
    UniverseBaseID id = Universe::GetBaseID(nickname);
    if (!IsSetID(id))
        return PUB_RESULT_INVALID_ARGUMENT;
    outID = id;
    return 0;
}

// Closes the reader first, also on a failure.
// Retail: 0x06d5ea10
SERVER_API int __cdecl BuildSystemReader(INIReader& reader, const StarSystemID& systemID)
{
    reader.Close();
    Universe::ISystem const* sys = Universe::GetSystem(systemID);
    if (sys == nullptr)
        return PUB_RESULT_NOT_FOUND;
    char path[MAX_PATH];
    Universe::GetFilename(path, sys->File.Value);
    if (reader.Open(path, false))
        return 0;
    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: missing System file '%s'",
          __FILE__, __LINE__, path);
    return PUB_RESULT_NOT_FOUND;
}

// Closes the reader first. A missing file is not logged.
// Retail: 0x06d5eab0
SERVER_API int __cdecl BuildBaseReader(INIReader& reader, const UniverseBaseID& baseID)
{
    reader.Close();
    Universe::IBase const* base = Universe::GetBase(baseID);
    if (base == nullptr)
        return PUB_RESULT_NOT_FOUND;
    char dataDir[MAX_PATH];
    DALib::g_DataFileSystem->GetFileSysPath(dataDir, MAX_PATH);
    char path[MAX_PATH];
    _makepath(path, nullptr, dataDir, base->File.Value, nullptr);
    if (reader.Open(path, false))
        return 0;
    return PUB_RESULT_NOT_FOUND;
}

// 0 on success and for an unknown system; the size needed when the buffer is too small.
// Retail: 0x06d5eb60
SERVER_API unsigned int __cdecl GetSystemNickname(char* outBuffer, unsigned int maxLen, const StarSystemID& systemID)
{
    Universe::ISystem const* sys = Universe::GetSystem(systemID);
    if (sys == nullptr)
        return 0;
    unsigned int needed = (unsigned int)strlen(sys->Nickname.Value) + 1;
    if (maxLen < needed)
        return needed;
    memcpy(outBuffer, sys->Nickname.Value, needed);
    return 0;
}

// As GetSystemNickname.
// Retail: 0x06d5ebc0
SERVER_API unsigned int __cdecl GetBaseNickname(char* outBuffer, unsigned int maxLen, const UniverseBaseID& baseID)
{
    Universe::IBase const* base = Universe::GetBase(baseID);
    if (base == nullptr)
        return 0;
    unsigned int needed = (unsigned int)strlen(base->Nickname.Value) + 1;
    if (needed > maxLen)
        return needed;
    memcpy(outBuffer, base->Nickname.Value, needed);
    return 0;
}

// Retail: 0x06d5ec20
SERVER_API int __cdecl GetBaseStridName(unsigned int& outStrid, const UniverseBaseID& baseID)
{
    Universe::IBase const* base = Universe::GetBase(baseID);
    if (base)
    {
        outStrid = base->StridName;
        return 0;
    }
    return PUB_RESULT_NOT_FOUND;
}

// Only rooms with one of these names are found.
// Retail: 0x06d5ec50
SERVER_API int __cdecl GetLocations(const UniverseBaseID& baseID, BaseRoomID* const outLocations, unsigned int maxCount, unsigned int& outCount)
{
    static char const* const roomNames[] = {
        "Bar", "Deck", "Trader", "Equipment", "Cityscape", "ShipDealer", "Planetside"
    };
    unsigned int count = 0;
    if (BaseDataListGet()->GetBaseData(baseID) == nullptr)
    {
        outCount = count;
        return 0;
    }
    for (unsigned int index = 0; index < sizeof(roomNames) / sizeof(roomNames[0]); ++index)
    {
        BaseRoomID roomID = MakeLocationID(baseID, roomNames[index]);
        if (BaseDataListGet()->GetRoomData(roomID) != nullptr && count < maxCount)
        {
            outLocations[count] = roomID;
            ++count;
        }
    }
    outCount = count;
    return 0;
}

// Retail: 0x06d5ed10
SERVER_API unsigned int __cdecl GetLocationNickname(char* outBuffer, unsigned int maxLen, const BaseRoomID& roomID)
{
    RoomData const* room = BaseDataListGet()->GetRoomData(roomID);
    unsigned int needed = (unsigned int)room->Nickname.size() + 1;
    if (needed > maxLen)
        return needed;
    memcpy(outBuffer, room->Nickname.c_str(), needed);
    return 0;
}

// Changes the position of Universe::GetNextBase.
// Retail: 0x06d5ed60
SERVER_API int __cdecl GetBases(const StarSystemID& systemID, UniverseBaseID* const outBases, unsigned int maxCount, unsigned int& outCount)
{
    unsigned int count = 0;
    Universe::IBase const* base = Universe::GetFirstBase();
    while (base != nullptr)
    {
        if (base->SystemID == systemID && count < maxCount)
        {
            outBases[count] = base->NicknameID;
            ++count;
        }
        base = Universe::GetNextBase();
    }
    outCount = count;
    return 0;
}

SERVER_API int __cdecl GetSystem(StarSystemID& outSystemID, const UniverseBaseID& baseID)
{
    outSystemID = NO_SYSTEM_ID;
    Universe::IBase const* base = Universe::GetBase(baseID);
    if (base)
    {
        outSystemID = base->SystemID;
        return 0;
    }
    return PUB_RESULT_NOT_FOUND;
}

} // namespace pub

extern "C" int __cdecl Server_ControllerSetTimer(ContentControllerID controllerID, unsigned int timerID,
                                                 unsigned int userData, float timeout)
{
    if (timeout < 0.0f) return PUB_RESULT_INVALID_ARGUMENT;
    s_Timers.push_back({ controllerID, { timerID, userData }, timeout });
    return 0;
}

namespace pub
{

// The controller gets TIMER_EXPIRED after timeout seconds. Its id is not tested.
// Retail: 0x06d5ee00
SERVER_API int __cdecl SetTimer(const ContentControllerID& controllerID, const Controller::TimerExpired& timer, float timeout)
{
    return Server_ControllerSetTimer(controllerID, timer.TimerID, timer.UserData, timeout);
}

SERVER_API unsigned int __cdecl GetNicknameID(const char* nickname)
{
    return CreateID(nickname);
}

SERVER_API unsigned short __cdecl MakeID(const char* nickname)
{
    return ::MakeID(nickname);
}

namespace Audio
{

// Retail: 0x06d5eec0
SERVER_API int __cdecl SetMusic(GameClientID playerID, const Tryptich& track)
{
    // the bits of a float
    float fade;
    memcpy(&fade, &track.FadeBits, sizeof(fade));
    g_ClientInterface->SendServerSetMusic(playerID, track.SpaceMusic, track.DangerMusic, track.BattleMusic,
                                           track.OverrideMusic, track.PlayOnce, fade);
    return 0;
}

// Retail: 0x06d5ef00
SERVER_API int __cdecl CancelMusic(GameClientID playerID)
{
    g_ClientInterface->SendServerCancelMusic(playerID);
    return 0;
}

// Retail: 0x06d5ef20
SERVER_API int __cdecl PlaySoundEffect(GameClientID playerID, unsigned int soundID)
{
    g_ClientInterface->SendServerPlaySoundEffect(playerID, soundID);
    return 0;
}

} // namespace Audio

// Other levels are ignored.
// Retail: 0x06d5ef40
SERVER_API void __cdecl DebugPrint(const char* msg, PubDebugLevel level)
{
    if (level == PUB_DEBUG_WARNING)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: pub: %s",
              __FILE__, __LINE__, msg);
    }
    else if (level == PUB_DEBUG_ERROR)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: pub: %s",
              __FILE__, __LINE__, msg);
    }
}

// Single player only. saveType 1 saves automatically; another value is the string id of the
// description. playerID is not tested.
// Retail: 0x06d5efa0
SERVER_API int __cdecl Save(GameClientID playerID, unsigned int saveType)
{
    if (!::SinglePlayer())
        return 0;
    PlayerData& slot = g_Players[playerID];
    if (saveType == SAVE_AUTOMATIC)
        slot.AutoSave();
    else
        slot.MissionSave(saveType);
    return 0;
}

// -1 and a scale of 0 for an unknown system.
// Retail: 0x06d5f000
SERVER_API int __cdecl GetNavMapScale(StarSystemID systemID, float& outScale)
{
    outScale = 0.0f;
    Universe::ISystem const* sys = Universe::GetSystem(systemID);
    if (sys == nullptr)
        return -1;
    outScale = sys->NavMapScale;
    return 0;
}

} // namespace pub
