#include "Global.hpp"

std::wstring SetSizeToSmall(const std::wstring& wscDataFormat)
{
	return wscDataFormat.substr(0, 8) + L"90";
}

/**************************************************************************************************************
Send "Death: ..." chat-message
**************************************************************************************************************/

void SendDeathMessage(const std::wstring& msg, SystemId systemId, ClientId clientVictim, ClientId clientKiller)
{
	CallPluginsBefore(HookedCall::IEngine__SendDeathMessage, msg, systemId, clientVictim, clientKiller);

	// encode xml std::string(default and small)
	// non-sys
	std::wstring xmlMsg = L"<TRA data=\"" + FLHookConfig::i()->messages.msgStyle.deathMsgStyle + L"\" mask=\"-1\"/> <TEXT>";
	xmlMsg += XMLText(msg);
	xmlMsg += L"</TEXT>";

	char xmlBuf[0xFFFF];
	uint ret;
	if(Hk::Message::FMsgEncodeXML(xmlMsg, xmlBuf, sizeof(xmlBuf), ret).has_error())
		return;

	std::wstring styleSmall = SetSizeToSmall(FLHookConfig::i()->messages.msgStyle.deathMsgStyle);
	std::wstring xmlMsgSmall = std::wstring(L"<TRA data=\"") + styleSmall + L"\" mask=\"-1\"/> <TEXT>";
	xmlMsgSmall += XMLText(msg);
	xmlMsgSmall += L"</TEXT>";
	char bufSmall[0xFFFF];
	uint retSmall;
	if (Hk::Message::FMsgEncodeXML(xmlMsgSmall, bufSmall, sizeof(bufSmall), retSmall).has_error())
		return;

	// sys
	std::wstring xmlMsgSys = L"<TRA data=\"" + FLHookConfig::i()->messages.msgStyle.deathMsgStyleSys + L"\" mask=\"-1\"/> <TEXT>";
	xmlMsgSys += XMLText(msg);
	xmlMsgSys += L"</TEXT>";
	char bufSys[0xFFFF];
	uint retSys;
	if (Hk::Message::FMsgEncodeXML(xmlMsgSys, bufSys, sizeof(bufSys), retSys).has_error())
		return;

	std::wstring styleSmallSys = SetSizeToSmall(FLHookConfig::i()->messages.msgStyle.deathMsgStyleSys);
	std::wstring xmlMsgSmallSys = L"<TRA data=\"" + styleSmallSys + L"\" mask=\"-1\"/> <TEXT>";
	xmlMsgSmallSys += XMLText(msg);
	xmlMsgSmallSys += L"</TEXT>";
	char szBufSmallSys[0xFFFF];
	uint retSmallSys;
	if (Hk::Message::FMsgEncodeXML(xmlMsgSmallSys, szBufSmallSys, sizeof(szBufSmallSys), retSmallSys).has_error())
		return;

	// send
	// for all players
	PlayerData* playerData = nullptr;
	while ((playerData = Players.TraverseActive(playerData)))
	{
		const auto client = playerData->ClientID;
		StarSystemID clientSystemId = NO_SYSTEM_ID;
		pub::Player::GetSystem(client, clientSystemId);

		char* sendXmlBuf;
		int sendXmlRet;
		char* sendXmlBufSys;
		int sendXmlSysRet;
		if (FLHookConfig::i()->userCommands.userCmdSetDieMsgSize && (ClientInfo[client].dieMsgSize == CS_SMALL))
		{
			sendXmlBuf = bufSmall;
			sendXmlRet = retSmall;
			sendXmlBufSys = szBufSmallSys;
			sendXmlSysRet = retSmallSys;
		}
		else
		{
			sendXmlBuf = xmlBuf;
			sendXmlRet = ret;
			sendXmlBufSys = bufSys;
			sendXmlSysRet = retSys;
		}

		if (!FLHookConfig::i()->userCommands.userCmdSetDieMsg)
		{ // /set diemsg disabled, thus send to all
			if (systemId == clientSystemId)
				Hk::Message::FMsgSendChat(client, sendXmlBufSys, sendXmlSysRet);
			else
				Hk::Message::FMsgSendChat(client, sendXmlBuf, sendXmlRet);
			continue;
		}

		if (ClientInfo[client].dieMsg == DIEMSG_NONE)
			continue;
		else if ((ClientInfo[client].dieMsg == DIEMSG_SYSTEM) && (systemId == clientSystemId))
			Hk::Message::FMsgSendChat(client, sendXmlBufSys, sendXmlSysRet);
		else if (
		    (ClientInfo[client].dieMsg == DIEMSG_SELF) &&
		    ((client == clientVictim) || (client == clientKiller)))
			Hk::Message::FMsgSendChat(client, sendXmlBufSys, sendXmlSysRet);
		else if (ClientInfo[client].dieMsg == DIEMSG_ALL)
		{
			if (systemId == clientSystemId)
				Hk::Message::FMsgSendChat(client, sendXmlBufSys, sendXmlSysRet);
			else
				Hk::Message::FMsgSendChat(client, sendXmlBuf, sendXmlRet);
		}
	}
}

