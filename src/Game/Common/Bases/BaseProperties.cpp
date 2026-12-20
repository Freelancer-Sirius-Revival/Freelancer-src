// The base-side records: MissionVendorProperties and MissionVendorAcceptanceInfo,
// NewsBroadcastProperties, CharacterProperties, AmbientScriptInfo and AmbientScriptProperties,
// CCostumeHint and CBaseHint, and CBase.
//
// The property bags share one shape: the constructor zero-constructs the FmtStr members and
// then runs Clear(); Destroy() releases what the record owns and then runs Clear(); the
// destructor is Destroy() plus the members' ~FmtStr; operator= is Destroy() (no self test)
// followed by a memberwise copy. Marshal and Unmarshal take the MarshalBuffer unchecked.
//
// Retail: Common.dll.

#include "Archetypes/GoodsInternal.h"
#include "Common/Object.h"
#include "Common/FLIDMaker.h"
#include "Common/CmnMisc.h"
#include "Common/RoomData.h"
#include "RPC/IClientArgs.h"

#include <cstdint>
#include <cstdlib>
#include <cstring>

using CmnGoods::AssignCostume;

// ---------------------------------------------------------------------------
// MissionVendorProperties
// ---------------------------------------------------------------------------

// Retail: 0x0631a770
MissionVendorProperties::MissionVendorProperties()
{
    Clear();
}

// Memberwise.
// Retail: 0x06308d10
MissionVendorProperties::MissionVendorProperties(MissionVendorProperties const& other)
    : Key(other.Key)
    , BaseID(other.BaseID)
    , OfferID(other.OfferID)
    , OfferKind(other.OfferKind)
    , MissionClass(other.MissionClass)
    , Title(other.Title)
    , Description(other.Description)
    , Briefing(other.Briefing)
    , Reward(other.Reward)
{
}

// Retail: 0x0631a890
MissionVendorProperties::~MissionVendorProperties()
{
    Destroy();
}

// No self test.
// Retail: 0x0631ac40
MissionVendorProperties& MissionVendorProperties::operator=(MissionVendorProperties const& other)
{
    Destroy();
    Key = other.Key;
    BaseID = other.BaseID;
    OfferID = other.OfferID;
    OfferKind = other.OfferKind;
    MissionClass = other.MissionClass;
    Title = other.Title;
    Description = other.Description;
    Briefing = other.Briefing;
    Reward = other.Reward;
    return *this;
}

// Retail: 0x0631a970
void MissionVendorProperties::Clear()
{
    Key = (int)NO_BASE_DB_HANDLE;
    BaseID = 0;
    OfferID = 0;
    OfferKind = 0;
    MissionClass = 0;
    Title.Reset();
    Description.Reset();
    Briefing.Reset();
    Reward = 0;
}

// Clear() releases the texts again, a no-op on an empty chain.
// Retail: 0x0631a9d0
void MissionVendorProperties::Destroy()
{
    Title.Destroy();
    Description.Destroy();
    Briefing.Destroy();
    Clear();
}

unsigned long MissionVendorProperties::GetKey() const
{
    return (unsigned long)Key;
}

// Retail: 0x0631add0
char const* MissionVendorProperties::GetIconTexture() const
{
    switch (MissionClass)
    {
    case MISSION_CLASS_DESTROY: return "MIS_destroy";
    case MISSION_CLASS_DESTROY_INSTALLATION: return "MIS_destroyinstallation";
    case MISSION_CLASS_ASSASSINATE: return "MIS_assassinate";
    case MISSION_CLASS_DESTROY_CONTRABAND: return "MIS_destroycontraband";
    case MISSION_CLASS_BOUNTY_OFFER: return "MIS_bountyoffer";
    case MISSION_CLASS_RETRIEVE_MISSING_ITEM: return "MIS_retrievemissingitem";
    default: return nullptr;
    }
}

// Retail: 0x0631ad10
void MissionVendorProperties::Init(MissionVendorOfferDescription const& desc)
{
    Destroy();
    Key = (int)NO_BASE_DB_HANDLE;
    BaseID = desc.BaseID;
    OfferID = desc.OfferID;
    OfferKind = desc.OfferKind;
    MissionClass = desc.MissionClass;
    Title = desc.Title;
    Description = desc.Description;
    Briefing = desc.Briefing;
    Reward = desc.Reward;
}

