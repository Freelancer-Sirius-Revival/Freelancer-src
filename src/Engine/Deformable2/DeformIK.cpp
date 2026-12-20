// Inverse kinematics for characters: the small SVD and pseudo-inverse matrix routines, and the
// CIkEvent joint chain with its damped-least-squares solvers.
//
// Retail: Deformable2.dll, Src\Deformable2\deformIK.cpp and Mat.h.

#include "Deformable2Internal.h"
#include "DeformMath.h"
#include "EyeMaterial.h"
#include "Render/ICamera.h"
#include "Decomp/MsvcrtCompat.h"
#include "Math/X87Trig.h"

#include <cstddef>
#include <cstdarg>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <new>
#include <vector>

// Types local to this file.
namespace
{
    // The 12-stride Golub SVD of the IK Jacobian (at most 4 joints of 3 rows).
    static const int SVD_MAX_DIM = 12;
    static const int SVD_MAX_ITER = 30;
    static const int IK_MAX_JOINTS = 4;

    // SvdMatrix-shaped vectors; MulVec writes its row count into Count.
    struct IkVec
    {
        float Cell[SVD_MAX_DIM];
        int Count;
    };

    struct SvdMatrix
    {
    private:
        float m_Cell[SVD_MAX_DIM][SVD_MAX_DIM]; // first member: IkDlsCells reads the cells flat
        int m_RowCount;
        int m_ColCount;

        struct LayoutCheck;

    public:
        int GetRowCount() const { return m_RowCount; }
        int GetColCount() const { return m_ColCount; }
        void SetSize(int rows, int cols)
        {
            m_RowCount = rows;
            m_ColCount = cols;
        }

        // Matrix products and updates (DeformIK.cpp).
        void ScaleColumns(const float* w, SvdMatrix* out) const;
        void MulABt(const SvdMatrix* right, SvdMatrix* out) const;
        void MulAB(const SvdMatrix* right, SvdMatrix* out) const;
        void MulVec(const IkVec* vec, IkVec* out) const;
        void Damp(float damp);

        // Defined in DeformIK.cpp.
        unsigned char SvdCmp(float* a, float* w, float* v);

        // Defined in DeformIK.cpp.
        void PseudoInverse(SvdMatrix* out);

        // Defined in DeformIK.cpp.
        void Transpose(SvdMatrix* out) const;
    };

    static_assert(sizeof(SvdMatrix) == 0x248, "SVD matrix must be 0x248");
    struct SvdMatrix::LayoutCheck
    {
        static_assert(offsetof(SvdMatrix, m_RowCount) == 0x240, "SVD rows +240");
        static_assert(offsetof(SvdMatrix, m_ColCount) == 0x244, "SVD cols +244");
    };
} // namespace

// Helpers local to this file.
namespace
{
    double IkLen3(const Vector* vec);
    void IkCross3(Vector* dest, const Vector* left, const Vector* right);
    void IkColsToMat(Matrix* out, const Vector* col0, const Vector* col1, const Vector* col2);
    Matrix* IkEulerClamp(Matrix* out, const EngineJointBlock* bone, const Matrix* mat);

    void IkEulerExtract(float* outYaw, float* outPitch, float* outRoll, const Matrix* mat,
                        bool alt);

    void IkMathMulMatrix(Matrix* out, const Matrix* left, const Matrix* right);


    // IK current and trial poses; row zero holds the start joint.
    Matrix s_IkCurRot[IK_MAX_JOINTS + 1];
    Vector s_IkCurPos[IK_MAX_JOINTS + 1];
    Vector s_IkNewPos[IK_MAX_JOINTS + 1];
    Matrix s_IkNewRot[IK_MAX_JOINTS + 1];
} // namespace

// Retail: 0x065f9d70
void SvdMatrix::Transpose(SvdMatrix* out) const
{
    out->m_RowCount = m_ColCount;
    out->m_ColCount = m_RowCount;
    const int rows = m_RowCount;
    const int cols = m_ColCount;
    for (int row = 0; row < rows; ++row)
    {
        for (int col = 0; col < cols; ++col)
            out->m_Cell[col][row] = m_Cell[row][col];
    }
}

// Shared helpers for the two damped-least-squares solvers.

// Types local to this file.
namespace
{
    // Keep Rest9 adjacent: a locked first joint writes into the preceding cells.
    struct IkDlsJacobian
    {
        Matrix Rest9;
        SvdMatrix j;
    };

    static_assert(offsetof(IkDlsJacobian, j) == 0x24, "the Jacobian sits right after the scratch");
} // namespace

// The locals both solvers share. Nothing in the frame is cleared except JointStep: the Jacobian,
// the vectors and TargetPos / TargetMat when their flag is clear hold whatever was there.
struct IkDlsFrame
{
    bool Pos;               // m_AimFlags bit 5
    bool Ori;               // m_AimFlags bit 6
    int PosDim;              // Pos ? 3 : 0
    int TaskDim;             // PosDim + (Ori ? 3 : 0)
    int Dof;
    int JointIters;
    int EndIndex;            // m_JointCount, the chain end's scratch row
    int Counter;
    int CounterFloor;
    float Alpha;
    float Accum;
    Vector TargetPos;        // m_TargetPosition, copied when Pos
    Matrix TargetMat;        // m_TargetOrientation, copied when Ori
    Quaternion TargetQ;
    Vector JointStep;
    IkDlsJacobian Block;
    SvdMatrix JtJ;
    SvdMatrix Jt;
    SvdMatrix Pinv;
    IkVec Error;
    IkVec Achieved;
    IkVec JtE;
    IkVec Delta;
    IkVec Pull;
};

// Helpers local to this file.
namespace
{
    // The dimension stores before the first round. The Jacobian's counts are the only ones read
    // as stored; Transpose, MulAB and MulVec rewrite the others.
    void IkDlsSetup(IkDlsFrame* frame)
    {
        frame->Block.j.SetSize(frame->TaskDim, frame->Dof);
        frame->Jt.SetSize(frame->Dof, frame->TaskDim);
        frame->JtJ.SetSize(frame->TaskDim + frame->Dof, frame->Dof);
        frame->Delta.Count = frame->Dof;
        frame->Achieved.Count = frame->TaskDim;
        frame->Counter = 1;
        frame->CounterFloor = 1;
        frame->Alpha = 1.0f;
        frame->Accum = 0.0f;
        // Locked joints before the first unlocked one take no step. The original leaves the step
        // uninitialised.
        frame->JointStep = {0.0f, 0.0f, 0.0f};
    }

    // Shared scratch used by the SVD scalar operations.
    float s_SvdSqrArg = 0.0f;

    // Scale by the larger magnitude before squaring the ratio to compute the hypotenuse.
    // Retail: 0x065f9e00
    double SvdPythag(float left, float right)
    {
        const double absLeft = std::fabs((double)left);
        const float absRight = std::fabs(right);
        if (absLeft > (double)absRight)
        {
            const double ratio = (double)absRight / absLeft;
            s_SvdSqrArg = (float)ratio;
            if (ratio == 0.0)
                return absLeft * std::sqrt(0.0 + 1.0);
            const double ratioF = (double)s_SvdSqrArg;
            return absLeft * std::sqrt(ratioF * ratioF + 1.0);
        }
        if ((double)absRight == 0.0)
            return 0.0;
        const double ratio = absLeft / (double)absRight;
        s_SvdSqrArg = (float)ratio;
        if (ratio == 0.0)
            return std::sqrt(0.0 + 1.0) * (double)absRight;
        const double ratioF = (double)s_SvdSqrArg;
        return std::sqrt(ratioF * ratioF + 1.0) * (double)absRight;
    }

    // The sum is rounded to float once before the compare.
    // Retail: 0x065f9ed0
    bool SvdIsNegligible(float value, float anorm)
    {
        return (value + anorm) == anorm;
    }

    float SvdAbs(float value)
    {
        return (value < 0.0f) ? -value : value;
    }

    float s_SvdMaxArg1 = 0.0f;
    float s_SvdMaxArg2 = 0.0f;
    int s_SvdMinArg1 = 0;
    int s_SvdMinArg2 = 0;

    float& SvdCell(float* base, int row, int col)
    {
        return base[row * SVD_MAX_DIM + col];
    }

    // The sign test: true when below zero or unordered (a NaN counts as negative).
    bool SvdSignC0(float value)
    {
        return !((double)value >= 0.0);
    }

    // |value| when signNegative, else -|value|: the sign transfer both Householder halves use.
    double SvdNegSignOf(double value, bool signNegative)
    {
        double magnitude = std::fabs(value);
        if (signNegative)
            magnitude = -magnitude;
        return -magnitude;
    }
} // namespace

