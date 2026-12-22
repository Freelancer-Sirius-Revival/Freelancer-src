// Trigonometry with the x87 instructions, as float (...F) and as double.
//
// Decomp-only: no retail counterpart.

#pragma once

// The functions of the C runtime can use SSE2 and then differ in the last bits. Physics, files and
// packets depend on these bits, so the code calls these functions instead.
//
// Each function rounds the exact x87 result once. Never write (float)X87Sin(a) where the result is
// kept as a float: that rounds twice. Use X87SinF(a).
// Angles must be below 2^63.

inline double X87Sin(double angle)
{
    double result;
    __asm
    {
        fld qword ptr [angle]
        fsin
        fstp qword ptr [result]
    }
    return result;
}

inline float X87SinF(double angle)
{
    float result;
    __asm
    {
        fld qword ptr [angle]
        fsin
        fstp dword ptr [result]
    }
    return result;
}

inline double X87Cos(double angle)
{
    double result;
    __asm
    {
        fld qword ptr [angle]
        fcos
        fstp qword ptr [result]
    }
    return result;
}

inline float X87CosF(double angle)
{
    float result;
    __asm
    {
        fld qword ptr [angle]
        fcos
        fstp dword ptr [result]
    }
    return result;
}

inline double X87Tan(double angle)
{
    double result;
    __asm
    {
        fld qword ptr [angle]
        fptan
        fstp st(0)
        fstp qword ptr [result]
    }
    return result;
}

inline double X87Atan(double x)
{
    double result;
    __asm
    {
        fld qword ptr [x]
        fld1
        fpatan
        fstp qword ptr [result]
    }
    return result;
}

inline float X87AtanF(double x)
{
    float result;
    __asm
    {
        fld qword ptr [x]
        fld1
        fpatan
        fstp dword ptr [result]
    }
    return result;
}

// x from -1 to 1.
inline double X87Acos(double x)
{
    double result;
    __asm
    {
        fld qword ptr [x]
        fld1
        fadd st(0), st(1)
        fld1
        fsub st(0), st(2)
        fmulp st(1), st(0)
        fsqrt
        fxch st(1)
        fpatan
        fstp qword ptr [result]
    }
    return result;
}

// x from -1 to 1.
inline float X87AcosF(double x)
{
    float result;
    __asm
    {
        fld qword ptr [x]
        fld1
        fadd st(0), st(1)
        fld1
        fsub st(0), st(2)
        fmulp st(1), st(0)
        fsqrt
        fxch st(1)
        fpatan
        fstp dword ptr [result]
    }
    return result;
}

// x from -1 to 1.
inline double X87Asin(double x)
{
    double result;
    __asm
    {
        fld qword ptr [x]
        fld1
        fadd st(0), st(1)
        fld1
        fsub st(0), st(2)
        fmulp st(1), st(0)
        fsqrt
        fpatan
        fstp qword ptr [result]
    }
    return result;
}

// x from -1 to 1.
inline float X87AsinF(double x)
{
    float result;
    __asm
    {
        fld qword ptr [x]
        fld1
        fadd st(0), st(1)
        fld1
        fsub st(0), st(2)
        fmulp st(1), st(0)
        fsqrt
        fpatan
        fstp dword ptr [result]
    }
    return result;
}

inline double X87Atan2(double y, double x)
{
    double result;
    __asm
    {
        fld qword ptr [y]
        fld qword ptr [x]
        fpatan
        fstp qword ptr [result]
    }
    return result;
}

inline float X87Atan2F(double y, double x)
{
    float result;
    __asm
    {
        fld qword ptr [y]
        fld qword ptr [x]
        fpatan
        fstp dword ptr [result]
    }
    return result;
}