/**************************************************************************************************************
Called when ship was destroyed
**************************************************************************************************************/

void IEngineHook::ShipDestroyed(DecompServerShipDestroyedArgs& args)
{
	// Decomp port: an empty list when no damage destroys the ship.
	const DamageList noDamage;
	const DamageList* dmgList = args.Damage ? static_cast<const DamageList*>(args.Damage) : &noDamage;
	const ShipId ship = (WorldObjectID)args.ObjectID;
	const uint kill = args.Kind;
	CallPluginsBefore(HookedCall::IEngine__ShipDestroyed, dmgList, ship, kill);

	TRY_HOOK
	{
		if (kill == 1)
		{
			const ClientId client = (GameClientID)args.ClientID;

			if (client != NO_CLIENT_ID)
			{ // a player was killed
				// Decomp port: FLHook's own message replaces the server's.
				args.HideDeathMessage = FLHookConfig::i()->messages.dieMsg;

				DamageList dmg = *dmgList;

				std::wstring eventStr;
				eventStr.reserve(256);
				eventStr = L"kill";

				StarSystemID systemId = NO_SYSTEM_ID;
				pub::Player::GetSystem(client, systemId);

				if (dmg.GetCause() == DamageCause::UNKNOWN)
					dmg = ClientInfo[client].dmgLast;

				DamageCause cause = dmg.GetCause();
				const auto clientKiller = Hk::Client::GetClientIdByShip(dmg.GetInflictorID());

				std::wstring victimName = ToWCharSafe(Players.GetActiveCharacterName(client));
				eventStr += L" victim=" + victimName;
				if (clientKiller.has_value())
				{
					std::wstring killType;
					switch (cause)
					{
						case DamageCause::COLLISION:
							killType = L"Collision";
							break;
						case DamageCause::GUN:
							killType = L"Gun";
							break;
						case DamageCause::MISSILE_TORPEDO:
							killType = L"Missile/Torpedo";
							break;
						case DamageCause::CRUISE_DISRUPTER:
						case DamageCause::DUMMY_DISRUPTER:
						case DamageCause::FUSE:
							killType = L"Cruise Disruptor";
							break;
						case DamageCause::MINE:
							killType = L"Mine";
							break;
						case DamageCause::ZONE_DAMAGE:
							killType = L"Suicide";
							break;
						default: 
							killType = L"Somehow";
							;
					}						

					std::wstring deathMessage;
					if (client == clientKiller.value() || cause == DamageCause::ZONE_DAMAGE)
					{
						eventStr += L" type=selfkill";
						deathMessage = ReplaceStr(FLHookConfig::i()->messages.msgStyle.deathMsgTextSelfKill, L"%victim", victimName);
					}
					else if (cause == DamageCause::PENDING)
					{
						eventStr += L" type=admin";
						deathMessage = ReplaceStr(FLHookConfig::i()->messages.msgStyle.deathMsgTextAdminKill, L"%victim", victimName);
					}
					else
					{
						eventStr += L" type=player";
						std::wstring wscKiller = ToWCharSafe(Players.GetActiveCharacterName(clientKiller.value()));
						eventStr += L" by=" + wscKiller;

						deathMessage = ReplaceStr(FLHookConfig::i()->messages.msgStyle.deathMsgTextPlayerKill, L"%victim", victimName);
						deathMessage = ReplaceStr(deathMessage, L"%killer", wscKiller);
					}

					deathMessage = ReplaceStr(deathMessage, L"%type", killType);
					if (FLHookConfig::i()->messages.dieMsg && deathMessage.length())
						SendDeathMessage(deathMessage, systemId, client, clientKiller.value());
					ProcessEvent(eventStr);
				}
				else if (dmg.GetInflictorID() != NO_OBJECT_ID)
				{
					std::wstring killType;
					switch (cause)
					{
						case DamageCause::COLLISION:
							killType = L"Collision";
							break;
						case DamageCause::GUN:
							break;
						case DamageCause::MISSILE_TORPEDO:
							killType = L"Missile/Torpedo";
							break;
						case DamageCause::CRUISE_DISRUPTER:
						case DamageCause::DUMMY_DISRUPTER:
						case DamageCause::FUSE:
							killType = L"Cruise Disruptor";
							break;
						case DamageCause::MINE:
							killType = L"Mine";
							break;
						default:
							killType = L"Gun";
					}			

					eventStr += L" type=npc";
					std::wstring deathMessage = ReplaceStr(FLHookConfig::i()->messages.msgStyle.deathMsgTextNPC, L"%victim", victimName);
					deathMessage = ReplaceStr(deathMessage, L"%type", killType);

					if (FLHookConfig::i()->messages.dieMsg && deathMessage.length())
						SendDeathMessage(deathMessage, systemId, client, NO_CLIENT_ID);
					ProcessEvent(eventStr);
				}
				else if (cause == DamageCause::ZONE_DAMAGE)
				{
					eventStr += L" type=suicide";

					if (std::wstring deathMessage = ReplaceStr(FLHookConfig::i()->messages.msgStyle.deathMsgTextSuicide, L"%victim", victimName);
					    FLHookConfig::i()->messages.dieMsg && !deathMessage.empty())
						SendDeathMessage(deathMessage, systemId, client, NO_CLIENT_ID);
					ProcessEvent(eventStr);
				}
				else if (cause == DamageCause::PENDING)
				{
					if (std::wstring deathMessage = ReplaceStr(FLHookConfig::i()->messages.msgStyle.deathMsgTextAdminKill, L"%victim", victimName);
					    FLHookConfig::i()->messages.dieMsg && deathMessage.length())
						SendDeathMessage(deathMessage, systemId, client, NO_CLIENT_ID);
				}
				else
				{
					std::wstring deathMessage = L"Death: " + victimName + L" has died";
					if (FLHookConfig::i()->messages.dieMsg && deathMessage.length())
						SendDeathMessage(deathMessage, systemId, client, NO_CLIENT_ID);
				}

				ClientInfo[client].shipOld = ClientInfo[client].ship;
				ClientInfo[client].ship = NO_OBJECT_ID;
			}
		}
	}
	CATCH_HOOK({})
}

/**************************************************************************************************************
Called when base was destroyed
**************************************************************************************************************/

void BaseDestroyed(WorldObjectID objectId, ClientId clientBy)
{
	CallPluginsBefore(HookedCall::IEngine__BaseDestroyed, objectId, clientBy);

	UniverseBaseID baseId = NO_BASE_ID;
	pub::SpaceObj::GetDockingTarget(objectId, baseId);
	const Universe::IBase* base = Universe::GetBase(baseId);
	const char* baseName = base ? base->GetNickname() : "";

	// Decomp port: basehash is the ID of the base and solarhash that of the object. They were swapped.
	ProcessEvent(std::format(
	    L"basedestroy basename={} basehash={} solarhash={} by={}", stows(baseName), (uint)baseId, (uint)objectId,
	    ToWCharSafe(Players.GetActiveCharacterName(clientBy))));
}