// Golub-Reinsch SVD replaces a with the left singular vectors. The singular values go
// into w and the right singular vectors into v. Return zero on failure to converge.
// Retail: 0x065f9f00
unsigned char SvdMatrix::SvdCmp(float* a, float* w, float* v)
{
    float rv1[SVD_MAX_DIM];
    float g = 0.0f;
    float anorm = 0.0f;
    double scale = 0.0;
    int l = 0;
    int i = 0;
    while (i < m_ColCount)
    {
        l = i + 1;
        rv1[i] = (float)(scale * (double)g);
        g = 0.0f;
        scale = 0.0;
        double sum = 0.0;
        if (i < m_RowCount)
        {
            for (int k = i; k < m_RowCount; ++k)
                scale += std::fabs((double)(SvdCell(a, k, i)));
            if (scale != 0.0)
            {
                const double inv = 1.0 / scale;
                for (int k = i; k < m_RowCount; ++k)
                {
                    const double scaled = inv * (double)(SvdCell(a, k, i));
                    SvdCell(a, k, i) = (float)scaled;
                    sum += scaled * scaled;
                }
                const float f = SvdCell(a, i, i);
                g = (float)(SvdNegSignOf(std::sqrt(sum), SvdSignC0(f)));
                const double h = (double)f * (double)g - sum;
                SvdCell(a, i, i) = (float)((double)f - (double)g);
                if (l < m_ColCount)
                {
                    const double hInv = 1.0 / h;
                    for (int j = l; j < m_ColCount; ++j)
                    {
                        double dot = 0.0;
                        if (i < m_RowCount)
                        {
                            for (int k = i; k < m_RowCount; ++k)
                                dot += (double)(SvdCell(a, k, j)) *
                                       (double)(SvdCell(a, k, i));
                        }
                        const float factor = (float)(hInv * dot);
                        if (i >= m_RowCount)
                            continue;

                        for (int k = i; k < m_RowCount; ++k)
                            SvdCell(a, k, j) = (float)(
                                (double)factor * SvdCell(a, k, i) +
                                (double)(SvdCell(a, k, j)));
                    }
                }
                for (int k = i; k < m_RowCount; ++k)
                    SvdCell(a, k, i) = (float)(scale * (double)(SvdCell(a, k, i)));
            }
        }
        w[i] = (float)(scale * (double)g);

        g = 0.0f;
        scale = 0.0;
        sum = 0.0;
        if (i < m_RowCount && i != m_ColCount && l < m_ColCount)
        {
            for (int k = l; k < m_ColCount; ++k)
                scale += std::fabs((double)(SvdCell(a, i, k)));
            if (scale != 0.0)
            {
                const double inv = 1.0 / scale;
                for (int k = l; k < m_ColCount; ++k)
                {
                    const double scaled = inv * (double)(SvdCell(a, i, k));
                    SvdCell(a, i, k) = (float)scaled;
                    sum += scaled * scaled;
                }
                const float sumF = (float)sum;
                const float f = SvdCell(a, i, l);
                const double gd = SvdNegSignOf(std::sqrt((double)sumF), SvdSignC0(f));
                g = (float)gd;
                const float h = (float)(gd * (double)f -
                                                   (double)sumF);
                SvdCell(a, i, l) = (float)((double)f - (double)g);
                if (l < m_ColCount)
                {
                    const double hInv = 1.0 / (double)h;
                    for (int k = l; k < m_ColCount; ++k)
                        rv1[k] = (float)(hInv * (double)(SvdCell(a, i, k)));
                }
                if (l < m_RowCount)
                {
                    for (int j = l; j < m_RowCount; ++j)
                    {
                        double dot = 0.0;
                        if (l < m_ColCount)
                        {
                            for (int k = l; k < m_ColCount; ++k)
                                dot += (double)(SvdCell(a, i, k)) *
                                       (double)(SvdCell(a, j, k));
                        }
                        if (l >= m_ColCount)
                            continue;

                        for (int k = l; k < m_ColCount; ++k)
                            SvdCell(a, j, k) = (float)(
                                dot * (double)rv1[k] +
                                (double)(SvdCell(a, j, k)));
                    }
                }
                if (l < m_ColCount)
                {
                    for (int k = l; k < m_ColCount; ++k)
                        SvdCell(a, i, k) = (float)(scale * (double)(SvdCell(a, i, k)));
                }
            }
        }
        s_SvdMaxArg1 = anorm;
        s_SvdMaxArg2 = (float)(std::fabs((double)w[i]) + std::fabs((double)rv1[i]));
        if (!(anorm > s_SvdMaxArg2))
            anorm = s_SvdMaxArg2;
        i = l;
    }

    // Right-hand transforms into V, i from n-1 down; g (float) and l carry.
    i = m_ColCount - 1;
    while (i >= 0)
    {
        if (i < m_ColCount)
        {
            if (g != 0.0f)
            {
                if (l < m_ColCount)
                {
                    const double gInv = 1.0 / (double)g;
                    for (int j = l; j < m_ColCount; ++j)
                        SvdCell(v, j, i) = (float)(
                            (double)(SvdCell(a, i, j)) /
                            (double)(SvdCell(a, i, l)) * gInv);
                }
                if (l < m_ColCount)
                {
                    for (int j = l; j < m_ColCount; ++j)
                    {
                        double dot = 0.0;
                        if (l < m_ColCount)
                        {
                            for (int k = l; k < m_ColCount; ++k)
                                dot += (double)(SvdCell(v, k, j)) *
                                       (double)(SvdCell(a, i, k));
                        }
                        if (l >= m_ColCount)
                            continue;

                        for (int k = l; k < m_ColCount; ++k)
                            SvdCell(v, k, j) = (float)(
                                dot * (double)(SvdCell(v, k, i)) +
                                (double)(SvdCell(v, k, j)));
                    }
                }
            }
            if (l < m_ColCount)
            {
                for (int j = l; j < m_ColCount; ++j)
                {
                    SvdCell(v, j, i) = 0.0f;
                    SvdCell(v, i, j) = 0.0f;
                }
            }
        }
        SvdCell(v, i, i) = 1.0f;
        g = rv1[i];
        l = i;
        i -= 1;
    }

    // Left-hand transforms into A, i from min(m, n)-1 down.
    s_SvdMinArg1 = m_RowCount;
    s_SvdMinArg2 = m_ColCount;
    const int minDim = (s_SvdMinArg1 < s_SvdMinArg2) ? s_SvdMinArg1 : s_SvdMinArg2;
    i = minDim - 1;
    while (i >= 0)
    {
        l = i + 1;
        const float wVal = w[i];
        if (l < m_ColCount)
        {
            for (int j = l; j < m_ColCount; ++j)
                SvdCell(a, i, j) = 0.0f;
        }
        if (wVal != 0.0f)
        {
            const float gInv = (float)(1.0 / (double)wVal);
            if (l < m_ColCount)
            {
                for (int j = l; j < m_ColCount; ++j)
                {
                    double dot = 0.0;
                    if (l < m_RowCount)
                    {
                        for (int k = l; k < m_RowCount; ++k)
                            dot += (double)(SvdCell(a, k, i)) *
                                   (double)(SvdCell(a, k, j));
                    }
                    const float factor = (float)(
                        dot / (double)(SvdCell(a, i, i)) * (double)gInv);
                    if (i >= m_RowCount)
                        continue;

                    for (int k = i; k < m_RowCount; ++k)
                        SvdCell(a, k, j) = (float)(
                            (double)factor * SvdCell(a, k, i) +
                            (double)(SvdCell(a, k, j)));
                }
            }
            if (i < m_RowCount)
            {
                for (int k = i; k < m_RowCount; ++k)
                    SvdCell(a, k, i) = (float)((double)gInv *
                                                          (double)(SvdCell(a, k, i)));
            }
        }
        else
        {
            if (i < m_RowCount)
            {
                for (int k = i; k < m_RowCount; ++k)
                    SvdCell(a, k, i) = 0.0f;
            }
        }
        SvdCell(a, i, i) = (float)((double)(SvdCell(a, i, i)) + 1.0);
        i -= 1;
    }

    // Diagonalise from the last singular value to the first.
    int k = m_ColCount - 1;
    while (k >= 0)
    {
        int iteration = 1;
        for (;;)
        {
            // l from k down. |rv1[l]| negligible -> no cancellation;
            // |w[l-1]| negligible (or l ran below 0) -> cancellation with this l.
            bool cancel = true;
            int nm = k - 1;
            l = k;
            while (l >= 0)
            {
                nm = l - 1;
                if (SvdIsNegligible(SvdAbs(rv1[l]), anorm))
                {
                    cancel = false;
                    break;
                }
                if (SvdIsNegligible(SvdAbs(w[nm]), anorm))
                    break;
                l = nm;
            }
            if (cancel && l <= k)
            {
                // cosValue rounds to float while sinValue stays double.
                float cosValue = 0.0f;
                double sinValue = 1.0;
                for (int row = l; row <= k; ++row)
                {
                    const float f = (float)(sinValue * (double)rv1[row]);
                    rv1[row] = (float)((double)cosValue * rv1[row]);
                    if (SvdIsNegligible(SvdAbs(f), anorm))
                        break;
                    const float gw = w[row];
                    const double hyp = SvdPythag(f, gw);
                    w[row] = (float)hyp;
                    const double hInv = 1.0 / hyp;
                    cosValue = (float)((double)gw * hInv);
                    sinValue = -(hInv * (double)f);
                    for (int j = 0; j < m_RowCount; ++j)
                    {
                        const double y = (double)(SvdCell(a, j, nm));
                        const double z = (double)(SvdCell(a, j, row));
                        SvdCell(a, j, nm) = (float)(y * cosValue + z * sinValue);
                        SvdCell(a, j, row) = (float)(z * cosValue - y * sinValue);
                    }
                }
            }

            const float z = w[k];
            if (l == k)
            {
                // Only "below zero" flips; an unordered compare (NaN) does not.
                if ((double)z < 0.0)
                {
                    w[k] = -z;
                    for (int j = 0; j < m_ColCount; ++j)
                        SvdCell(v, j, k) = -SvdCell(v, j, k);
                }
                break;
            }
            if (iteration == SVD_MAX_ITER)
                return 0;

            // Shift from the bottom 2x2 minor.
            float x = w[l];
            nm = k - 1;
            float y = w[nm];
            float gv = rv1[nm];
            float h = rv1[k];
            float f = (float)(
                (((double)y - z) * ((double)z + y) +
                 ((double)gv - h) * ((double)h + gv)) /
                ((double)y * h + (double)y * h));
            const double gSigned = SvdSignC0(f) ? -std::fabs(SvdPythag(f, 1.0f))
                                                : std::fabs(SvdPythag(f, 1.0f));
            f = (float)(
                (((double)y / ((double)f + gSigned) - h) * h +
                 ((double)x - z) * ((double)x + z)) /
                (double)x);
            float cosValue = 1.0f;
            float sinValue = 1.0f;

            // The QR sweep; every quantity is stored as float between steps.
            for (int j = l; j <= nm; ++j)
            {
                const int next = j + 1;
                const float gNext = rv1[next];
                y = w[next];
                h = (float)((double)sinValue * gNext);
                gv = (float)((double)cosValue * gNext);
                double zd = SvdPythag(f, h);
                rv1[j] = (float)zd;
                double zInv = 1.0 / zd;
                cosValue = (float)((double)f * zInv);
                sinValue = (float)(zInv * (double)h);
                f = (float)((double)x * cosValue + (double)gv * sinValue);
                gv = (float)((double)cosValue * gv - (double)x * sinValue);
                h = (float)((double)y * sinValue);
                y = (float)((double)y * cosValue);
                for (int jj = 0; jj < m_ColCount; ++jj)
                {
                    const double vx = (double)(SvdCell(v, jj, j));
                    const double vz = (double)(SvdCell(v, jj, next));
                    SvdCell(v, jj, j) = (float)(vx * cosValue + vz * sinValue);
                    SvdCell(v, jj, next) = (float)(vz * cosValue - vx * sinValue);
                }
                zd = SvdPythag(f, h);
                w[j] = (float)zd;
                if (zd != 0.0)
                {
                    zInv = 1.0 / zd;
                    cosValue = (float)((double)f * zInv);
                    sinValue = (float)(zInv * (double)h);
                }
                f = (float)((double)y * sinValue + (double)cosValue * gv);
                x = (float)((double)y * cosValue - (double)sinValue * gv);
                for (int jj = 0; jj < m_RowCount; ++jj)
                {
                    const double ay = (double)(SvdCell(a, jj, j));
                    const double az = (double)(SvdCell(a, jj, next));
                    SvdCell(a, jj, j) = (float)(ay * cosValue + az * sinValue);
                    SvdCell(a, jj, next) = (float)(az * cosValue - ay * sinValue);
                }
            }
            w[k] = x;
            rv1[l] = 0.0f;
            rv1[k] = f;
            iteration += 1;
            if (iteration > SVD_MAX_ITER)
                break;
        }
        k -= 1;
    }
    return 1;
}