// Retail: 0x0631aa50
void MissionVendorProperties::Marshal(MarshalBuffer* buf) const
{
    buf->PutVoid(&Key, sizeof(Key));
    buf->PutVoid(&BaseID, sizeof(BaseID));
    buf->PutVoid(&OfferID, sizeof(OfferID));
    buf->PutVoid(&OfferKind, sizeof(OfferKind));
    buf->PutVoid(&MissionClass, sizeof(MissionClass));
    buf->PutFmtStr(Title);
    buf->PutFmtStr(Description);
    buf->PutFmtStr(Briefing);
    buf->PutVoid(&Reward, sizeof(Reward));
}

// Every dword before the texts goes through one scratch cell that starts as the MarshalBuffer
// pointer, so when GetVoid has too few bytes left the field receives the cell's previous
// content. Reward goes through a cell that starts at 0.
// Retail: 0x0631ab00
void MissionVendorProperties::Unmarshal(MarshalBuffer* buf)
{
    unsigned int scratch = (unsigned int)(std::uintptr_t)buf;
    buf->GetVoid(&scratch, sizeof(scratch));
    Key = (int)scratch;
    buf->GetVoid(&scratch, sizeof(scratch));
    BaseID = scratch;
    buf->GetVoid(&scratch, sizeof(scratch));
    OfferID = scratch;
    buf->GetVoid(&scratch, sizeof(scratch));
    OfferKind = scratch;
    buf->GetVoid(&scratch, sizeof(scratch));
    MissionClass = scratch;
    Title = buf->GetFmtStr();
    Description = buf->GetFmtStr();
    Briefing = buf->GetFmtStr();
    unsigned int trailingScratch = 0;
    buf->GetVoid(&trailingScratch, sizeof(trailingScratch));
    Reward = trailingScratch;
}

// ---------------------------------------------------------------------------
// MissionVendorAcceptance
// ---------------------------------------------------------------------------

// Retail: 0x0631ae20
MissionVendorAcceptanceInfo::MissionVendorAcceptanceInfo()
{
    Clear();
}

// Memberwise.
// Retail: 0x06308da0
MissionVendorAcceptanceInfo::MissionVendorAcceptanceInfo(MissionVendorAcceptanceInfo const& other)
    : Key(other.Key)
    , TargetID(other.TargetID)
    , Accepted(other.Accepted)
    , Reason(other.Reason)
{
}

// Retail: 0x0631aeb0
MissionVendorAcceptanceInfo::~MissionVendorAcceptanceInfo()
{
    Destroy();
}

// No self test.
// Retail: 0x0631b080
MissionVendorAcceptanceInfo& MissionVendorAcceptanceInfo::operator=(MissionVendorAcceptanceInfo const& other)
{
    Destroy();
    Key = other.Key;
    TargetID = other.TargetID;
    Accepted = other.Accepted;
    Reason = other.Reason;
    return *this;
}

// Retail: 0x0631af30
void MissionVendorAcceptanceInfo::Clear()
{
    Key = (int)NO_BASE_DB_HANDLE;
    TargetID = 0;
    Accepted = false;
    Reason.Reset();
}

// Retail: 0x0631af60
void MissionVendorAcceptanceInfo::Destroy()
{
    Reason.Destroy();
    Clear();
}

// Retail: 0x0631af90
void MissionVendorAcceptanceInfo::Marshal(MarshalBuffer* buf) const
{
    buf->PutVoid(&Key, sizeof(Key));
    buf->PutVoid(&TargetID, sizeof(TargetID));
    buf->PutBool(Accepted);
    buf->PutFmtStr(Reason);
}

// The same scratch-cell quirk as MissionVendorProperties::Unmarshal.
// Retail: 0x0631afe0
void MissionVendorAcceptanceInfo::Unmarshal(MarshalBuffer* buf)
{
    unsigned int scratch = (unsigned int)(std::uintptr_t)buf;
    buf->GetVoid(&scratch, sizeof(scratch));
    Key = (int)scratch;
    buf->GetVoid(&scratch, sizeof(scratch));
    TargetID = scratch;
    Accepted = buf->GetBool();
    Reason = buf->GetFmtStr();
}

// Retail: 0x06261d90
unsigned long MissionVendorAcceptanceInfo::GetKey() const
{
    return (unsigned long)Key;
}

// ---------------------------------------------------------------------------
// NewsBroadcastProperties
// ---------------------------------------------------------------------------

// Retail: 0x0631b0e0
NewsBroadcastProperties::NewsBroadcastProperties()
{
    Clear();
}

