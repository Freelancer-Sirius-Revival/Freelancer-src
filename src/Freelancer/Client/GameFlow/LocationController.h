// The bases and rooms of the client: their data, what the server sent about them, and the change
// from one to another.
//
// Retail: freelancer.exe, Client\Gf\LocationController.cpp.

#pragma once

class RoomData;
class BaseData;
struct ICamera;
struct CRoomRuntime;
enum class WorldObjectID : unsigned int;  // Common/IDTypes.h

// Reads the list of bases and rooms from the base data; call after DataConfig.
void BuildClientLocationMaps();
void ClearClientLocationMaps();
// Null for an unknown room.
RoomData* LookupClientLocationRoom(unsigned locationID);
// baseID must be known.
BaseData* LookupClientLocationBase(unsigned baseID);

// The pointers are null until the base or room is loaded.
void* GetClientLocationBaseRuntime(unsigned baseID);
// Mission offers of the base.
template <class T> struct MirrorPropertyBucket;
class MissionVendorProperties;
MirrorPropertyBucket<MissionVendorProperties>* GetClientLocationBaseMissionOffers(unsigned baseID);
// News of the base.
class NewsBroadcastProperties;
MirrorPropertyBucket<NewsBroadcastProperties>* GetClientLocationBaseNews(unsigned baseID);
void SetClientLocationBaseStartLocation(unsigned baseID, unsigned locationID);
void UpsertClientLocationBaseMissionOffer(MissionVendorProperties const& offer);
void EraseClientLocationBaseMissionOffer(unsigned baseID, unsigned long key);
void UpsertClientLocationBaseNews(NewsBroadcastProperties const& news);
void EraseClientLocationBaseNews(unsigned baseID, unsigned long key);
void SetClientLocationBaseMissionListComplete(unsigned baseID);
void SetClientLocationBaseNewsListComplete(unsigned baseID);
void* GetClientLocationRoomState(unsigned locationID);
// Changes that the server sends about a room.
class CharacterProperties;
class ScriptBehavior;
class AmbientScriptProperties;
void UpsertClientLocationRoomCharacter(CharacterProperties const& character);
void SetClientLocationRoomCharactersComplete(unsigned locationID);
void UpsertClientLocationRoomScriptBehavior(ScriptBehavior const& behavior);
void EraseClientLocationRoomScriptBehavior(unsigned locationID, unsigned long key);
void SetClientLocationRoomScriptBehaviorsComplete(unsigned locationID);
void UpsertClientLocationRoomAmbientScript(AmbientScriptProperties const& script);
void EraseClientLocationRoomAmbientScript(unsigned locationID, unsigned long key);
void SetClientLocationRoomAmbientScriptsComplete(unsigned locationID);
// Null state is not tested: the room must be loaded.
MirrorPropertyBucket<CharacterProperties>* GetClientLocationRoomCharacters(unsigned locationID);
MirrorPropertyBucket<ScriptBehavior>* GetClientLocationRoomScriptBehaviors(unsigned locationID);
MirrorPropertyBucket<AmbientScriptProperties>* GetClientLocationRoomAmbientScripts(
    unsigned locationID);
bool IsClientLocationRoomLoaded(unsigned locationID);
CRoomRuntime* GetClientCurrentLocationRuntime();
void UnloadClientLocationRoomState(unsigned locationID);

// While disabled the server is not told about bases and rooms. The intro uses it for its background
// base.
void SetClientLocationNoServerNotify(bool disabled);
void ResetClientLocationController();
// Makes a queued change when its delay is over.
void TickClientLocationController(float deltaSeconds);
// delay in seconds. withAudio also starts the music and ambience of the new room.
void QueueClientLocationChange(unsigned location, float delay, bool withAudio);
// Enters a base in its start room: the one that the server sent, otherwise the one of the base
// file.
void EnterClientLocationBase(unsigned baseID);
// Enters a base without a room.
void SetClientLocationBase(unsigned baseID);
// Leaves the current room and, when location is in another base, the current base. Loads what is
// entered and tells the server.
void ChangeClientLocation(unsigned location);
// Starts the music and ambience of a room.
void ApplyClientLocationAudio(unsigned locationID);
// The next ApplyClientLocationAudio also starts sounds that do not loop.
void SetClientLocationKeepAudio();
void LeaveClientLocationBase();
void DrawClientLocation();
unsigned GetClientLocationCurrentBase();
// Id of the space object of the current base; 0 = none.
WorldObjectID GetClientLocationBaseSolarID();
// 0 when no base is entered or the universe does not have it.
int GetClientCurrentBaseStridName();
unsigned GetClientLocationCurrentRoom();
// True during a room change and from the start of entering a base.
bool IsClientLocationInTransition();
void SetClientLocationInTransition();

// Null when no room is entered.
ICamera* GetClientRoomCamera();