void SvdMatrix::ScaleColumns(const float* w, SvdMatrix* out) const
{
    out->m_RowCount = m_RowCount;
    out->m_ColCount = m_ColCount;
    const int rows = m_RowCount;
    const int cols = m_ColCount;
    for (int row = 0; row < rows; ++row)
    {
        for (int col = 0; col < cols; ++col)
            out->m_Cell[row][col] = w[col] * m_Cell[row][col];
    }
}

void SvdMatrix::MulABt(const SvdMatrix* right, SvdMatrix* out) const
{
    out->m_RowCount = m_RowCount;
    out->m_ColCount = right->m_RowCount;
    const int rows = m_RowCount;
    // out's column count is right's row count, but the loop bound is right's column count.
    const int outCols = right->m_ColCount;
    const int inner = m_ColCount;
    // The cell is accumulated in place, so each step rounds to float once (the product never
    // does on its own).
    for (int row = 0; row < rows; ++row)
    {
        for (int col = 0; col < outCols; ++col)
        {
            float sum = 0.0f;
            for (int k = 0; k < inner; ++k)
                sum = (float)((double)right->m_Cell[col][k] *
                                             (double)m_Cell[row][k] +
                                         (double)sum);
            out->m_Cell[row][col] = sum;
        }
    }
}

// Ignore singular values below 1e-6. Even if the SVD fails to converge, use its partial result.
// Retail: 0x065fadb0
void SvdMatrix::PseudoInverse(SvdMatrix* out)
{
    out->m_RowCount = m_ColCount;
    out->m_ColCount = m_RowCount;
    const int n = m_ColCount;
    float w[SVD_MAX_DIM];
    int index = 0;
    while (index < n)
    {
        w[index] = 0.0f;
        index += 1;
    }
    SvdMatrix v;
    v.m_RowCount = m_ColCount;
    v.m_ColCount = m_ColCount;
    SvdMatrix work = *this;

    if (SvdCmp(&work.m_Cell[0][0], w, &v.m_Cell[0][0]) == 0)
        g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s", __FILE__, __LINE__,
              "svdcmp: didnt approach a finite soln.");

    index = 0;
    while (index < n)
    {
        if ((double)w[index] < 1.0e-6)
            w[index] = 0.0f;
        else
            w[index] = (float)(1.0 / (double)w[index]);
        index += 1;
    }

    SvdMatrix scaled;
    scaled.m_RowCount = v.m_RowCount;
    scaled.m_ColCount = v.m_ColCount;
    v.ScaleColumns(w, &scaled);
    scaled.MulABt(&work, out);
}

CIkEvent::CIkEvent(IkListNode* owner, const DeformAimDesc& aim, const std::vector<int>& jointIDs,
                   bool sphereAxis)
    : m_Owner(owner),
      m_JointIDs(new int[jointIDs.size()]),
      m_BindMats(new Matrix[jointIDs.size()]),
      m_StartJoint(aim.RootPart),
      m_EndJoint(aim.EndPart),
      m_ChannelKeys(new unsigned long[jointIDs.size()]()),
      m_Quats(new Quaternion[jointIDs.size()]),
      m_TargetPosition(aim.TargetPos),
      m_TargetOrientation(aim.TargetOrient),
      m_AimFlags(aim.Flags),
      m_LockBytes(new unsigned char[jointIDs.size()]()),
      m_LockCount(aim.LockCount),
      m_StateFlags(sphereAxis ? (unsigned char)IK_STATE_SPHERE_AXIS : (unsigned char)0),
      m_Damping(aim.Damping),
      m_ApplyTick(0),
      m_JointCount(0)
{
    // The locked joint ids follow the descriptor.
    const int* const lockIDs = reinterpret_cast<const int*>(&aim + 1);
    for (size_t index = 0; index < jointIDs.size(); ++index)
    {
        m_JointIDs[index] = jointIDs[index];
        for (int lock = 0; lock < aim.LockCount; ++lock)
        {
            if (lockIDs[lock] == jointIDs[index])
            {
                m_LockBytes[index] = 1;
                break;
            }
        }
    }
}

