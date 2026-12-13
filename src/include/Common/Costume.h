// The costume descriptions: DetailSwitchTable, body parts, accessories and costumes.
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

// Per-bodypart level-of-detail switch-distance curve, read from a "[DetailSwitchTable]" INI
// section in bodyparts.ini. A vector<pair<Key,Value>> of "switch=" entries in file order plus
// two camera constants ("fovx" halved, "sizex") used by AdjustDistance. GetSwitchDistance's
// bracket search assumes the INI lists Key descending.
// CostumeDescriptions::LoadBodyparts builds one per section, keeps it in its own std::list and
// passes the element's address to each following LoadBodypart, which stores it in
// Bodypart::SwitchTable.
class COMMON_API DetailSwitchTable
{
public:
    // Zeroed vector, room for 16 pairs, then 20.0f / 1280.0f.
    DetailSwitchTable() : m_FovXHalf(20.0f), m_SizeX(1280.0f) { m_Table.reserve(0x10); }

    // The vector reserve that LoadBodyparts calls with a count of 16. The original class has
    // no such member, hence a friend free function (CostumeDescriptions.cpp) rather than a
    // member of this exported class.
    friend void DetailSwitchTableReserve(DetailSwitchTable& target, std::size_t count);
    // Memberwise copy and assignment, as in the original.
    DetailSwitchTable(DetailSwitchTable const&) = default;
    DetailSwitchTable& operator=(DetailSwitchTable const&) = default;
    ~DetailSwitchTable() = default;

    // Interpolate between descending keys. An empty table or a missing bracket
    // between the end keys gives 1.0. The client compares the unrounded result.
    double GetSwitchDistance(float x) const;  // retail: get_switch_distance
    // tan(angleDeg in degrees) / tan(m_FovXHalf) * distance, computed in double (x87) and
    // rounded to float once on return. The third parameter is never read.
    // retail: adjust_distance
    float AdjustDistance(float distance, float angleDeg, float unused) const;
    // Parses "switch"/"fovx"/"sizex" values until the next header.
    void ReadFromINI(INIReader* reader);  // retail: read_from_ini

private:
    // Always appends; relies on the INI order (see the class note).
    void AddTableEntry(float key, float value);  // retail: add_table_entry

    std::vector<std::pair<float, float>> m_Table;
    float m_FovXHalf; // half of "fovx", in degrees
    float m_SizeX;    // "sizex"; stored, never read
};

// FixedString<N> (the length-prefixed fixed string) lives in FixedString.h.
#include "FixedString.h"

// The values of Bodypart::Sex and of the gender GetCostumeGender answers: the client picks the
// voice profile prefix "gcs_ml_" / "gcs_fm_" by it, Content the male / female name lists.
enum CostumeGender
{
    GENDER_MALE = 1,
    GENDER_FEMALE = 2,
};

// One [Head]/[Body]/[LeftHand]/[RightHand] entry of bodyparts.ini. ID is atol(nickname), else
// CreateID(nickname); the nickname text is not stored: GetName formats ID into a static buffer.
struct COMMON_API Bodypart  // retail: bodypart
{
    Bodypart();
    Bodypart(Bodypart const& other) = default;
    ~Bodypart() = default;
    Bodypart& operator=(Bodypart const& other) = default;

    // retail: init
    void Init(char const* nickname, char const* inMesh, int inSex,
              std::list<std::string>* inPetalAnimations, DetailSwitchTable* inSwitch);

    unsigned long GetNameCRC() const;             // retail: get_name_crc
    // retail: get_name
    char const* GetName() const;
    char const* GetMesh() const;                   // retail: get_mesh
    int GetGender() const;                         // retail: get_gender
    DetailSwitchTable* GetSwitchTable() const;    // retail: get_switch_table
    std::list<std::string>* GetPetalAnims() const; // retail: get_petal_anims

    unsigned long ID;
    std::string Mesh;
    int Sex;
    // Borrowed, non-owning pointer into CostumeDescriptions::m_DetailSwitchTables (node-stable
    // std::list). Null when no "[DetailSwitchTable]" preceded this bodypart.
    DetailSwitchTable* SwitchTable;
    // Borrowed, non-owning pointer into CostumeDescriptions::m_PetalAnimations (the most
    // recently parsed "[PetalAnimations]" block).
    std::list<std::string>* PetalAnimations;
};