// LogoTexture is duplicated, as in operator=, because Destroy() frees it.
// Retail: 0x06308dd0
NewsBroadcastProperties::NewsBroadcastProperties(NewsBroadcastProperties const& other)
    : Key(other.Key)
    , BaseID(other.BaseID)
    , Breaking(other.Breaking)
    , Autoselect(other.Autoselect)
    , Icon(other.Icon)
    , CategoryName(other.CategoryName)
    , Headline(other.Headline)
    , Text(other.Text)
    , LogoTexture(nullptr)
    , AudioID(other.AudioID)
{
    MallocStrcpy(&LogoTexture, other.LogoTexture);
}

// Retail: 0x0631b210
NewsBroadcastProperties::~NewsBroadcastProperties()
{
    Destroy();
}

// LogoTexture is duplicated; no self test.
// Retail: 0x0631b5c0
NewsBroadcastProperties& NewsBroadcastProperties::operator=(NewsBroadcastProperties const& other)
{
    Destroy();
    Key = other.Key;
    BaseID = other.BaseID;
    Breaking = other.Breaking;
    Autoselect = other.Autoselect;
    Icon = other.Icon;
    CategoryName = other.CategoryName;
    Headline = other.Headline;
    Text = other.Text;
    MallocStrcpy(&LogoTexture, other.LogoTexture);
    AudioID = other.AudioID;
    return *this;
}

// The texts are released and zeroed; LogoTexture is only set to null (not
// freed), so Clear() on a record that still owns one leaks it.
// Retail: 0x0631b300
void NewsBroadcastProperties::Clear()
{
    Key = (int)NO_BASE_DB_HANDLE;
    BaseID = 0;
    Breaking = false;
    Autoselect = false;
    Icon = NEWS_ICON_DEFAULT;
    CategoryName.Reset();
    Headline.Reset();
    Text.Reset();
    LogoTexture = nullptr;
    AudioID = 0;
}

// Retail: 0x0631b360
void NewsBroadcastProperties::Destroy()
{
    CategoryName.Destroy();
    Headline.Destroy();
    Text.Destroy();
    MallocStrfree(&LogoTexture);
    Clear();
}

unsigned long NewsBroadcastProperties::GetKey() const
{
    return (unsigned long)Key;
}

// Retail: 0x0631b790
char const* NewsBroadcastProperties::GetLogoTexture() const
{
    return (LogoTexture != nullptr) ? LogoTexture : "genericnews";
}

// CreateID maps a null AudioName to 0.
// Retail: 0x0631b6a0
void NewsBroadcastProperties::Init(NewsBroadcastDescription const& desc)
{
    Destroy();
    Key = (int)NO_BASE_DB_HANDLE;
    BaseID = desc.BaseID;
    Breaking = desc.Breaking;
    Autoselect = desc.Autoselect;
    Icon = desc.Icon;
    CategoryName = desc.CategoryName;
    Headline = desc.Headline;
    Text = desc.Text;
    MallocStrcpy(&LogoTexture, desc.LogoTexture);
    AudioID = CreateID(desc.AudioName);
}

// Retail: 0x0631b3f0
void NewsBroadcastProperties::Marshal(MarshalBuffer* buf) const
{
    buf->PutVoid(&Key, sizeof(Key));
    buf->PutVoid(&BaseID, sizeof(BaseID));
    buf->PutBool(Breaking);
    buf->PutBool(Autoselect);
    buf->PutVoid(&Icon, sizeof(Icon));
    buf->PutFmtStr(CategoryName);
    buf->PutFmtStr(Headline);
    buf->PutFmtStr(Text);
    buf->PutString(LogoTexture);
    buf->PutFLID(AudioID);
}

// The same scratch-cell quirk as MissionVendorProperties::Unmarshal. LogoTexture
// is overwritten without freeing a previous string.
// Retail: 0x0631b490
void NewsBroadcastProperties::Unmarshal(MarshalBuffer* buf)
{
    unsigned int scratch = (unsigned int)(std::uintptr_t)buf;
    buf->GetVoid(&scratch, sizeof(scratch));
    Key = (int)scratch;
    buf->GetVoid(&scratch, sizeof(scratch));
    BaseID = scratch;
    Breaking = buf->GetBool();
    Autoselect = buf->GetBool();
    buf->GetVoid(&scratch, sizeof(scratch));
    Icon = scratch;
    CategoryName = buf->GetFmtStr();
    Headline = buf->GetFmtStr();
    Text = buf->GetFmtStr();
    LogoTexture = buf->GetString();
    AudioID = buf->GetFLID();
}