// Each joint's bind rotation is its current joint rotation; the Euler middle of its limits is
// computed first and overwritten.
void CIkEvent::CreateChannels(float blendDuration, int rootInstance)
{
    ChannelPlayHeader playHeader;
    playHeader.StartTime = 0.0f;
    playHeader.LoopFlags = (m_AimFlags & IK_AIM_KEEP_OUTGOING) != 0 ? LOOP_FLAG_KEEP_OUTGOING : 0;
    playHeader.Rate = 1.0f;
    playHeader.BlendDuration = blendDuration;
    playHeader.Scale = 1.0f;
    playHeader.TranslationScale = 1.0f;
    playHeader.PlayTransform = nullptr;
    ChannelBinding binding = {BIND_KIND_JOINT, nullptr, nullptr, INVALID_INSTANCE_INDEX};
    for (int index = 0; index < m_JointCount; ++index)
    {
        const InstanceIndex jointInstance = m_JointIDs[index];
        binding.Instance = jointInstance;
        const unsigned long key = g_Channel->CreateTyped(this, TYPED_TYPE_QUAT, &binding, rootInstance);
        m_ChannelKeys[index] = key;
        g_Channel->Play(key, &playHeader);

        const EngineJointBlock* relative = g_Engine->GetInstanceRelative(jointInstance);
        // (hi + lo) * 0.5 in double, rounded to float once.
        const float yaw = (float)(
            ((double)relative->YawMax + (double)relative->YawMin) * 0.5);
        const float pitch = (float)(
            ((double)relative->PitchMax + (double)relative->PitchMin) * 0.5);
        const float roll = (float)(
            ((double)relative->RollMax + (double)relative->RollMin) * 0.5);
        IkEulerRebuild(&m_BindMats[index], yaw, pitch, roll);

        // A loose joint gets seven floats from EngBase's GetJointParams, so the buffer holds
        // seven.
        float jointQuat[7];
        g_Engine->GetJointParams(jointInstance, 0, jointQuat);
        Matrix liveMat;
        IkMathQuatToMatrix(&liveMat, reinterpret_cast<const Quaternion*>(jointQuat));
        m_BindMats[index] = liveMat;
    }
}

// The joints are unregistered from the end up to the excluded start joint.
void CIkEvent::Stop()
{
    m_StateFlags = (unsigned char)(m_StateFlags | IK_STATE_STOPPED);
    if (g_Animation == nullptr)
        return;
    int cursor = m_EndJoint;
    while (cursor != m_StartJoint)
    {
        g_Animation->UnregisterHandle((unsigned long)cursor);
        cursor = (int)((ptrdiff_t)(
            g_Engine->GetInstanceParent(cursor)));
    }
}

bool CIkEvent::HasLeftMixer() const
{
    return (m_StateFlags & IK_STATE_STOPPED) != 0 && g_Channel->InMixer(m_ChannelKeys[0]) == 0;
}

// Retail: 0x065fb030
bool CIkEvent::SetJointCount(unsigned int jointCount)
{
    if (jointCount > (unsigned int)IK_MAX_JOINTS)
    {
        char message[0x2000];
        g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s", __FILE__, __LINE__,
              FormatFdumpText(message, "too many joints specified for ik event. %d / %d",
                                  (int)jointCount, IK_MAX_JOINTS));
        return false;
    }
    this->m_JointCount = (int)jointCount;
    return true;
}

// Helpers local to this file.
namespace
{
    // Count of yaw/pitch/roll outside [min,max] on bone.
    // Retail: 0x065fb090
    int IkEulerOutOfRange(const EngineJointBlock* bone, float yaw, float pitch, float roll)
    {
        int count = 0;
        if (yaw < bone->YawMin || bone->YawMax < yaw)
            count += 1;
        if (pitch < bone->PitchMin || bone->PitchMax < pitch)
            count += 1;
        if (roll < bone->RollMin || bone->RollMax < roll)
            count += 1;
        return count;
    }

    void IkCopy3(Vector* dest, const Vector* src)
    {
        *dest = *src;
    }

    // Align the first selected axis with dir and use the parent frame to fix the other axes.
    // Retail: 0x065fb100
    void IkLookAt(Matrix* out, const Vector* dir, const Matrix* parent, unsigned char flags)
    {
        Vector col0 = {0.0f, 0.0f, 0.0f};
        Vector col1 = {0.0f, 0.0f, 0.0f};
        Vector col2 = {0.0f, 0.0f, 0.0f};
        if ((flags & IK_AIM_AXIS_X) != 0)
        {
            IkCopy3(&col0, dir);
            const double p2 = (double)parent->e[0][2];
            const double p5 = (double)parent->e[1][2];
            const double p8 = (double)parent->e[2][2];
            col2.x = (float)((double)col0.z * p5 - (double)col0.y * p8);
            col2.y = (float)(p8 * (double)col0.x - (double)col0.z * p2);
            col2.z = (float)((double)col0.y * p2 - p5 * (double)col0.x);
            const double y0 = (double)col2.x;
            const double y1 = (double)col2.y;
            const double y2 = (double)col2.z;
            const double inv = 1.0 / std::sqrt(y2 * y2 + y1 * y1 + y0 * y0);
            col1 = {(float)(y0 * inv), (float)(y1 * inv), (float)(y2 * inv)};
            IkCross3(&col2, &col0, &col1);
        }
        else if ((flags & IK_AIM_AXIS_Y) != 0)
        {
            IkCopy3(&col1, dir);
            Vector temp = {parent->e[0][0], parent->e[1][0], parent->e[2][0]};
            IkCross3(&col2, &temp, &col1);
            const double inv = 1.0 / IkLen3(&col2);
            col2.x = (float)((double)col2.x * inv);
            col2.y = (float)((double)col2.y * inv);
            col2.z = (float)((double)col2.z * inv);
            IkCross3(&col0, &col1, &col2);
        }
        else if ((flags & IK_AIM_AXIS_Z) != 0)
        {
            IkCopy3(&col2, dir);
            col1 = {parent->e[0][1], parent->e[1][1], parent->e[2][1]};
            IkCross3(&col0, &col1, &col2);
            const double inv = 1.0 / IkLen3(&col0);
            col0.x = (float)((double)col0.x * inv);
            col0.y = (float)((double)col0.y * inv);
            col0.z = (float)((double)col0.z * inv);
            IkCross3(&col1, &col2, &col0);
        }
        IkColsToMat(out, &col0, &col1, &col2);
    }

    // Returned as a double, never rounded to float.
    // Retail: 0x065fb480
    double IkLen3(const Vector* vec)
    {
        const double x = (double)vec->x;
        const double y = (double)vec->y;
        const double z = (double)vec->z;
        return std::sqrt(x * x + y * y + z * z);
    }

    // Each component is a difference of two double products, stored once as float.
    // Retail: 0x065fb4b0
    void IkCross3(Vector* dest, const Vector* left, const Vector* right)
    {
        const double z = (double)left->x * right->y - (double)left->y * right->x;
        const double y = (double)left->z * right->x - (double)right->z * left->x;
        const double x = (double)left->y * right->z - (double)left->z * right->y;
        *dest = {(float)x, (float)y, (float)z};
    }

    // Columns → 3×3.
    // Retail: 0x065fb4f0
    void IkColsToMat(Matrix* out, const Vector* col0, const Vector* col1, const Vector* col2)
    {
        out->e[0][0] = col0->x;
        out->e[1][0] = col0->y;
        out->e[2][0] = col0->z;
        out->e[0][1] = col1->x;
        out->e[1][1] = col1->y;
        out->e[2][1] = col1->z;
        out->e[0][2] = col2->x;
        out->e[1][2] = col2->y;
        out->e[2][2] = col2->z;
    }

    void IkCopy4(Quaternion* dest, const Quaternion* src)
    {
        *dest = *src;
    }

    void IkCopy9(Matrix* dest, const Matrix* src)
    {
        float* const destFloats = &dest->e[0][0];
        const float* const srcFloats = &src->e[0][0];
        int index = 0;
        while (index < 9)
        {
            destFloats[index] = srcFloats[index];
            index += 1;
        }
    }
} // namespace

