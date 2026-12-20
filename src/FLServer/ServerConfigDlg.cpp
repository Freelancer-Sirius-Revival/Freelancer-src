// Implementation of the "Server Configuration" dialog: loads and saves FLServer.cfg and hands
// the settings to the app's ServerControl.
//
// The class is declared in ServerConfigDlg.h.
//
// Retail: FLServer.exe, class CServerConfigDlg.

#include "StdAfx.h"

#include <stdio.h>
#include <wchar.h>
#include <imm.h>

#include "ServerConfigDlg.h"
#include "FLServerApp.h"
#include "RichEditText.h"
#include "Decomp/MsvcrtCompat.h"
#include "Server/PlayerDB.h"
#include "Common/DecompExtended.h"

// Types and helpers local to this file.
namespace
{
	// ServerResources.dll string table.
	const UINT IDS_BAD_MAX_PLAYERS = 0xf006;   // "...That number must be between 1 and 128."
	const UINT IDS_NO_SERVER_NAME = 0xf007;    // "You must provide a name for your server."

	// The string of the dialog's legal notice ([FLServer] legal_notice_ids).
	int s_LegalNoticeIds = IDS_LEGAL_NOTICE;

	const DecompExtended::Key SERVER_CONFIG_KEYS[] = {
		DecompExtended::Int("FLServer", "legal_notice_ids", &s_LegalNoticeIds, IDS_LEGAL_NOTICE,
		                  DecompExtended::SIDE_SERVER, "string id",
		                  "Text of ServerResources.dll shown as the legal notice in FLServer's "
		                  "configuration dialog.")
			.Range(0.0, 65535.0),
	};

	DecompExtended::Registration s_ServerConfigKeysRegistration(SERVER_CONFIG_KEYS);

	// FLServer.cfg — written and read field by field in this order (binary, "wb" / "rb").
	// Version 2 files lack the trailing AllowPvp byte.
	enum ConfigVersion
	{
		CONFIG_VERSION_NO_PVP = 2,
		CONFIG_VERSION_PVP = 3,         // the one written
	};

	// The longest texts of the dialog, in characters.
	const int SERVER_NAME_CHARS = 0x20;
	const int DESCRIPTION_CHARS = 0x80;
	const int PASSWORD_CHARS = 0x10;

	struct ServerConfigFile
	{
		int Version;                   // 3 when written
		wchar_t ServerName[SERVER_NAME_CHARS + 1];
		wchar_t Description[DESCRIPTION_CHARS + 1];
		wchar_t Password[PASSWORD_CHARS + 1];
		bool AllowNewPlayers;         // 1 byte
		bool InternetAccessible;      // 1 byte
		int MaxPlayers;                // 4 bytes
		bool AllowPvp;                // 1 byte, version 3 only
	};

	const int MIN_SERVER_PLAYERS = 1;
	const int MAX_SERVER_PLAYERS = 128;
	// The digits of MAX_SERVER_PLAYERS.
	const int MAX_PLAYERS_DIGITS = 3;
	const char* const CONFIG_FILE_NAME = "FLServer.cfg";
} // namespace

CServerConfigDlg::CServerConfigDlg(CWnd* parent)
	: CDialog(IDD, parent)
{
	// The control pointers stay unset; OnInitDialog assigns them before anything reads them.
}

// Binds no controls.
// Retail: 0x00407040
void CServerConfigDlg::DoDataExchange(CDataExchange* dx)
{
	CDialog::DoDataExchange(dx);
}

