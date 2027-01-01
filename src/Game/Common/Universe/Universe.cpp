// Loads universe.ini and the system files, and has the functions that find systems, bases, zones
// and gates.
//
// Retail: Common.dll, Common\Systems.cpp.

#include "Common/Universe.h"
#include "UniverseInternal.h"

#include "Common/Archetype.h"
#include "Common/EqObjArchetype.h"
#include "Common/IObjDB.h"
#include "Common/Csys.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/Reputation.h"
#include "Common/DecompExtended.h"
#include "Zone.h"

#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "Decomp/INIPlace.h"
#include "Decomp/TextBuffer.h"
#include "Decomp/TextOrEmpty.h"
#include "ReadFile/ReadFile.h"
#include "INI/CommonFileNames.h"
#include "INI/MisspeltNames.h"

#include <list>
#include <map>
#include <math.h>
#include <new>
#include <stdlib.h>
#include <string.h>
#include <vector>

using CmnUniverse::CBase;
using CmnUniverse::CSystem;

namespace
{
    constexpr size_t SYSTEM_OBJECT_RESERVE = 300;
    constexpr float NO_POS_COORDINATE = -0.1f;
} // namespace

namespace
{
    int s_UniverseRefCount = 0;
    IFileSystem* s_UniverseDirFs = nullptr;

    // For [NavMap] tradelane_rings_visited.
    bool s_TradeLaneRingsVisited = false;
    // For [NavMap] star_forces_visit. When off, a visit line after the star line counts.
    bool s_StarForcesVisit = true;
    // For [Zones] allow_drag_modifier_below_one.
    bool s_AllowDragModifierBelowOne = false;

    const DecompExtended::Key UNIVERSE_KEYS[] = {
        DecompExtended::Bool("NavMap", "tradelane_rings_visited", &s_TradeLaneRingsVisited, false,
                           DecompExtended::SIDE_CLIENT,
                           "true: trade lanes are on the nav map from the start. If the section "
                           "of a ring has a visit line after next_ring, that line overrides "
                           "this. Multiplayer advantage (true): trade lanes are on the map "
                           "before the player has used them."),
        DecompExtended::Bool("NavMap", "star_forces_visit", &s_StarForcesVisit, true,
                           DecompExtended::SIDE_CLIENT,
                           "Objects with a star line (suns) are on the nav map from the start, "
                           "whatever their visit line says. false: visit line overrides this if "
                           "it follows the star line."),
        DecompExtended::Bool("Zones", "allow_drag_modifier_below_one", &s_AllowDragModifierBelowOne,
                           false, DecompExtended::SIDE_MUST_MATCH,
                           "true: drag_modifier of a zone can be between 0 and 1, so ships have "
                           "less drag there than in open space. Values of 0 or less are logged "
                           "and count as 1. false: all values below 1 are logged and count as 1."),
    };

    DecompExtended::Registration s_UniverseKeysRegistration(UNIVERSE_KEYS);

    std::map<StarSystemID, CSystem> s_Systems;
    std::map<UniverseBaseID, CBase> s_Bases;
    std::map<SpaceZoneID, CZone> s_Zones;
    std::map<WorldObjectID, StarSystemID> s_GateSystems;
    std::vector<Universe::Territory> s_Territories;

    // The positions of GetFirst and GetNext.
    std::map<StarSystemID, CSystem>::iterator s_SystemWalk;
    std::map<UniverseBaseID, CBase>::iterator s_BaseWalk;

    // [Time] seconds_per_day. A day has 60 seconds of real time without the key.
    double s_DaysPerSecond = 1.0 / 60.0;

    // The objects of the system that was asked last, see GetSystemObjects.
    std::vector<Universe::SystemObject> s_SystemObjects;
    const CSystem* s_SystemObjectsOwner = nullptr;
} // namespace

namespace
{
    // Values that a section takes from the one before it when its key is missing: the position of a
    // [System], and the nickname of an [Object].
    struct UniverseLoadCarry
    {
        Vector SystemPos;
        WorldObjectID ObjectNickname;
    };

    void LoadSystemFile(CSystem& system, const char* relFile, UniverseLoadCarry& carry);

    void ReleaseUniverseDirFs()
    {
        if (s_UniverseDirFs == nullptr)
            return;

        s_UniverseDirFs->Release();
        s_UniverseDirFs = nullptr;
    }

    // The iterators must not point into the cleared maps.
    void ClearUniverseTables()
    {
        s_SystemWalk = s_Systems.end();
        s_BaseWalk = s_Bases.end();
        s_Systems.clear();
        s_Bases.clear();
        s_Zones.clear();
        s_GateSystems.clear();
        s_Territories.clear();
    }

    // A file system with the folder of universe.ini as its root.
    void CreateUniverseDirFs(const char* directory)
    {
        FileSystemDesc desc;
        desc.Init(directory, "FileSystem");
        desc.Implementation = "DOS";

        void* object = nullptr;
        Genresult result = DALib::g_Dacom->CreateInstance(&desc, &object);
        s_UniverseDirFs = (result == GR_OK) ? static_cast<IFileSystem*>(object) : nullptr;
    }