// Convert the target orientation or look direction to parent space before applying limits.
void CIkEvent::SolveSingleJoint(InstanceIndex joint, const EngineJointBlock* bone)
{
    const Matrix* parentRot = g_Engine->GetInstanceOrientation(g_Engine->GetInstanceParent(joint));
    Matrix local;
    IkCopy9(&local, parentRot);
    Matrix trans;
    if ((m_AimFlags & IK_AIM_ORIENTATION_TARGET) != 0)
    {
        trans.e[0][0] = local.e[0][0];
        trans.e[0][1] = local.e[1][0];
        trans.e[0][2] = local.e[2][0];
        trans.e[1][0] = local.e[0][1];
        trans.e[1][1] = local.e[1][1];
        trans.e[1][2] = local.e[2][1];
        trans.e[2][0] = local.e[0][2];
        trans.e[2][1] = local.e[1][2];
        trans.e[2][2] = local.e[2][2];
        AcquireMathEngine()->MulMatrix(local,
                                       trans,
                                       *m_TargetOrientation);
    }
    else
    {
        const Vector* pos = g_Engine->GetInstancePosition(joint);
        Vector p;
        IkCopy3(&p, pos);
        const Vector* target = m_TargetPosition;
        Vector diff;
        const Vector* src = target;
        if ((m_AimFlags & IK_AIM_TARGET_IS_POINT) != 0)
        {
            diff.x = (float)((double)target->x - (double)p.x);
            diff.y = (float)((double)target->y - (double)p.y);
            diff.z = (float)((double)target->z - (double)p.z);
            src = &diff;
        }
        Vector dir;
        IkCopy3(&dir, src);
        const double x = (double)dir.x;
        const double y = (double)dir.y;
        const double z = (double)dir.z;
        const double inv = 1.0 / std::sqrt(y * y + z * z + x * x);
        dir = {(float)(x * inv), (float)(y * inv), (float)(z * inv)};
        Matrix look;
        IkLookAt(&look, &dir, &local, (unsigned char)m_AimFlags);
        trans.e[0][0] = local.e[0][0];
        trans.e[0][1] = local.e[1][0];
        trans.e[0][2] = local.e[2][0];
        trans.e[1][0] = local.e[0][1];
        trans.e[1][1] = local.e[1][1];
        trans.e[1][2] = local.e[2][1];
        trans.e[2][0] = local.e[0][2];
        trans.e[2][1] = local.e[1][2];
        trans.e[2][2] = local.e[2][2];
        AcquireMathEngine()->MulMatrix(local,
                                       trans,
                                       look);
    }
    Matrix result;
    IkCopy9(&result, &local);
    if ((m_AimFlags & IK_AIM_NO_CLAMP) == 0)
    {
        Matrix clamp;
        const Matrix* clamped = IkEulerClamp(&clamp, bone, &result);
        IkCopy9(&result, clamped);
    }
    Quaternion q;
    AcquireMathEngine()->MatrixToQuaternion(q,
                                            result);
    IkCopy4(m_Quats, &q);
}

// Solve once on the first joint callback of a round. Each channel reads its own quaternion.
// A stopped event supplies the current joint parameters instead.
// Retail: 0x065fb540
int CIkEvent::Apply(float* outQuat, unsigned long channelKey, const ChannelBinding* binding, float time)
{
    (void)time;
    if ((m_StateFlags & IK_STATE_STOPPED) != 0)
    {
        for (int index = 0; index < m_JointCount; ++index)
        {
            if (m_ChannelKeys[index] != channelKey)
                continue;

            g_Engine->GetJointParams(
                m_JointIDs[index], 0,
                outQuat);
            return 1;
        }
        return 1;
    }

    const int oldTick = m_ApplyTick;
    m_ApplyTick = oldTick + 1;
    if (oldTick == 0 && binding->Kind == BIND_KIND_JOINT)
    {
        const EngineJointBlock* bone = g_Engine->GetInstanceRelative(binding->Instance);
        if (m_JointCount == 1)
            SolveSingleJoint(binding->Instance, bone);
        else if ((m_StateFlags & IK_STATE_SPHERE_AXIS) != 0)
            SolveDlsAlt();
        else
            SolveDls();
    }

    if (m_ApplyTick == m_JointCount)
        m_ApplyTick = 0;

    for (int index = 0; index < m_JointCount; ++index)
    {
        if (m_ChannelKeys[index] == channelKey)
        {
            IkCopy4(reinterpret_cast<Quaternion*>(outQuat), &m_Quats[index]);
            return 0;
        }
    }
    return 0;
}

// Helpers local to this file.
namespace
{
    // If an angle exceeds its limits, prefer the alternate Euler solution on a tie.
    // Rebuild the matrix only if an angle still needs clamping.
    // Retail: 0x065fb900
    Matrix* IkEulerClamp(Matrix* out, const EngineJointBlock* bone, const Matrix* mat)
    {
        float yaw = 0.0f;
        float pitch = 0.0f;
        float roll = 0.0f;
        IkEulerExtract(&yaw, &pitch, &roll, mat, false);
        const int score = IkEulerOutOfRange(bone, yaw, pitch, roll);
        if (score != 0)
        {
            float altYaw = 0.0f;
            float altPitch = 0.0f;
            float altRoll = 0.0f;
            IkEulerExtract(&altYaw, &altPitch, &altRoll, mat, true);
            if (!(IkEulerOutOfRange(bone, altYaw, altPitch, altRoll) > score))
            {
                yaw = altYaw;
                pitch = altPitch;
                roll = altRoll;
            }
        }

        bool changed = false;
        if (yaw < bone->YawMin)
        {
            yaw = bone->YawMin;
            changed = true;
        }
        if (yaw > bone->YawMax)
        {
            yaw = bone->YawMax;
            changed = true;
        }
        if (pitch < bone->PitchMin)
        {
            pitch = bone->PitchMin;
            changed = true;
        }
        if (pitch > bone->PitchMax)
        {
            pitch = bone->PitchMax;
            changed = true;
        }
        if (roll < bone->RollMin)
        {
            roll = bone->RollMin;
            changed = true;
        }
        if (roll > bone->RollMax)
        {
            roll = bone->RollMax;
            changed = true;
        }

        Matrix local;
        if (!changed)
            IkCopy9(&local, mat);
        else
            IkEulerRebuild(&local, yaw, pitch, roll);
        IkCopy9(out, &local);
        return out;
    }

    // 2^-19, written out exactly.
    const float IK_GIMBAL_EPS = 1.9073486328125e-06f;

    // Choose one of two Euler solutions. Near gimbal lock, fix roll at zero.
    // Retail: 0x065fbb90
    void IkEulerExtract(float* outYaw, float* outPitch, float* outRoll, const Matrix* mat,
                        bool alt)
    {
        const double m0 = (double)mat->e[0][0];
        const double m3 = (double)mat->e[1][0];
        const double m6 = (double)mat->e[2][0];
        const double hyp = std::sqrt(m0 * m0 + m3 * m3);
        if (!(hyp > (double)IK_GIMBAL_EPS))
        {
            if (alt)
            {
                *outYaw = X87Atan2F((double)mat->e[1][2], -(double)mat->e[1][1]);
                *outPitch = X87Atan2F(m6, -hyp);
            }
            else
            {
                *outYaw = X87Atan2F(-(double)mat->e[1][2], (double)mat->e[1][1]);
                *outPitch = X87Atan2F(-m6, hyp);
            }
            *outRoll = 0.0f;
            return;
        }
        if (alt)
        {
            *outYaw = X87Atan2F((double)mat->e[2][1], -(double)mat->e[2][2]);
            *outPitch = X87Atan2F(-m6, -hyp);
            *outRoll = X87Atan2F(m3, -m0);
            return;
        }
        *outYaw = X87Atan2F((double)mat->e[2][1], (double)mat->e[2][2]);
        *outPitch = X87Atan2F(-m6, hyp);
        *outRoll = X87Atan2F(m3, m0);
    }

    // The double widening of 1e-5f.
    const double IK_LOG_EPS = (double)1.0e-5f;

    // quat -> log axis (acos / sin).
    // Retail: 0x065fbc90
    void IkQuatLogVec(Vector* out, const Quaternion* quat)
    {
        const double w = (double)quat->w;
        if (std::fabs(1.0 - w) < IK_LOG_EPS)
        {
            *out = {0.0f, 0.0f, 0.0f};
            return;
        }
        const double scale = X87Acos(w) / std::sqrt(1.0 - w * w);
        out->x = (float)(scale * (double)quat->x);
        out->y = (float)(scale * (double)quat->y);
        out->z = (float)(scale * (double)quat->z);
    }

    // The double 1e-5.
    const double IK_EXP_EPS = 1.0e-5;

