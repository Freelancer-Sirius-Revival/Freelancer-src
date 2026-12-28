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

// The display name of a reputation instance. An empty one is built from the pilot's name and
// stored.
void MiscUtilAppendRepInstanceName(int repID, wchar_t** cursor, wchar_t* end);

// Moves cursor behind the text. A text that fills the space exactly loses its last character to the
// terminator.
void MiscUtilAppendIDs(wchar_t** cursor, wchar_t const* end, unsigned ids);

// The text of FmtStr::Sprintf, with at most 0xfff characters.
std::wstring FmtStrText(FmtStr const& fmt);

// The size of a buffer for FormatGroupedNumber, with the terminator.
constexpr int GROUPED_NUMBER_SIZE = 0xff;

// "1,234,567" after an optional prefix: prefixIDs is a string id, 0 for none, or below 0 for the
// dollar sign. Only values below 1,000,000,000 have correct groups. out has GROUPED_NUMBER_SIZE
// characters; a prefix that does not fit is cut.
void FormatGroupedNumber(wchar_t* out, int value, int prefixIDs);

// The same text as a string.
std::wstring GroupedNumberText(int value, int prefixIDs);

// The text of swprintf, with at most 0xfff characters.
std::wstring FormatText(wchar_t const* format, ...);

// The caller frees the copy. *out also gets it.
wchar_t const* MiscUtilLoadIDsCopy(wchar_t** out, unsigned ids);

// Returns the texture group, or -1 when the file cannot be loaded.
int MiscUtilLoadTextureLibrary(char const* file);

void MiscUtilReleaseTextureLibrary(int group);

// Returns the material group, or -1 when the file cannot be loaded. Free it with
// DALib::g_MaterialLib->DeleteGroup.
int MiscUtilLoadMaterialLibrary(char const* file);

// Creates an instance of a .cmp or .3db file. Returns INVALID_INSTANCE_INDEX when the file is
// missing or damaged. scripts, entries and outHandle can be null. entries gets a reference on the
// materials of the file and of up to five files of materialPaths; for a model that is already
// loaded it stays as it is.
InstanceIndex MiscUtilLoadEngineInstance(char const* file, AnimScriptSet* scripts,
                                         std::vector<Archetype::CliMaterialPathPair> const* materialPaths,
                                         std::vector<Archetype::CliMaterialEntry*>* entries,
                                         long* outHandle);

// The same with the model and the materials of arch. A model that cannot be loaded is logged with
// the section that names it.
InstanceIndex MiscUtilLoadArchetypeInstance(Archetype::CRootArchetype const& arch, AnimScriptSet* scripts,
                                            std::vector<Archetype::CliMaterialEntry*>* entries,
                                            long* outHandle);

struct ICamera;

// Also true for a sphere that is only partly in view.
bool MiscUtilSphereInView(ICamera* camera, Vector const* center, float radius);
