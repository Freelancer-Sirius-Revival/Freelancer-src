// The hardware database (flconfigdatabase.txt): it sets workarounds for the adapter, its driver,
// the Windows version and the memory of this machine.
//
// Retail: rp8.dll, the MGSDB code.

#pragma once

#include "Rp9D3d8Types.h"

#include <map>
#include <string>
#include <vector>

class MgsdbDatabase;

struct MgsdbRecord
{
    std::string Name;
    std::string Value;
};

struct MgsdbRecordSet
{
    explicit MgsdbRecordSet(MgsdbDatabase* owner);

    // Replaces the value of a record with the same name, ignoring case.
    void Insert(const char* name, const char* value);
    // Ignores case. A value that fills the buffer has no terminating null.
    bool Find(const char* name, char* out, size_t outSize) const;

    std::vector<MgsdbRecord> Records;
    MgsdbDatabase* Owner;
};

// What the key of an "if" is compared with.
enum MgsdbIfKind
{
    MGSDB_KIND_NUMBER = 0,
    MGSDB_KIND_GUID = 1,
    MGSDB_KIND_DRIVER = 2, // A.B.C.D
    MGSDB_KIND_OS = 3
};

enum MgsdbIfOp
{
    MGSDB_OP_EQ = 0,  // == =
    MGSDB_OP_NE = 1,  // != <>
    MGSDB_OP_GT = 2,  // >
    MGSDB_OP_LT = 3,  // <
    MGSDB_OP_GE = 4,  // >= =>
    MGSDB_OP_LE = 5,  // <= =<
    MGSDB_OP_AND = 6  // & (bit test)
};

enum MgsdbOs
{
    MGSDB_OS_WIN95 = 0,
    MGSDB_OS_WIN98 = 1,
    MGSDB_OS_WIN98_SE = 2,
    MGSDB_OS_WIN_ME = 3,
    MGSDB_OS_WIN2K = 4,
    MGSDB_OS_WIN_XP = 5
};

class MgsdbDatabase
{
public:
    // Null when there is no memory.
    static MgsdbDatabase* Create();

    MgsdbDatabase();
    ~MgsdbDatabase();

    bool Load(const char* path, const Rp9Identifier8* ident, const Rp9Caps8* caps,
              unsigned long ram, unsigned long videoRam, unsigned long cpuSpeed);
    void Destroy();
    MgsdbRecordSet* GetRecords() const;
    // Null when there is no such set.
    MgsdbRecordSet* FindPropertySet(const char* name);
    // Empty until Load has found the adapter.
    const char* GetDeviceName() const;
    // Empty until Load has found the adapter.
    const char* GetVendorName() const;
    bool HasError() const;
    const char* GetError() const;

private:
    void SkipLine();
    void SkipWhite();
    void SetError(const char* message);
    int ReadHexDigit();
    unsigned long ReadNumber();
    const char* ReadQuoted();
    const char* ReadFlag(MgsdbRecordSet* target);
    unsigned long ReadGUIDWord();
    unsigned long ReadGUIDWordSwapped();
    bool Match(const char* keyword) const;
    const char* EvaluateIf();
    bool ReadIfKey(unsigned long* current, int* kind);
    bool ReadIfOperator(unsigned long* op);
    const char* CompareGuid(unsigned long op);
    const char* CompareDriverVersion(unsigned long op);
    const char* CompareIfValue(unsigned long current, int kind, unsigned long op);

    // The parts of Load, in their order.
    bool ReadPropertySets();
    bool ReadLeadingApplyToAll();
    bool ReadVendorDevice();
    bool ReadTrailingApplyToAll();
    bool ReadBlock(MgsdbRecordSet* target);
    void DeletePropertySet(MgsdbRecordSet* set);
    bool ReadDetailLimit();
    bool ReadPropertySetUse(MgsdbRecordSet* target);

    char* m_Buffer;
    const char* m_Cursor;
    const char* m_End;
    const char* m_LineStart;
    unsigned long m_Line;
    MgsdbRecordSet* m_Records;
    bool m_ErrorFlag;
    std::string m_Error;
    std::string m_DeviceName;
    std::string m_VendorName;
    unsigned long m_CPUSpeed;
    unsigned long m_Ram;
    unsigned long m_VideoRam;
    Rp9Identifier8 m_Ident;
    Rp9Caps8 m_Caps;
    // Owned.
    std::map<std::string, MgsdbRecordSet*> m_PropertySets;
    // The sets by their OverallGraphicDetail value; not owned.
    std::map<std::string, MgsdbRecordSet*> m_DetailSets;
};

void MgsdbReplay(MgsdbRecordSet* target, const MgsdbRecordSet* source);