    // Convert a half-angle vector to a quaternion, using identity for negligible lengths.
    // Retail: 0x065fbd30
    void IkQuatExp(Quaternion* out, const Vector* axis)
    {
        const double len = IkLen3(axis);
        if (!(len > IK_EXP_EPS))
        {
            *out = {1.0f, 0.0f, 0.0f, 0.0f};
            return;
        }
        const float w = X87CosF(len);
        const double scale = X87Sin(len) / len;
        out->w = w;
        out->x = (float)(scale * (double)axis->x);
        out->y = (float)(scale * (double)axis->y);
        out->z = (float)(scale * (double)axis->z);
    }

    // Choose the sign of the second quaternion for the shorter rotation and return the full
    // rotation vector from the first to the second.
    // Retail: 0x065fbdf0
    void IkQuatLog(Vector* out, const Quaternion* quatA, const Quaternion* quatB)
    {
        const double dot = (double)quatA->z * quatB->z +
                           (double)quatA->y * quatB->y +
                           (double)quatA->x * quatB->x +
                           (double)quatA->w * quatB->w;
        Quaternion useB;
        if (!(dot >= 0.0))
        {
            useB.w = -quatB->w;
            useB.x = -quatB->x;
            useB.y = -quatB->y;
            useB.z = -quatB->z;
        }
        else
        {
            IkCopy4(&useB, quatB);
        }
        Quaternion conjA;
        conjA.w = quatA->w;
        conjA.x = -quatA->x;
        conjA.y = -quatA->y;
        conjA.z = -quatA->z;
        Quaternion prod;
        AcquireMathEngine()->MulQuat(prod,
                                     useB,
                                     conjA);
        Vector log3;
        IkQuatLogVec(&log3, &prod);
        out->x = log3.x + log3.x;
        out->y = log3.y + log3.y;
        out->z = log3.z + log3.z;
    }
} // namespace


// Destroy the owned channels before freeing their joint data.
// Retail: 0x065fbf40
CIkEvent::~CIkEvent()
{
    int index = 0;
    while (index < m_JointCount)
    {
        g_Channel->Destroy(m_ChannelKeys[index]);
        index += 1;
    }
    m_JointCount = 0;
    delete[] m_JointIDs;
    m_JointIDs = nullptr;
    delete[] m_ChannelKeys;
    m_ChannelKeys = nullptr;
    delete[] m_Quats;
    m_Quats = nullptr;
    delete[] m_BindMats;
    m_BindMats = nullptr;
    delete[] m_LockBytes;
    m_LockBytes = nullptr;
}

// Helpers local to this file.
namespace
{
    // The Jacobian's cells, flat, 12 per row, from the first cell.
    float* IkDlsCells(IkDlsJacobian* block)
    {
        return (float*)block + 9;
    }

    // An unlocked joint's position rows: the skew matrix of the joint's lever arm (x, y, z) in
    // columns col..col+2 of rows 0..2.
    void IkDlsWriteSkew(float* cells, int col, float axisX, float axisY, float axisZ)
    {
        cells[col] = 0.0f;
        cells[col + 1] = axisZ;
        cells[col + 2] = -axisY;
        cells[col + 12] = -axisZ;
        cells[col + 13] = 0.0f;
        cells[col + 14] = axisX;
        cells[col + 24] = axisY;
        cells[col + 25] = -axisX;
        cells[col + 26] = 0.0f;
    }

    // A locked joint's position rows: its skew terms are ADDED into the previous three columns (the
    // joint moves with the last unlocked one). Each add rounds to float once. A locked joint before
    // the first unlocked one has no columns to add to; the original writes into the cells in front
    // of the Jacobian there.
    void IkDlsAddSkew(float* cells, int col, float axisX, float axisY, float axisZ)
    {
        if (col == 0)
            return;
        cells[col - 2] = axisZ + cells[col - 2];
        cells[col - 1] = cells[col - 1] - axisY;
        cells[col + 9] = cells[col + 9] - axisZ;
        cells[col + 11] = axisX + cells[col + 11];
        cells[col + 21] = axisY + cells[col + 21];
        cells[col + 22] = cells[col + 22] - axisX;
    }

    // An unlocked joint's orientation rows: identity in the 3x3
    // block at row PosDim, column col (first = col + 12 * PosDim).
    void IkDlsWriteIdentity(float* cells, int first)
    {
        cells[first] = 1.0f;
        cells[first + 1] = 0.0f;
        cells[first + 2] = 0.0f;
        cells[first + 12] = 0.0f;
        cells[first + 13] = 1.0f;
        cells[first + 14] = 0.0f;
        cells[first + 24] = 0.0f;
        cells[first + 25] = 0.0f;
        cells[first + 26] = 1.0f;
    }

    void IkMathMatrixToQuat(Quaternion* out, const Matrix* mat)
    {
        AcquireMathEngine()->MatrixToQuaternion(*out,
                                                *mat);
    }
} // namespace

// The write-back: for each unlocked joint among the first jointIters, the local rotation
// transpose(s_IkNewRot[i]) x s_IkNewRot[i + 1] goes to the event's quaternion i.
void CIkEvent::WriteQuats(int jointIters)
{
    int joint = 0;
    while (joint < jointIters)
    {
        if (m_LockBytes[joint] == 0)
        {
            const Matrix* parent = &s_IkNewRot[joint];
            Matrix parentT;
            parentT.e[0][0] = parent->e[0][0];
            parentT.e[0][1] = parent->e[1][0];
            parentT.e[0][2] = parent->e[2][0];
            parentT.e[1][0] = parent->e[0][1];
            parentT.e[1][1] = parent->e[1][1];
            parentT.e[1][2] = parent->e[2][1];
            parentT.e[2][0] = parent->e[0][2];
            parentT.e[2][1] = parent->e[1][2];
            parentT.e[2][2] = parent->e[2][2];
            Matrix product;
            IkMathMulMatrix(&product, &parentT, &s_IkNewRot[joint + 1]);
            Matrix local;
            IkCopy9(&local, &product);
            Quaternion q;
            IkMathMatrixToQuat(&q, &local);
            IkCopy4(&m_Quats[joint], &q);
        }
        joint += 1;
    }
}

// The entry reads of the chain start's position and orientation.
void CIkEvent::ReadStart()
{
    const Vector* startPos = g_Engine->GetInstancePosition(m_StartJoint);
    IkCopy3(&s_IkNewPos[0], startPos);
    IkCopy3(&s_IkCurPos[0], startPos);
    IkCopy9(&s_IkNewRot[0], g_Engine->GetInstanceOrientation(m_StartJoint));
    IkCopy9(&s_IkCurRot[0], &s_IkNewRot[0]);
}

// Helpers local to this file.
namespace
{
    // Whether the chain end's orientation is off target.
    bool IkDlsOriOff(const IkDlsFrame* frame)
    {
        Quaternion curQ;
        IkMathMatrixToQuat(&curQ, &s_IkCurRot[frame->EndIndex]);
        Vector log3;
        IkQuatLog(&log3, &curQ, &frame->TargetQ);
        const double x = (double)log3.x;
        const double y = (double)log3.y;
        const double z = (double)log3.z;
        return std::sqrt((y * y + z * z) + x * x) > 0.01;
    }
} // namespace

// Retail: 0x065faef0
void SvdMatrix::MulAB(const SvdMatrix* right, SvdMatrix* out) const
{
    out->m_RowCount = m_RowCount;
    out->m_ColCount = right->m_ColCount;
    const int rows = m_RowCount;
    const int cols = right->m_ColCount;
    const int inner = m_ColCount;
    for (int row = 0; row < rows; ++row)
    {
        for (int col = 0; col < cols; ++col)
        {
            // Each step rounds to float once.
            float sum = 0.0f;
            for (int k = 0; k < inner; ++k)
                sum = (float)((double)m_Cell[row][k] *
                                             (double)right->m_Cell[k][col] +
                                         (double)sum);
            out->m_Cell[row][col] = sum;
        }
    }
}

// Retail: 0x065fafc0
void SvdMatrix::MulVec(const IkVec* vec, IkVec* out) const
{
    const int rows = m_RowCount;
    const int cols = m_ColCount;
    // Count holds the integer row count.
    out->Count = rows;
    for (int row = 0; row < rows; ++row)
    {
        // Each step rounds to float once.
        float sum = 0.0f;
        for (int col = 0; col < cols; ++col)
            sum = (float)((double)vec->Cell[col] *
                                         (double)m_Cell[row][col] +
                                     (double)sum);
        out->Cell[row] = sum;
    }
}

