// fl_probe_flhook_characters.dll: a plugin of FLHook (plugins/flhook) that tests its functions for
// character files, accounts and mail (scenarios mp_flhook_character.ini, mp_flhook_accounts.ini and
// mp_flhook_mail.ini). The chat line /ct <test> runs a test; every check logs "ct <test>: <check> ok"
// or "... BROKEN". A test that disconnects the player runs in the next server frame.
//
// The runner builds it with FLHook's settings (build_test_plugin, chosen by the include of
// FLHook.hpp) and stages it as plugins/fl_probe_flhook_characters.dll.

#include <FLHook.hpp>
#include <plugin.h>
#include <Features/Mail.hpp>

#include <filesystem>
#include <fstream>
#include <functional>

#pragma comment(lib, "flhook_server.lib")
#pragma comment(lib, "Server.lib")
#pragma comment(lib, "Common.lib")

namespace
{
    ReturnCode s_ReturnCode = ReturnCode::Default;
    std::function<void()> s_NextFrame;

    const std::string TEXT_VALUE = "first, second; third = 3";
    const std::wstring OFFLINE_NAME = L"fl_probe_offline";
    const std::wstring RENAMED_OFFLINE = L"fl_probe_moved";
    const std::wstring RENAMED_ONLINE = L"fl_probe_renamed";
    const std::wstring CREATED_NAME = L"fl_probe_created";
    const std::wstring FREE_NAME = L"fl_probe_free";

    void Check(const char* test, const std::string& what, bool passed)
    {
        Console::ConInfo(std::format("ct {}: {} {}", test, what, passed ? "ok" : "BROKEN"));
    }

    std::filesystem::path CharacterPath(const CAccount* account, const std::wstring& name)
    {
        return std::filesystem::path(CoreGlobals::c()->accPath) / Hk::Client::GetAccountDirName(account) /
               (Hk::Client::GetCharFileName(name, true).value() + L".fl");
    }