// ---------------------------------------------------------------------------
// CharacterProperties
// ---------------------------------------------------------------------------

// The inline Costume constructor zeroes the four part ids and the accessory
// count. Cost.AccessoryIDs are zeroed too.
// Retail: 0x0632d890
CharacterProperties::CharacterProperties()
    : Key(0)
    , SessionID(0)
    , RoomID(0)
    , NameIDs(0)
    , FactionID(NO_AFFILIATION)
    , NameWide(nullptr)
    , NameAnsi(nullptr)
    , CharType(SETPOINT_CHAR_NPC)
    , Posture(SETPOINT_POSTURE_STAND)
    , Script(nullptr)
    , BehaviorID(NO_BASE_DB_HANDLE)
    , VoiceID(0)
{
    memset(&Cost, 0, sizeof(Cost));
}

// The same body as Destroy().
// Retail: 0x0632d8d0
CharacterProperties::~CharacterProperties()
{
    Destroy();
}

// No self test and no Destroy(): the strings are duplicated over the old
// pointers without freeing them (MallocStrcpy never frees), and the Costume goes through its
// inline operator= (the count-bounded copy).
// Retail: 0x0632db50
CharacterProperties& CharacterProperties::operator=(CharacterProperties const& other)
{
    Key = other.Key;
    SessionID = other.SessionID;
    RoomID = other.RoomID;
    NameIDs = other.NameIDs;
    FactionID = other.FactionID;
    MallocWstrcpy(&NameWide, other.NameWide);
    MallocStrcpy(&NameAnsi, other.NameAnsi);
    CharType = other.CharType;
    Posture = other.Posture;
    AssignCostume(Cost, other.Cost);
    MallocStrcpy(&Script, other.Script);
    BehaviorID = other.BehaviorID;
    VoiceID = other.VoiceID;
    return *this;
}

// Frees NameWide, NameAnsi and Script; no other field is touched.
// Retail: 0x0632d8d0
void CharacterProperties::Destroy()
{
    MallocWstrfree(&NameWide);
    MallocStrfree(&NameAnsi);
    MallocStrfree(&Script);
    NameWide = nullptr;
    Script = nullptr;
    NameAnsi = nullptr;
}

unsigned long CharacterProperties::GetKey() const
{
    return Key;
}

// No Destroy(): NameWide is set to null and the two strings are duplicated
// over the old pointers, so Init() on a populated record leaks them.
// Retail: 0x0632dc10
void CharacterProperties::Init(CharacterDescription const& desc)
{
    Key = 0;
    SessionID = 0;
    RoomID = desc.RoomID;
    NameIDs = desc.NameIDs;
    FactionID = desc.FactionID;
    NameWide = nullptr;
    MallocStrcpy(&NameAnsi, desc.Location);
    CharType = SETPOINT_CHAR_NPC;
    Posture = SETPOINT_POSTURE_STAND;
    AssignCostume(Cost, desc.Cost);
    MallocStrcpy(&Script, desc.Script);
    BehaviorID = desc.BehaviorID;
    VoiceID = desc.VoiceID;
}

// Retail: 0x0632d910
void CharacterProperties::Marshal(MarshalBuffer* buf) const
{
    buf->PutVoid(&Key, sizeof(Key));
    buf->PutVoid(&SessionID, sizeof(SessionID));
    buf->PutVoid(&RoomID, sizeof(RoomID));
    buf->PutVoid(&NameIDs, sizeof(NameIDs));
    buf->PutVoid(&FactionID, sizeof(FactionID));
    buf->PutWstring(NameWide);
    buf->PutCostume(Cost);
    buf->PutString(Script);
    buf->PutVoid(&BehaviorID, sizeof(BehaviorID));
    buf->PutString(NameAnsi);
    buf->PutVoid(&CharType, sizeof(CharType));
    buf->PutVoid(&Posture, sizeof(Posture));
    buf->PutVoid(&VoiceID, sizeof(VoiceID));
}

