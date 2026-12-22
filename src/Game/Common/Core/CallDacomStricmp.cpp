// A file of its own, because the import has the same name as a function of the CRT.
//
// Retail: Common.dll, import of DACOM.DLL!stricmp.

extern "C" __declspec(dllimport) int __cdecl stricmp(const char* left, const char* right);

int CallDacomStricmp(const char* left, const char* right)
{
    return stricmp(left, right);
}
