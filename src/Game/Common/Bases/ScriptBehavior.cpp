// ScriptBehavior, the script behavior of a character in a base. It is not one of the AI behaviors.
//
// Retail: Common.dll, class ScriptBehavior.

#include "Common/IObjInspectImpl.h"
#include "Common/ScriptBehavior.h"
#include "Common/CmnMisc.h"

// Helpers local to this file.
namespace
{
    // The fields that a behavior and its description have in common. The strings are copied.
    template <typename Source>
    void CopySettings(ScriptBehavior& to, Source const& from)
    {
        to.ApplySpatial = from.ApplySpatial;
        to.Autoplay = from.Autoplay;
        to.GenericScript = from.GenericScript;
        to.RelocateLocationID = from.RelocateLocationID;
        to.StartRoomLocationID = from.StartRoomLocationID;
        to.BindSingleCharacter = from.BindSingleCharacter;

        to.IDArrayCount = from.IDArrayCount;
        for (int i = 0; i < to.IDArrayCount; ++i)
        {
            to.IDArray[i] = from.IDArray[i];
            MallocStrcpy(&to.StringArray[i], from.StringArray[i]);
        }

        to.ScriptCount = from.ScriptCount;
        for (int i = 0; i < to.ScriptCount; ++i)
        {
            MallocStrcpy(&to.ScriptFiles[i], from.ScriptFiles[i]);
            to.ScriptKinds[i] = from.ScriptKinds[i];
        }

        to.DialogType = from.DialogType;
        to.OfferID = from.OfferID;
        to.OfferKind = from.OfferKind;
        to.NameFmtStr = from.NameFmtStr;
        to.DescFmtStr = from.DescFmtStr;
    }
}

// Retail: 0x0632dcb0
ScriptBehavior::ScriptBehavior()
{
    Clear();
}

// Retail: 0x0632d760
ScriptBehavior::ScriptBehavior(ScriptBehavior const& other)
{
    Clear();
    *this = other;
}

// Retail: 0x0632ddb0
ScriptBehavior::~ScriptBehavior()
{
    Destroy();
}

// Retail: 0x0632e370
ScriptBehavior& ScriptBehavior::operator=(ScriptBehavior const& other)
{
    Destroy();
    BehaviorID = other.BehaviorID;
    LocationID = other.LocationID;
    CopySettings(*this, other);
    RTCID = other.RTCID;
    return *this;
}

// Does not free the strings, because the constructor calls it on unset slots.
// Retail: 0x0632de70
void ScriptBehavior::Clear()
{
    ApplySpatial = 1;
    GenericScript = 1;
    BindSingleCharacter = 1;
    BehaviorID = -1;
    LocationID = NO_ROOM_ID;
    Autoplay = 0;
    RelocateLocationID = NO_ROOM_ID;
    StartRoomLocationID = NO_ROOM_ID;
    for (int i = 0; i < BEHAVIOR_ID_SLOTS; ++i)
    {
        IDArray[i] = 0;
        StringArray[i] = nullptr;
    }
    IDArrayCount = 0;
    for (int i = 0; i < BEHAVIOR_SCRIPT_SLOTS; ++i)
    {
        ScriptFiles[i] = nullptr;
        ScriptKinds[i] = 0;
    }
    ScriptCount = 0;
    DialogType = 0;
    OfferID = 0;
    OfferKind = 0;
    NameFmtStr.Reset();
    DescFmtStr.Reset();
    RTCID = 0;
}

// Retail: 0x0632df20
void ScriptBehavior::Destroy()
{
    for (int i = 0; i < IDArrayCount; ++i)
    {
        MallocStrfree(&StringArray[i]);
    }
    for (int i = 0; i < BEHAVIOR_SCRIPT_SLOTS; ++i)
    {
        MallocStrfree(&ScriptFiles[i]);
    }
    NameFmtStr.Destroy();
    DescFmtStr.Destroy();
}

// Retail: 0x06261d90
unsigned long ScriptBehavior::GetKey() const
{
    return (unsigned long)BehaviorID;
}

// Retail: 0x0632e530
void ScriptBehavior::Init(CharacterBehaviorDescription const& desc)
{
    Destroy();
    BehaviorID = -1;
    LocationID = desc.LocationID;
    CopySettings(*this, desc);
    RTCID = desc.RtcID;
}

