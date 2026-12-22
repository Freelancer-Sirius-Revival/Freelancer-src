// The physics constants and the helpers of the physics files.
//
// Collision.cpp has the damage, PhySysBuild.cpp builds bodies, PhySysQuery.cpp reads and pushes
// them, PhysicalSystem.cpp has CPhysicalSystem.
//
// Retail: Common.dll, Common\physys.cpp.

#include "PhySysInternal.h"
#include "Math/X87Trig.h"
#include "X86Math/X86Math.h"

using namespace CmnPhySys;

namespace CmnPhySys
{
    // The material of all bodies, from Startup to Shutdown.
    IVP_Material* g_PhySysMaterial = nullptr;
}

// Variables local to this file.
namespace
{
    PhyArch::Part s_DefaultPartStorage;
} // namespace

namespace PhySys
{
    float g_BulletLengthFudge = 0.0f;
    CollisionFilterFn g_CollisionFilter = nullptr;

    // The defaults; ReadConstants sets the values of the INI file.
    float g_DefaultLinearDamping = 1.0f;
    Vector g_DefaultAngularDamping = {2.0f, 2.0f, 2.0f};
    float g_GolemChildMass = 100000.0f;
    float g_GolemChildLinearDamp = 1.0f;
    Vector g_GolemChildAngularDamp = {1.0f, 1.0f, 1.0f};
    float g_GolemMaxDeltaPosition = 10.0f;
    float g_GolemDeltaOrientation = HALF_PI_FLOAT;
    Vector g_GolemMaxTranslationForce = {1.0e12f, 1.0e12f, 1.0e12f};
    float g_GolemMaxTorque = 1.0E+12f;
    float g_GolemForceFactor = 0.8f;
    float g_GolemDampFactor = 1.0f;
    float g_GolemTorqueFactor = 0.8f;
    float g_GolemAngularDampFactor = 1.0f;
    float g_RcMaxDeltaPosition = 50.0f;
    float g_RcMaxDeltaOrientation = 5.0f;
}

namespace CmnPhySys
{
    std::map<unsigned, CPhysicalSystem> g_PhysicalSystems;
}