// One [Accessory] entry of bodyparts.ini. INI keys: "mesh", "hardpoint" (AccessoryHardpoint),
// "body_hardpoint" (CharacterHardpoint), "material_library" (one Materials entry per line).
struct COMMON_API Accessory  // retail: accessory
{
    Accessory();
    Accessory(Accessory const& other) = default;
    ~Accessory() = default;
    Accessory& operator=(Accessory const& other) = default;

    // retail: init
    void Init(char const* nickname, char const* inMesh, char const* inAccessoryHardpoint,
              char const* inCharacterHardpoint, std::list<std::string> const& inMaterials);

    unsigned long GetNameCRC() const;             // retail: get_name_crc
    // retail: get_name
    char const* GetName() const;
    char const* GetMesh() const;                   // retail: get_mesh
    // retail: get_accessory_hardpoint
    char const* GetAccessoryHardpoint() const;
    // retail: get_character_hardpoint
    char const* GetCharacterHardpoint() const;
    std::list<std::string> const& GetMaterials() const; // retail: get_materials

    unsigned long ID;
    std::string Mesh;
    std::string AccessoryHardpoint;
    std::string CharacterHardpoint;
    std::list<std::string> Materials;
};

// CostumeEntry follows the body-part type table, with body before head.
enum BodypartType : int
{
    BODYPART_BODY,
    BODYPART_HEAD,
    BODYPART_LEFT_HAND,
    BODYPART_RIGHT_HAND,
    BODYPART_TYPE_COUNT,
};

// Costume stores the head first, then the body.
enum CostumePartSlot : int
{
    COSTUME_HEAD,
    COSTUME_BODY,
    COSTUME_LEFT_HAND,
    COSTUME_RIGHT_HAND,
    COSTUME_PART_COUNT,
};

unsigned int const COSTUME_ACCESSORY_CAPACITY = 8;

// The value of the costume map, as CostumeDescriptions::LoadCostumes builds it and GetCostume /
// GetCostumeGender(id) read it. No nickname is stored.
struct CostumeEntry  // retail: costume
{
    unsigned ID;
    int Gender;                         // the first non-zero part sex
    Bodypart const* Parts[BODYPART_TYPE_COUNT];
    Accessory const* Accessories[COSTUME_ACCESSORY_CAPACITY];
    unsigned AccessoryCount;
};

// Shared runtime costume.
struct Costume
{
    unsigned PartIDs[COSTUME_PART_COUNT];
    unsigned AccessoryIDs[COSTUME_ACCESSORY_CAPACITY];
    unsigned AccessoryCount;

    // No zero test: an id of 0 is appended too. An accessory past the slots is skipped.
    void AddAccessory(unsigned accessoryID)
    {
        if (AccessoryCount >= COSTUME_ACCESSORY_CAPACITY)
            return;
        AccessoryIDs[AccessoryCount] = accessoryID;
        ++AccessoryCount;
    }

    // Compares the four parts, the accessory count, then that many accessories.
    bool operator==(Costume const& other) const
    {
        if (PartIDs[COSTUME_HEAD] != other.PartIDs[COSTUME_HEAD] ||
            PartIDs[COSTUME_BODY] != other.PartIDs[COSTUME_BODY] ||
            PartIDs[COSTUME_LEFT_HAND] != other.PartIDs[COSTUME_LEFT_HAND] ||
            PartIDs[COSTUME_RIGHT_HAND] != other.PartIDs[COSTUME_RIGHT_HAND])
            return false;
        if (AccessoryCount != other.AccessoryCount)
            return false;
        // The count is signed; a count above the slots compares the slots only.
        int const count = (int)AccessoryCount;
        for (int index = 0; index < count && index < (int)COSTUME_ACCESSORY_CAPACITY; ++index)
        {
            if (AccessoryIDs[index] != other.AccessoryIDs[index])
                return false;
        }
        return true;
    }

    // The original's assignment operator; the comm inbox and every CharacterInfo copy use it.
    // Copies the four parts, the count, and only the first AccessoryCount accessory ids; the
    // rest keeps what it had. A count above the slots (modded data, a damaged record or
    // packet) is cut to COSTUME_ACCESSORY_CAPACITY; a negative (high-bit) count gives no
    // accessories. A named member, so that a plain assignment still copies the whole record.
    void CopyFrom(Costume const* from)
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

class COMMON_API CostumeDescriptions
{
public:
    CostumeDescriptions();
    ~CostumeDescriptions();

