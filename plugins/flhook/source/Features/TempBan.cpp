#include "Global.hpp"
#include "Features/TempBan.hpp"
#include "Tools/Hk.hpp"

void TempBanManager::ClearFinishedTempBans()
{
	auto timeNow = Hk::Time::GetUnixMiliseconds();
	auto it = tempBanList.begin();
	while (it != tempBanList.end())
	{
		if ((*it).banEnd < timeNow)
		{
			it = tempBanList.erase(it);
		}
		else
		{
			it++;
		}
	}
}

void TempBanManager::AddTempBan(ClientId client, uint durationInMin, const std::wstring& banReason)
{
	if (!FLHookConfig::i()->general.tempBansEnabled)
		return;

	auto account = Hk::Client::GetAccountByClientID(client);
	const auto accId = Hk::Client::GetAccountID(account);
	if (accId.has_error())
		return;

	TempBanInfo banInfo;
	banInfo.banStart = Hk::Time::GetUnixMiliseconds();
	banInfo.banEnd = banInfo.banStart + (static_cast<mstime>(durationInMin) * 1000 * 60);
	banInfo.accountId = accId.value();

	if (!banReason.empty())
	{
		Hk::Player::KickReason(client, banReason);
	}
	else
	{
		Hk::Player::Kick(client);
	}
	
	tempBanList.push_back(banInfo);
}

void TempBanManager::AddTempBan(ClientId client, uint durationInMin)
{
	AddTempBan(client, durationInMin, L"");
}

bool TempBanManager::CheckIfTempBanned(ClientId client)
{
	if (!FLHookConfig::i()->general.tempBansEnabled)
		return false;

	CAccount* acc = Players.FindAccountFromClientID(client);
	const auto id = Hk::Client::GetAccountID(acc);
	if (id.has_error())
		return false;

	return std::ranges::any_of(tempBanList, [&id, timeNow = Hk::Time::GetUnixMiliseconds()](TempBanInfo const& ban) {
		return ban.accountId == id.value() && ban.banEnd >= timeNow;
	});
}