namespace CmnPhySys
{
    // Moves the parts of object to where their joints put them.
    // Retail: 0x062883c0
    void PhySys_UpdateJointedChildren(long instance, CObject* object)
    {
        if (instance == INVALID_INSTANCE_INDEX)
            return;

        IEngine* const engine = DALib::g_Engine;

        Transform const* const parentTransform =
            engine->GetInstanceTransform(instance);

        for (long child = PhySys_RelatedInstance(instance, RELATED_CHILDREN, INVALID_INSTANCE_INDEX); child != INVALID_INSTANCE_INDEX;
             child = PhySys_RelatedInstance(instance, RELATED_CHILDREN,child))
        {
            if (PhySys_InstanceObject(child) != object)
                continue;

            // Other joints leave the part at the pose of its parent.
            Transform local = *parentTransform;
            EngineJointBlock const* const joint = engine->GetInstanceRelative(child);
            Matrix const parentRotation = local.rotation;

            if (joint->Type == JOINT_TYPE_FIX)
            {
                local.rotation = MultiplyMatrices(local.rotation, joint->Orient);
                Vector const offset = RotateVector(parentRotation, joint->ChildPos);
                local.translation.x = local.translation.x + offset.x;
                local.translation.y = local.translation.y + offset.y;
                local.translation.z = local.translation.z + offset.z;
            }
            else if (joint->Type == JOINT_TYPE_PRIS)
            {
                // The parameter is the distance along Axis.
                float parameter;
                engine->GetJointParams(child, 0, &parameter);

                local.rotation = MultiplyMatrices(local.rotation, joint->Orient);
                Vector const childOffset = RotateVector(local.rotation, joint->ChildPos);

                Vector scaled;
                scaled.x = joint->Axis.x * parameter;
                scaled.y = joint->Axis.y * parameter;
                scaled.z = joint->Axis.z * parameter;
                Vector slid;
                slid.x = joint->ParentPos.x + scaled.x;
                slid.y = joint->ParentPos.y + scaled.y;
                slid.z = joint->ParentPos.z + scaled.z;

                Vector const parentOffset = RotateVector(parentRotation, slid);
                Vector delta;
                delta.x = parentOffset.x - childOffset.x;
                delta.y = parentOffset.y - childOffset.y;
                delta.z = parentOffset.z - childOffset.z;
                local.translation.x = local.translation.x + delta.x;
                local.translation.y = local.translation.y + delta.y;
                local.translation.z = local.translation.z + delta.z;
            }
            else if (joint->Type == JOINT_TYPE_REV)
            {
                // The parameter is the angle around Axis.
                float angle;
                engine->GetJointParams(child, 0, &angle);

                float const halfAngle = angle * 0.5f;
                float const sinHalf = X87SinF(halfAngle);
                double const axisLength = sqrt((double)joint->Axis.x * joint->Axis.x +
                                               (double)joint->Axis.y * joint->Axis.y +
                                               (double)joint->Axis.z * joint->Axis.z);
                float const axisScale = (float)((double)sinHalf / axisLength);

                Quaternion rotation;
                rotation.w = X87CosF(halfAngle);
                rotation.x = joint->Axis.x * axisScale;
                rotation.y = joint->Axis.y * axisScale;
                rotation.z = joint->Axis.z * axisScale;

                Matrix const jointRotation = QuaternionToMatrix(rotation);
                local.rotation = MultiplyMatrices(local.rotation,
                                                  MultiplyMatrices(jointRotation, joint->Orient));

                Vector const childOffset = RotateVector(local.rotation, joint->ChildPos);
                Vector const parentOffset = RotateVector(parentRotation, joint->ParentPos);
                Vector delta;
                delta.x = parentOffset.x - childOffset.x;
                delta.y = parentOffset.y - childOffset.y;
                delta.z = parentOffset.z - childOffset.z;
                local.translation.x = local.translation.x + delta.x;
                local.translation.y = local.translation.y + delta.y;
                local.translation.z = local.translation.z + delta.z;
            }

            engine->SetInstanceMatrix(child, &local);

            // Writing the sphere back makes the engine compute the bounds again.
            float extent;
            Vector extentVector;
            engine->GetInstanceExtent(child, INSTANCE_EXTENT_SELF, &extent, &extentVector);
            engine->SetInstanceExtent(child, INSTANCE_EXTENT_SELF, extent, &extentVector);

            PhySys_UpdateJointedChildren(child, object);
        }
    }
}

// Retail: 0x062802d0
PhyArch::Part const* __cdecl PhyArch::GetDefaultPart()
{
    if (s_DefaultPartStorage.Surface == nullptr)
    {
        IVP_SurfaceBuilder_Ledge_Soup soup;
        IVP_U_Vector<IVP_U_Float_Point> points;

        // A pyramid with its tip at z = -0.5.
        IVP_U_Float_Point pyramid[5] = {
            { -0.5f, -0.5f,  0.5f, 0.0f },
            {  0.5f, -0.5f,  0.5f, 0.0f },
            {  0.5f,  0.5f,  0.5f, 0.0f },
            { -0.5f,  0.5f,  0.5f, 0.0f },
            {  0.0f,  0.0f, -0.5f, 0.0f },
        };
        for (int index = 0; index < 5; ++index)
            points.Add(&pyramid[index]);

        IVP_Compact_Ledge* const hull = IVP_SurfaceBuilder_Pointsoup::convert_pointsoup_to_compact_ledge(&points);
        soup.InsertLedge(hull);
        s_DefaultPartStorage.Surface = static_cast<IVP_Compact_Surface*>(soup.Compile(nullptr));

        s_DefaultPartStorage.ExtentsMin = {-0.5f, -0.5f, -0.5f};
        s_DefaultPartStorage.ExtentsMax = {0.5f, 0.5f, 0.5f};
    }
    return &s_DefaultPartStorage;
}
