// The costume database: the body parts, accessories and costumes of the character INI files.
//
// Retail: Common.dll, Common\CharDescrip.cpp.

#include "Common/Reputation.h"
#include "Common/Costume.h"
#include "ReputationInternal.h"
#include "Decomp/MsvcrtCompat.h"

#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "DACOM/DACOM.h"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>

#include "Math/X87Trig.h"

// Constants local to this file.
namespace
{
    constexpr int NO_BODYPART_TYPE = -1;

    constexpr double DEFAULT_SWITCH_DISTANCE = 1.0;

    constexpr std::size_t SWITCH_TABLE_RESERVE = 0x10;
} // namespace

// Helpers local to this file.
namespace
{
    char const* const BODYPART_TYPE_NAMES[BODYPART_TYPE_COUNT] = {
        "Body",
        "Head",
        "LeftHand",
        "RightHand",
    };

    CostumeDescriptions* s_CostumeDescriptions = nullptr;

    // The number in name, or CreateID(name) if there is none.
    // Retail: 0x062feba0
    unsigned NicknameToCreateID(char const* name)
    {
        long parsed = MsvcrtAtoi(name);
        if (parsed == 0)
            return CreateID(name);
        return (unsigned)parsed;
    }

    // Appends name unless the list has it. Case does not matter.
    void AddUniqueName(std::list<std::string>& list, char const* name)
    {
        for (std::string const& listed : list)
        {
            if (CallDacomStricmp(name, listed.c_str()) == 0)
                return;
        }
        list.push_back(std::string(name));
    }

    int BodypartTypeFromName(char const* name)
    {
        unsigned index = 0;
        for (; index < BODYPART_TYPE_COUNT; ++index)
        {
            if (CallDacomStricmp(BODYPART_TYPE_NAMES[index], name) == 0)
                return (int)index;
        }
        return NO_BODYPART_TYPE;
    }

    CostumeDescriptions* EnsureCostumeDescriptions()
    {
        if (s_CostumeDescriptions == nullptr)
            s_CostumeDescriptions = new (std::nothrow) CostumeDescriptions();
        return s_CostumeDescriptions;
    }

    void FillCostume(CostumeEntry const* desc, Costume& out)
    {
        // A Costume has the head first, a CostumeEntry the body.
        const unsigned typeIDs[COSTUME_PART_COUNT] = {
            BODYPART_HEAD, BODYPART_BODY, BODYPART_LEFT_HAND, BODYPART_RIGHT_HAND,
        };
        unsigned index = 0;
        for (; index < COSTUME_PART_COUNT; ++index)
        {
            Bodypart const* const part = desc != nullptr ? desc->Parts[typeIDs[index]] : nullptr;
            out.PartIDs[index] = part != nullptr ? part->ID : 0;
        }

        out.AccessoryCount = desc != nullptr ? desc->AccessoryCount : 0;
        // The unused accessory slots are not set.
        for (index = 0; index < out.AccessoryCount; ++index)
            out.AccessoryIDs[index] = desc->Accessories[index]->ID;
    }

    // Shared by Bodypart::GetName and Accessory::GetName: a result is valid until the next call.
    char s_CostumeNameBuffer[0x100];
} // namespace

// Retail: 0x062ff030
Bodypart::Bodypart()
    : ID(0)
    , Sex(GENDER_NONE)
    , SwitchTable(nullptr)
    , PetalAnimations(nullptr)
{
}

// Retail: 0x062ff060
void Bodypart::Init(char const* nickname, char const* mesh, int sex,
                    std::list<std::string>* petalAnimations, DetailSwitchTable* switchTable)
{
    ID = (unsigned long)MsvcrtAtoi(nickname);
    if (ID == 0)
        ID = CreateID(nickname);
    Mesh = mesh;
    Sex = sex;
    PetalAnimations = petalAnimations;
    SwitchTable = switchTable;
}

// Retail: 0x06261d90
unsigned long Bodypart::GetNameCRC() const
{
    return ID;
}

