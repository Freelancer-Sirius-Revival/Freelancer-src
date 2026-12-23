#include "CInGame.h"


///////////////////////////////////////////////////////////////////////////////////////////////////////////////

void CInGame::DoPrint(const std::string& text)
{
	// Decomp port: one chat line for each line of the text.
	std::wstringstream lines(stows(text));
	std::wstring line;
	while (std::getline(lines, line))
	{
		if (line.empty())
			continue;
		std::wstring wscXML = std::wstring(L"<TRA data=\"" + FLHookConfig::i()->messages.msgStyle.adminCmdStyle + L"\" mask=\"-1\"/><TEXT>") +
		    XMLText(line) + L"</TEXT>";
		Hk::Message::FMsg(this->client, wscXML);
	}
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////

void CInGame::ReadRights(const std::string& scAdminFile)
{
	rights = RIGHT_NOTHING;
	std::string scRights = IniGetS(scAdminFile, "admin", "rights", "");

	SetRightsByString(scRights);
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////

std::wstring CInGame::GetAdminName()
{
	return wscAdminName;
}
