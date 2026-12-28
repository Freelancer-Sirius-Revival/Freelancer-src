// The mission objectives: CMissionObjective and its eight types, the objective factory with its
// load and save, and the owning lists MissionObjectiveList and MissionOwnedObjectiveList.
//
// Retail: Content.dll.

#pragma once

#include "ObjListDirective.h"

#include "Common/FLIDMaker.h"
#include "Common/FixedString.h"
#include "Server/Pub.h"

#include <cstdio>
#include <list>

class INIReader;
struct CContentPlayerState;

class CMissionObject;

// The type ids of the objectives; a save writes them as numbers.
enum MissionObjectiveType
{
    NNOBJ_NONE = 0,
    NNOBJ_BASE = 1,
    NNOBJ_NAVMARKER = 2,
    NNOBJ_IDS = 3,
    NNOBJ_REP_INST = 4,
    NNOBJ_PATH = 5,
    NNOBJ_TYPE6 = 6,
    NNOBJ_TEXT = 7,
    NNOBJ_COUNT = 8,
};

class CMissionObjective
{
public:
    explicit CMissionObjective(CMissionObject* mission);
    CMissionObjective(CMissionObjective const& other) = default;
    virtual ~CMissionObjective();
    // Reads values 1 and on of the "type" key.
    virtual void Parse(INIReader* reader) = 0;
    // Writes the values after "type = %d, ".
    virtual void Save(FILE* file) = 0;
    // Builds Objective.Description from the fields. Always true.
    virtual bool BuildDescription() = 0;
    virtual MissionObjectiveType GetType() const = 0;
    virtual CMissionObjective* Clone() = 0;
    // Two objectives are the same when their type and description match; the state flags are
    // ignored.
    virtual bool IsSame(CMissionObjective const* other) const;

protected:
    // Shared by types 5 and 6. The position is read and written in the order z, y, x.
    void ParseType56(INIReader* reader, int& repInstance, StarSystemID& systemID,
                     FmtStr::NavMarker& marker);
    void SaveType56(FILE* file, int repInstance, StarSystemID systemID,
                    FmtStr::NavMarker const& marker) const;
    void BuildType56(int const& repInstance, StarSystemID const& systemID,
                     FmtStr::NavMarker const& marker);

public:
    bool Hidden;                                         // SendObjectives skips the objective
    IDString Nickname;

    int IDs;                                              // mad-lib string id

    int Index;                                            // index sent to the client; -1 for none
    CMissionObject* Mission;
    CContentPlayerState* PlayerState;                     // the mission's at construction

    pub::Player::MissionObjective Objective;
};

// Type 1: "base, <base nickname or id>, <ids>".
class CNNObjectiveBase : public CMissionObjective
{
public:
    explicit CNNObjectiveBase(CMissionObject* mission);
    void Parse(INIReader* reader) override;
    void Save(FILE* file) override;
    bool BuildDescription() override;
    MissionObjectiveType GetType() const override;
    CMissionObjective* Clone() override;

private:
    UniverseBaseID m_BaseID = NO_BASE_ID;
};

// Type 2: "navmarker, <system>, <ids>, <int>, x, y, z".
class CNNObjectiveNavMarker : public CMissionObjective
{
public:
    explicit CNNObjectiveNavMarker(CMissionObject* mission);
    void Parse(INIReader* reader) override;
    void Save(FILE* file) override;
    bool BuildDescription() override;
    MissionObjectiveType GetType() const override;
    CMissionObjective* Clone() override;

    void SetMarker(StarSystemID systemID, int textIDs, Vector const& position)
    {
        m_Marker.SystemID = systemID;
        m_Marker.TextIDs = textIDs;
        m_Marker.Position = position;
    }

private:
    FmtStr::NavMarker m_Marker{};
};

// Type 3: "ids, <ids>".
class CNNObjectiveIDs : public CMissionObjective
{
public:
    explicit CNNObjectiveIDs(CMissionObject* mission);
    void Parse(INIReader* reader) override;
    void Save(FILE* file) override;
    bool BuildDescription() override;
    MissionObjectiveType GetType() const override;
    CMissionObjective* Clone() override;
};

// Type 4: "rep_inst, <system>, <ids>, <int>, x, y, z, <mission label>".
class CNNObjectiveRepInst : public CMissionObjective
{
public:
    explicit CNNObjectiveRepInst(CMissionObject* mission);
    void Parse(INIReader* reader) override;
    void Save(FILE* file) override;
    bool BuildDescription() override;
    MissionObjectiveType GetType() const override;
    CMissionObjective* Clone() override;