    // Only the first valid seconds_per_day counts.
    void ReadTimeBlock(INIReader& reader)
    {
        while (reader.ReadValue())
        {
            if (reader.IsValue("seconds_per_day"))
            {
                const double seconds = reader.GetValueFloat(0);
                if (seconds > 0.0)
                {
                    s_DaysPerSecond = 1.0 / seconds;
                    break;
                }
                g_Fdump(FDUMP_ERROR,
                        "%s(%d) : *** ERROR: %s: [Time] seconds_per_day is %g, which is not above "
                        "0; the line is left out\n",
                        __FILE__, __LINE__, reader.GetFileName(), seconds);
            }
        }
    }

    // The file key loads the system file at once. nickname must stand before it, because zones and
    // objects get the id of the system.
    void ReadSystemValues(INIReader& reader, CSystem& record, UniverseLoadCarry& carry)
    {
        bool hasPos = false;
        while (reader.ReadValue())
        {
            if (reader.IsValue("nickname"))
            {
                const char* text = reader.GetValueString();
                record.NicknameID = (StarSystemID)CreateNicknameID(text);
                record.Nickname.Value = StringAlloc(text, false);
            }
            else if (record.ReadCommINIData(reader))
            {
            }
            else if (reader.IsValue("file"))
            {
                record.File.Value = StringAlloc(reader.GetValueString(), false);
                LoadSystemFile(record, record.File.Value, carry);
            }
            else if (reader.IsValue("strid_name"))
            {
                record.StridName = reader.GetValueInt(0);
            }
            else if (reader.IsValue("ids_info"))
            {
                record.IDsInfo = reader.GetValueInt(0);
            }
            else if (reader.IsValue("visit"))
            {
                record.Visit = (unsigned char)reader.GetValueInt(0);
            }
            else if (reader.IsValue("NavMapScale"))
            {
                record.NavMapScale = reader.GetValueFloat(0);
            }
            else if (reader.IsValue("nav_map"))
            {
                record.HasNavMap = reader.GetValueBool(0);
            }
            else if (reader.IsValue("links"))
            {
                // Not used.
            }
            else if (reader.IsValue("pos"))
            {
                hasPos = true;
                record.Pos.x = reader.GetValueFloat(0);
                record.Pos.y = reader.GetValueFloat(1);
                if (reader.IsValueEmpty(2))
                    record.Pos.z = 0.0f;
                else
                    record.Pos.z = reader.GetValueFloat(2);
            }
            else if (reader.IsValue("real_pos"))
            {
                hasPos = true;
                record.Pos = reader.GetVector();
            }
        }

        if (!hasPos)
        {
            g_Fdump(FDUMP_ERROR,
                    "%s(%d) : *** ERROR: %s: [System] %s has no pos; it takes the position of the "
                    "system before it\n",
                    __FILE__, __LINE__, reader.GetFileName(), record.Nickname.Value);
        }
    }

    // The first system with an id is kept.
    void InsertSystem(const CSystem& record)
    {
        if (!IsSetID(record.NicknameID))
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: Failed to insert system \"%s\" into system DB due to invalid ID.\n",
                  __FILE__, __LINE__, record.Nickname.Value);
        }
        else
        {
            bool inserted = false;
            {
                const std::pair<StarSystemID, CSystem> pair(record.GetID(), record);
                inserted = s_Systems.insert(pair).second;
            }
            if (!inserted)
            {
                g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", __FILE__, __LINE__,
                      "Failed to insert new system into system DB due to ID collision.\n");
            }
        }

        // These systems of the story and the tutorial need no msg_id_prefix.
        if (record.GetMsgIDPrefix().Length != 0)
            return;

        static const char* const SYSTEMS_WITHOUT_PREFIX[] = {
            "St01", "St02", "St03", "St02b", "St02c", "St03", "St03b", "Tut", "Ew05",
            "FP7_system", "Ew06",
        };
        const char* name = record.Nickname.Value;
        bool listed = false;
        unsigned index = 0;
        for (; index < sizeof(SYSTEMS_WITHOUT_PREFIX) / sizeof(SYSTEMS_WITHOUT_PREFIX[0]); ++index)
        {
            if (strcmp(name, SYSTEMS_WITHOUT_PREFIX[index]) == 0)
            {
                listed = true;
                break;
            }
        }
        if (listed)
            return;

        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: System \"%s\" has no msg_id_prefix information, which it "
              "will need to be referred to by space GCS - See TAYBRO",
              __FILE__, __LINE__, name);
    }

    struct ZoneShapeName
    {
        const char* Name;
        unsigned Value;
    };

    // Retail: 0x063362d0
    unsigned ReadZoneShape(INIReader& reader)
    {
        const char* const text = TextOrEmpty(reader.GetValueString(0));
        static const ZoneShapeName SHAPES[] = {
            {"sphere", Universe::ZONE_SHAPE_SPHERE},
            {"ellipsoid", Universe::ZONE_SHAPE_ELLIPSOID},
            {"BOX", Universe::ZONE_SHAPE_BOX},
            {"CYLINDER", Universe::ZONE_SHAPE_CYLINDER},
            {"RING", Universe::ZONE_SHAPE_RING},
            {"MESH", Universe::ZONE_SHAPE_MESH},
        };

        unsigned index = 0;
        for (; index < sizeof(SHAPES) / sizeof(SHAPES[0]); ++index)
        {
            if (_stricmp(text, SHAPES[index].Name) == 0)
                return SHAPES[index].Value;
        }

        g_Fdump(FDUMP_WARNING,
                "%s(%d) : *** WARNING: %s: [Zone] has invalid ZoneShape '%s'; no point "
                "is inside it\n",
                __FILE__, __LINE__, GetINIPlace(reader).c_str(), text);
        return Universe::ZONE_SHAPE_INVALID;
    }

} // namespace