// Overlay the saved settings on the defaults. With /C, opening the file triggers OnOK
// even if the file version is unknown.
// Retail: 0x004067f0
BOOL CServerConfigDlg::OnInitDialog()
{
	m_MaxPlayersSpin = GetDlgItem(CONTROL_MAX_PLAYERS_SPIN);
	m_MaxPlayersEdit = GetDlgItem(CONTROL_MAX_PLAYERS_EDIT);
	m_AllowNewPlayersCheck = GetDlgItem(CONTROL_ALLOW_NEW_PLAYERS);
	m_PvpCheck = GetDlgItem(CONTROL_ALLOW_PVP);
	m_InternetCheck = GetDlgItem(CONTROL_INTERNET_ACCESSIBLE);
	m_ServerNameEdit = GetDlgItem(CONTROL_SERVER_NAME);
	m_DescriptionEdit = GetDlgItem(CONTROL_DESCRIPTION);
	m_PasswordEdit = GetDlgItem(CONTROL_PASSWORD);
	m_LegalNotice = GetDlgItem(CONTROL_LEGAL_NOTICE);

	::SendMessage(m_MaxPlayersEdit->m_hWnd, EM_LIMITTEXT, MAX_PLAYERS_DIGITS, 0);
	::SendMessage(m_ServerNameEdit->m_hWnd, EM_EXLIMITTEXT, 0, SERVER_NAME_CHARS);
	::SendMessage(m_DescriptionEdit->m_hWnd, EM_EXLIMITTEXT, 0, DESCRIPTION_CHARS);
	::SendMessage(m_PasswordEdit->m_hWnd, EM_EXLIMITTEXT, 0, PASSWORD_CHARS);

	ServerConfigFile config = {};
	config.Version = CONFIG_VERSION_PVP;
	config.AllowPvp = false;
	config.AllowNewPlayers = true;
	config.InternetAccessible = true;
	config.MaxPlayers = DEFAULT_MAX_PLAYERS;

	char path[0x400] = "";
	g_Players.MakeLocalUserPath(path, CONFIG_FILE_NAME);
	FILE* file = fopen(path, "rb");
	if (file != nullptr)
	{
		fread(&config.Version, sizeof(config.Version), 1, file);
		if (config.Version == CONFIG_VERSION_NO_PVP || config.Version == CONFIG_VERSION_PVP)
		{
			fread(config.ServerName, sizeof(config.ServerName), 1, file);
			fread(config.Description, sizeof(config.Description), 1, file);
			fread(config.Password, sizeof(config.Password), 1, file);
			fread(&config.AllowNewPlayers, 1, 1, file);
			fread(&config.InternetAccessible, 1, 1, file);
			fread(&config.MaxPlayers, sizeof(config.MaxPlayers), 1, file);
			if (config.Version == CONFIG_VERSION_PVP)
			{
				fread(&config.AllowPvp, 1, 1, file);
			}
		}
		fclose(file);
	}

	::SendMessage(m_MaxPlayersSpin->m_hWnd, UDM_SETRANGE, 0, MAKELONG(MAX_SERVER_PLAYERS, MIN_SERVER_PLAYERS));
	::SendMessage(m_MaxPlayersSpin->m_hWnd, UDM_SETPOS, 0, (WORD)config.MaxPlayers);
	::SendMessage(m_AllowNewPlayersCheck->m_hWnd, BM_SETCHECK, (BYTE)config.AllowNewPlayers, 0);
	::SendMessage(m_InternetCheck->m_hWnd, BM_SETCHECK, (BYTE)config.InternetAccessible, 0);
	::SendMessage(m_PvpCheck->m_hWnd, BM_SETCHECK, (BYTE)config.AllowPvp, 0);
	SetRichEditText(m_ServerNameEdit->m_hWnd, config.ServerName);
	SetRichEditText(m_DescriptionEdit->m_hWnd, config.Description);
	SetRichEditText(m_PasswordEdit->m_hWnd, config.Password);
	ImmAssociateContext(m_PasswordEdit->m_hWnd, nullptr);

	{
		CString legalText;
		LoadStringChecked(legalText, (UINT)s_LegalNoticeIds);
		m_LegalNotice->SetWindowText(legalText);
	}

	// Command-line /C switch: with a saved configuration,
	// accept it without showing the dialog. The test is on the (already closed) FILE pointer.
	if (g_App->GetServerControl().AutoAcceptConfig && file != nullptr)
	{
		OnOK();
	}
	return TRUE;
}

// Apply valid settings before saving version 3. Failure to open the file still closes the dialog.
// Retail: 0x00406b70
void CServerConfigDlg::OnOK()
{
	ServerConfigFile config;
	config.Version = CONFIG_VERSION_PVP;

	char maxPlayersText[MAX_PLAYERS_DIGITS + 1];
	m_MaxPlayersEdit->GetWindowText(maxPlayersText, sizeof(maxPlayersText));
	config.MaxPlayers = MsvcrtAtoi(maxPlayersText);
	GetRichEditText(m_ServerNameEdit->m_hWnd, config.ServerName, sizeof(config.ServerName));
	GetRichEditText(m_DescriptionEdit->m_hWnd, config.Description, sizeof(config.Description));
	GetRichEditText(m_PasswordEdit->m_hWnd, config.Password, sizeof(config.Password));
	config.AllowNewPlayers = ::SendMessage(m_AllowNewPlayersCheck->m_hWnd, BM_GETCHECK, 0, 0) != 0;
	config.InternetAccessible = ::SendMessage(m_InternetCheck->m_hWnd, BM_GETCHECK, 0, 0) != 0;
	config.AllowPvp = ::SendMessage(m_PvpCheck->m_hWnd, BM_GETCHECK, 0, 0) != 0;

	if (config.MaxPlayers < MIN_SERVER_PLAYERS || config.MaxPlayers > MAX_SERVER_PLAYERS)
	{
		AfxMessageBox(IDS_BAD_MAX_PLAYERS, 0, (UINT)-1);
		::SendMessage(m_hWnd, WM_NEXTDLGCTL, (WPARAM)m_MaxPlayersEdit->m_hWnd, TRUE);
		return;
	}
	if (wcslen(config.ServerName) == 0)
	{
		AfxMessageBox(IDS_NO_SERVER_NAME, 0, (UINT)-1);
		::SendMessage(m_hWnd, WM_NEXTDLGCTL, (WPARAM)m_ServerNameEdit->m_hWnd, TRUE);
		return;
	}

	ServerControl& control = g_App->GetServerControl();
	control.SetMaxPlayers(config.MaxPlayers);
	control.SetServerDescription(config.Description);
	control.SetServerName(config.ServerName);
	control.SetAllowNewPlayers(config.AllowNewPlayers);    // StartupInfo byte
	control.ListServerReporting = config.InternetAccessible;
	control.ServerPassword.assign(config.Password, wcslen(config.Password));
	control.SetAllowPvp(config.AllowPvp);                  // StartupInfo byte

	g_Players.BuildLocalUserDir();
	char path[0x400] = "";
	g_Players.MakeLocalUserPath(path, CONFIG_FILE_NAME);
	FILE* file = fopen(path, "wb");
	if (file != nullptr)
	{
		fwrite(&config.Version, sizeof(config.Version), 1, file);
		fwrite(config.ServerName, sizeof(config.ServerName), 1, file);
		fwrite(config.Description, sizeof(config.Description), 1, file);
		fwrite(config.Password, sizeof(config.Password), 1, file);
		fwrite(&config.AllowNewPlayers, 1, 1, file);
		fwrite(&config.InternetAccessible, 1, 1, file);
		fwrite(&config.MaxPlayers, sizeof(config.MaxPlayers), 1, file);
		fwrite(&config.AllowPvp, 1, 1, file);
		fclose(file);
	}
	CDialog::OnOK();
}