// Diagonal damping uses lam2 = float(damp * damp); every diagonal cell becomes
// float(lam2 + cell).
void SvdMatrix::Damp(float damp)
{
    const float lam2 = (float)((double)damp * (double)damp);
    int row = 0;
    while (row < m_RowCount)
    {
        int col = 0;
        while (col < m_ColCount)
        {
            if (row == col)
                m_Cell[row][col] = (float)((double)lam2 +
                                                         (double)m_Cell[row][col]);
            col += 1;
        }
        row += 1;
    }
}

// Pull unlocked joints towards the rotations captured at bind time.
void CIkEvent::FillRestPull(int jointIters, Matrix* rest9, float* pull)
{
    float* cursor = pull + 1;
    int joint = 0;
    while (joint < jointIters)
    {
        if (m_LockBytes[joint] == 0)
        {
            Matrix product;
            IkMathMulMatrix(&product, &s_IkCurRot[joint], &m_BindMats[joint]);
            IkCopy9(rest9, &product);
            Quaternion curQ;
            IkMathMatrixToQuat(&curQ, &s_IkCurRot[joint + 1]);
            Quaternion restQ;
            IkMathMatrixToQuat(&restQ, rest9);
            Vector log3;
            IkQuatLog(&log3, &curQ, &restQ);
            cursor[-1] = log3.x;
            cursor[0] = log3.y;
            cursor[1] = log3.z;
            cursor += 3;
        }
        joint += 1;
    }
}

// Helpers local to this file.
namespace
{
    void IkMathTransform(Vector* out, const Matrix* mat, const Vector* vec)
    {
        AcquireMathEngine()->TransformMatrix(*out,
                                             *mat,
                                             *vec);
    }
} // namespace

// Locked joints reuse the last unlocked joint's rotation step without consuming a delta.
void CIkEvent::StepJoints(int jointIters, const float* delta, Vector* jointStep)
{
    const float* cursor = delta + 2;
    int joint = 0;
    while (joint < jointIters)
    {
        const EngineJointBlock* bone = g_Engine->GetInstanceRelative(m_JointIDs[joint]);
        if (m_LockBytes[joint] == 0)
        {
            *jointStep = {cursor[-2], cursor[-1], cursor[0]};
            cursor += 3;
        }
        Vector axis;
        axis.x = (float)((double)jointStep->x * 0.5);
        axis.y = (float)((double)jointStep->y * 0.5);
        axis.z = (float)((double)jointStep->z * 0.5);
        Quaternion stepQ;
        IkQuatExp(&stepQ, &axis);
        Matrix stepM;
        IkMathQuatToMatrix(&stepM, &stepQ);
        Matrix rotated;
        IkMathMulMatrix(&rotated, &stepM, &s_IkCurRot[joint + 1]);
        IkCopy9(&s_IkNewRot[joint + 1], &rotated);
        Vector arm;
        IkMathTransform(&arm, &s_IkNewRot[joint], &bone->ParentPos);
        s_IkNewPos[joint + 1].x = (float)((double)arm.x + (double)s_IkNewPos[joint].x);
        s_IkNewPos[joint + 1].y = (float)((double)arm.y + (double)s_IkNewPos[joint].y);
        s_IkNewPos[joint + 1].z = (float)((double)arm.z + (double)s_IkNewPos[joint].z);
        joint += 1;
    }

    // A position-only SolveDls leaves the last joint's rotation out, but its trial end position
    // is still needed: the last joint moves with the step of the joint above it. The original
    // reads s_IkNewPos[m_JointCount] here as an earlier solve left it.
    if (jointIters < m_JointCount)
    {
        const EngineJointBlock* bone = g_Engine->GetInstanceRelative(m_JointIDs[jointIters]);
        Vector arm;
        IkMathTransform(&arm, &s_IkNewRot[jointIters], &bone->ParentPos);
        s_IkNewPos[jointIters + 1].x = (float)((double)arm.x + (double)s_IkNewPos[jointIters].x);
        s_IkNewPos[jointIters + 1].y = (float)((double)arm.y + (double)s_IkNewPos[jointIters].y);
        s_IkNewPos[jointIters + 1].z = (float)((double)arm.z + (double)s_IkNewPos[jointIters].z);
    }
}

// Helpers local to this file.
namespace
{
    // The squared residual, the difference and its square in double.
    double IkDlsResidual(const IkVec* error, const IkVec* achieved, int taskDim)
    {
        double sum = 0.0;
        int index = 0;
        while (index < taskDim)
        {
            const double diff = (double)error->Cell[index] -
                                (double)achieved->Cell[index];
            sum = sum + diff * diff;
            index += 1;
        }
        return sum;
    }
} // namespace

// Solve the damped normal equations. The halved step controls accumulated progress only,
// leaving the trial joint deltas unscaled. Return whether to rebuild the Jacobian.
bool CIkEvent::SolveRound(IkDlsFrame* frame)
{
    frame->Block.j.Transpose(&frame->Jt);
    frame->Jt.MulAB(&frame->Block.j, &frame->JtJ);
    frame->JtJ.Damp(m_Damping);
    frame->Pinv.SetSize(frame->JtJ.GetColCount(), frame->JtJ.GetRowCount());
    frame->JtJ.PseudoInverse(&frame->Pinv);

    const bool pull = (m_AimFlags & IK_AIM_NO_CLAMP) == 0;
    frame->Pull.Count = frame->Dof;
    if (pull)
        FillRestPull(frame->JointIters, &frame->Block.Rest9, frame->Pull.Cell);

    float step = 2.0f;
    float prevErr = FLT_MAX;
    float errDelta = 0.0f;
    for (;;)
    {
        step = (float)((double)step * 0.5);
        const Vector* const end = &s_IkCurPos[frame->EndIndex];
        Vector diff;
        diff.x = (float)((double)frame->TargetPos.x - (double)end->x);
        diff.y = (float)((double)frame->TargetPos.y - (double)end->y);
        diff.z = (float)((double)frame->TargetPos.z - (double)end->z);
        const int divisor = frame->Counter >= 1 ? frame->Counter : frame->CounterFloor;
        const double scale = 1.0 / (double)divisor;
        frame->Counter -= 1;
        frame->Error.Count = frame->TaskDim;
        const float scaledX = (float)((double)diff.x * scale);
        const float scaledY = (float)((double)diff.y * scale);
        const double scaledZ = scale * (double)diff.z;
        if (frame->Pos)
        {
            frame->Error.Cell[0] = scaledX;
            frame->Error.Cell[1] = scaledY;
            frame->Error.Cell[2] = (float)scaledZ;
        }
        if (frame->Ori)
        {
            Quaternion curQ;
            IkMathMatrixToQuat(&curQ, &s_IkCurRot[frame->EndIndex]);
            Vector log3;
            IkQuatLog(&log3, &curQ, &frame->TargetQ);
            frame->Error.Cell[frame->PosDim] = log3.x;
            frame->Error.Cell[frame->PosDim + 1] = log3.y;
            frame->Error.Cell[frame->PosDim + 2] = log3.z;
        }

        frame->JtE.Count = frame->Error.Count;
        frame->Jt.MulVec(&frame->Error, &frame->JtE);
        if (pull)
        {
            const float gain = (float)((double)m_Damping * 0.25);
            int index = 0;
            while (index < frame->JtE.Count)
            {
                frame->JtE.Cell[index] = (float)(
                    (double)gain * (double)(frame->Pull.Cell[index]) +
                    (double)(frame->JtE.Cell[index]));
                index += 1;
            }
        }
        frame->Pinv.MulVec(&frame->JtE, &frame->Delta);

        Vector oldEnd;
        IkCopy3(&oldEnd, end);
        StepJoints(frame->JointIters, frame->Delta.Cell, &frame->JointStep);
        if (frame->Pos)
        {
            const Vector* const newEnd = &s_IkNewPos[frame->EndIndex];
            frame->Achieved.Cell[0] = (float)((double)newEnd->x - (double)oldEnd.x);
            frame->Achieved.Cell[1] = (float)((double)newEnd->y - (double)oldEnd.y);
            frame->Achieved.Cell[2] = (float)((double)newEnd->z - (double)oldEnd.z);
        }
        if (frame->Ori)
        {
            Quaternion newQ;
            IkMathMatrixToQuat(&newQ, &s_IkNewRot[frame->EndIndex]);
            Vector log3;
            IkQuatLog(&log3, &newQ, &frame->TargetQ);
            frame->Achieved.Cell[frame->PosDim] = log3.x;
            frame->Achieved.Cell[frame->PosDim + 1] = log3.y;
            frame->Achieved.Cell[frame->PosDim + 2] = log3.z;
        }

        const double sum = IkDlsResidual(&frame->Error, &frame->Achieved, frame->TaskDim);
        errDelta = (float)(sum - (double)prevErr);
        prevErr = (float)sum;
        if (!(sum > 0.01))
            break;
        if (!((double)errDelta < -1.0e-5))
            break;
    }

    frame->Accum = (float)((double)step * (double)frame->Alpha +
                                      (double)frame->Accum);
    const double remain = 1.0 - (double)frame->Accum;
    const float remainF = (float)remain;
    if (remain < (double)frame->Alpha)
        frame->Alpha = remainF;
    if (std::fabs((double)frame->Accum - 1.0) <= 0.01)
        return false;
    return !(errDelta >= 0.0f);
}

