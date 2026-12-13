/* Retail EXE/zlib.dll (Gilles Vollant, 2002-03-13) returns "1.1.4". */

/* zlib.def exports this as zlibVersion at ordinal 27. Retail DALib passes
 * "1.1.4" directly to deflateInit_ and inflateInit_. The rebuilt DALib
 * passes ZLIB_VERSION from the vendor header through the same calls. */
const char* __stdcall FreelancerZlibVersion(void)
{
    return "1.1.4";
}
