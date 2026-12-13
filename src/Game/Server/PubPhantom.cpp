// The pub::Phantom exports (trigger volumes), the Server-side phantom record, and the pump that
// turns phantom enter and exit callbacks into controller events.
//
// Retail: Server.dll, namespace pub::Phantom.

#include "Server/Pub.h"
#include "Server/Controller.h"
#include "Common/PathfindManager.h"
#include "Common/FLIDMaker.h"
#include "Common/Universe.h"
#include "Common/Archetype.h"
#include "Common/Reputation.h"
#include "Common/IObjInspectImpl.h"
#include "Common/IObjDB.h"
#include "Common/Csys.h"
#include "Common/Object.h"
#include "Server/PlayerData.h"
#include "Server/Exports.h"
#include "GF/BaseDB.h"
#include "Server/SpaceObjInfo.h"
#include "Common/PhySys.h"
#include "Space/SrvGameObject.h"
#include "Server/StarSystem.h"
#include "Common/CmnMisc.h"
#include "Common/NewCharDB.h"
#include "X86Math/X86Math.h"
#include "RPC/IClient.h"
#include "RPC/IClientArgs.h"
#include "SaveGame.h"
#include "Common/AsteroidSystem.h"
#include "ServerInternal.h"
#include <windows.h>
#include <new>
#include <cmath>
#include <cstring>
#include <map>
#include <stdexcept>
#include <vector>
#include <list>
#include <cwchar>

// ===========================================================================
// pub::Phantom exports and the Server-side phantom record.
//
// One CServerPhantom per phantom: a PhySys::CObjectCB handed to PhySys::CreatePhantom as
// the PhantomParms listener. The pub::Phantom handle is that record. Every live record sits
// on a global list. s_PhantomPumpBusy is set while Server_PumpPhantomEvents dispatches;
// every pub::Phantom export returns PUB_RESULT_BUSY while it is set.
// ===========================================================================
// Types and helpers local to this file.
namespace {

class CServerPhantom : public PhySys::CObjectCB
{
public:
    // A CSimple whose type bits share a bit with TypeMask has its id appended to Entered.
    void Added(CObject* obj) override;
    // The same test, onto Left.
    void Deleted(CObject* obj) override;

    // PhySys::CreatePhantom (box or sphere) storing the PhySys handle in PhyHandle.
    void CreatePhysics(PhySys::PhantomParms const& parms, Vector const& size)
    {
        PhySys::CreatePhantom(parms, size, PhyHandle);
    }
    void CreatePhysics(PhySys::PhantomParms const& parms, float radius)
    {
        PhySys::CreatePhantom(parms, radius, PhyHandle);
    }


    std::list<unsigned int> Entered;
    std::list<unsigned int> Left;
    unsigned int TypeMask = 0;
    void* PhyHandle = nullptr;
    unsigned int SystemID = 0;
private:
    // The implicit destructor frees Left, then Entered.
};

// Retail: 0x06cffed0
void CServerPhantom::Added(CObject* obj)
{
    if (obj == nullptr) return;
    if (!IsObjectClass(obj, CObject::CLASS_SIMPLE)) return;
    if ((static_cast<CSimple*>(obj)->GetType() & TypeMask) == 0) return;
    Entered.push_back(static_cast<CSimple*>(obj)->GetID());
}

// Retail: 0x06cfff30
void CServerPhantom::Deleted(CObject* obj)
{
    if (obj == nullptr) return;
    if (!IsObjectClass(obj, CObject::CLASS_SIMPLE)) return;
    if ((static_cast<CSimple*>(obj)->GetType() & TypeMask) == 0) return;
    Left.push_back(static_cast<CSimple*>(obj)->GetID());
}

std::list<CServerPhantom*> s_Phantoms;
bool s_PhantomPumpBusy = false;

// The linear search every export opens with.
std::list<CServerPhantom*>::iterator FindPhantom(void* handle)
{
    std::list<CServerPhantom*>::iterator it = s_Phantoms.begin();
    while (it != s_Phantoms.end() && *it != handle)
        ++it;
    return it;
}

} // namespace

// Called once per server physics tick. With the busy latch set, dispatches PHANTOM_ENTER /
// PHANTOM_EXIT with a PhantomMessage for every queued id, emptying both lists.
// Retail: 0x06cffdc0
void Server_PumpPhantomEvents()
{
    s_PhantomPumpBusy = true;
    for (std::list<CServerPhantom*>::iterator it = s_Phantoms.begin(); it != s_Phantoms.end(); ++it) {
        CServerPhantom* const phantom = *it;
        for (std::list<unsigned int>::const_iterator id = phantom->Entered.begin();
             id != phantom->Entered.end(); ++id) {
            pub::Controller::PhantomMessage event;
            event.ObjectID = *id;
            event.Phantom = phantom;
            event.SystemID = phantom->SystemID;
            Server_ControllerDispatch(0, pub::Controller::Message::PHANTOM_ENTER, &event);
        }
        phantom->Entered.clear();
        for (std::list<unsigned int>::const_iterator id = phantom->Left.begin();
             id != phantom->Left.end(); ++id) {
            pub::Controller::PhantomMessage event;
            event.ObjectID = *id;
            event.Phantom = phantom;
            event.SystemID = phantom->SystemID;
            Server_ControllerDispatch(0, pub::Controller::Message::PHANTOM_EXIT, &event);
        }
        phantom->Left.clear();
    }
    s_PhantomPumpBusy = false;
}

