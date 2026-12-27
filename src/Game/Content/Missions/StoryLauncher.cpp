// The "StoryLauncher" controller: starts the "Story" controller for a player.
//
// Retail: Content.dll.

#include "Core/ContentInternal.h"
#include "Core/StaticIDs.h"
#include "NPCs/NpcArchetypes.h"
#include "Server/Controller.h"

#include <new>

using pub::Controller::Message;
using pub::Controller::ReadMessage;

// Types and helpers local to this file.
namespace
{
    class CStoryLauncher : public IDLL
    {
    public:
        explicit CStoryLauncher(ContentControllerID controllerID);
        ~CStoryLauncher() override;

        void HandleMessage(pub::Controller::Message messageID, void const* messageParms) override;

    private:
        ContentControllerID m_ControllerID;
    };

    // Retail: 0x06ea6ff0
    CStoryLauncher::CStoryLauncher(ContentControllerID controllerID)
        : m_ControllerID(controllerID)
    {
        pub::Controller::SetHeartbeatInterval(m_ControllerID, pub::Controller::HEARTBEAT_OFF);
        LoadSpecificNpcs();
    }

    // Retail: 0x06ea7350
    CStoryLauncher::~CStoryLauncher()
    {
        ClearSpecificNpcs();
    }

    // Retail: 0x06ea6f50
    void CStoryLauncher::HandleMessage(pub::Controller::Message messageID, void const* messageParms)
    {
        if (messageID != Message::PLAYER_LOGIN)
            return;

        pub::Controller::CStoryCreateParms storyParms;
        storyParms.PlayerID = ReadMessage<Message::PLAYER_LOGIN>(messageParms);
        char modulePath[MAX_PATH];
        GetModuleFileNameA(g_ContentModule, modulePath, MAX_PATH);
        pub::Controller::Create(modulePath, "Story", &storyParms, pub::Controller::NORMAL);
    }
} // namespace

IDLL* CreateStoryLauncher(char const* /*Name*/, ContentControllerID controllerID, void const* /*Parms*/)
{
    return new (std::nothrow) CStoryLauncher(controllerID);
}