// Does not set SystemID.
void CZone::ReadZoneValues(INIReader& reader)
{
    while (reader.ReadValue())
    {
        if (reader.IsValue("nickname") || reader.IsValue("name"))
        {
            // The nickname is only for the log.
            m_NicknameID = (SpaceZoneID)CreateNicknameID(reader.GetValueString());
        }
        else if (reader.IsValue("pos"))
        {
            m_Transform.translation = reader.GetVector();
        }
        else if (reader.IsValue("rotate"))
        {
            const Vector angles = reader.GetVector();
            m_Transform.rotation = EulerMatrix(angles);
        }
        else if (reader.IsValue("shape"))
        {
            m_Shape = ReadZoneShape(reader);
        }
        else if (reader.IsValue("size"))
        {
            m_Size.x = reader.GetValueFloat(0);
            if (reader.IsValueEmpty(1))
                m_Size.y = 0.0f;
            else
                m_Size.y = reader.GetValueFloat(1);
            if (reader.IsValueEmpty(2))
                m_Size.z = 0.0f;
            else
                m_Size.z = reader.GetValueFloat(2);
        }
        else if (reader.IsValue("mesh"))
        {
            Archetype::LoadMesh(reader.GetValueString(0), &m_MeshHandle, nullptr);
        }
        else if (reader.IsValue("edge_fraction"))
        {
            const double value = reader.GetValueFloat(0);
            if (value < 0.0)
                m_EdgeFraction = 0.0f;
            else if (value < 1.0)
                m_EdgeFraction = (float)value;
            else
                m_EdgeFraction = 1.0f;
        }
        else if (reader.IsValue("property_flags"))
        {
            m_PropertyFlags |= (unsigned)reader.GetValueInt(0);
        }
        else if (reader.IsValue("property_fog_color"))
        {
            m_FogColor = reader.GetVector();
            m_FogColor /= 255.0f;
        }
        else if (reader.IsValue("drag_modifier"))
        {
            // The test uses the value before the rounding to float.
            const double unrounded = reader.GetValueFloat(0);
            const float value = (float)unrounded;
            if (s_AllowDragModifierBelowOne ? unrounded <= 0.0 : unrounded < 1.0)
            {
                const char* const fileName = reader.GetFileName();
                IDString zoneID;
                zoneID.ID = (unsigned int)m_NicknameID;
                g_Fdump(FDUMP_ERROR,
                      "%s(%d) : *** ERROR: drag modifier should be >= 1.0  in zone (%s) in file (%s)",
                      __FILE__, __LINE__, zoneID.GetLogString(), fileName);
            }
            if (s_AllowDragModifierBelowOne)
            {
                m_DragModifier = value > 0.0f ? value : 1.0f;
                if (m_DragModifier != 1.0f)
                    m_PropertyFlags |= Universe::ZONE_PROP_DRAG;
            }
            else
            {
                if (value < 1.0f)
                    m_DragModifier = 1.0f;
                else
                    m_DragModifier = value;
                if (value > 1.0f)
                    m_PropertyFlags |= Universe::ZONE_PROP_DRAG;
            }
        }
        else if (reader.IsValue("damage"))
        {
            const double value = reader.GetValueFloat(0);
            m_Damage = (float)value;
            if (value > 0.0)
                m_PropertyFlags |= Universe::ZONE_PROP_DAMAGE;
        }
        else if (reader.IsValue("interference"))
        {
            const double value = reader.GetValueFloat(0);
            m_Interference = (float)value;
            if (value != 0.0)
                m_PropertyFlags |= Universe::ZONE_PROP_INTERFERENCE;
        }
        else if (reader.IsValue("music"))
        {
            m_MusicID = CreateID(reader.GetValueString());
            m_PropertyFlags |= Universe::ZONE_PROP_MUSIC;
        }
        // The second name is a typing error in the original files (CB-291).
        else if (reader.IsValue("spacedust") ||
                 reader.IsValue("pacedust"))
        {
            m_Spacedust.Value = StringAlloc(reader.GetValueString(), false);
            m_PropertyFlags |= Universe::ZONE_PROP_SPACEDUST;
        }
        // The other names are typing errors in the original files (CB-291).
        else if (reader.IsValue("spacedust_maxparticles") ||
                 reader.IsValue("spacedust _maxparticles") ||
                 reader.IsValue("spacedusr_maxparticles") ||
                 reader.IsValue("spacedust_masparticles") ||
                 reader.IsValue("spacedust_maxdust"))
        {
            m_SpacedustMaxParticles = reader.GetValueInt(0);
        }
        else if (reader.IsValue("faction"))
        {
            const ReputationGroupID factionID = (ReputationGroupID)MakeID(reader.GetValueString(0));
            const float weight = reader.GetValueFloat(1);
            m_Population.Items.push_back(std::pair<ReputationGroupID, float>(factionID, weight));
        }
        else if (reader.IsValue("path_label"))
        {
            m_PathLabel = true;
        }
        else if (reader.IsValue("visit"))
        {
            SetVisit((unsigned char)reader.GetValueInt(0));
        }
        else if (reader.IsValue("ids_name"))
        {
            m_IDsName = reader.GetValueInt(0);
        }
        else if (reader.IsValue("ids_info"))
        {
            m_IDsInfo = reader.GetValueInt(0);
        }
    }
}

