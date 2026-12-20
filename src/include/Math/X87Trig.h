// sin, cos, tan, atan and atan2 on the x87 unit, with the results of the instructions VC6
// inlines in the original.
//
// The original Common.dll never imports the CRT trigonometry: every call is one x87 instruction
// with no range reduction and no SSE2 path. The UCRT versions differ in their last bits, so
// these helpers execute the instruction itself and round the result once, to the width the
// original stores it at.

#pragma once

// The original Common.dll never imports the CRT's sin, cos, tan, atan or atan2 helpers: each
// call is inlined as one x87 instruction, with no range reduction and no SSE2 path. The UCRT
// sin/cos/tan/atan/atan2 the decomp would otherwise call dispatch to an SSE2 implementation
// whenever MXCSR and the x87 exception masks are at their defaults, so their last bits differ
// from the x87 instruction. These helpers execute the instruction itself.
//
// Rounding: the x87 trigonometry instructions ignore the precision control and return a 64-bit
// significand. The result is rounded exactly once, to the width the original stores it at:
//   - the plain names return double: the original keeps the result on the x87 stack (the
//     decomp's convention for a value the original keeps on the stack is double);
//   - the ...F names return float, stored straight from the register: the original stores the
//     result to a float right after the instruction. Never write (float)X87Sin(a) for such a
//     site: that rounds 80 -> 53 -> 24 bits where the original rounds 80 -> 24 once.
// The argument is passed as double. Every argument in the original is a float load or an x87
// product / quotient. Where the precision control rounds such a value to 24 or 53 bits a double
// holds it exactly. Inside the physics step (IVP_Sim_Unit_Manager::simulate_variable_time_step
// runs with a 64-bit significand) the original keeps an intermediate value at 64 bits in the
// register, where the decomp holds it in a double (53 bits): an angle that comes out of a trig
// call inside the step can differ from the original's in the last bits.
//
// acos: the original calls MSVCRT's _CIacos. msvcrt.dll uses its SSE2 code only after
// _set_SSE2_enable(1), which the original never calls, so it runs its x87 code:
// atan2(sqrt((1 + x) * (1 - x)), x) at the current precision control. With the 24-bit control
// of the game's main thread its last bits differ from the UCRT acos; X87Acos runs the same code.
// asin is not here.
//
// There is no fallback for out-of-range operands (|x| >= 2^63).

// sin, rounded once to double.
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

// sin, rounded once to float.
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

// cos, rounded once to double.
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

// cos, rounded once to float.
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

// tan, rounded once to double (the 1.0 the instruction also pushes is dropped).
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

// atan(x) as VC6 inlines it (atan2 of x over 1.0), rounded once to double.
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

// atan(x), rounded once to float.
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

// acos as msvcrt.dll's x87 code computes it, rounded once to double (no domain check: x is
// a quaternion component in [-1, 1]).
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

// atan2(y, x) as VC6 inlines it (atan of y / x, quadrant from both signs), rounded once to
// double.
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

// atan2(y, x) as VC6 inlines it (atan of y / x, quadrant from both signs), rounded once to
// float.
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
