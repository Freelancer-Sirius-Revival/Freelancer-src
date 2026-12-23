// The helpers FLHook's compiled code calls that the pilot does not port yet. Each does nothing or
// fails with Error::UnknownError, and says once in the log that it is not ported yet. A stub goes
// when the file that holds the real helper joins the build.

#include "Global.hpp"
#include "DecompApi.hpp"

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
	cpp::result<const uint, Error> GetCash(const std::variant<uint, std::wstring>&)
	{
		NotPorted("Hk::Player::GetCash");
		return cpp::fail(Error::UnknownError);
	}

	cpp::result<void, Error> AddCash(const std::variant<uint, std::wstring>&, uint)
	{
		NotPorted("Hk::Player::AddCash");
		return cpp::fail(Error::UnknownError);
	}

	cpp::result<void, Error> RemoveCash(const std::variant<uint, std::wstring>&, uint)
	{
		NotPorted("Hk::Player::RemoveCash");
		return cpp::fail(Error::UnknownError);
	}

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

	cpp::result<std::vector<GroupMember>, Error> GetGroupMembers(const std::variant<uint, std::wstring>&)
	{
		NotPorted("Hk::Player::GetGroupMembers");
		return cpp::fail(Error::UnknownError);
	}

	cpp::result<const ShipId, Error> GetTarget(const std::variant<uint, std::wstring>&)
	{
		NotPorted("Hk::Player::GetTarget");
		return cpp::fail(Error::UnknownError);
	}

	cpp::result<ClientId, Error> GetTargetClientID(const std::variant<uint, std::wstring>&)
	{
		NotPorted("Hk::Player::GetTargetClientID");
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

// The admin commands of the console and of a socket.
void CCmds::ExecuteCommandString(const std::wstring&)
{
	Print("ERR admin commands not ported yet");
}