namespace
{
    // Null when the zone has no nickname or its id exists already. The zone in the map owns the
    // mesh handle then.
    Universe::IZone* InsertZone(CZone& record)
    {
        if (record.GetID() == NO_ZONE_ID)
            return nullptr;

        const SpaceZoneID zoneID = record.GetID();
        const std::pair<std::map<SpaceZoneID, CZone>::iterator, bool> inserted =
            s_Zones.emplace(zoneID, std::move(record));
        if (!inserted.second)
            return nullptr;
        return &inserted.first->second;
    }

    unsigned SolarGateTypeFromObjectType(unsigned objectType)
    {
        if ((objectType & OBJ_JUMP_GATE) != 0)
            return Universe::SOLAR_GATE_JUMP_GATE;
        if ((objectType & OBJ_JUMP_HOLE) != 0)
            return Universe::SOLAR_GATE_JUMP_HOLE;
        if ((objectType & OBJ_AIRLOCK_GATE) != 0)
            return Universe::SOLAR_GATE_AIRLOCK;
        return Universe::SOLAR_GATE_NONE;
    }

    // Retail: 0x06336380
    void ReadSystemObject(Universe::SystemObject& record, INIReader& reader)
    {
        memset(&record, 0, sizeof(record));
        bool star = false;
        while (reader.ReadValue())
        {
            if (reader.IsValue("nickname"))
            {
                record.Nickname = reader.GetValueString();
            }
            else if (reader.IsValue("next_ring"))
            {
                record.NextRing = reader.GetValueString();
                if (s_TradeLaneRingsVisited)
                    record.Visit = VISIT_SHOWN;
            }
            else if (reader.IsValue("prev_ring"))
            {
                record.PrevRing = reader.GetValueString();
            }
            else if (reader.IsValue("pos"))
            {
                record.Pos = reader.GetVector();
            }
            else if (reader.IsValue("archetype"))
            {
                IDString name;
                name.ID = CreateID(reader.GetValueString());
                record.ArchetypeID = Archetype::GetAsteroidID(name);
            }
            else if (reader.IsValue("ids_name"))
            {
                record.IDsName = reader.GetValueInt(0);
            }
            else if (reader.IsValue("ids_info") || reader.IsValue("ids_info_card") ||
                     reader.IsValue("infocard_ids") || IsMisspeltInfocardKey(reader))
            {
                record.IDsInfo = reader.GetValueInt(0);
            }
            else if (reader.IsValue("goto"))
            {
                record.GotoSystemID = (StarSystemID)CreateID(reader.GetValueString(0));
            }
            else if (reader.IsValue("dock_with"))
            {
                record.DockWith = (UniverseBaseID)CreateID(reader.GetValueString(0));
            }
            else if (reader.IsValue("reputation"))
            {
                record.Reputation = reader.GetValueString(0);
            }
            else if (reader.IsValue("visit"))
            {
                record.Visit = (unsigned char)reader.GetValueInt(0);
            }
            else if (reader.IsValue("base"))
            {
                record.BaseID = Universe::GetBaseID(reader.GetValueString());
            }
            else if (reader.IsValue("star"))
            {
                if (s_StarForcesVisit)
                    star = true;
                else
                    record.Visit = VISIT_SHOWN;
            }
        }

        if (star)
            record.Visit = VISIT_SHOWN;
    }

    // The list is empty when the file cannot be opened.
    // Retail: 0x06336750
    void LoadSystemObjects(const char* relFile)
    {
        s_SystemObjects.clear();

        char fullPath[PATH_CHARS];
        Universe::GetFilename(fullPath, relFile);

        INIReader reader;
        if (!reader.Open(fullPath, false))
            return;

        if (s_SystemObjects.capacity() < SYSTEM_OBJECT_RESERVE)
            s_SystemObjects.reserve(SYSTEM_OBJECT_RESERVE);

        while (reader.ReadHeader())
        {
            if (!reader.IsHeader("Object"))
                continue;
            s_SystemObjects.push_back(Universe::SystemObject());
            ReadSystemObject(s_SystemObjects.back(), reader);
        }
    }
} // namespace

namespace CmnUniverse
{
    const std::vector<Universe::SystemObject>& GetSystemObjects(const CSystem& system)
    {
        if (&system != s_SystemObjectsOwner)
        {
            LoadSystemObjects(system.File.Value);
            s_SystemObjectsOwner = &system;
        }
        return s_SystemObjects;
    }
}

