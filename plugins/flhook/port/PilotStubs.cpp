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

// Players, cargo, market and movement.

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

	cpp::result<void, Error> AdjustCash(const std::variant<uint, std::wstring>&, int)
	{
		NotPorted("Hk::Player::AdjustCash");
		return cpp::fail(Error::UnknownError);
	}

	cpp::result<void, Error> Beam(const std::variant<uint, std::wstring>&, const std::variant<uint, std::wstring>&)
	{
		NotPorted("Hk::Player::Beam");
		return cpp::fail(Error::UnknownError);
	}

	cpp::result<const std::list<CARGO_INFO>, Error> EnumCargo(const std::variant<uint, std::wstring>&, int&)
	{
		NotPorted("Hk::Player::EnumCargo");
		return cpp::fail(Error::UnknownError);
	}

	cpp::result<void, Error> RemoveCargo(const std::variant<uint, std::wstring>&, ushort, int)
	{
		NotPorted("Hk::Player::RemoveCargo");
		return cpp::fail(Error::UnknownError);
	}

	cpp::result<void, Error> AddCargo(const std::variant<uint, std::wstring>&, const std::wstring&, int, bool)
	{
		NotPorted("Hk::Player::AddCargo");
		return cpp::fail(Error::UnknownError);
	}

	cpp::result<void, Error> Kill(const std::variant<uint, std::wstring>&)
	{
		NotPorted("Hk::Player::Kill");
		return cpp::fail(Error::UnknownError);
	}

	cpp::result<void, Error> ResetRep(const std::variant<uint, std::wstring>&)
	{
		NotPorted("Hk::Player::ResetRep");
		return cpp::fail(Error::UnknownError);
	}

	cpp::result<void, Error> SetRep(const std::variant<uint, std::wstring>&, const std::wstring&, float)
	{
		NotPorted("Hk::Player::SetRep");
		return cpp::fail(Error::UnknownError);
	}

	cpp::result<float, Error> GetRep(const std::variant<uint, std::wstring>&, const std::variant<uint, std::wstring>&)
	{
		NotPorted("Hk::Player::GetRep");
		return cpp::fail(Error::UnknownError);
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

	void RelocateClient(ClientId, Vector, const Matrix&)
	{
		NotPorted("Hk::Player::RelocateClient");
	}
} // namespace Hk::Player

namespace Hk::Solar
{
	cpp::result<Universe::IBase*, Error> GetBaseByWildcard(const std::wstring&)
	{
		NotPorted("Hk::Solar::GetBaseByWildcard");
		return cpp::fail(Error::UnknownError);
	}
} // namespace Hk::Solar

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