    FixedString<0x30> const& GetLabel() const { return m_Label; }

private:
    FixedString<0x30> m_Label{};
    FmtStr::NavMarker m_Marker{};
};

// Types 5 and 6, created by code. Both have the same fields.
class CNNObjectivePath : public CMissionObjective
{
public:
    explicit CNNObjectivePath(CMissionObject* mission);
    void Parse(INIReader* reader) override;
    void Save(FILE* file) override;
    bool BuildDescription() override;
    MissionObjectiveType GetType() const override;
    CMissionObjective* Clone() override;

    void FillPath(int repInstance, StarSystemID gotoSystemID, StarSystemID currentSystemID,
                  Vector const& point);

    FmtStr::NavMarker const& GetMarker() const { return m_Marker; }

private:
    int m_RepInstance = -1;                                 // -1 for none
    StarSystemID m_SystemID = NO_SYSTEM_ID;
    FmtStr::NavMarker m_Marker{};
};

class CNNObjectiveType6 : public CMissionObjective
{
public:
    explicit CNNObjectiveType6(CMissionObject* mission);
    void Parse(INIReader* reader) override;
    void Save(FILE* file) override;
    bool BuildDescription() override;
    MissionObjectiveType GetType() const override;
    CMissionObjective* Clone() override;

private:
    int m_RepInstance = -1;                                 // -1 for none
    StarSystemID m_SystemID = NO_SYSTEM_ID;
    FmtStr::NavMarker m_Marker{};
};

// Type 7: a text set by code. It has no values in an ini or a save.
class CNNObjectiveText : public CMissionObjective
{
public:
    explicit CNNObjectiveText(CMissionObject* mission);
    ~CNNObjectiveText() override;
    void Parse(INIReader* reader) override;
    void Save(FILE* file) override;
    bool BuildDescription() override;
    MissionObjectiveType GetType() const override;
    CMissionObjective* Clone() override;

    void SetText(FmtStr const& value) { m_Text = value; }

private:
    FmtStr m_Text;
};

// Type 8: one number appended to the mad lib. It has no values in an ini or a save.
class CNNObjectiveCount : public CMissionObjective
{
public:
    explicit CNNObjectiveCount(CMissionObject* mission);
    void Parse(INIReader* reader) override;
    void Save(FILE* file) override;
    bool BuildDescription() override;
    MissionObjectiveType GetType() const override;
    CMissionObjective* Clone() override;

    unsigned int Count = 0;
};

// True when *out is set. A type outside 1 to 8 leaves *out as it is.
bool __cdecl CreateMissionObjective(int type, CMissionObject* mission, CMissionObjective** out);
// True when text starts with a digit or '-'.
bool __cdecl IsNumberText(char const* text);
// Always true.
bool __cdecl DeleteMissionObjective(CMissionObjective** objective);

class MissionObjectiveList;
void __cdecl LoadNNObjective(INIReader* reader, CMissionObject* mission, MissionObjectiveList* list);
void __cdecl SaveNNObjectives(FILE* file, MissionObjectiveList const* list);

// A list that owns its objectives.
class MissionObjectiveList
{
public:
    MissionObjectiveList();
    ~MissionObjectiveList();
    MissionObjectiveList(MissionObjectiveList const& other);
    // Replaces the objectives by clones of other's.
    MissionObjectiveList& operator=(MissionObjectiveList const& other);
    void Clear();
    // Deletes [first, last).
    void EraseRange(std::list<CMissionObjective*>::iterator first,
                    std::list<CMissionObjective*>::iterator last);
    // Inserts clones of source's objectives and gives them the mission.
    void InsertClones(std::list<CMissionObjective*>::iterator where,
                      MissionObjectiveList const* source, CMissionObject* mission);
    // Null for an unknown type.
    CMissionObjective* Add(MissionObjectiveType type, CMissionObject* mission);
    void PopFront();
    // 0 when the list is empty.
    MissionObjectiveType GetFrontType() const;
    // Null when the list is empty.
    CMissionObjective* GetFront() const;

    std::list<CMissionObjective*> const& GetObjectives() const { return m_Objectives; }
    std::list<CMissionObjective*>& GetMutableObjectives() { return m_Objectives; }
    bool IsEmpty() const { return m_Objectives.empty(); }
    void PushBack(CMissionObjective* objective) { m_Objectives.push_back(objective); }
    void PushFront(CMissionObjective* objective) { m_Objectives.push_front(objective); }

private:
    std::list<CMissionObjective*> m_Objectives;
};

class CMissionPlayer;

// An objective list that knows its player.
class MissionOwnedObjectiveList : public MissionObjectiveList
{
public:
    // The player that owns the list, or null.
    CMissionPlayer* Owner = nullptr;
};