// Retail: 0x062ff140
char const* Bodypart::GetName() const
{
    _ultoa(ID, s_CostumeNameBuffer, 10);
    return s_CostumeNameBuffer;
}

// Retail: 0x062b68f0
char const* Bodypart::GetMesh() const
{
    return Mesh.c_str();
}

// Retail: 0x06263bb0
int Bodypart::GetGender() const
{
    return Sex;
}

// Retail: 0x062a0160
DetailSwitchTable* Bodypart::GetSwitchTable() const
{
    return SwitchTable;
}

// Retail: 0x062629e0
std::list<std::string>* Bodypart::GetPetalAnims() const
{
    return PetalAnimations;
}

// Retail: 0x062ff160
Accessory::Accessory()
    : ID(0)
{
}

// Retail: 0x062ff2f0
void Accessory::Init(char const* nickname, char const* mesh, char const* accessoryHardpoint,
                     char const* characterHardpoint, std::list<std::string> const& materials)
{
    ID = (unsigned long)MsvcrtAtoi(nickname);
    if (ID == 0)
        ID = CreateID(nickname);
    Mesh = mesh;
    AccessoryHardpoint = accessoryHardpoint;
    CharacterHardpoint = characterHardpoint;
    if (&Materials != &materials)
        Materials = materials;
}

// Retail: 0x06261d90
unsigned long Accessory::GetNameCRC() const
{
    return ID;
}

// Retail: 0x062ff140
char const* Accessory::GetName() const
{
    _ultoa(ID, s_CostumeNameBuffer, 10);
    return s_CostumeNameBuffer;
}

// Retail: 0x062b68f0
char const* Accessory::GetMesh() const
{
    return Mesh.c_str();
}

// Retail: 0x062b6900
char const* Accessory::GetAccessoryHardpoint() const
{
    return AccessoryHardpoint.c_str();
}

// Retail: 0x062b6910
char const* Accessory::GetCharacterHardpoint() const
{
    return CharacterHardpoint.c_str();
}

// Retail: 0x06295a30
std::list<std::string> const& Accessory::GetMaterials() const
{
    return Materials;
}

CostumeDescriptions::CostumeDescriptions()
{
}

// Retail: 0x062ff600
CostumeDescriptions::~CostumeDescriptions()
{
}

// Retail: 0x062fed90
void DetailSwitchTable::AddTableEntry(float key, float value)
{
    m_Table.emplace_back(key, value);
}

// Retail: 0x063011b0
void DetailSwitchTableReserve(DetailSwitchTable& target, std::size_t count)
{
    target.m_Table.reserve(count);
}

// Retail: 0x062fecb0
double DetailSwitchTable::GetSwitchDistance(float x) const
{
    std::pair<float, float> const* const rows = m_Table.data();
    int const count = (int)m_Table.size();

    if (count == 0)
        return DEFAULT_SWITCH_DISTANCE;

    if (x >= rows[0].first)
        return rows[0].second;

    if (x <= rows[count - 1].first)
        return rows[count - 1].second;

    for (int index = 0; index < count - 1; ++index)
    {
        if (!(rows[index].first >= x))
            continue;
        if (!(rows[index + 1].first <= x))
            continue;

        double const upperKey = rows[index].first;
        double const upperDistance = rows[index].second;
        double const lowerDistance = rows[index + 1].second;
        double const lowerKey = rows[index + 1].first;
        return (((double)x - upperKey) * (lowerDistance - upperDistance)) /
               (lowerKey - upperKey) + upperDistance;
    }
    return DEFAULT_SWITCH_DISTANCE;
}

// Retail: 0x062fed60
float DetailSwitchTable::AdjustDistance(float distance, float angleDeg,
                                        float /*surfaceWidth*/) const
{
    double const degToRad = (double)0.017453277f;
    double const tanAngle = X87Tan((double)angleDeg * degToRad);
    double const tanFov = X87Tan((double)m_FovXHalf * degToRad);
    return (float)((tanAngle / tanFov) * (double)distance);
}

