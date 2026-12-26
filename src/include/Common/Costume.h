// The costume descriptions: body parts, accessories and costumes.
//
// Retail: Common.dll, class CostumeDescriptions.

#pragma once

#include "Common/Exports.h"

#include <cstddef>
#include <list>
#include <map>
#include <string>
#include <utility>
#include <vector>

class INIReader;

// A [DetailSwitchTable] of bodyparts.ini: the switch distances of the levels of detail, for the
// body parts that follow it. The "switch" lines must be in descending order of their first value.
class COMMON_API DetailSwitchTable
{
public:
    DetailSwitchTable() : m_FovXHalf(20.0f) { m_Table.reserve(0x10); }

    friend void DetailSwitchTableReserve(DetailSwitchTable& target, std::size_t count);
    ~DetailSwitchTable() = default;

    // Interpolates between the rows. 1.0 without rows.
    double GetSwitchDistance(float x) const;  // retail: get_switch_distance
    // Scales distance by the ratio of the tangents of angleDeg and m_FovXHalf. surfaceWidth is not
    // used.
    // retail: adjust_distance
    float AdjustDistance(float distance, float angleDeg, float surfaceWidth) const;
    void ReadFromINI(INIReader* reader);  // retail: read_from_ini

private:
    void AddTableEntry(float key, float value);  // retail: add_table_entry

    std::vector<std::pair<float, float>> m_Table;
    float m_FovXHalf; // half of "fovx", in degrees
};

#include "FixedString.h"

// Selects the voice and the list of names.
enum CostumeGender : int
{
    GENDER_MALE = 1,
    GENDER_FEMALE = 2,
    // "sex = none" or no key.
    GENDER_NONE = 0,
};

// A body part of bodyparts.ini. ID is the number in the nickname, or CreateID of the nickname if
// there is none.
struct COMMON_API Bodypart  // retail: bodypart
{
    Bodypart();
    ~Bodypart() = default;

    // retail: init
    void Init(const char* nickname, const char* mesh, int sex,
              std::list<std::string>* petalAnimations, DetailSwitchTable* switchTable);

    unsigned long GetNameCRC() const;             // retail: get_name_crc
    // retail: get_name
    const char* GetName() const;
    const char* GetMesh() const;                   // retail: get_mesh
    int GetGender() const;                         // retail: get_gender
    DetailSwitchTable* GetSwitchTable() const;    // retail: get_switch_table
    std::list<std::string>* GetPetalAnims() const; // retail: get_petal_anims

    unsigned long ID;
    std::string Mesh;
    int Sex;
    // Owned by CostumeDescriptions. Null without a [DetailSwitchTable] before the part.
    DetailSwitchTable* SwitchTable;
    // Owned by CostumeDescriptions. The last [PetalAnimations] before the part.
    std::list<std::string>* PetalAnimations;
};

// An [Accessory] of bodyparts.ini: mesh, hardpoint (AccessoryHardpoint), body_hardpoint
// (CharacterHardpoint) and material_library (one on each line).
struct COMMON_API Accessory  // retail: accessory
{
    Accessory();
    ~Accessory() = default;

    // retail: init
    void Init(const char* nickname, const char* mesh, const char* accessoryHardpoint,
              const char* characterHardpoint, const std::list<std::string>& materials);

    unsigned long GetNameCRC() const;             // retail: get_name_crc
    // retail: get_name
    const char* GetName() const;
    const char* GetMesh() const;                   // retail: get_mesh
    // retail: get_accessory_hardpoint
    const char* GetAccessoryHardpoint() const;
    // retail: get_character_hardpoint
    const char* GetCharacterHardpoint() const;
    const std::list<std::string>& GetMaterials() const; // retail: get_materials

    unsigned long ID;
    std::string Mesh;
    std::string AccessoryHardpoint;
    std::string CharacterHardpoint;
    std::list<std::string> Materials;
};

// The order in CostumeEntry: the body first.
enum BodypartType : int
{
    BODYPART_BODY,
    BODYPART_HEAD,
    BODYPART_LEFT_HAND,
    BODYPART_RIGHT_HAND,
    BODYPART_TYPE_COUNT,
};

// The order in Costume: the head first.
enum CostumePartSlot : int
{
    COSTUME_HEAD,
    COSTUME_BODY,
    COSTUME_LEFT_HAND,
    COSTUME_RIGHT_HAND,
    COSTUME_PART_COUNT,
};

const unsigned int COSTUME_ACCESSORY_CAPACITY = 8;

// A [Costume] of costumes.ini. CostumeDescriptions owns the parts and accessories.
struct CostumeEntry  // retail: costume
{
    unsigned ID;
    int Gender;                         // the first part sex other than GENDER_NONE
    const Bodypart* Parts[BODYPART_TYPE_COUNT];
    const Accessory* Accessories[COSTUME_ACCESSORY_CAPACITY];
    unsigned AccessoryCount;
};

// A costume as packets carry it.
struct Costume
{
    unsigned PartIDs[COSTUME_PART_COUNT];
    unsigned AccessoryIDs[COSTUME_ACCESSORY_CAPACITY];
    unsigned AccessoryCount;

    // AccessoryIDs stays as it is.
    void Clear()
    {
        PartIDs[COSTUME_HEAD] = 0;
        PartIDs[COSTUME_BODY] = 0;
        PartIDs[COSTUME_LEFT_HAND] = 0;
        PartIDs[COSTUME_RIGHT_HAND] = 0;
        AccessoryCount = 0;
    }

    void AddAccessory(unsigned accessoryID)
    {
        if (AccessoryCount >= COSTUME_ACCESSORY_CAPACITY)
            return;
        AccessoryIDs[AccessoryCount] = accessoryID;
        ++AccessoryCount;
    }

