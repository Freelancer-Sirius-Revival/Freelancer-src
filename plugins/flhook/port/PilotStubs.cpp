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

// Characters.

namespace Hk::Player
{
	cpp::result<void, Error> SaveChar(const std::variant<uint, std::wstring>&)
	{
		NotPorted("Hk::Player::SaveChar");
		return cpp::fail(Error::UnknownError);
	}

	cpp::result<void, Error> Rename(const std::variant<uint, std::wstring>&, const std::wstring&, bool)
	{
		NotPorted("Hk::Player::Rename");
		return cpp::fail(Error::UnknownError);
	}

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

	void SaveChar(ClientId)
	{
		NotPorted("Hk::Player::SaveChar");
	}
} // namespace Hk::Player

namespace Hk::Ini
{
	void CharacterClearClientInfo(ClientId)
	{
	}
} // namespace Hk::Ini