// Retail: 0x062fef70
void DetailSwitchTable::ReadFromINI(INIReader* reader)
{
    while (reader->ReadValue())
    {
        if (reader->IsValue("switch"))
        {
            float key = reader->GetValueFloat(0);
            float value = reader->GetValueFloat(1);
            AddTableEntry(key, value);
        }
        else if (reader->IsValue("fovx"))
        {
            m_FovXHalf = reader->GetValueFloat(0) * 0.5f;
        }
    }
}

// Retail: 0x062ffc50
void CostumeDescriptions::LoadBodypart(int typeID, int sex, DetailSwitchTable* detailSwitchTable,
                                        INIReader* reader)
{
    std::string nickname;
    std::string mesh;

    while (reader->ReadValue())
    {
        if (reader->IsValue("nickname"))
        {
            nickname = reader->GetValueString();
        }
        else if (reader->IsValue("mesh"))
        {
            mesh = reader->GetValueString();
        }
        else if (reader->IsValue("multilevel"))
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", __FILE__, __LINE__,
                  "multilevel is obsolete");
        }
    }

    if (nickname.empty() || mesh.empty())
        return;

    unsigned id = NicknameToCreateID(nickname.c_str());

    std::list<std::string>* petalAnims = nullptr;
    if (!m_PetalAnimations.empty())
        petalAnims = &m_PetalAnimations.back();

    // The first part with an id stays.
    Bodypart part;
    part.Init(nickname.c_str(), mesh.c_str(), sex, petalAnims, detailSwitchTable);
    m_Bodyparts[typeID].insert(std::map<unsigned, Bodypart>::value_type(id, part));
}

// Retail: 0x062fff60
void CostumeDescriptions::LoadAccessory(INIReader* reader)
{
    std::string nickname;
    std::string mesh;
    std::string hardpoint;
    std::string bodyHardpoint;
    std::list<std::string> materialLibrary;

    while (reader->ReadValue())
    {
        if (reader->IsValue("nickname"))
            nickname = reader->GetValueString();
        else if (reader->IsValue("mesh"))
            mesh = reader->GetValueString();
        else if (reader->IsValue("hardpoint"))
            hardpoint = reader->GetValueString();
        else if (reader->IsValue("body_hardpoint"))
            bodyHardpoint = reader->GetValueString();
        else if (reader->IsValue("material_library"))
            materialLibrary.push_back(std::string(reader->GetValueString()));
    }

    unsigned id = NicknameToCreateID(nickname.c_str());

    // The first accessory with an id stays.
    Accessory acc;
    acc.ID = id;
    acc.Mesh = mesh;
    acc.AccessoryHardpoint = hardpoint;
    acc.CharacterHardpoint = bodyHardpoint;
    acc.Materials = std::move(materialLibrary);
    m_Accessories.insert(std::map<unsigned, Accessory>::value_type(id, acc));
}