// Without a sphere axis, a position-only target omits the final joint's rotation.
// Retail: 0x065fc000
void CIkEvent::SolveDls()
{
    IkDlsFrame frame;
    const unsigned long flags = m_AimFlags;
    frame.Pos = (flags & IK_AIM_POSITION_TARGET) != 0;
    frame.Ori = (flags & IK_AIM_ORIENTATION_TARGET) != 0;
    const int count = m_JointCount;
    frame.Dof = (frame.Ori ? count : count - 1) * 3;
    frame.PosDim = frame.Pos ? 3 : 0;
    frame.TaskDim = frame.PosDim + (frame.Ori ? 3 : 0);
    if (frame.Ori)
        frame.Dof += m_LockCount * -3;
    else if (frame.Pos)
    {
        int locked = m_LockCount;
        if (locked > 0 && m_LockBytes[count - 1] != 0)
            locked -= 1;
        frame.Dof += locked * -3;
    }

    ReadStart();
    int joint = 0;
    while (joint < m_JointCount)
    {
        g_Engine->GetJointParams(m_JointIDs[joint], 0, &m_Quats[joint].w);
        g_Engine->GetInstanceRelative(m_JointIDs[joint]);
        IkCopy3(&s_IkCurPos[joint + 1], g_Engine->GetInstancePosition(m_JointIDs[joint]));
        IkCopy9(&s_IkCurRot[joint + 1], g_Engine->GetInstanceOrientation(m_JointIDs[joint]));
        joint += 1;
    }

    frame.EndIndex = m_JointCount;
    if (frame.Pos)
        IkCopy3(&frame.TargetPos, m_TargetPosition);
    if (frame.Ori)
        IkCopy9(&frame.TargetMat, m_TargetOrientation);
    bool positionOffTarget = false;
    if (frame.Pos)
    {
        const Vector* const end = &s_IkCurPos[frame.EndIndex];
        const double dx = (double)frame.TargetPos.x - (double)end->x;
        const double dy = (double)frame.TargetPos.y - (double)end->y;
        const double dz = (double)frame.TargetPos.z - (double)end->z;
        positionOffTarget = std::sqrt((dz * dz + dy * dy) + dx * dx) > 0.001;
    }
    IkMathMatrixToQuat(&frame.TargetQ, &frame.TargetMat);
    if (!positionOffTarget)
    {
        if (!frame.Ori)
            return;
        if (!IkDlsOriOff(&frame))
            return;
    }

    IkDlsSetup(&frame);
    frame.JointIters = frame.Ori ? m_JointCount : m_JointCount - 1;
    do
    {
        float* const cells = IkDlsCells(&frame.Block);
        int limit = m_JointCount;
        if (frame.Ori)
            limit += 1;
        int col = 0;
        int link = 1;
        while (link < limit)
        {
            if (frame.Pos)
            {
                Vector arm;
                if (link == m_JointCount)
                {
                    arm = {0.0f, 0.0f, 0.0f};
                }
                else
                {
                    const EngineJointBlock* bone = g_Engine->GetInstanceRelative(m_JointIDs[link]);
                    IkMathTransform(&arm, &s_IkCurRot[link], &bone->ParentPos);
                }
                if (m_LockBytes[link - 1] != 0)
                    IkDlsAddSkew(cells, col, arm.x, arm.y, arm.z);
                else
                    IkDlsWriteSkew(cells, col, arm.x, arm.y, arm.z);
            }
            if (frame.Ori && m_LockBytes[link - 1] == 0)
                IkDlsWriteIdentity(cells, col + SVD_MAX_DIM * frame.PosDim);
            if (m_LockBytes[link - 1] == 0)
                col += 3;
            link += 1;
        }
    } while (SolveRound(&frame));
    WriteQuats(frame.JointIters);
}

// The sphere-axis variant includes the final rotation even for position-only targets.
// The last link has no bone below it: its arm is zero, as in SolveDls. The original reads
// m_JointIDs[m_JointCount] there, one past the array.
// Retail: 0x065fce60
void CIkEvent::SolveDlsAlt()
{
    IkDlsFrame frame;
    const unsigned long flags = m_AimFlags;
    frame.Pos = (flags & IK_AIM_POSITION_TARGET) != 0;
    frame.Ori = (flags & IK_AIM_ORIENTATION_TARGET) != 0;
    frame.Dof = m_JointCount * 3;
    frame.PosDim = frame.Pos ? 3 : 0;
    frame.TaskDim = frame.PosDim + (frame.Ori ? 3 : 0);
    if (frame.Ori)
        frame.Dof += m_LockCount * -3;
    else if (frame.Pos)
        frame.Dof += m_LockCount * -3;

    ReadStart();
    int joint = 0;
    while (joint < m_JointCount)
    {
        g_Engine->GetJointParams(m_JointIDs[joint], 0, &m_Quats[joint].w);
        IkCopy3(&s_IkCurPos[joint + 1], g_Engine->GetInstancePosition(m_JointIDs[joint]));
        IkCopy9(&s_IkCurRot[joint + 1], g_Engine->GetInstanceOrientation(m_JointIDs[joint]));
        joint += 1;
    }

    frame.EndIndex = m_JointCount;
    if (frame.Pos)
        IkCopy3(&frame.TargetPos, m_TargetPosition);
    if (frame.Ori)
        IkCopy9(&frame.TargetMat, m_TargetOrientation);
    bool positionOffTarget = false;
    if (frame.Pos)
    {
        const Vector* const end = &s_IkCurPos[frame.EndIndex];
        const float fx = (float)((double)frame.TargetPos.x - (double)end->x);
        const float fy = (float)((double)frame.TargetPos.y - (double)end->y);
        const float fz = (float)((double)frame.TargetPos.z - (double)end->z);
        const double x = (double)fx;
        const double y = (double)fy;
        const double z = (double)fz;
        positionOffTarget = std::sqrt((y * y + z * z) + x * x) > 0.001;
    }
    IkMathMatrixToQuat(&frame.TargetQ, &frame.TargetMat);
    if (!positionOffTarget)
    {
        if (!frame.Ori)
            return;
        if (!IkDlsOriOff(&frame))
            return;
    }

    IkDlsSetup(&frame);
    frame.JointIters = m_JointCount;
    do
    {
        float* const cells = IkDlsCells(&frame.Block);
        const int limit = m_JointCount + 1;
        int col = 0;
        int link = 1;
        while (link < limit)
        {
            if (frame.Pos)
            {
                Vector arm;
                if (link == m_JointCount)
                {
                    arm = {0.0f, 0.0f, 0.0f};
                }
                else
                {
                    const EngineJointBlock* bone = g_Engine->GetInstanceRelative(m_JointIDs[link]);
                    IkMathTransform(&arm, &s_IkCurRot[link], &bone->ParentPos);
                }
                if (m_LockBytes[link - 1] != 0)
                    IkDlsAddSkew(cells, col, arm.x, arm.y, arm.z);
                else
                    IkDlsWriteSkew(cells, col, arm.x, arm.y, arm.z);
            }
            if (frame.Ori && m_LockBytes[link - 1] == 0)
                IkDlsWriteIdentity(cells, col + SVD_MAX_DIM * frame.PosDim);
            if (m_LockBytes[link - 1] == 0)
                col += 3;
            link += 1;
        }
    } while (SolveRound(&frame));
    WriteQuats(frame.JointIters);
}

// Helpers local to this file.
namespace
{
    // Wrappers of the math engine methods the IK solvers call. They add no checks.
    void IkMathMulMatrix(Matrix* out, const Matrix* left, const Matrix* right)
    {
        AcquireMathEngine()->MulMatrix(*out,
                                       *left,
                                       *right);
    }
} // namespace
