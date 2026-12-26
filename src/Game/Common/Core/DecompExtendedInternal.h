// The loading functions of DecompExtended.cpp that only Common.dll uses.
//
// Decomp-only: no retail counterpart.

#pragma once

namespace DecompExtended
{
    // relPath is relative to dataPath, or to the data file system's folder with a null dataPath.
    // The lines are kept for tables registered later. False when the file cannot be opened.
    bool Load(const char* relPath, const char* dataPath = nullptr);

    // Reads the files as DecompExtended::LoadAtStart describes and logs their names. When
    // iniPath names an absolute path, only that file is read. False when no file was read.
    bool LoadConfigured(const char* iniPath, const char* exeFolder, const char* dataPath);
} // namespace DecompExtended