// Retail: 0x06300570
void CostumeDescriptions::LoadBodyparts(char const* path)
{
    INIReader reader;
    if (!reader.Open(path, false))
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Cannot open bodyparts ini file: %s",
              __FILE__, __LINE__, path);
        return;
    }

    // Both apply to the sections that follow. A [Skeleton] without a "sex" key resets the sex.
    int currentSex = GENDER_NONE;
    DetailSwitchTable* currentSwitch = nullptr;

    while (reader.ReadHeader())
    {
        if (reader.IsHeader("Skeleton"))
        {
            currentSex = GENDER_NONE;
            while (reader.ReadValue())
            {
                if (reader.IsValue("nomotion"))
                {
                    g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", __FILE__, __LINE__,
                          "nomotion is obsolete");
                }
                else if (reader.IsValue("sex"))
                {
                    char const* sex = reader.GetValueString();
                    if (CallDacomStricmp(sex, "none") == 0)
                        currentSex = GENDER_NONE;
                    else if (CallDacomStricmp(sex, "male") == 0)
                        currentSex = GENDER_MALE;
                    else if (CallDacomStricmp(sex, "female") == 0)
                        currentSex = GENDER_FEMALE;
                }
            }
        }
        else if (reader.IsHeader("Animations"))
        {
            while (reader.ReadValue())
            {
                if (reader.IsValue("anim"))
                {
                    AddUniqueName(AnimationNames, reader.GetValueString());
                }
                else if (reader.IsValue("preload"))
                {
                    AddUniqueName(PreloadNames, reader.GetValueString());
                }
            }
        }
        else if (reader.IsHeader("PetalAnimations"))
        {
            // "preload" has no effect here.
            std::list<std::string> names;
            while (reader.ReadValue())
            {
                if (reader.IsValue("anim"))
                {
                    AddUniqueName(names, reader.GetValueString());
                }
            }
            m_PetalAnimations.push_back(names);
        }
        else if (reader.IsHeader("DetailSwitchTable"))
        {
            DetailSwitchTable table;
            DetailSwitchTableReserve(table, SWITCH_TABLE_RESERVE);
            table.ReadFromINI(&reader);
            m_DetailSwitchTables.push_back(table);
            currentSwitch = &m_DetailSwitchTables.back();
        }
        else if (reader.IsHeader("Accessory"))
        {
            LoadAccessory(&reader);
        }
        else
        {
            int typeID = BodypartTypeFromName(reader.GetHeaderPtr());
            if (typeID != NO_BODYPART_TYPE)
            {
                LoadBodypart(typeID, currentSex, currentSwitch, &reader);
            }
            else
            {
                g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Unknown header %s in bodyparts.ini\n",
                      __FILE__, __LINE__, reader.GetHeaderPtr());
            }
        }
    }

    reader.Close();
}

// Retail: 0x06300bf0
void CostumeDescriptions::LoadCostumes(char const* path)
{
    INIReader reader;
    if (!reader.Open(path, false))
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Cannot open costume ini file: %s",
              __FILE__, __LINE__, path);
        return;
    }

    char nicknameText[0x400];

    while (reader.ReadHeader())
    {
        if (!reader.IsHeader("Costume"))
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Unknown header %s in costumes.ini\n",
                  __FILE__, __LINE__, reader.GetHeaderPtr());
            continue;
        }

        CostumeEntry scratch;
        std::memset(&scratch, 0, sizeof(scratch));

        memset(nicknameText, 0, sizeof(nicknameText));

        while (reader.ReadValue())
        {
            if (reader.IsValue("nickname"))
            {
                char const* value = reader.GetValueString();
                // Only the text is cut. The id is from the whole nickname.
                strncpy_s(nicknameText, sizeof(nicknameText), value, _TRUNCATE);
                scratch.ID = NicknameToCreateID(value);
            }
            else if (reader.IsValue("accessory"))
            {
                char const* accName = reader.GetValueString();
                Accessory const* acc = FindAccessory((unsigned long)NicknameToCreateID(accName));
                if (acc != nullptr)
                {
                    // More than 8 accessories are ignored.
                    if (scratch.AccessoryCount < COSTUME_ACCESSORY_CAPACITY)
                    {
                        scratch.Accessories[scratch.AccessoryCount] = acc;
                        scratch.AccessoryCount += 1;
                    }
                }
                else
                {
                    g_Fdump(FDUMP_WARNING,
                          "%s(%d) : *** WARNING: Cannot find accessory %s for costume %s\n",
                          __FILE__, __LINE__, accName, nicknameText);
                }
            }
            else
            {
                char const* keyName = reader.GetNamePtr();
                int typeID = BodypartTypeFromName(keyName);
                if (typeID == NO_BODYPART_TYPE)
                {
                    g_Fdump(FDUMP_WARNING,
                          "%s(%d) : *** WARNING: Invalid part type %s for costume %s\n",
                          __FILE__, __LINE__, keyName, nicknameText);
                    continue;
                }

                char const* partName = reader.GetValueString();
                Bodypart const* part =
                    FindBodypart(typeID, (unsigned long)NicknameToCreateID(partName));
                if (part != nullptr)
                {
                    scratch.Parts[typeID] = part;
                    if (part->Sex != GENDER_NONE && scratch.Gender == GENDER_NONE)
                        scratch.Gender = part->Sex;
                }
                else
                {
                    g_Fdump(FDUMP_WARNING,
                          "%s(%d) : *** WARNING: Cannot find bodypart %s (type %s) for costume %s\n",
                          __FILE__, __LINE__, partName, keyName, nicknameText);
                }
            }
        }

        // The first costume with an id stays.
        m_Costumes.insert(std::map<unsigned, CostumeEntry>::value_type(scratch.ID, scratch));
    }

    reader.Close();
}

