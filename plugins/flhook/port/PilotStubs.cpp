// The helpers FLHook's compiled code calls that the pilot does not port yet. Each does nothing or
// fails with Error::UnknownError, and says once in the log that it is not ported yet. A stub goes
// when the file that holds the real helper joins the build.

#include "Global.hpp"
#include "DecompApi.hpp"
#include "Features/TempBan.hpp"

namespace
{
	void NotPorted(const char* name)
	{
		static std::set<std::string> s_Reported;
		if (s_Reported.insert(name).second)
		{
			DecompApi::Log(std::format("{} is not ported yet", name));
		}
	}
} // namespace

namespace Hk::Player
{
	cpp::result<void, Error> Kick(const std::variant<uint, std::wstring>&)
	{
		NotPorted("Hk::Player::Kick");
		return cpp::fail(Error::UnknownError);
	}

	cpp::result<void, Error> Ban(const std::variant<uint, std::wstring>&, bool)
	{
		NotPorted("Hk::Player::Ban");
		return cpp::fail(Error::UnknownError);
	}

	void SaveChar(ClientId)
	{
		NotPorted("Hk::Player::SaveChar");
	}
} // namespace Hk::Player

// The character files (characters part of the port).
namespace Hk::Player
{
	cpp::result<std::list<std::wstring>, Error> ReadCharFile(const std::variant<uint, std::wstring>&)
	{
		NotPorted("Hk::Player::ReadCharFile");
		return cpp::fail(Error::UnknownError);
	}

	cpp::result<void, Error> WriteCharFile(const std::variant<uint, std::wstring>&, std::wstring)
	{
		NotPorted("Hk::Player::WriteCharFile");
		return cpp::fail(Error::UnknownError);
	}
} // namespace Hk::Player

namespace Hk::Admin
{
	// The connect event and the cheater log name the player's address; the plugin interface has
	// no function for it yet.
	std::wstring GetPlayerIP(ClientId)
	{
		NotPorted("Hk::Admin::GetPlayerIP");
		return L"";
	}

	std::list<PlayerInfo> GetPlayers()
	{
		NotPorted("Hk::Admin::GetPlayers");
		return {};
	}
} // namespace Hk::Admin

namespace Hk::Ini
{
	void CharacterClearClientInfo(ClientId)
	{
	}
} // namespace Hk::Ini

// For the calls of a client: characters.
namespace Hk::Ini
{
	void CharacterSelect(CHARACTER_ID const, ClientId)
	{
		NotPorted("Hk::Ini::CharacterSelect");
	}
} // namespace Hk::Ini

// For the calls of a client: administration (Features/TempBan.cpp, Features/Timers.cpp).
bool TempBanManager::CheckIfTempBanned(ClientId)
{
	return false;
}

namespace
{
	CRITICAL_SECTION NewCriticalSection()
	{
		CRITICAL_SECTION section;
		InitializeCriticalSection(&section);
		return section;
	}
} // namespace
CRITICAL_SECTION csIPResolve = NewCriticalSection();
std::list<RESOLVE_IP> g_lstResolveIPs;

// The admin commands of the console and of a socket.
void CCmds::ExecuteCommandString(const std::wstring&)
{
	Print("ERR admin commands not ported yet");
}
