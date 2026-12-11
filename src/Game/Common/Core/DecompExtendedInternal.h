// The loader of decomp_extended.ini inside Common.dll (the registration side is in
// Common/DecompExtended.h).
//
// Decomp-only: no retail counterpart.

#pragma once

namespace DecompExtended
{
    // Reads the file at relPath (relative to dataPath, or with a null dataPath to the data file
    // system's folder), keeps its entries for tables registered later and writes their values
    // into the registered tables' variables. False when the file cannot be opened.
    bool Load(char const* relPath, char const* dataPath = nullptr);

    // Finds and reads the files LoadAtStart reads: the one the last [Data] decomp_extended line
    // of iniPath (freelancer.ini) names, or decomp_extended.ini without such a line. A relative
    // name is read from dataPath (null: the data file system's folder) and then from exeFolder,
    // whichever exist, so the EXE folder's values take precedence; the tables' changed functions
    // run once after both. An absolute path reads that file alone. An empty value or "none"
    // reads nothing. Logs which files are read, or that none is. False when no file is read.
    bool LoadConfigured(char const* iniPath, char const* exeFolder, char const* dataPath);
} // namespace DecompExtended