// Retail: 0x062ff7d0
Bodypart const* CostumeDescriptions::FindBodypart(int typeID, unsigned long nicknameID) const
{
    std::map<unsigned, Bodypart>::const_iterator it =
        m_Bodyparts[typeID].find((unsigned)nicknameID);
    if (it == m_Bodyparts[typeID].end())
        return nullptr;
    return &it->second;
}

Bodypart const* CostumeDescriptions::FindBodypart(int typeID, char const* name) const
{
    return FindBodypart(typeID, NicknameToCreateID(name));
}

// Retail: 0x062ff8b0
Accessory const* CostumeDescriptions::FindAccessory(unsigned long nicknameID) const
{
    std::map<unsigned, Accessory>::const_iterator it =
        m_Accessories.find((unsigned)nicknameID);
    if (it == m_Accessories.end())
        return nullptr;
    return &it->second;
}

Accessory const* CostumeDescriptions::FindAccessory(char const* name) const
{
    return FindAccessory(NicknameToCreateID(name));
}

// Retail: 0x062ff990
CostumeEntry const* CostumeDescriptions::FindCostume(unsigned long nicknameID) const
{
    std::map<unsigned, CostumeEntry>::const_iterator it =
        m_Costumes.find((unsigned)nicknameID);
    if (it == m_Costumes.end())
        return nullptr;
    return &it->second;
}

CostumeEntry const* CostumeDescriptions::FindCostume(char const* name) const
{
    return FindCostume(NicknameToCreateID(name));
}

// Retail: 0x062b6c80
unsigned long CostumeDescriptions::FindCostumeID(char const* name) const
{
    CostumeEntry const* desc = FindCostume(name);
    if (desc == nullptr)
        return 0;
    return desc->ID;
}

// Retail: 0x062b6d20
unsigned long CostumeDescriptions::FindPartID(int typeID, char const* name) const
{
    Bodypart const* part = FindBodypart(typeID, name);
    if (part == nullptr)
        return 0;
    return part->ID;
}

// Retail: 0x062b6cc0
char const* CostumeDescriptions::GetPartName(int typeID, unsigned long nicknameID) const
{
    Bodypart const* part = FindBodypart(typeID, nicknameID);
    if (part == nullptr)
        return nullptr;
    return part->GetName();
}

// Retail: 0x062b6cf0
char const* CostumeDescriptions::GetPartMesh(int typeID, unsigned long nicknameID) const
{
    Bodypart const* part = FindBodypart(typeID, nicknameID);
    if (part == nullptr)
        return nullptr;
    return part->GetMesh();
}

// Retail: 0x062b6d50
unsigned long CostumeDescriptions::FindAccessoryID(char const* name) const
{
    Accessory const* acc = FindAccessory(name);
    if (acc == nullptr)
        return 0;
    return acc->ID;
}

void CostumeDescriptions::GetCostume(char const* name, Costume& out) const
{
    GetCostume((int)NicknameToCreateID(name), out);
}

