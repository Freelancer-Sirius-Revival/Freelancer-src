// CSphereIntruderChecker lists the objects in a sphere. It makes a phantom for a moment.
//
// Declared in PhyCollisionStateManager.h.
//
// Retail: Common.dll, class SphereIntruderChecker.

#include "PhySysInternal.h"
#include "Common/PhyCollisionStateManager.h"

using namespace CmnPhySys;

// Retail: 0x06332470
CSphereIntruderChecker::CSphereIntruderChecker()
{
}

// Retail: 0x06332610
CSphereIntruderChecker::~CSphereIntruderChecker()
{
}

// Retail: 0x06332420
void CSphereIntruderChecker::Added(CObject* object)
{
    m_Intruders.push_back(object);
}

void CSphereIntruderChecker::Deleted(CObject* /*Object*/)
{
}

// Switching the phantom on calls Added for each object inside.
// Retail: 0x06332660
void CSphereIntruderChecker::CheckSphere(StarSystemID systemID, Vector const& center, float radius,
                                         std::list<CObject*>& out)
{
    m_Intruders.clear();

    PhySys::PhantomParms parms;
    memset(&parms, 0, sizeof(parms));
    parms.SystemID = systemID;
    parms.PhysicalUnmoveable = 0;
    parms.ResolveCompoundMindists = 0;
    parms.Name[0] = '\0';
    parms.Position = center;
    MatrixSetIdentity(parms.Orientation);
    parms.Listener = this;

    PhySys::CPhantom* phantom = nullptr;
    PhySys::CreatePhantom(parms, radius, phantom);
    PhySys::SetCollisionStatePhantom(phantom, true);
    PhySys::DestroyPhantom(phantom);

    m_Intruders.unique();

    if (&out != &m_Intruders)
    {
        out = m_Intruders;
    }
}
