// The listener of the physics steps (PSI).

#pragma once

class IVP_Environment;

struct IVP_Event_PSI
{
    IVP_Environment* environment;
};

// An element of IVP_Environment::psi_listeners. The original has no implementation, so only the two
// called methods are declared. CRemotePhysicsController uses it.
class IVP_Listener_PSI
{
public:
    // At the start of a step, before the controllers.
    virtual void event_PSI(IVP_Event_PSI* Event) = 0;
    // ~IVP_Environment calls it on every element, last to first.
    virtual void environment_will_be_deleted(IVP_Environment* Environment) = 0;
};