// The same scratch-cell quirk as MissionVendorProperties::Unmarshal. The strings
// are overwritten without freeing previous ones.
// Retail: 0x0632da10
void CharacterProperties::Unmarshal(MarshalBuffer* buf)
{
    unsigned int scratch = (unsigned int)(std::uintptr_t)buf;
    buf->GetVoid(&scratch, sizeof(scratch));
    Key = scratch;
    buf->GetVoid(&scratch, sizeof(scratch));
    SessionID = scratch;
    buf->GetVoid(&scratch, sizeof(scratch));
    RoomID = scratch;
    buf->GetVoid(&scratch, sizeof(scratch));
    NameIDs = scratch;
    buf->GetVoid(&scratch, sizeof(scratch));
    FactionID = scratch;
    NameWide = buf->GetWstring();
    AssignCostume(Cost, buf->GetCostume());
    Script = buf->GetString();
    buf->GetVoid(&scratch, sizeof(scratch));
    BehaviorID = scratch;
    NameAnsi = buf->GetString();
    buf->GetVoid(&scratch, sizeof(scratch));
    CharType = scratch;
    buf->GetVoid(&scratch, sizeof(scratch));
    Posture = scratch;
    buf->GetVoid(&scratch, sizeof(scratch));
    VoiceID = scratch;
}

// ---------------------------------------------------------------------------
// AmbientScriptInfo
// ---------------------------------------------------------------------------

// Retail: 0x06274130
AmbientScriptInfo::AmbientScriptInfo()
    : Type(0)
    , Path(nullptr)
    , Priority(0)
{
}

// The same body as Destroy(): nothing but Path is touched.
// Retail: 0x06274140
AmbientScriptInfo::~AmbientScriptInfo()
{
    MallocStrfree(&Path);
}

// The string pointer is dropped, not freed.
// Retail: 0x062ee230
void AmbientScriptInfo::Clear()
{
    Type = 0;
    Path = nullptr;
    Priority = 0;
}

// The dtor's body.
// Retail: 0x06274140
void AmbientScriptInfo::Destroy()
{
    MallocStrfree(&Path);
}

// ---------------------------------------------------------------------------
// AmbientScriptProperties
// ---------------------------------------------------------------------------

// Retail: 0x0631b7a0
AmbientScriptProperties::AmbientScriptProperties()
    : Key((int)NO_BASE_DB_HANDLE)
    , RoomID(0)
    , ScriptID(0)
    , SoundsUseFade(true)
    , Name(nullptr)
{
}

// The same body as Destroy().
// Retail: 0x0631b7c0
AmbientScriptProperties::~AmbientScriptProperties()
{
    Destroy();
}

// Name is set to null, not freed.
// Retail: 0x0631b7f0
void AmbientScriptProperties::Clear()
{
    Key = (int)NO_BASE_DB_HANDLE;
    RoomID = 0;
    ScriptID = 0;
    SoundsUseFade = true;
    Name = nullptr;
}

// Retail: 0x0631b7c0
void AmbientScriptProperties::Destroy()
{
    MallocStrfree(&Name);
    Clear();
}

// Retail: 0x06261d90
unsigned long AmbientScriptProperties::GetKey() const
{
    return (unsigned long)Key;
}

// With no self test, self-assignment frees Name before reading other.Name,
// which is then null.
// Retail: 0x0631b8e0
AmbientScriptProperties& AmbientScriptProperties::operator=(AmbientScriptProperties const& other)
{
    Destroy();
    Key = other.Key;
    RoomID = other.RoomID;
    ScriptID = other.ScriptID;
    SoundsUseFade = other.SoundsUseFade;
    MallocStrcpy(&Name, other.Name);
    return *this;
}

// Key becomes 0 here (Clear() makes it -1); Server's RoomEntry::CreateAmbientScript stores
// the real handle afterwards. The flag is the low byte of desc.Flags; the bool normalises a
// byte other than 0/1 to 1 -- every producer (Content's ambient-scene actions) passes 0.
// Retail: 0x0631b930
void AmbientScriptProperties::Init(AmbientScriptDescription const& desc)
{
    MallocStrfree(&Name);
    RoomID = 0;
    ScriptID = 0;
    Key = 0;
    SoundsUseFade = true;
    RoomID = desc.RoomID;
    ScriptID = desc.ScriptID;
    SoundsUseFade = (unsigned char)desc.Flags != 0;
    MallocStrcpy(&Name, desc.Name);
}

// Retail: 0x0631b810
void AmbientScriptProperties::Marshal(MarshalBuffer* buf) const
{
    buf->PutVoid(&Key, sizeof(Key));
    buf->PutVoid(&RoomID, sizeof(RoomID));
    buf->PutVoid(&ScriptID, sizeof(ScriptID));
    buf->PutBool(SoundsUseFade);
    buf->PutString(Name);
}

