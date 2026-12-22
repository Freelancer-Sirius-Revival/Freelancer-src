// CallDacomStricmp: the case-insensitive string compare of DACOM.DLL. Common, ReadFile and x86math
// each define it in their own source file.
//
// Retail: Common.dll, ReadFile.dll and x86math.dll, import of DACOM.DLL!stricmp.

#pragma once

int CallDacomStricmp(const char* left, const char* right);