void CostumeDescriptions::GetCostume(int nicknameID, Costume& out) const
{
    CostumeEntry const* desc = FindCostume((unsigned long)nicknameID);
    if (desc == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Costume id %x does not exist\n",
              __FILE__, __LINE__, nicknameID);
        FillCostume(nullptr, out);
        return;
    }
    FillCostume(desc, out);
}

// Retail: 0x062ffb90
int CostumeDescriptions::GetCostumeGender(Costume const& cost) const
{
    // A Costume has the head first, the maps the body.
    const unsigned partIDs[BODYPART_TYPE_COUNT] = {
        cost.PartIDs[COSTUME_BODY], cost.PartIDs[COSTUME_HEAD],
        cost.PartIDs[COSTUME_LEFT_HAND], cost.PartIDs[COSTUME_RIGHT_HAND],
    };
    static char const* const SLOT_NAMES[BODYPART_TYPE_COUNT] = { "body", "head", "left hand", "right hand" };
    int gender = GENDER_NONE;
    int slot = 0;
    for (; slot < BODYPART_TYPE_COUNT; ++slot)
    {
        unsigned const partID = partIDs[slot];
        if (partID == 0)
            continue;

        Bodypart const* const part = FindBodypart(slot, partID);
        if (part == nullptr)
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: Costume %s 0x%08x names no body part of the bodyparts "
                  "file; it counts as a part with no gender\n",
                  __FILE__, __LINE__, SLOT_NAMES[slot], partID);
            continue;
        }
        if (part->Sex == GENDER_NONE)
            continue;

        if (gender == GENDER_NONE)
        {
            gender = part->Sex;
            continue;
        }
        if (gender == part->Sex)
            continue;

        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: Costume body/head/lhand/rhand values %u/%u/%u/%u have "
              "inconsistent gender\n",
              __FILE__, __LINE__, cost.PartIDs[COSTUME_BODY], cost.PartIDs[COSTUME_HEAD],
              cost.PartIDs[COSTUME_LEFT_HAND], cost.PartIDs[COSTUME_RIGHT_HAND]);
    }
    return gender;
}

int CostumeDescriptions::GetCostumeGender(unsigned long nicknameID) const
{
    CostumeEntry const* desc = FindCostume(nicknameID);
    if (desc == nullptr)
        return GENDER_NONE;
    return desc->Gender;
}

// Retail: 0x06301090
void __cdecl LoadBodypartDescriptions(char const* path)
{
    EnsureCostumeDescriptions()->LoadBodyparts(path);
}

// Retail: 0x06301030
bool __cdecl CostumeIsEqual(Costume const& a, Costume const& b)
{
    bool equal = true;
    unsigned part = 0;
    for (; part < COSTUME_PART_COUNT; ++part)
    {
        if (a.PartIDs[part] != b.PartIDs[part])
        {
            equal = false;
            break;
        }
    }

    if (a.AccessoryCount != b.AccessoryCount)
        return false;

    // At most COSTUME_ACCESSORY_CAPACITY.
    int const used = (int)a.AccessoryCount;
    int slot = 0;
    for (; slot < used; ++slot)
    {
        if (a.AccessoryIDs[slot] != b.AccessoryIDs[slot])
            equal = false;
    }
    return equal;
}

// Retail: 0x06301100
void __cdecl LoadCostumeDescriptions(char const* path)
{
    EnsureCostumeDescriptions()->LoadCostumes(path);
}

void __cdecl FreeCostumeDescriptions()
{
    delete s_CostumeDescriptions;
    s_CostumeDescriptions = nullptr;
}

CostumeDescriptions const* __cdecl GetCostumeDescriptions()
{
    return s_CostumeDescriptions;
}

// Retail: 0x062febc0
bool __cdecl CostumeGenderAdjust(int* gender, int adjustment)
{
    if (adjustment == GENDER_NONE)
        return true;
    if (*gender == GENDER_NONE)
    {
        *gender = adjustment;
        return true;
    }
    if (*gender != adjustment)
    {
        return false;
    }
    return true;
}