    std::string RawFile(const std::filesystem::path& path)
    {
        std::ifstream file(path, std::ios::binary);
        return std::string((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    }

    int CountLines(const std::string& text, const std::string& start)
    {
        std::istringstream lines(text);
        std::string line;
        int count = 0;
        while (std::getline(lines, line))
        {
            line.erase(0, line.find_first_not_of(' '));
            count += line.starts_with(start) ? 1 : 0;
        }
        return count;
    }

    std::wstring ActiveName(ClientId client)
    {
        return Hk::Client::GetCharacterNameByID(client).value();
    }

    bool Saved(ClientId client)
    {
        const std::variant<GameClientID, std::wstring> player = client;
        return Hk::Player::SaveChar(player).has_value();
    }

    void CheckFile(const char* test, ClientId client, bool encoded)
    {
        const std::wstring name = ActiveName(client);
        const std::filesystem::path path = CharacterPath(Players.FindAccountFromClientID(client), name);
        const std::string raw = RawFile(path);
        Check(test, encoded ? "file is encoded" : "file is plain text", raw.starts_with("FLS1") == encoded && !raw.empty());
        Check(test, "IsEncoded", Hk::Client::IsEncoded(path.string()) == encoded);

        const auto lines = Hk::Player::ReadCharFile(client);
        std::string text;
        if (lines.has_value())
        {
            for (const std::wstring& line : lines.value())
                text += wstos(line) + "\n";
        }
        Check(test, "one flhook section", CountLines(text, "[flhook]") == 1);
        Check(test, "one Player section", CountLines(text, "[Player]") == 1);
        Check(test, "one money line", CountLines(text, "money") == 1);
    }

    void SetValues(ClientId client)
    {
        Hk::Ini::SetCharacterIni(client, L"probe.text", stows(TEXT_VALUE));
        Hk::Ini::SetCharacterIni(client, L"probe.number", L"-42");
        Hk::Ini::SetCharacterIni(client, L"probe.flag", L"true");
        Hk::Ini::SetCharacterIni(client, L"probe.break", L"a\r\nmoney = 999999\n[Player]\x1A");
        Hk::Ini::SetCharacterIni(client, L"probe.long", std::wstring(3000, L'x'));
        Hk::Ini::SetCharacterIni(client, L" [Player]", L"x");
        Hk::Ini::SetCharacterIni(client, L"\n[Player]", L"x");
        Check("set", "saved", Saved(client));
        CheckFile("set", client, false);
        // Saved by the logout, not by this test.
        Hk::Ini::SetCharacterIni(client, L"probe.late", L"at logout");
    }

    void ReadValues(ClientId client)
    {
        Check("get", "text", wstos(Hk::Ini::GetCharacterIniString(client, L"probe.text")) == TEXT_VALUE);
        Check("get", "number", Hk::Ini::GetCharacterIniInt(client, L"probe.number") == -42);
        Check("get", "flag", Hk::Ini::GetCharacterIniBool(client, L"probe.flag"));
        Check("get", "line break", Hk::Ini::GetCharacterIniString(client, L"probe.break") == L"amoney = 999999[Player]");
        Check("get", "long value cut", Hk::Ini::GetCharacterIniString(client, L"probe.long").size() > 900);
        Check("get", "value of the logout", Hk::Ini::GetCharacterIniString(client, L"probe.late") == L"at logout");
        Check("get", "unknown key", Hk::Ini::GetCharacterIniString(client, L"probe.none").empty());
        CheckFile("get", client, false);
        Check("get", "saved again", Saved(client));
        CheckFile("get", client, false);
        Check("get", "money", Hk::Ini::GetFromPlayerFile(client, L"money").value_or(L"") == L"2000");
    }

    // The client's account is locked and unlocked, which ends its connection.
    void Disconnect(ClientId client)
    {
        CAccount* const account = Players.FindAccountFromClientID(client);
        Hk::Client::LockAccountAccess(account, true);
        Hk::Client::UnlockAccountAccess(account);
        Check("drop", "account free", account->ClientID == NO_CLIENT_ID && !account->Locked);
    }

    bool HasCharacter(const CAccount* account, const std::wstring& name)
    {
        for (const auto& character : account->Characters)
        {
            if (_wcsicmp(character.c_str(), name.c_str()) == 0)
                return Hk::Client::GetAccountByCharName(name).value_or(nullptr) == account &&
                       std::filesystem::is_regular_file(CharacterPath(account, name));
        }
        return false;
    }

    bool IsGone(const CAccount* account, const std::wstring& name)
    {
        return Hk::Client::GetAccountByCharName(name).has_error() && !std::filesystem::exists(CharacterPath(account, name));
    }

    std::string NameLine(const std::wstring& name)
    {
        return wstos(Hk::Ini::GetFromPlayerFile(name, L"name").value_or(L""));
    }

    std::string NameHex(const std::wstring& name)
    {
        char hex[0x100];
        WideToHex(name.c_str(), hex);
        return hex;
    }

    // A rename that fails: to a name in use, and to a name whose file exists already.
    void FailedRenames(const char* test, const std::variant<GameClientID, std::wstring>& player, const std::wstring& name)
    {
        CAccount* const account = Hk::Client::GetAccountByCharName(name).value();
        const std::string before = RawFile(CharacterPath(account, name));
        const size_t characters = account->Characters.size();
        // The rename disconnects a player, which saves the character.
        const bool offline = account->ClientID == NO_CLIENT_ID;

        const auto taken = Hk::Player::Rename(player, name, false);
        Check(test, "name in use refused", taken.has_error() && taken.error() == Error::AlreadyExists);
        const auto tooLong = Hk::Player::Rename(player, std::wstring(24, L'n'), false);
        Check(test, "long name refused", tooLong.has_error() && tooLong.error() == Error::CharacterNameTooLong);

        const std::filesystem::path blocker = CharacterPath(account, FREE_NAME);
        std::ofstream(blocker) << "blocker";
        Check(test, "failed rename reported", Hk::Player::Rename(name, FREE_NAME, false).has_error());
        Check(test, "failed rename keeps the character",
              HasCharacter(account, name) && account->Characters.size() == characters && NameLine(name) == NameHex(name));
        if (offline)
            Check(test, "failed rename keeps the file", !before.empty() && RawFile(CharacterPath(account, name)) == before);
        Check(test, "failed rename leaves the other file", RawFile(blocker) == "blocker");
        std::filesystem::remove(blocker);
    }

    // Money, rank and ship value from the file of a character that nobody plays.
    void OfflineValues()
    {
        const std::wstring name = OFFLINE_NAME;
        const auto cash = [&name] { return Hk::Player::GetCash(name).value_or(UINT_MAX); };
        Check("offline", "cash", cash() == 2000);
        const uint value = Hk::Player::GetShipValue(name).value_or(0u);
        Check("offline", "ship value above the cash", value > 2000);
        Check("offline", "cash added", Hk::Player::AddCash(name, 500).has_value() && cash() == 2500);
        Check("offline", "ship value follows the cash", Hk::Player::GetShipValue(name).value_or(0u) == value + 500);
        Check("offline", "cash not below 0", Hk::Player::RemoveCash(name, 9999).has_value() && cash() == 0);
        Check("offline", "cash not above the limit", Hk::Player::AddCash(name, 2000000000).has_value() && cash() == 999999999);
        Check("offline", "rank", Hk::Player::GetRank(name).value_or(-1) == 1);
        Check("offline", "cash of an unknown character", Hk::Player::AddCash(std::wstring(L"nobody"), 1).has_error());
    }

    void OfflineAccount()
    {
        CAccount* const account = Hk::Client::GetAccountByCharName(OFFLINE_NAME).value_or(nullptr);
        Check("offline", "account found", account != nullptr);
        if (account == nullptr)
            return;

        Check("offline", "money", Hk::Ini::GetFromPlayerFile(OFFLINE_NAME, L"money").value_or(L"") == L"2000");
        OfflineValues();
        Check("offline", "money written", Hk::Ini::WriteToPlayerFile(OFFLINE_NAME, L"money", L"4321\nrank = 90").has_value());
        Check("offline", "money read", Hk::Ini::GetFromPlayerFile(OFFLINE_NAME, L"money").value_or(L"") == L"4321rank = 90");
        Hk::Ini::WriteToPlayerFile(OFFLINE_NAME, L"money", L"4321");
        Check("offline", "file is encoded", Hk::Client::IsEncoded(CharacterPath(account, OFFLINE_NAME).string()));
        Check("offline", "online time", Hk::Player::GetOnlineTime(OFFLINE_NAME).value_or(-1) >= 0);
        Check("offline", "no reserved slot", !Hk::Player::GetReservedSlot(OFFLINE_NAME).value_or(true));
        Hk::Player::SetReservedSlot(OFFLINE_NAME, true);
        Check("offline", "reserved slot", Hk::Player::GetReservedSlot(OFFLINE_NAME).value_or(false));
        Check("offline", "unknown character", Hk::Player::ReadCharFile(L"nobody").has_error());

        FailedRenames("offline", OFFLINE_NAME, OFFLINE_NAME);

        Check("offline", "renamed", Hk::Player::Rename(OFFLINE_NAME, RENAMED_OFFLINE, false).has_value());
        Check("offline", "old name gone", IsGone(account, OFFLINE_NAME));
        Check("offline", "new name in the list", HasCharacter(account, RENAMED_OFFLINE) && account->Characters.size() == 1);
        Check("offline", "new name in the file", NameLine(RENAMED_OFFLINE) == NameHex(RENAMED_OFFLINE));
        Check("offline", "money kept", Hk::Ini::GetFromPlayerFile(RENAMED_OFFLINE, L"money").value_or(L"") == L"4321");

        std::wstring created = CREATED_NAME;
        Check("offline", "character created", Hk::Player::NewCharacter(account, created).has_value());
        Check("offline", "created in the list", HasCharacter(account, CREATED_NAME) && account->Characters.size() == 2);
        Check("offline", "created name in the file", NameLine(CREATED_NAME) == NameHex(CREATED_NAME));
        Check("offline", "second creation refused", Hk::Player::NewCharacter(account, created).has_error());
        Hk::Player::DeleteCharacter(account, CREATED_NAME);
        Check("offline", "character deleted", IsGone(account, CREATED_NAME) && account->Characters.size() == 1);
    }

    void RenameOnline(ClientId client)
    {
        const std::wstring name = ActiveName(client);
        CAccount* const account = Players.FindAccountFromClientID(client);
        FailedRenames("online", client, name);
        // The failed rename has disconnected the player.
        Check("online", "player disconnected", account->ClientID == NO_CLIENT_ID);
        Check("online", "renamed", Hk::Player::Rename(name, RENAMED_ONLINE, false).has_value());
        Check("online", "old name gone", IsGone(account, name));
        Check("online", "new name in the list", HasCharacter(account, RENAMED_ONLINE) && account->Characters.size() == 1);

        CAccount* const other = Hk::Client::GetAccountByCharName(RENAMED_OFFLINE).value_or(nullptr);
        Check("online", "moved to another account", Hk::Player::MoveToAccount(RENAMED_OFFLINE, account).has_value());
        Check("online", "in the new account", HasCharacter(account, RENAMED_OFFLINE) && account->Characters.size() == 2);
        Check("online", "not in the old account",
              other != nullptr && other->Characters.empty() && !std::filesystem::exists(CharacterPath(other, RENAMED_OFFLINE)));
        Check("online", "moved character deleted", Hk::Player::Rename(RENAMED_OFFLINE, L"", true).has_value());
        Check("online", "deleted one gone", IsGone(account, RENAMED_OFFLINE) && account->Characters.size() == 1);
    }

    void AfterRename(ClientId client)
    {
        Check("renamed", "plays with the new name", ActiveName(client) == RENAMED_ONLINE);
        Check("renamed", "saved", Saved(client));
        CheckFile("renamed", client, true);
        CAccount* const account = Players.FindAccountFromClientID(client);
        s_NextFrame = [client, account]
        {
            Check("renamed", "renamed by client id", Hk::Player::Rename(client, FREE_NAME, false).has_value());
            Check("renamed", "old name gone", IsGone(account, RENAMED_ONLINE));
            Check("renamed", "new name in the list", HasCharacter(account, FREE_NAME) && account->Characters.size() == 1);
        };
    }

    void SendMail(ClientId client)
    {
        MailManager* const mail = MailManager::i();
        Check("mail", "none", mail->GetUnreadMail(client).value_or(-1) == 0);
        MailManager::MailItem item;
        item.subject = "First subject";
        item.author = "fl_probe";
        item.body = "Text of the first mail; it's here.";
        item.timestamp = 1000000000;
        Check("mail", "first sent", mail->SendNewMail(client, item).has_value());
        item.subject = "Second subject";
        item.timestamp = 1000000060;
        Check("mail", "second sent", mail->SendNewMail(ActiveName(client), item).has_value());
        item.body = std::string(256, 'x');
        Check("mail", "long text refused", mail->SendNewMail(client, item).has_error());
        item.body = "x";
        Check("mail", "unknown receiver refused", mail->SendNewMail(L"nobody", item).has_error());
        Check("mail", "two unread", mail->GetUnreadMail(client).value_or(-1) == 2);
        mail->SendMailNotification(client);
    }

    void CheckMail(ClientId client, int all, int unread)
    {
        MailManager* const mail = MailManager::i();
        const auto list = mail->GetMail(client, false, 1);
        Check("mail", std::format("{} mail", all), list.has_value() && list.value().size() == (size_t)all);
        Check("mail", std::format("{} unread", unread), mail->GetUnreadMail(client).value_or(-1) == unread);
    }

    void CleanMail(ClientId client)
    {
        MailManager* const mail = MailManager::i();
        MailManager::MailItem item;
        item.subject = "Third subject";
        item.author = "fl_probe";
        item.body = "x";
        const std::string name = wstos(ActiveName(client));
        mail->SendNewMail(client, item);
        mail->SendNewMail(OFFLINE_NAME, item);
        Check("mail", "name changed", mail->UpdateCharacterName(name, wstos(OFFLINE_NAME)).value_or(-1) == 1);
        Check("mail", "mail of the other name", mail->GetUnreadMail(OFFLINE_NAME).value_or(-1) == 2);
        mail->CleanUpOldMail();
        Check("mail", "clean-up keeps mail", mail->GetUnreadMail(OFFLINE_NAME).value_or(-1) == 2);
        Hk::Player::Rename(OFFLINE_NAME, RENAMED_OFFLINE, false);
        mail->CleanUpOldMail();
        Hk::Player::Rename(RENAMED_OFFLINE, OFFLINE_NAME, false);
        Check("mail", "clean-up deletes mail of unknown names", mail->GetUnreadMail(OFFLINE_NAME).value_or(-1) == 0);
    }

    void UserCmdTest(ClientId& client, const std::wstring& param)
    {
        const std::wstring test = GetParam(param, L' ', 0);
        const ClientId id = client;
        if (test == L"set")
            SetValues(id);
        else if (test == L"get")
            ReadValues(id);
        else if (test == L"drop")
            s_NextFrame = [id] { Disconnect(id); };
        else if (test == L"offline")
            OfflineAccount();
        else if (test == L"online")
            s_NextFrame = [id] { RenameOnline(id); };
        else if (test == L"renamed")
            AfterRename(id);
        else if (test == L"mail")
            SendMail(id);
        else if (test == L"count")
            CheckMail(id, ToInt(GetParam(param, L' ', 1)), ToInt(GetParam(param, L' ', 2)));
        else if (test == L"clean")
            CleanMail(id);
        PrintUserCmdText(client, L"ct done: " + param);
    }

    void Update()
    {
        if (s_NextFrame)
            std::exchange(s_NextFrame, nullptr)();
    }

    const std::vector s_Commands = {{CreateUserCommand(L"/ct", L"<test>", UserCmdTest, L"Tests of fl_probe.")}};
} // namespace

DefaultDllMain();

extern "C" EXPORT void ExportPluginInfo(PluginInfo* pi)
{
    pi->name("fl_probe characters");
    pi->shortName("fl_probe_characters");
    pi->mayUnload(true);
    pi->commands(&s_Commands);
    pi->returnCode(&s_ReturnCode);
    pi->versionMajor(PluginMajorVersion::VERSION_04);
    pi->versionMinor(PluginMinorVersion::VERSION_00);
    pi->emplaceHook(HookedCall::IServerImpl__Update, &Update);
}