namespace
{
    // Reads the keys for gates and bases. ReadSystemObject reads the whole object.
    void ReadSystemFileObject(INIReader& reader, CSystem& system, UniverseLoadCarry& carry)
    {
        unsigned nicknameID = 0;
        UniverseBaseID baseID = NO_BASE_ID;
        int idsName = 0;
        GameArchetypeID archetypeID = NO_ARCHETYPE_ID;
        StarSystemID gotoID = NO_SYSTEM_ID;
        unsigned char visit = 0;
        bool sawGoto = false;
        Vector pos = {NO_POS_COORDINATE, NO_POS_COORDINATE, NO_POS_COORDINATE};

        WorldObjectID carriedNickname = carry.ObjectNickname;
        while (reader.ReadValue())
        {
            if (reader.IsValue("nickname"))
            {
                nicknameID = CreateNicknameID(reader.GetValueString(0));
                carriedNickname = (WorldObjectID)nicknameID;
            }
            else if (reader.IsValue("base"))
            {
                baseID = Universe::GetBaseID(reader.GetValueString());
            }
            else if (reader.IsValue("ids_name"))
            {
                idsName = reader.GetValueInt(0);
            }
            else if (reader.IsValue("archetype"))
            {
                archetypeID = (GameArchetypeID)CreateID(reader.GetValueString(0));
            }
            else if (reader.IsValue("pos"))
            {
                pos = reader.GetVector();
            }
            else if (reader.IsValue("visit"))
            {
                visit = (unsigned char)reader.GetValueInt(0);
            }
            else if (reader.IsValue("goto"))
            {
                // goto uses the nickname read so far, or the one of the object before. The first
                // entry of an id is kept.
                gotoID = (StarSystemID)CreateID(reader.GetValueString(0));
                s_GateSystems.insert(std::pair<WorldObjectID, StarSystemID>(carriedNickname, gotoID));
                sawGoto = true;
            }
        }

        carry.ObjectNickname = carriedNickname;

        if (sawGoto)
        {
            IDString archName;
            archName.ID = (unsigned int)archetypeID;
            unsigned gateType = Universe::SOLAR_GATE_NONE;
            const Archetype::CSolarArchetype* solarArch = Archetype::GetSolarByName(archName);
            if (solarArch != nullptr)
                gateType = SolarGateTypeFromObjectType(solarArch->ObjectType);

            Universe::SystemConnection connection;
            connection.GotoSystemID = gotoID;
            connection.Object.ID = nicknameID;
            connection.ObjectID = carriedNickname;
            connection.Pos = pos;
            connection.Visit = visit;
            connection.GateType = gateType;
            system.AddConnection(connection);
        }

        if (!IsSetID(baseID))
            return;
        std::map<UniverseBaseID, CBase>::iterator found = s_Bases.find(baseID);
        if (found == s_Bases.end())
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: get_base(%#X) failed.\n", __FILE__, __LINE__,
                  (unsigned int)baseID);
            return;
        }
        // Only an object with the name of the base is its place in space.
        Universe::IBase& base = found->second;
        if (base.GetStridName() != idsName)
            return;
        base.SetSpaceObjectID(carriedNickname);
        base.SetSpaceObjectVisit(visit);
    }

    // The reputations of all objects are loaded first. A file that cannot be opened is skipped.
    void LoadSystemFile(CSystem& system, const char* relFile, UniverseLoadCarry& carry)
    {
        char fullPath[PATH_CHARS];
        Universe::GetFilename(fullPath, relFile);

        INIReader reader;
        if (!reader.Open(fullPath, false))
        {
            g_Fdump(FDUMP_ERROR,
                    "%s(%d) : *** ERROR: [System] %s names file %s, which cannot be opened; the system "
                    "is empty\n",
                    __FILE__, __LINE__, FormatLogID((unsigned int)system.NicknameID, true), relFile);
            return;
        }

        Reputation::SolarReps::LoadObjectVibesFromSystemINI(reader);
        reader.Reset();
        reader.WarnUnknownNames(SYSTEM_NAMES);

        while (reader.ReadHeader())
        {
            if (reader.IsHeader("Zone"))
            {
                // At the header, before the values are read.
                Universe::SystemZone entry;
                reader.GetState(entry.ReaderState);

                CZone stack;
                stack.SystemID = system.NicknameID;
                stack.ReadZoneValues(reader);
                const Universe::IZone* const inserted = InsertZone(stack);
                if (inserted != nullptr)
                {
                    entry.Zone = inserted;
                    system.AddZone(entry);
                }
            }
            else if (reader.IsHeader("Music"))
            {
                while (reader.ReadValue())
                {
                    if (reader.IsValue("space"))
                        system.SetSpaceMusicID(CreateNicknameID(reader.GetValueString()));
                }
            }
            else if (reader.IsHeader("Object"))
            {
                ReadSystemFileObject(reader, system, carry);
            }
        }
    }

    void ReadBaseValues(INIReader& reader, Universe::IBase* record)
    {
        while (reader.ReadValue())
        {
            if (reader.IsValue("nickname"))
            {
                const char* text = reader.GetValueString();
                record->NicknameID = (UniverseBaseID)CreateNicknameID(text);
                record->Nickname.Value = StringAlloc(text, false);
            }
            else if (reader.IsValue("strid_name"))
            {
                record->StridName = reader.GetValueInt(0);
            }
            else if (reader.IsValue("file"))
            {
                record->File.Value = StringAlloc(reader.GetValueString(), false);
            }
            else if (reader.IsValue("system"))
            {
                record->SystemID = (StarSystemID)CreateID(reader.GetValueString());
            }
            else if (reader.IsValue("BGCS_base_run_by"))
            {
                record->BgcsBaseRunBy = reader.GetValueString();
            }
            else if (reader.IsValue("ship_sml_01"))
            {
                record->ShipSml[0] = (GameArchetypeID)CreateID(reader.GetValueString());
            }
            else if (reader.IsValue("ship_sml_02"))
            {
                record->ShipSml[1] = (GameArchetypeID)CreateID(reader.GetValueString());
            }
            else if (reader.IsValue("ship_sml_03"))
            {
                record->ShipSml[2] = (GameArchetypeID)CreateID(reader.GetValueString());
            }
            else if (reader.IsValue("ship_mdm_01"))
            {
                record->ShipMdm[0] = (GameArchetypeID)CreateID(reader.GetValueString());
            }
            else if (reader.IsValue("ship_mdm_02"))
            {
                record->ShipMdm[1] = (GameArchetypeID)CreateID(reader.GetValueString());
            }
            else if (reader.IsValue("ship_mdm_03"))
            {
                record->ShipMdm[2] = (GameArchetypeID)CreateID(reader.GetValueString());
            }
            else if (reader.IsValue("ship_lrg_01"))
            {
                record->ShipLrg[0] = (GameArchetypeID)CreateID(reader.GetValueString());
            }
            else if (reader.IsValue("ship_lrg_02"))
            {
                record->ShipLrg[1] = (GameArchetypeID)CreateID(reader.GetValueString());
            }
            else if (reader.IsValue("ship_lrg_03"))
            {
                record->ShipLrg[2] = (GameArchetypeID)CreateID(reader.GetValueString());
            }
            else if (reader.IsValue("terrain_tiny"))
            {
                record->TerrainTiny = (GameArchetypeID)CreateID(reader.GetValueString());
            }
            else if (reader.IsValue("terrain_sml"))
            {
                record->TerrainSml = (GameArchetypeID)CreateID(reader.GetValueString());
            }
            else if (reader.IsValue("terrain_mdm"))
            {
                record->TerrainMdm = (GameArchetypeID)CreateID(reader.GetValueString());
            }
            else if (reader.IsValue("terrain_lrg"))
            {
                record->TerrainLrg = (GameArchetypeID)CreateID(reader.GetValueString());
            }
            else if (reader.IsValue("terrain_dyna_01"))
            {
                record->TerrainDyna01 = (GameArchetypeID)CreateID(reader.GetValueString());
            }
            else if (reader.IsValue("terrain_dyna_02"))
            {
                record->TerrainDyna02 = (GameArchetypeID)CreateID(reader.GetValueString());
            }
            else if (reader.IsValue("autosave_forbidden"))
            {
                record->AutosaveForbidden = reader.GetValueBool(0);
            }
        }
    }

    // The first base with an id is kept.
    void InsertBase(const CBase& record)
    {
        if (!IsSetID(record.NicknameID))
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: Failed to insert base \"%s\" into system DB due to invalid ID.\n",
                  __FILE__, __LINE__, record.Nickname.Value);
            return;
        }

        bool inserted = false;
        {
            const std::pair<UniverseBaseID, CBase> pair(record.GetID(), record);
            inserted = s_Bases.insert(pair).second;
        }
        if (!inserted)
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", __FILE__, __LINE__,
                  "Failed to insert new base into system DB due to ID collision.\n");
        }
    }

    void ReadTerritoryValues(INIReader& reader, Universe::Territory& territory)
    {
        while (reader.ReadValue())
        {
            if (reader.IsValue("territory_strid"))
            {
                territory.TerritoryStrid = reader.GetValueInt(0);
            }
            else if (reader.IsValue("nav_map_pos"))
            {
                territory.HasNavMapPos = true;
                territory.NavMapPos.x = reader.GetValueFloat(0);
                territory.NavMapPos.y = reader.GetValueFloat(1);
            }
            else if (reader.IsValue("system_arrival_strid"))
            {
                territory.SystemArrivalStrid = reader.GetValueInt(0);
            }
            else if (reader.IsValue("systems"))
            {
                const unsigned count = reader.GetNumParameters();
                for (unsigned index = 0; index < count; ++index)
                    territory.Systems.push_back((StarSystemID)CreateID(reader.GetValueString(index)));
            }
        }
    }

    // Returns the number of systems. The reputations loaded here stay until the universe is loaded
    // again.
    // Retail: 0x06337250
    unsigned LoadUniverseINI(const char* fullPath)
    {
        ClearUniverseTables();
        Reputation::Vibe::FreeStatic();

        UniverseLoadCarry carry;
        carry.SystemPos = {0.0f, 0.0f, 0.0f};
        carry.ObjectNickname = NO_OBJECT_ID;

        INIReader reader;
        if (!reader.Open(fullPath, false))
            return (unsigned)s_Systems.size();
        reader.WarnUnknownNames();

        Reputation::Vibe::BeginStaticLoad();

        while (reader.ReadHeader())
        {
            if (reader.IsHeader("Time"))
            {
                ReadTimeBlock(reader);
            }
            else if (reader.IsHeader("System"))
            {
                CSystem stack;
                stack.Pos = carry.SystemPos;
                ReadSystemValues(reader, stack, carry);
                InsertSystem(stack);
                carry.SystemPos = stack.Pos;
            }
            else if (reader.IsHeader("Base"))
            {
                CBase stack;
                ReadBaseValues(reader, &stack);
                InsertBase(stack);
            }
            else if (reader.IsHeader("Territory"))
            {
                ReadTerritoryValues(reader, s_Territories.emplace_back());
            }
        }

        Reputation::Vibe::EndStaticLoad();

        return (unsigned)s_Systems.size();
    }
} // namespace