    bool operator==(const Costume& other) const
    {
        if (PartIDs[COSTUME_HEAD] != other.PartIDs[COSTUME_HEAD] ||
            PartIDs[COSTUME_BODY] != other.PartIDs[COSTUME_BODY] ||
            PartIDs[COSTUME_LEFT_HAND] != other.PartIDs[COSTUME_LEFT_HAND] ||
            PartIDs[COSTUME_RIGHT_HAND] != other.PartIDs[COSTUME_RIGHT_HAND])
            return false;
        if (AccessoryCount != other.AccessoryCount)
            return false;
        // The count can come from a packet.
        const int count = (int)AccessoryCount;
        for (int index = 0; index < count && index < (int)COSTUME_ACCESSORY_CAPACITY; ++index)
        {
            if (AccessoryIDs[index] != other.AccessoryIDs[index])
                return false;
        }
        return true;
    }

    // Copies only the used accessory ids. The count can come from a packet, so it is limited to the
    // slots.
    void CopyFrom(const Costume* from)
    {
        PartIDs[COSTUME_HEAD] = from->PartIDs[COSTUME_HEAD];
        PartIDs[COSTUME_BODY] = from->PartIDs[COSTUME_BODY];
        PartIDs[COSTUME_LEFT_HAND] = from->PartIDs[COSTUME_LEFT_HAND];
        PartIDs[COSTUME_RIGHT_HAND] = from->PartIDs[COSTUME_RIGHT_HAND];
        AccessoryCount = from->AccessoryCount;
        if ((int)AccessoryCount < 0)
            AccessoryCount = 0;
        else if (AccessoryCount > COSTUME_ACCESSORY_CAPACITY)
            AccessoryCount = COSTUME_ACCESSORY_CAPACITY;
        for (int index = 0; index < (int)AccessoryCount; ++index)
        {
            AccessoryIDs[index] = from->AccessoryIDs[index];
        }
    }
};
static_assert(sizeof(Costume) == 0x34, "Costume size");

class COMMON_API CostumeDescriptions
{
public:
    CostumeDescriptions();
    ~CostumeDescriptions();

    void LoadBodyparts(const char* path);  // retail: load_bodyparts
    // Call it after LoadBodyparts.
    void LoadCostumes(const char* path);  // retail: load_costumes

    // retail: find_bodypart
    const Bodypart* FindBodypart(int typeID, unsigned long nicknameID) const;
    const Bodypart* FindBodypart(int typeID, const char* name) const;  // retail: find_bodypart
    const Accessory* FindAccessory(unsigned long nicknameID) const;  // retail: find_accessory
    const Accessory* FindAccessory(const char* name) const;  // retail: find_accessory
    const CostumeEntry* FindCostume(unsigned long nicknameID) const;  // retail: find_costume
    const CostumeEntry* FindCostume(const char* name) const;  // retail: find_costume
    unsigned long FindCostumeID(const char* name) const;  // retail: find_costume_id
    unsigned long FindAccessoryID(const char* name) const;  // retail: find_accessory_id
    unsigned long FindPartID(int typeID, const char* name) const;  // retail: find_part_id
    const char* GetPartName(int typeID, unsigned long nicknameID) const;  // retail: get_part_name
    const char* GetPartMesh(int typeID, unsigned long nicknameID) const;  // retail: get_part_mesh

    void GetCostume(const char* name, Costume& out) const;  // retail: get_costume
    void GetCostume(int nicknameID, Costume& out) const;  // retail: get_costume
    int GetCostumeGender(const Costume& cost) const;  // retail: get_costume_gender
    int GetCostumeGender(unsigned long nicknameID) const;  // retail: get_costume_gender

private:
    // sex and detailSwitchTable come from the last [Skeleton] and [DetailSwitchTable] section.
    // retail: load_bodypart
    void LoadBodypart(int typeID, int sex, DetailSwitchTable* detailSwitchTable, INIReader* reader);
    void LoadAccessory(INIReader* reader);  // retail: load_accessory
    // Lines of a [Costume] section. costumeName is for the warnings.
    void ReadCostumeAccessory(INIReader& reader, const char* costumeName, CostumeEntry& costume) const;
    void ReadCostumePart(INIReader& reader, const char* costumeName, CostumeEntry& costume) const;

public:
    // [Animations] "anim". The client reads both lists directly.
    std::list<std::string> AnimationNames;
    // [Animations] "preload".
    std::list<std::string> PreloadNames;

private:
    // One for each [PetalAnimations] section. The body parts point to the elements of this list and
    // the next.
    std::list<std::list<std::string>> m_PetalAnimations;
    // One for each [DetailSwitchTable] section.
    std::list<DetailSwitchTable> m_DetailSwitchTables;
    std::map<unsigned, Bodypart> m_Bodyparts[BODYPART_TYPE_COUNT];
    std::map<unsigned, Accessory> m_Accessories;
    std::map<unsigned, CostumeEntry> m_Costumes;
};

COMMON_API void __cdecl LoadBodypartDescriptions(const char* path);
// retail: Costume_is_equal
COMMON_API bool __cdecl CostumeIsEqual(const Costume& a, const Costume& b);

COMMON_API void __cdecl LoadCostumeDescriptions(const char* path);
COMMON_API void __cdecl FreeCostumeDescriptions();
COMMON_API const CostumeDescriptions* __cdecl GetCostumeDescriptions();

// Sets an unset *gender to adjustment. False if the two are different genders.
COMMON_API bool __cdecl CostumeGenderAdjust(int* gender, int adjustment);
