# C runtime and STL compatibility

This page lists the differences between the C runtime and standard library of the original and those
of the decomp, and the functions that reproduce the original results. It is for contributors who
change code that reads or writes numbers or calls other runtime functions.

The modules of the original use `MSVCRT.DLL`, `MSVCP60.DLL`, `CRTDLL.DLL` or a statically linked
runtime of Visual C++ 6. The decomp uses the current C runtime (UCRT) and standard library in every
module.

A difference can change a ship ID, a Lua table key or a number on the HUD, so the decomp reproduces the
original result where gameplay depends on it.

## Functions with the original results

| Function | Use it for | Source |
|---|---|---|
| `MsvcrtAtoi`, `MsvcrtWtoi` | every integer that the original reads with `atoi`, `atol`, `_wtoi` or `_wtol` | `src/include/Decomp/MsvcrtCompat.h` |
| `MsvcrtAtof` | decimal numbers of INI and BINI files in `Common.dll` | `src/Game/Common/Core/MsvcrtAtof.h` |
| `MsvcrtFormatLuaNumber` | Lua numbers as text (`luaV_tostring`) | `src/include/Decomp/MsvcrtNumericFormat.h` |
| `MsvcrtNumericVsnprintf` | numbers on the HUD (`CNumberStringChild`) | `src/include/Decomp/MsvcrtNumericFormat.h` |
| `X87Sin`, `X87AcosF` and others | angles in physics, AI, files and packets | `src/include/Math/X87Trig.h` |

The current `atoi` is only for decomp-only code whose values are far below 2^31. Where the original
calls another function, such as `strtoul`, the decomp calls the same.

## Numeric conversions and formatting

- **`atoi`, `_wtoi`:** the original wraps at 32 bits, UCRT stops at the largest or smallest `int`. Game
  data and saves contain 32-bit IDs as decimal numbers (`ship_archetype = 2806013121`), which only the
  wrap reads correctly. The helpers do not depend on the locale.
- **`atof`:** the original returns 0 for `0x10`, `0x1p+2`, `inf` and `nan`, which UCRT accepts.
  `ParseNumber` also reads hexadecimal and binary numbers and cannot be replaced by `strtod`.
- **Float to integer:** the original (`_ftol`) truncates to 64 bits and keeps the low 32 bits, so 2^32
  gives 0. Write a cast to `long long` first, then to the smaller type. A cast straight to `int`
  gives `0x80000000` for every value outside its range.
- **Lua numbers as text (`%.16g`):** the original writes three exponent digits (`1e+020`), `1.#INF` and
  `1.#QNAN`, and rounds from 17 to 16 digits. The legacy options of UCRT do not give the same digits.
- **HUD numbers (`%.Nf`):** the original rounds halves away from zero (2.5 gives `3`, UCRT gives `2`).
  `MsvcrtNumericVsnprintf` does this for one `%.Nf` with a literal suffix and N up to 100. Other formats
  use the legacy options of UCRT and can differ.

The helpers gave the original results for all tested values: 2 million random strings for `atoi`,
20,025 for `atof`, 300,009 Lua numbers and 2,988,419 HUD numbers.

## Known differences

| Case | Original | UCRT |
|---|---|---|
| `atoi("2806013121")` | -1488954175 | 2147483647 |
| `atof("0x10")`, `atof("inf")` | 0 | 16, infinity |
| `sscanf("1e+", "%lf", &d)` | 1, writes 1.0 | EOF, writes nothing |
| `sprintf("%.0f", 2.5)`, `"%.1f"` of 1.25 | `3`, `1.3` | `2`, `1.2` |
| `sprintf("%.16g", 1e20)` | `1e+020` | `1e+20` |
| infinity and NaN in `%g` | `1.#INF`, `1.#QNAN` | `inf`, `nan` |
| `strtoul("-4294967297", 0, 10)` | 1, `ERANGE` | 4294967295, `ERANGE` |
| float to integer out of range (`_ftol`) | low 32 bits (4294967296 gives 0) | `0x80000000` |
| `_stricmp("a", "z")` | -1 | -25 (same sign) |
| `iswspace(U+0085)`, `iswcntrl(U+00AD)` | false | true |
| `iswctype` | other classes for U+0009, U+0085, U+00A0, U+00AA, U+00AD, U+00B5, U+00BA | - |
| `strftime("%c")` in the C locale | `06/06/24 08:02:03` | `Thu Jun  6 08:02:03 2024` |
| `acos` | x87 calculation at the current precision | SSE2, can differ in the last bit |
| `pow(NaN, 0)` | NaN, `EDOM` | 1, no error |
| `localtime` of a negative time | null, `errno` unchanged | null, `EINVAL` |
| `_clearfp` | does not return the SSE flags | returns a combined status |
| invalid parameters | often accepted | can end the process |

These functions give the same results: `rand` and `srand`, `strtol` for valid strings, `isalnum`,
`isalpha`, `isdigit`, `isspace`, `isxdigit`, `tolower` and `toupper` in the C locale, `memcmp` and
`strcmp` by sign, `qsort`, `calloc`, `_snprintf`, `time`, `_ftime`, `clock`, `_strdate` and `_strtime`.
Do not replace `rand` with another generator or `sscanf("%d")` with `strtol`.

## Standard library

- **Binary layout:** strings, containers and streams have other layouts than in the original, so
  they cannot be exchanged with an original DLL.
- **`vector` growth:** the capacity grows by half instead of doubling. Do not depend on the
  capacity or on the address of the elements after growth.
- **Failed allocation:** the original's `new` returns null, the current one throws `std::bad_alloc` and
  the process ends. If the program must survive a failed allocation, for example of a size
  from the network, use `new (std::nothrow)` and test the result.
- **`filebuf::setbuf`:** `setbuf(nullptr, 0)` fails in the original and switches buffering off in the current
  library. After `setbuf(buf, 16)` the original does not close a borrowed `FILE`, the current library does.

## Differences that remain

These cases need unusual text or changed scripts:

- The chat input ignores a typed or pasted soft hyphen (U+00AD), which the original does not treat
  as a control character.
- A text can wrap at U+0085 (`SplitTextAtSize`).
- The Lua function `date` without a format gives the date in the UCRT form.
- The Lua function `setlocale` accepts names such as `en-US` and `.UTF8`, which the old runtime refuses.

## Checking another function

1. Build a separate Win32 program that loads the 32-bit `msvcrt.dll` and `msvcp60.dll` from
   `C:\Windows\SysWOW64` and compares them with the current runtime: boundary values, `errno`, end
   pointers and state. Do not pass objects, `FILE` pointers or memory from one runtime to the other.
   Windows updates its `msvcrt.dll`, so it is not identical to the one of 2003.
2. Read the callers and decide whether the difference can affect the game.
3. If it can, add a function with the original result to `src/include/Decomp/Msvcrt*.h` or
   `src/Game/Common/Core` and compare again.