namespace Archetype
{
    GameArchetypeID __cdecl GetAsteroidID(const IDString& name)
    {
        return (GameArchetypeID)name.ID;
    }

    GameArchetypeID __cdecl GetDynamicAsteroidID(const IDString& name)
    {
        return (GameArchetypeID)name.ID;
    }

    GameArchetypeID __cdecl GetEquipmentID(const IDString& name)
    {
        return (GameArchetypeID)name.ID;
    }

    GameArchetypeID __cdecl GetShipID(const IDString& name)
    {
        return (GameArchetypeID)name.ID;
    }

    GameArchetypeID __cdecl GetSimpleID(const IDString& name)
    {
        return (GameArchetypeID)name.ID;
    }

    GameArchetypeID __cdecl GetSolarID(const IDString& name)
    {
        return (GameArchetypeID)name.ID;
    }

}

namespace Universe
{
    // Only the first call loads. True when the folder of universe.ini exists, also without a
    // system.
    // Retail: 0x06337060
    bool __cdecl Startup(const char* relPath)
    {
        if (s_UniverseRefCount == 0)
        {
            ClearUniverseTables();
            Reputation::Vibe::FreeStatic();
            ReleaseUniverseDirFs();

            char fullPath[PATH_CHARS];
            GetFileSysPath(fullPath, relPath, DALib::g_DataFileSystem);

            char drive[PATH_CHARS];
            char dir[PATH_CHARS];
            char directory[PATH_CHARS];
            _splitpath(fullPath, drive, dir, nullptr, nullptr);
            _makepath(directory, drive, dir, nullptr, nullptr);

            CreateUniverseDirFs(directory);

            unsigned systemCount = LoadUniverseINI(fullPath);
            if (systemCount == 0)
            {
                g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: could not create universe '%s'\n",
                      __FILE__, __LINE__, fullPath);
            }
        }