// The same scratch-cell quirk as MissionVendorProperties::Unmarshal. Name is
// overwritten without freeing a previous string.
// Retail: 0x0631b880
void AmbientScriptProperties::Unmarshal(MarshalBuffer* buf)
{
    unsigned int scratch = (unsigned int)(std::uintptr_t)buf;
    buf->GetVoid(&scratch, sizeof(scratch));
    Key = (int)scratch;
    buf->GetVoid(&scratch, sizeof(scratch));
    RoomID = scratch;
    buf->GetVoid(&scratch, sizeof(scratch));
    ScriptID = scratch;
    SoundsUseFade = buf->GetBool();
    Name = buf->GetString();
}

// ---------------------------------------------------------------------------
// CCostumeHint / CBaseHint
// ---------------------------------------------------------------------------

// m_Cost.AccessoryIDs are zeroed.
// Retail: 0x06311370
CCostumeHint::CCostumeHint()
{
    memset(&m_Cost, 0, sizeof(m_Cost));
    m_Kind = LOAD_HINT_KIND_COSTUME;
}

// All thirteen Costume dwords are copied (not count-bounded).
// Retail: 0x06311280
CCostumeHint::CCostumeHint(CCostumeHint const& other)
    : CBaseHint(other)
    , m_Cost(other.m_Cost)
{
}

CCostumeHint::~CCostumeHint()
{
}

// The Costume's count-bounded operator=. No self test, no bound on the count.
// Retail: 0x063112b0
CCostumeHint& CCostumeHint::operator=(CCostumeHint const& other)
{
    m_Kind = other.m_Kind;
    AssignCostume(m_Cost, other.m_Cost);
    return *this;
}

void CCostumeHint::AssignCost(Costume const& source)
{
    // The count is cut to the accessory slots.
    m_Cost.CopyFrom(&source);
}

// Neither pointer is tested. CleanUp frees the block.
// Retail: 0x063113a0
unsigned CCostumeHint::Serialize(unsigned char** outBuf)
{
    unsigned char* buf = new unsigned char[sizeof(Costume)];
    memcpy(buf, &m_Cost, sizeof(Costume));
    *outBuf = buf;
    return sizeof(Costume);
}

// No test of buf or of size: a size above sizeof(Costume) runs past the Costume.
// Retail: 0x063113d0
void CCostumeHint::UnSerialize(unsigned char* buf, unsigned size)
{
    memcpy(&m_Cost, buf, size);
}

// Retail: 0x06311400
void CCostumeHint::CleanUp(unsigned char* buf)
{
    if (buf != nullptr)
        delete[] buf;
}

// m_Kind starts at zero.
// Retail: 0x063111e0
CBaseHint::CBaseHint()
    : m_Kind(0)
{
}

// Retail: 0x063111f0
CBaseHint::CBaseHint(CBaseHint const& other)
    : m_Kind(other.m_Kind)
{
}

CBaseHint::~CBaseHint()
{
}

// No self test.
// Retail: 0x06325980
CBaseHint& CBaseHint::operator=(CBaseHint const& other)
{
    m_Kind = other.m_Kind;
    return *this;
}

// ---------------------------------------------------------------------------
// CBase
// ---------------------------------------------------------------------------

// Retail: 0x062a8250
CBase::CBase()
    : m_Object(nullptr)
{
}

// Retail: 0x062a8260
CBase::CBase(CBase const& other)
    : m_Object(other.m_Object)
{
}

// Retail: 0x062a82f0
CBase::~CBase()
{
}

// Retail: 0x06325980
CBase& CBase::operator=(CBase const& other)
{
    m_Object = other.m_Object;
    return *this;
}

// Does nothing.
// Retail: 0x062ed730
void CBase::Advise(bool flag)
{
    (void)flag;
}

void CBase::Cobject(CObject* obj)
{
    m_Object = obj;
}

CObject* CBase::Cobject() const
{
    return m_Object;
}

// The attached object supplies the engine instance ID. It must already be set.
// Retail: 0x062a82e0
long CBase::GetIndex() const
{
    return m_Object->GetIndex();
}

// Does nothing.
// Retail: 0x062ed730
void CBase::NotifyOfDestruction(void* ptr)
{
    (void)ptr;
}
