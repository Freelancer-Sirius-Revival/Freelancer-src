// Text with placeholders (FmtStr::Sprintf), numbers with separators and the loading of libraries
// and models.
//
// Retail: freelancer.exe, Client\cmn\MiscUtil.cpp.

#pragma once

#include "EngBase/IEngineInstance.h"
#include "CliArch.h"

#include <array>
#include <string>
#include <vector>

struct AnimScriptSet;
struct FmtStr;

// The string ids of the two characters in the name of a sector, "C" and "4" in "Sector C4".
// [Interface] sector_letter_first sets their order. sector: the row in the low three bits, the
// column in the next three.
std::array<unsigned, 2> GetSectorNameIDs(unsigned sector);

// The string id of a variant of a name, such as "the Liberty Navy" for "Liberty Navy". The texts
// of random missions ask for it with "v<digit>" behind %F or %Z. A variant below 0 stands for the
// plain name, which is also the result for a name without variants.
unsigned GetFactionNameIDs(unsigned name, int variant);
unsigned GetZoneNameIDs(unsigned name, int variant);

// The display name of a reputation instance. An empty one is built from the pilot's name and
// stored.
void MiscUtilAppendRepInstanceName(int repID, wchar_t** cursor, wchar_t* end);

// Moves cursor behind the text. A text that fills the space exactly loses its last character to the
// terminator.
void MiscUtilAppendIDs(wchar_t** cursor, const wchar_t* end, unsigned ids);

// The text of FmtStr::Sprintf, with at most 0xfff characters.
std::wstring FmtStrText(const FmtStr& fmt);

// The size of a buffer for FormatGroupedNumber, with the terminator.
constexpr int GROUPED_NUMBER_SIZE = 0xff;

// "1,234,567" after an optional prefix: prefixIDs is a string id, 0 for none, or below 0 for the
// dollar sign. Only values below 1,000,000,000 have correct groups. out has GROUPED_NUMBER_SIZE
// characters; a prefix that does not fit is cut.
void FormatGroupedNumber(wchar_t* out, int value, int prefixIDs);

// The same text as a string.
std::wstring GroupedNumberText(int value, int prefixIDs);

// The text of swprintf, with at most 0xfff characters.
std::wstring FormatText(const wchar_t* format, ...);

// Returns the texture group, or -1 when the file cannot be loaded.
int MiscUtilLoadTextureLibrary(const char* file);

void MiscUtilReleaseTextureLibrary(int group);

// Returns the material group, or -1 when the file cannot be loaded. Free it with
// DALib::g_MaterialLib->DeleteGroup.
int MiscUtilLoadMaterialLibrary(const char* file);

// Creates an instance of a .cmp or .3db file. Returns INVALID_INSTANCE_INDEX when the file is
// missing or damaged. scripts, entries and outHandle can be null. entries gets a reference on the
// materials of the file and of up to five files of materialPaths; for a model that is already
// loaded it stays as it is.
InstanceIndex MiscUtilLoadEngineInstance(const char* file, AnimScriptSet* scripts,
                                         const std::vector<Archetype::CliMaterialPathPair>* materialPaths,
                                         std::vector<Archetype::CliMaterialEntry*>* entries,
                                         long* outHandle);

// The same with the model and the materials of arch. A model that cannot be loaded is logged with
// the section that names it.
InstanceIndex MiscUtilLoadArchetypeInstance(const Archetype::CRootArchetype& arch, AnimScriptSet* scripts,
                                            std::vector<Archetype::CliMaterialEntry*>* entries,
                                            long* outHandle);

// The sphere around a model and all of its parts, for the size of an object in a view. Returns the
// radius. outCenter is in the space of the model.
float MiscUtilGetModelSphere(InstanceIndex instance, Vector& outCenter);

struct ICamera;

// Also true for a sphere that is only partly in view.
bool MiscUtilSphereInView(ICamera* camera, const Vector* center, float radius);
