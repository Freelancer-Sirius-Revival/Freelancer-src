#include "Global.hpp"
#include "DecompApi.hpp"

/**************************************************************************************************************
called when chat-text is being sent to a player, we reformat it(/set chatfont)
**************************************************************************************************************/

#define HAS_FLAG(a, b) ((a).wscFlags.find(b) != -1)

// Decomp port: the CHAT_DELIVER hook of the decomp's plugin interface. Returns true when the server
// is not to send the message (FLHook dropped it or sent it reformatted itself).
bool IChatHook::Deliver(const DecompServerChatDeliverArgs& args)
{
	uint client = args.Target;
	uint clientTo = args.Partner;
	uint size = args.DataSize;
	void* rdl = const_cast<void*>(args.Data);
	// Decomp port: a plugin can drop the message.
	if (CallPluginsBefore(HookedCall::IChat__SendChat, client, clientTo, size, rdl))
		return true;

	TRY_HOOK
	{
		if (IServerImplHook::chatData->inSubmitChat && args.IsRdl && (clientTo != 0x10004))
		{
			const std::wstring buffer = DecompApi::RdlToText(rdl, size);

			const std::wstring sender = IServerImplHook::chatData->characterName;
			// Decomp port: only the sender's own line ("<name>: <text>") is reformatted or ignored; other
			// messages sent while the line is handled, such as the server's answers to its commands, pass.
			const std::wstring prefix = sender + L": ";
			if (sender.empty() || buffer.compare(0, prefix.length(), prefix) != 0)
				return false;
			const std::wstring text = buffer.substr(prefix.length());

			if (FLHookConfig::i()->userCommands.userCmdIgnore && ((clientTo & 0xFFFF) != 0))
			{ // check ignores
				for (const auto& ci : ClientInfo[client].lstIgnore)
				{
					if (HAS_FLAG(ci, L"p") && (clientTo & 0x10000))
						continue; // no privchat
					else if (!HAS_FLAG(ci, L"i") && !(ToLower(sender).compare(ToLower(ci.character))))
						return true; // ignored
					else if (HAS_FLAG(ci, L"i") && (ToLower(sender).find(ToLower(ci.character)) != -1))
						return true; // ignored
				}
			}

			uchar format = 0x00;
			if (FLHookConfig::i()->userCommands.userCmdSetChatFont)
			{
				// adjust chat size
				switch (ClientInfo[client].chatSize)
				{
					case CS_SMALL:
						format = 0x90;
						break;

					case CS_BIG:
						format = 0x10;
						break;

					default:
						format = 0x00;
						break;
				}

				// adjust chat style
				switch (ClientInfo[client].chatStyle)
				{
					case CST_BOLD:
						format += 0x01;
						break;

					case CST_ITALIC:
						format += 0x02;
						break;

					case CST_UNDERLINE:
						format += 0x04;
						break;

					default:
						format += 0x00;
						break;
				}
			}

			wchar_t formatBuf[8];
			swprintf_s(formatBuf, L"%02X", (long)format);
			std::wstring traDataFormat = formatBuf;
			std::wstring traDataColor;
			std::wstring traDataSenderColor = L"FFFFFF";
			if (CoreGlobals::c()->messagePrivate)
			{
				traDataColor = L"19BD3A"; // pm chat color
			}
			else if (CoreGlobals::c()->messageSystem)
			{
				traDataSenderColor = L"00FF00";
				traDataColor = L"E6C684"; // system chat color
			}
			else if (CoreGlobals::c()->messageUniverse)
			{
				traDataSenderColor = L"00FF00";
				traDataColor = L"FFFFFF"; // universe chat color
			}
			else if (clientTo == 0x10000)
				traDataColor = L"FFFFFF"; // universe chat color
			else if (clientTo == 0)
				traDataColor = L"FFFFFF"; // console
			else if (clientTo == 0x10003)
				traDataColor = L"FF7BFF"; // group chat
			else if (clientTo == 0x10002)
				traDataColor = L"FF8F40"; // local chat color
			else if (clientTo & 0x10000)
				traDataColor = L"E6C684"; // system chat color
			else
				traDataColor = L"19BD3A"; // pm chat color

			std::wstringstream wos;
			wos << L"<TRA data=\"0x" << traDataSenderColor + traDataFormat << L"\" mask=\"-1\"/><TEXT>"
			    << XMLText(sender) << L": </TEXT>" << L"<TRA data =\"0x" << traDataColor + traDataFormat
			    << L"\" mask=\"-1\"/>" << "<TEXT>" << XMLText(text) + L"</TEXT>";

			Hk::Message::FMsg(client, wos.str());
			return true;
		}
	}
	CATCH_HOOK({})
	return false;
}