// The order of the fields is the packet.
// Retail: 0x0632df90
void ScriptBehavior::Marshal(MarshalBuffer* buf) const
{
    buf->PutVoid(&BehaviorID, sizeof(BehaviorID));
    buf->PutVoid(&LocationID, sizeof(LocationID));
    buf->PutBool(ApplySpatial != 0);
    buf->PutBool(Autoplay != 0);
    buf->PutBool(GenericScript != 0);
    buf->PutVoid(&RelocateLocationID, sizeof(RelocateLocationID));
    buf->PutVoid(&StartRoomLocationID, sizeof(StartRoomLocationID));
    buf->PutBool(BindSingleCharacter != 0);
    buf->PutVoid(&IDArrayCount, sizeof(IDArrayCount));
    for (int i = 0; i < IDArrayCount; ++i)
    {
        buf->PutVoid(&IDArray[i], sizeof(IDArray[i]));
        buf->PutString(StringArray[i]);
    }
    buf->PutVoid(&ScriptCount, sizeof(ScriptCount));
    for (int i = 0; i < ScriptCount; ++i)
    {
        buf->PutString(ScriptFiles[i]);
        buf->PutVoid(&ScriptKinds[i], sizeof(ScriptKinds[i]));
    }
    buf->PutVoid(&DialogType, sizeof(DialogType));
    buf->PutVoid(&OfferID, sizeof(OfferID));
    buf->PutVoid(&OfferKind, sizeof(OfferKind));
    buf->PutFmtStr(NameFmtStr);
    buf->PutFmtStr(DescFmtStr);
    buf->PutVoid(&RTCID, sizeof(RTCID));
}

// For an empty record: earlier strings are not freed. If the buffer is too short, a field gets the
// value read before it.
// Retail: 0x0632e160
void ScriptBehavior::Unmarshal(MarshalBuffer* buf)
{
    unsigned int scratch = (unsigned int)reinterpret_cast<uintptr_t>(buf);

    buf->GetVoid(&scratch, sizeof(scratch));
    BehaviorID = (int)scratch;
    buf->GetVoid(&scratch, sizeof(scratch));
    LocationID = (BaseRoomID)scratch;
    ApplySpatial = buf->GetBool();
    Autoplay = buf->GetBool();
    GenericScript = buf->GetBool();
    buf->GetVoid(&scratch, sizeof(scratch));
    RelocateLocationID = (BaseRoomID)scratch;
    buf->GetVoid(&scratch, sizeof(scratch));
    StartRoomLocationID = (BaseRoomID)scratch;
    BindSingleCharacter = buf->GetBool();
    buf->GetVoid(&scratch, sizeof(scratch));
    IDArrayCount = (int)scratch;
    // A packet can give a larger count.
    if (IDArrayCount > BEHAVIOR_ID_SLOTS)
        IDArrayCount = BEHAVIOR_ID_SLOTS;
    for (int i = 0; i < IDArrayCount; ++i)
    {
        buf->GetVoid(&scratch, sizeof(scratch));
        IDArray[i] = scratch;
        StringArray[i] = buf->GetString();
    }
    buf->GetVoid(&scratch, sizeof(scratch));
    ScriptCount = (int)scratch;
    if (ScriptCount > BEHAVIOR_SCRIPT_SLOTS)
        ScriptCount = BEHAVIOR_SCRIPT_SLOTS;
    for (int i = 0; i < ScriptCount; ++i)
    {
        ScriptFiles[i] = buf->GetString();
        buf->GetVoid(&scratch, sizeof(scratch));
        ScriptKinds[i] = scratch;
    }
    buf->GetVoid(&scratch, sizeof(scratch));
    DialogType = scratch;
    buf->GetVoid(&scratch, sizeof(scratch));
    OfferID = scratch;
    buf->GetVoid(&scratch, sizeof(scratch));
    OfferKind = scratch;
    NameFmtStr = buf->GetFmtStr();
    DescFmtStr = buf->GetFmtStr();
    unsigned int trailingScratch = 0;
    buf->GetVoid(&trailingScratch, sizeof(trailingScratch));
    RTCID = trailingScratch;
}