        s_UniverseRefCount += 1;
        return s_UniverseDirFs != nullptr;
    }

    // Every Startup needs its Shutdown. The last one frees the data.
    // Retail: 0x0633bd80
    void __cdecl Shutdown()
    {
        s_UniverseRefCount -= 1;
        if (s_UniverseRefCount != 0)
            return;

        ClearUniverseTables();
        Reputation::Vibe::FreeStatic();
        ReleaseUniverseDirFs();
    }

    double __cdecl SecondsToDays(double seconds)
    {
        return seconds * s_DaysPerSecond;
    }

    unsigned __cdecl NumSystems()
    {
        return (unsigned)s_Systems.size();
    }

    const std::vector<Territory>& __cdecl GetTerritories()
    {
        return s_Territories;
    }

    int __cdecl GetTerritoryOrSystemStrid(StarSystemID systemID)
    {
        for (const Territory& territory : s_Territories)
        {
            if (territory.TerritoryStrid == 0)
                continue;
            for (const StarSystemID member : territory.Systems)
            {
                if (member == systemID)
                    return territory.TerritoryStrid;
            }
        }
        const ISystem* const system = GetSystem(systemID);
        return system != nullptr ? system->GetStridName() : 0;
    }

    StarSystemID __cdecl GetSystemID(const char* nickname)
    {
        const StarSystemID systemID = (StarSystemID)CreateID(nickname);
        if (s_Systems.find(systemID) == s_Systems.end())
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: get_system(%s) failed.\n", __FILE__, __LINE__,
                  nickname);
            return NO_SYSTEM_ID;
        }
        return systemID;
    }

    const ISystem* __cdecl GetSystem(StarSystemID systemID)
    {
        if (!IsSetID(systemID))
            return nullptr;

        std::map<StarSystemID, CSystem>::iterator found = s_Systems.find(systemID);
        if (found == s_Systems.end())
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: get_system(%#X) failed.\n", __FILE__, __LINE__,
                  (unsigned int)systemID);
            return nullptr;
        }
        return &found->second;
    }

    // Retail: 0x0633c650
    void __cdecl GetFilename(char* dest, const char* relPath)
    {
        if (s_UniverseDirFs != nullptr)
        {
            char root[PATH_CHARS];
            s_UniverseDirFs->GetFileSysPath(root, PATH_CHARS);
            _makepath(dest, nullptr, root, relPath, nullptr);
            return;
        }
        CopyToBuffer(dest, PATH_CHARS, relPath);
    }

    // Retail: 0x0633c030
    ISystem* __cdecl GetFirstSystem()
    {
        s_SystemWalk = s_Systems.begin();
        if (s_SystemWalk == s_Systems.end())
            return nullptr;
        CSystem* const current = &s_SystemWalk->second;
        ++s_SystemWalk;
        return current;
    }

    // Retail: 0x0633c0a0
    ISystem* __cdecl GetNextSystem()
    {
        if (s_SystemWalk == s_Systems.end())
            return nullptr;
        CSystem* const current = &s_SystemWalk->second;
        ++s_SystemWalk;
        return current;
    }

    unsigned __cdecl NumBases()
    {
        return (unsigned)s_Bases.size();
    }

    // 0 for an unknown base.
    // Retail: 0x0633bb20
    UniverseBaseID __cdecl GetBaseID(const char* nickname)
    {
        UniverseBaseID nicknameID = (UniverseBaseID)CreateID(nickname);
        if (s_Bases.find(nicknameID) == s_Bases.end())
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: get_base(%s) failed.\n", __FILE__, __LINE__,
                  nickname);
            return NO_BASE_ID;
        }
        return nicknameID;
    }

    IBase* __cdecl GetBase(UniverseBaseID nicknameID)
    {
        if (!IsSetID(nicknameID))
            return nullptr;

        std::map<UniverseBaseID, CBase>::iterator found = s_Bases.find(nicknameID);
        if (found == s_Bases.end())
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: get_base(%#X) failed.\n", __FILE__, __LINE__,
                  (unsigned int)nicknameID);
            return nullptr;
        }
        return &found->second;
    }

    // Retail: 0x0633c230
    IBase* __cdecl GetFirstBase()
    {
        s_BaseWalk = s_Bases.begin();
        if (s_BaseWalk == s_Bases.end())
            return nullptr;
        CBase* const current = &s_BaseWalk->second;
        ++s_BaseWalk;
        return current;
    }

    // Retail: 0x0633c2a0
    IBase* __cdecl GetNextBase()
    {
        if (s_BaseWalk == s_Bases.end())
            return nullptr;
        CBase* const current = &s_BaseWalk->second;
        ++s_BaseWalk;
        return current;
    }

    // Retail: 0x0633c310
    const IZone* __cdecl GetZone(SpaceZoneID zoneID)
    {
        std::map<SpaceZoneID, CZone>::iterator found = s_Zones.find(zoneID);
        if (found == s_Zones.end())
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: get_zone(%d) failed", __FILE__, __LINE__,
                  (unsigned int)zoneID);
            return nullptr;
        }
        return &found->second;
    }

    // Retail: 0x0633c380
    const IZone* __cdecl GetZone(const char* nickname)
    {
        const char* name = nickname;
        const SpaceZoneID zoneID = (SpaceZoneID)CreateID(nickname);
        std::map<SpaceZoneID, CZone>::iterator found = s_Zones.find(zoneID);
        if (found == s_Zones.end())
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: get_zone(%s) failed", __FILE__, __LINE__,
                  name);
            return nullptr;
        }
        return &found->second;
    }

    IZone* __cdecl GetNonConstZone(const char* nickname)
    {
        const char* name = nickname;
        const SpaceZoneID zoneID = (SpaceZoneID)CreateID(nickname);
        std::map<SpaceZoneID, CZone>::iterator found = s_Zones.find(zoneID);
        if (found == s_Zones.end())
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: get_non_const_zone(%s) failed", __FILE__, __LINE__, name);
            return nullptr;
        }
        return &found->second;
    }

    IZone* __cdecl GetNonConstZone(SpaceZoneID zoneID)
    {
        std::map<SpaceZoneID, CZone>::iterator found = s_Zones.find(zoneID);
        if (found == s_Zones.end())
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: get_non_const_zone(%d) failed", __FILE__, __LINE__, (unsigned int)zoneID);
            return nullptr;
        }
        return &found->second;
    }

    // Retail: 0x0633c4f0
    const IZone* __cdecl FirstZone(StarSystemID systemID)
    {
        std::map<StarSystemID, CSystem>::iterator found = s_Systems.find(systemID);
        if (found == s_Systems.end())
            return nullptr;
        if (found->second.GetZoneList().size() == 0)
            return nullptr;
        return found->second.GetZoneList().front().Zone;
    }

    // Retail: 0x0633c550
    const IZone* __cdecl NextZone(const IZone* current)
    {
        if (current == nullptr)
            return nullptr;

        std::map<StarSystemID, CSystem>::iterator found = s_Systems.find(current->GetSystem());
        if (found == s_Systems.end())
            return nullptr;

        const std::list<SystemZone>& zones = found->second.GetZoneList();
        std::list<SystemZone>::const_iterator it = zones.begin();
        std::list<SystemZone>::const_iterator end = zones.end();
        for (; it != end; ++it)
        {
            if (it->Zone == nullptr)
                continue;
            if (it->Zone->GetID() != current->GetID())
                continue;
            ++it;
            if (it == end)
                return nullptr;
            return it->Zone;
        }
        return nullptr;
    }

    // Retail: 0x0633c5e0
    StarSystemID __cdecl GetGateSystem(WorldObjectID nicknameID)
    {
        std::map<WorldObjectID, StarSystemID>::iterator found = s_GateSystems.find(nicknameID);
        if (found == s_GateSystems.end())
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: get_gate_system(%d) failed", __FILE__, __LINE__, nicknameID);
            return NO_SYSTEM_ID;
        }
        return found->second;
    }
}
