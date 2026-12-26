// Text with placeholders (FmtStr::Sprintf), numbers with separators and the loading of libraries
// and models.
//
// Retail: freelancer.exe, Client\cmn\MiscUtil.cpp.

#pragma once

#include "EngBase/IEngineInstance.h"
#include "CliArch.h"

#include <vector>

struct AnimScriptSet;

// "Sector C4" instead of "Sector 4C": [Interface] sector_letter_first of decomp_extended.ini.
extern bool g_SectorLetterFirst;

// The display name of a reputation instance. An empty one is built from the pilot's name and
// stored.
void MiscUtilAppendRepInstanceName(int repID, wchar_t** cursor, wchar_t* end);

// Moves cursor behind the text. A text that fills the space exactly loses its last character to the
// terminator.
void MiscUtilAppendIDs(wchar_t** cursor, const wchar_t* end, unsigned ids);

// The size of a buffer for FormatGroupedNumber, with the terminator.
constexpr int GROUPED_NUMBER_SIZE = 0xff;

// "1,234,567" after an optional prefix: prefixIDs is a string id, 0 for none, or below 0 for the
// dollar sign. Only values below 1,000,000,000 have correct groups. out has GROUPED_NUMBER_SIZE
// characters; a prefix that does not fit is cut.
void FormatGroupedNumber(wchar_t* out, int value, int prefixIDs);

// The caller frees the copy. *out also gets it.
const wchar_t* MiscUtilLoadIDsCopy(wchar_t** out, unsigned ids);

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

struct ICamera;

// Also true for a sphere that is only partly in view.
bool MiscUtilSphereInView(ICamera* camera, const Vector* center, float radius);