    // Memberwise. Borrowed pointers inside the copied records (Bodypart::SwitchTable /
    // PetalAnimations, CostumeEntry::Parts / Accessories) keep pointing into the source
    // object, as in the original.
    CostumeDescriptions(CostumeDescriptions const&) = default;
    CostumeDescriptions& operator=(CostumeDescriptions const&) = default;

    void LoadBodyparts(char const* path);  // retail: load_bodyparts
    // Resolves references against the body parts and accessories already loaded.
    void LoadCostumes(char const* path);  // retail: load_costumes

    // retail: find_bodypart
    Bodypart const* FindBodypart(int typeID, unsigned long nicknameID) const;
    Bodypart const* FindBodypart(int typeID, char const* name) const;  // retail: find_bodypart
    Accessory const* FindAccessory(unsigned long nicknameID) const;  // retail: find_accessory
    Accessory const* FindAccessory(char const* name) const;  // retail: find_accessory
    CostumeEntry const* FindCostume(unsigned long nicknameID) const;  // retail: find_costume
    CostumeEntry const* FindCostume(char const* name) const;  // retail: find_costume
    unsigned long FindCostumeID(char const* name) const;  // retail: find_costume_id
    unsigned long FindAccessoryID(char const* name) const;  // retail: find_accessory_id
    unsigned long FindPartID(int typeID, char const* name) const;  // retail: find_part_id
    char const* GetPartName(int typeID, unsigned long nicknameID) const;  // retail: get_part_name
    char const* GetPartMesh(int typeID, unsigned long nicknameID) const;  // retail: get_part_mesh

    void GetCostume(char const* name, Costume& out) const;  // retail: get_costume
    void GetCostume(int nicknameID, Costume& out) const;  // retail: get_costume
    int GetCostumeGender(Costume const& cost) const;  // retail: get_costume_gender
    // Reads the stored Gender off the costume record by id instead of re-deriving it from the
    // bodypart maps.
    int GetCostumeGender(unsigned long nicknameID) const;  // retail: get_costume_gender

private:
    // detailSwitchTable is the sticky "[DetailSwitchTable]" pointer from LoadBodyparts.
    // retail: load_bodypart
    void LoadBodypart(int typeID, int sex, DetailSwitchTable* detailSwitchTable, INIReader* reader);
    void LoadAccessory(INIReader* reader);  // retail: load_accessory
    // An empty body.
    void Warn(INIReader* reader);  // retail: warn

public:
    // The client's CharacterInfo code reads the two name lists in place and there is no
    // accessor, so they are public. m_DetailSwitchTables and m_PetalAnimations are lists
    // because they hand out interior pointers that must survive later insertions.
    // "[Animations]" / "anim="
    std::list<std::string> AnimationNames;
    // "[Animations]" / "preload="
    std::list<std::string> PreloadNames;

private:
    // One entry per "[PetalAnimations]" section.
    std::list<std::list<std::string>> m_PetalAnimations;
    // One entry per "[DetailSwitchTable]" section.
    std::list<DetailSwitchTable> m_DetailSwitchTables;
    // The four bodypart maps (indexed by type), the accessories and the costumes. Every map
    // holds its record by value (the finds return the mapped value's address); the destructor
    // only runs the member destructors.
    std::map<unsigned, Bodypart> m_Bodyparts[BODYPART_TYPE_COUNT];
    std::map<unsigned, Accessory> m_Accessories;
    std::map<unsigned, CostumeEntry> m_Costumes;
};

COMMON_API void __cdecl LoadBodypartDescriptions(char const* path);
// Compares the four body part ids, the accessory count, and only the accessories the count claims are in use.
// retail: Costume_is_equal
COMMON_API bool __cdecl CostumeIsEqual(Costume const& a, Costume const& b);

COMMON_API void __cdecl LoadCostumeDescriptions(char const* path);
COMMON_API void __cdecl FreeCostumeDescriptions();
COMMON_API CostumeDescriptions const* __cdecl GetCostumeDescriptions();

// Fills in an unspecified gender. Fails only when two specified genders disagree.
COMMON_API bool __cdecl CostumeGenderAdjust(int* gender, int adjustment);