namespace pub {

// pub::Phantom exports; the record, the global list and the event pump are above.
namespace Phantom {

// The box overload. Size components must be > 0 (NaN rejected). CreatePhantom's result is
// not tested. The original leaves some PhantomParms bytes unwritten; here they are zero.
// Retail: 0x06cfbe20
SERVER_API int __cdecl Create(unsigned int systemID, const Vector& size, const Vector& pos,
                              const Matrix& orient, unsigned int typeMask, void*& outHandle) {
    if (s_PhantomPumpBusy) return PUB_RESULT_BUSY;
    if (!(size.x > 0.0f)) return PUB_RESULT_INVALID_ARGUMENT;
    if (!(size.y > 0.0f)) return PUB_RESULT_INVALID_ARGUMENT;
    if (!(size.z > 0.0f)) return PUB_RESULT_INVALID_ARGUMENT;
    if ((systemID & FLIDMaker::ID_VALUE_MASK) == 0) return PUB_RESULT_INVALID_ARGUMENT;

    CServerPhantom* const phantom = new CServerPhantom();
    PhySys::PhantomParms parms;
    memset(&parms, 0, sizeof(parms));
    parms.SystemID = systemID;
    parms.PhysicalUnmoveable = 1;
    parms.ResolveCompoundMindists = 0;
    parms.Name[0] = 0;
    parms.Position = pos;
    parms.Orientation = orient;
    parms.Listener = phantom;
    phantom->TypeMask = typeMask;
    phantom->SystemID = systemID;
    phantom->CreatePhysics(parms, size);
    outHandle = phantom;
    s_Phantoms.push_back(phantom);
    return 0;
}

// The sphere overload. As the box version with an identity orientation; radius must be
// > 0 (NaN rejected).
// Retail: 0x06cfc020
SERVER_API int __cdecl Create(unsigned int systemID, float radius, const Vector& center,
                              unsigned int typeMask, void*& outHandle) {
    if (s_PhantomPumpBusy) return PUB_RESULT_BUSY;
    if (!(radius > 0.0f)) return PUB_RESULT_INVALID_ARGUMENT;
    if ((systemID & FLIDMaker::ID_VALUE_MASK) == 0) return PUB_RESULT_INVALID_ARGUMENT;

    CServerPhantom* const phantom = new CServerPhantom();
    PhySys::PhantomParms parms;
    memset(&parms, 0, sizeof(parms));
    parms.SystemID = systemID;
    parms.PhysicalUnmoveable = 1;
    parms.ResolveCompoundMindists = 0;
    parms.Name[0] = 0;
    parms.Position = center;
    MatrixSetIdentity(parms.Orientation);
    parms.Listener = phantom;
    phantom->TypeMask = typeMask;
    phantom->SystemID = systemID;
    phantom->CreatePhysics(parms, radius);
    outHandle = phantom;
    s_Phantoms.push_back(phantom);
    return 0;
}

// A handle not on the global list -> PUB_RESULT_NOT_FOUND.
// Retail: 0x06cfbcd0
SERVER_API int __cdecl Destroy(void* handle) {
    if (s_PhantomPumpBusy) return PUB_RESULT_BUSY;
    std::list<CServerPhantom*>::iterator it = FindPhantom(handle);
    if (it == s_Phantoms.end()) return PUB_RESULT_NOT_FOUND;
    PhySys::DestroyPhantom((*it)->PhyHandle);
    delete *it;
    s_Phantoms.erase(it);
    return 0;
}

// Toggles collision detection without removing the phantom or its queued events.
// Retail: 0x06cfbfd0
SERVER_API int __cdecl SetActive(void* handle, bool active) {
    if (s_PhantomPumpBusy) return PUB_RESULT_BUSY;
    std::list<CServerPhantom*>::iterator it = FindPhantom(handle);
    if (it == s_Phantoms.end()) return PUB_RESULT_NOT_FOUND;
    PhySys::SetCollisionStatePhantom((*it)->PhyHandle, active);
    return 0;
}

// A missing object is PUB_RESULT_NOT_FOUND, a missing handle -3. The CObject is taken under the
// CLASS_OBJECT test, not null-tested after.
// Retail: 0x06cfc1e0
SERVER_API int __cdecl Attach(const unsigned int& objID, void* handle) {
    if (s_PhantomPumpBusy) return PUB_RESULT_BUSY;
    CSrvGameObject* const obj = Server_LookupLiveObject(objID);
    if (obj == nullptr) return PUB_RESULT_NOT_FOUND;
    std::list<CServerPhantom*>::iterator it = FindPhantom(handle);
    if (it == s_Phantoms.end()) return -3;
    CObject* raw = obj->GetCObject();
    if (raw != nullptr && !IsObjectClass(raw, CObject::CLASS_OBJECT))
        raw = nullptr;
    if (PhySys::AttachPhantom(raw, (*it)->PhyHandle) != 0) return -1;
    return 0;
}

// Keeps the phantom registered and returns -1 if physics cannot detach it.
// Retail: 0x06cfc270
SERVER_API int __cdecl Detach(void* handle) {
    if (s_PhantomPumpBusy) return PUB_RESULT_BUSY;
    std::list<CServerPhantom*>::iterator it = FindPhantom(handle);
    if (it == s_Phantoms.end()) return PUB_RESULT_NOT_FOUND;
    if (PhySys::DetachPhantom((*it)->PhyHandle) != 0) return -1;
    return 0;
}

} // namespace Phantom

} // namespace pub
