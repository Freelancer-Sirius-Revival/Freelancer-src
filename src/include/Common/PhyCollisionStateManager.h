// CPhyCollisionStateManager, which switches the collisions of an object, and
// CSphereIntruderChecker, which lists the objects in a sphere.
//
// Retail: Common.dll, PhySys::PhyCollisionStateManager and SphereIntruderChecker.

#pragma once

#include "Exports.h"

#include "Common/PhySys.h"
#include "IVP/ivp_phantom.h"
#include "Common/CheapSet.h"
#include "Math/Math3D.h"

#include <list>

struct CObject;

class IVP_Mindist_Base;

namespace PhySys
{
    // An object with surfaces always has one, a ball only if it can collide.
#pragma warning(push)
#pragma warning(disable : 4275)
    // retail: PhyCollisionStateManager
    class COMMON_API CPhyCollisionStateManager : public IVP_Listener_Phantom
    {
    public:
        explicit CPhyCollisionStateManager(CObject* object);
        ~CPhyCollisionStateManager();

        void EnableCollisions(bool enable, bool immediate);  // retail: enable_collisions
        // Also true while a phantom prevents contact.
        bool GetDesiredCollisionState() const;  // retail: get_desired_collision_state
        bool GetActualCollisionState() const;  // retail: get_actual_collision_state
        void Update(float dt);  // retail: update
        // Adds the objects inside this one to out, with root the root of each. Returns the size of
        // out.
        // retail: get_intruding_cobjs
        int GetIntrudingCobjs(bool root, CheapSet<CObject*, std::less<CObject*>>& out);

        void mindist_entered_volume(IVP_Controller_Phantom* phantomCtrl, IVP_Mindist_Base* mindistBase) override;
        void mindist_left_volume(IVP_Controller_Phantom* phantomCtrl, IVP_Mindist_Base* mindistBase) override;
        void phantom_is_going_to_be_deleted_event(IVP_Controller_Phantom* phantomCtrl) override;

    protected:
        IVP_Real_Object* GetOtherObject(IVP_Mindist_Base* mindistBase);  // retail: get_other_object
        CObject* MindistToCobject(IVP_Mindist_Base* mindistBase);  // retail: mindist_to_cobject

    private:
        CObject* m_OwnerObject;
        unsigned m_IntruderCount;
        // In seconds, while something is inside.
        float m_IntruderTime;
        unsigned char m_CollisionType;  // PhantomPhysics of the archetype
    };
#pragma warning(pop)
}

class COMMON_API CSphereIntruderChecker : public PhySys::CObjectCB  // retail: SphereIntruderChecker
{
public:
    CSphereIntruderChecker();
    ~CSphereIntruderChecker();

    // retail: check_sphere
    void CheckSphere(StarSystemID systemID, Vector const& center, float radius, std::list<CObject*>& out);

protected:
    virtual void Added(CObject* object) override;  // retail: added
    virtual void Deleted(CObject* object) override;  // retail: deleted

private:
    std::list<CObject*> m_Intruders;
};
