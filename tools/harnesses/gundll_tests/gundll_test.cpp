// Test of the XML reader, the messages and the key exchange of gundll.dll with broken input,
// without memory and with failing CryptoAPI calls.
//
// The program compiles the source files of src/Network/GunDll into itself. Each case prints its
// result and the order in which its blocks and keys are made and freed:
//   +1 +2 -2 -1    blocks 1 and 2 made, then freed
//   k+1 k-1        CryptoAPI key 1 made and destroyed
//   !              this allocation or CryptoAPI call was made to fail
//   left=<n>       blocks that nobody freed
// A case runs again with the first, second, ... allocation failing until none is left to fail.

#include <windows.h>
#include <wincrypt.h>

#include <malloc.h>
#include <new>
#include <stdio.h>
#include <string.h>

#include <functional>
#include <initializer_list>
#include <memory>
#include <string>
#include <utility>

// The watch over blocks, keys and CryptoAPI calls.
namespace
{
    constexpr int NEVER = -1;
    constexpr int MAX_BLOCKS = 4096;

    struct Watch
    {
        bool Active;
        int FailBlock;                   // the allocation that fails; NEVER for none
        int FailCrypto;                  // the CryptoAPI call that fails; NEVER for none
        int BlockCalls;
        int CryptoCalls;
        void* Blocks[MAX_BLOCKS];        // null after the release
        HCRYPTKEY Keys[MAX_BLOCKS];      // 0 after the release
        int KeyCount;
        char Trace[0x10000];
        size_t TraceLength;
    };

    Watch s_Watch;

    void TraceEvent(char const* const format, int const number)
    {
        s_Watch.TraceLength += (size_t)sprintf_s(s_Watch.Trace + s_Watch.TraceLength,
                                                 sizeof(s_Watch.Trace) - s_Watch.TraceLength, format, number);
    }

    void* WINAPI TestHeapAlloc(HANDLE const heap, DWORD const flags, SIZE_T const size)
    {
        if (!s_Watch.Active)
            return ::HeapAlloc(heap, flags, size);
        int const number = s_Watch.BlockCalls++;
        if (number == s_Watch.FailBlock || number >= MAX_BLOCKS)
        {
            TraceEvent(" !", 0);
            return nullptr;
        }
        void* const block = ::HeapAlloc(heap, flags, size);
        s_Watch.Blocks[number] = block;
        TraceEvent(" +%d", number + 1);
        return block;
    }

    BOOL WINAPI TestHeapFree(HANDLE const heap, DWORD const flags, void* const block)
    {
        for (int number = 0; number < s_Watch.BlockCalls && number < MAX_BLOCKS; ++number)
        {
            if (s_Watch.Blocks[number] != block)
                continue;
            s_Watch.Blocks[number] = nullptr;
            TraceEvent(" -%d", number + 1);
            break;
        }
        return ::HeapFree(heap, flags, block);
    }

    bool CryptoFails()
    {
        if (!s_Watch.Active || s_Watch.CryptoCalls++ != s_Watch.FailCrypto)
            return false;
        TraceEvent(" k!", 0);
        SetLastError((DWORD)NTE_FAIL);
        return true;
    }

    BOOL AddKey(BOOL const made, HCRYPTKEY const* const key)
    {
        if (made && s_Watch.Active && s_Watch.KeyCount < MAX_BLOCKS)
        {
            s_Watch.Keys[s_Watch.KeyCount++] = *key;
            TraceEvent(" k+%d", s_Watch.KeyCount);
        }
        return made;
    }

    // A provider without a container, so that the test leaves no key container behind.
    BOOL WINAPI TestCryptAcquireContextA(HCRYPTPROV* const provider, char const*, char const* const name,
                                         DWORD const type, DWORD)
    {
        return CryptoFails() ? FALSE : ::CryptAcquireContextA(provider, nullptr, name, type, CRYPT_VERIFYCONTEXT);
    }

    BOOL WINAPI TestCryptImportKey(HCRYPTPROV const provider, BYTE const* const data, DWORD const length,
                                   HCRYPTKEY const importKey, DWORD const flags, HCRYPTKEY* const key)
    {
        return CryptoFails() ? FALSE
                             : AddKey(::CryptImportKey(provider, data, length, importKey, flags, key), key);
    }

    BOOL WINAPI TestCryptGenRandom(HCRYPTPROV const provider, DWORD const length, BYTE* const data)
    {
        return CryptoFails() ? FALSE : ::CryptGenRandom(provider, length, data);
    }

    BOOL WINAPI TestCryptDeriveKey(HCRYPTPROV const provider, ALG_ID const algorithm, HCRYPTHASH const hash,
                                   DWORD const flags, HCRYPTKEY* const key)
    {
        return CryptoFails() ? FALSE : AddKey(::CryptDeriveKey(provider, algorithm, hash, flags, key), key);
    }

    BOOL WINAPI TestCryptExportKey(HCRYPTKEY const key, HCRYPTKEY const exportKey, DWORD const type,
                                   DWORD const flags, BYTE* const data, DWORD* const length)
    {
        return CryptoFails() ? FALSE : ::CryptExportKey(key, exportKey, type, flags, data, length);
    }

    BOOL WINAPI TestCryptEncrypt(HCRYPTKEY const key, HCRYPTHASH const hash, BOOL const final, DWORD const flags,
                                 BYTE* const data, DWORD* const length, DWORD const size)
    {
        return CryptoFails() ? FALSE : ::CryptEncrypt(key, hash, final, flags, data, length, size);
    }

    BOOL WINAPI TestCryptDestroyKey(HCRYPTKEY const key)
    {
        for (int number = 0; number < s_Watch.KeyCount; ++number)
        {
            if (s_Watch.Keys[number] != key)
                continue;
            s_Watch.Keys[number] = 0;
            TraceEvent(" k-%d", number + 1);
            break;
        }
        return ::CryptDestroyKey(key);
    }
} // namespace

// The two files with the calls that the test watches.
#undef CryptAcquireContext
#define HeapAlloc TestHeapAlloc
#define HeapFree TestHeapFree
#define CryptAcquireContextA TestCryptAcquireContextA
#define CryptImportKey TestCryptImportKey
#define CryptGenRandom TestCryptGenRandom
#define CryptDeriveKey TestCryptDeriveKey
#define CryptExportKey TestCryptExportKey
#define CryptEncrypt TestCryptEncrypt
#define CryptDestroyKey TestCryptDestroyKey
#include "GunMemory.cpp"
#include "Crypto.cpp"
#undef HeapAlloc
#undef HeapFree
#undef CryptAcquireContextA
#undef CryptImportKey
#undef CryptGenRandom
#undef CryptDeriveKey
#undef CryptExportKey
#undef CryptEncrypt
#undef CryptDestroyKey

#include "GunConnection.h"
#include "GunMessageFields.h"
#include "GunMessages.h"
#include "MessageFactory.h"
#include "NetGlue.h"
#include "Text.h"
#include "XMLDocument.h"
#include "XMLParser.h"

// In place of NetGlue.cpp: a sink that prints what the connection sends.
namespace
{
    HRESULT s_SendResult = S_OK;
    std::string s_Sent;
} // namespace

CNetSinkBase::CNetSinkBase()
{
    m_Glue = nullptr;
    m_Endpoint = nullptr;
    m_Transport = nullptr;
}

CNetSinkBase::~CNetSinkBase()
{
}

// Random values and encrypted texts differ in each run, so only the length of a Val is printed.
HRESULT __stdcall CNetSinkBase::Send(char const* const bytes, unsigned long const length)
{
    bool const wasActive = s_Watch.Active;
    s_Watch.Active = false;
    std::string text(bytes, length == 0 ? 0 : length - 1);
    for (size_t start = text.find("Val=\""); start != std::string::npos; start = text.find("Val=\"", start))
    {
        start += 5;
        size_t const end = text.find('"', start);
        text.replace(start, end - start, std::to_string(end - start));
    }
    s_Sent += text;
    s_Watch.Active = wasActive;
    return s_SendResult;
}

HRESULT __stdcall CNetSinkBase::Close()
{
    return S_OK;
}

HRESULT __stdcall CNetSinkBase::Pump()
{
    return S_OK;
}

CNetSink::CNetSink(CGunEventQueue* const queue)
{
    m_Queue = queue;
}

CNetSinkBase* CNetSink::Clone()
{
    return nullptr;
}

HRESULT __stdcall CNetSink::OnConnectResult(HRESULT)
{
    return S_OK;
}

HRESULT __stdcall CNetSink::OnReceive(char const*, unsigned long)
{
    return S_OK;
}

HRESULT __stdcall CNetSink::OnDisconnected(HRESULT)
{
    return S_OK;
}

HRESULT __stdcall CNetClientGlue::Create(GunComInit const*, char const*, unsigned long, GUID, CNetSinkBase*)
{
    return S_OK;
}

HRESULT GunPostTransportEvent(CGunEventQueue* const queue, unsigned long const kind, CNetSinkBase* const sink,
                              HRESULT const result)
{
    GunTransportEvent event = {kind, sink, result};
    Gun2::GUNQueueMessage const item =
        GunQueueItem(0, GUN_QUEUE_ITEM_TRANSPORT_EVENT, 0, sizeof(GunTransportEvent), &event);
    return queue->Post(&item);
}

// The cases.
namespace
{
    // A case returns its result as text.
    typedef std::function<std::string()> TestCase;

    std::string ResultText(HRESULT const result)
    {
        char text[16];
        sprintf_s(text, "%08lx", (unsigned long)result);
        return text;
    }

    std::string Narrow(std::wstring const& wide)
    {
        std::string text;
        for (wchar_t const character : wide)
            text += character < 0x80 ? (char)character : '?';
        return text;
    }

    void StartWatch(int const failBlock, int const failCrypto)
    {
        memset(&s_Watch, 0, sizeof(s_Watch));
        s_Watch.FailBlock = failBlock;
        s_Watch.FailCrypto = failCrypto;
        s_Watch.Active = true;
    }

    // Runs test once and gives its line. test ends the watch itself where it prints values.
    std::string RunOnce(TestCase const& test, int const failBlock, int const failCrypto)
    {
        StartWatch(failBlock, failCrypto);
        std::string line;
        try
        {
            line = test();
        }
        catch (std::bad_alloc const&)
        {
            line = "bad_alloc";
        }
        s_Watch.Active = false;
        int left = 0;
        for (int number = 0; number < s_Watch.BlockCalls && number < MAX_BLOCKS; ++number)
            left += s_Watch.Blocks[number] != nullptr ? 1 : 0;
        for (int number = 0; number < s_Watch.KeyCount; ++number)
            left += s_Watch.Keys[number] != 0 ? 1 : 0;
        return line + " left=" + std::to_string(left) + " :" + s_Watch.Trace;
    }

    void Run(char const* const name, TestCase const& test)
    {
        printf("%s\n    %s\n", name, RunOnce(test, NEVER, NEVER).c_str());
        int const blocks = s_Watch.BlockCalls;
        int const cryptoCalls = s_Watch.CryptoCalls;
        for (int number = 0; number < blocks; ++number)
            printf("    block %d: %s\n", number + 1, RunOnce(test, number, NEVER).c_str());
        for (int number = 0; number < cryptoCalls; ++number)
            printf("    crypto %d: %s\n", number + 1, RunOnce(test, NEVER, number).c_str());
    }

    // XML

    std::string ParseXML(std::wstring const& text, bool const takeText)
    {
        s_Watch.Active = false;
        size_t const size = (text.size() + 1) * sizeof(wchar_t);
        wchar_t* const buffer = static_cast<wchar_t*>(GunAlloc(size));
        memcpy(buffer, text.c_str(), size);
        s_Watch.Active = true;
        std::unique_ptr<CXMLDocument> document;
        int line = 0;
        int column = 0;
        HRESULT const result = GunXMLParse(buffer, (int)text.size() + 1, takeText, &document, &line, &column);
        s_Watch.Active = false;
        std::string shown = ResultText(result) + " " + std::to_string(line) + "," + std::to_string(column);
        if (document != nullptr)
        {
            std::wstring out;
            document->Serialize(out);
            shown += " " + Narrow(out);
        }
        document.reset();
        // The document owns the text only after a success with takeText.
        if (result < 0 || !takeText)
            GunFree(buffer);
        return shown;
    }

    void RunXML(char const* const name, std::wstring const& text)
    {
        Run((std::string("xml ") + name + ", copied").c_str(), [&] { return ParseXML(text, false); });
        Run((std::string("xml ") + name + ", taken").c_str(), [&] { return ParseXML(text, true); });
    }

    void RunXMLCases()
    {
        RunXML("good", L"<a x=\"1\" y=\"2 &amp; 3\"><b z=\"4\"/><c>text</c></a>");
        RunXML("no attributes", L"<a><b/></a>");
        RunXML("empty text", L"");
        RunXML("no element", L"text");
        RunXML("open element", L"<a x=\"1\"><b>");
        RunXML("wrong end tag", L"<a x=\"1\"></b>");
        RunXML("end tag without a name", L"<a x=\"1\"></>");
        RunXML("unknown entity", L"<a x=\"1\" y=\"&bad;\"/>");
        RunXML("unknown entity in the text", L"<a x=\"1\">&bad;</a>");
        RunXML("missing value", L"<a x=\"1\" y=/>");
        RunXML("missing quote", L"<a x=\"1/>");
        RunXML("long element name", L"<" + std::wstring(0x7f, L'n') + L" x=\"1\"/>");
        RunXML("long attribute name", L"<a x=\"1\" " + std::wstring(0x80, L'n') + L"=\"1\"/>");
        RunXML("attribute name outside ASCII", L"<a x=\"1\" \x4e00=\"2\"/>");
        std::wstring nested;
        for (int depth = 0; depth < 0x81; ++depth)
            nested += L"<a x=\"1\">";
        printf("xml too deep\n    %s\n", RunOnce([&] { return ParseXML(nested, true); }, NEVER, NEVER).c_str());
        std::wstring many = L"<a";
        for (int count = 0; count < 0x41; ++count)
            many += L" x=\"1\"";
        RunXML("too many attributes", many + L"/>");
    }

    // Messages

    std::string ParseMessage(char const* const text, bool const serialize)
    {
        CGunMessage* message = nullptr;
        HRESULT const result = GunParseMessage(text, (unsigned long)strlen(text) + 1, &message);
        s_Watch.Active = false;
        std::string shown = ResultText(result);
        if (message != nullptr)
        {
            // Written from the members, not from the document.
            std::wstring out;
            if (serialize)
                message->Serialize(out);
            shown += " " + Narrow(out);
            delete message;
        }
        return shown;
    }

    void RunMessage(char const* const name, char const* const text, bool const serialize = true)
    {
        Run((std::string("message ") + name).c_str(), [=] { return ParseMessage(text, serialize); });
    }

    void RunMessageCases()
    {
        RunMessage("ConInfo", "<ConInfo Cx=\"0x5\" Locale=\"7\" AppGuid=\"{g}\"><CdKey Val=\"bbbb\"/>"
                              "<Random Val=\"cccc\"/></ConInfo>");
        RunMessage("ConInfo, only Cx", "<ConInfo Cx=\"0x5\"/>");
        RunMessage("ConInfo without Cx", "<ConInfo Locale=\"7\"/>");
        RunMessage("ConInfo, bad Locale", "<ConInfo Cx=\"0x5\" Locale=\"x\"><CdKey Val=\"bbbb\"/></ConInfo>");
        RunMessage("ConInfo, bad CdKey", "<ConInfo Cx=\"0x5\"><CdKey Val=\"!!\"/><Random Val=\"cccc\"/></ConInfo>");
        RunMessage("ConInfo, CdKey without Val", "<ConInfo Cx=\"0x5\"><CdKey/></ConInfo>");
        RunMessage("ConInfo, bad Random", "<ConInfo Cx=\"0x5\"><CdKey Val=\"bbbb\"/><Random Val=\"!!\"/></ConInfo>");

        RunMessage("ConnectRes", "<ConnectRes Cx=\"0x5\" HR=\"0x0\" Random=\"9\"><RSAKey Val=\"bbbb\"/></ConnectRes>");
        RunMessage("ConnectRes, no key", "<ConnectRes Cx=\"0x5\" HR=\"0x80004005\"/>");
        RunMessage("ConnectRes without HR", "<ConnectRes Cx=\"0x5\"/>");
        RunMessage("ConnectRes, bad Random", "<ConnectRes Cx=\"0x5\" HR=\"0x0\" Random=\"x\"/>");
        RunMessage("ConnectRes, bad key", "<ConnectRes Cx=\"0x5\" HR=\"0x0\"><RSAKey Val=\"!!\"/></ConnectRes>");

        RunMessage("PageRes", "<PageRes Cx=\"0x5\" HR=\"0x0\" Vid=\"1\" VIdx=\"2\" VTotal=\"3\">"
                              "<Row A=\"a\" B=\"b\"/><Other/><Row/><Row A=\"c\"/></PageRes>");
        RunMessage("PageRes, no rows", "<PageRes Cx=\"0x5\" HR=\"0x0\"/>");
        RunMessage("PageRes, only other children", "<PageRes Cx=\"0x5\" HR=\"0x0\"><Other/></PageRes>");
        RunMessage("PageRes without Cx", "<PageRes HR=\"0x0\"><Row A=\"a\"/></PageRes>");
        RunMessage("PageRes, bad Vid", "<PageRes Cx=\"0x5\" HR=\"0x0\" Vid=\"x\"><Row A=\"a\"/><Row A=\"b\"/></PageRes>");
        RunMessage("PageRes, bad VIdx", "<PageRes Cx=\"0x5\" HR=\"0x0\" VIdx=\"x\"><Row A=\"a\"/></PageRes>");
        RunMessage("PageRes, bad VTotal", "<PageRes Cx=\"0x5\" HR=\"0x0\" VTotal=\"x\"><Row A=\"a\"/></PageRes>");

        RunMessage("HostData", "<HostData Cx=\"0x5\"><HostData><New><Item ItemId=\"1\" GName=\"n\"/></New><Mod/>"
                               "<Del><Item Num=\"4\"/><Other/><Item Num=\"-5\"/></Del></HostData></HostData>");
        RunMessage("HostData, no numbers", "<HostData Cx=\"0x5\"><HostData><New/><Mod/><Del/></HostData></HostData>");
        RunMessage("HostData, other children in Del",
                   "<HostData Cx=\"0x5\"><HostData><New/><Mod/><Del><Other/></Del></HostData></HostData>");
        // Parse takes the missing attribute for missing host data and succeeds. Serialize needs the
        // host data.
        RunMessage("HostData, no Num", "<HostData Cx=\"0x5\"><HostData><New/><Mod/><Del><Item Num=\"4\"/><Item/></Del>"
                                       "</HostData></HostData>", false);
        RunMessage("HostData, bad Num", "<HostData Cx=\"0x5\"><HostData><New/><Mod/><Del><Item Num=\"x\"/></Del>"
                                        "</HostData></HostData>");
    }

    std::string InitConInfo(unsigned char* const key, wchar_t const* const guid, unsigned char* const random)
    {
        GunBlob const keyBlob = {3, key};
        GunBlob const randomBlob = {4, random};
        CGunConInfoMsg message;
        HRESULT const result = message.Init(5, 7, key != nullptr ? &keyBlob : nullptr, guid,
                                            random != nullptr ? &randomBlob : nullptr);
        s_Watch.Active = false;
        std::wstring out;
        message.Serialize(out);
        return ResultText(result) + (message.IsReady() ? " ready " : " ") + Narrow(out);
    }

    void RunInitCases()
    {
        static unsigned char s_Key[] = {1, 2, 3};
        static unsigned char s_Random[] = {4, 5, 6, 7};
        Run("ConInfo Init", [] { return InitConInfo(s_Key, L"{g}", s_Random); });
        Run("ConInfo Init, nothing", [] { return InitConInfo(nullptr, nullptr, nullptr); });
    }

    // Host data

    // The properties of the dedicated server, then changes, then the answer that repeats the
    // connect. The server list gets these messages, so their bytes must stay the same.
    void RunHostSession()
    {
        CGunConnection* const connection = new CGunConnection;
        GUID const application = {1, 2, 3, {4, 5, 6, 7, 8, 9, 10, 11}};
        connection->Initialize(&application, L"11", 0, L"key name");
        connection->Connect("127.0.0.1", 1);
        s_SendResult = S_OK;
        auto const connect = [connection]
        {
            CGunConInfoResMsg message;
            message.Init(5, S_OK, 6);
            connection->OnConInfoRes(&message);
        };
        auto const show = [connection](char const* const name)
        {
            connection->DispatchQueue(nullptr);
            printf("host session, %s\n    %s\n", name, s_Sent.c_str());
            s_Sent.clear();
        };
        s_Sent.clear();
        connect();
        connection->CreateSession(L"First <Server> & \"co\"");
        connection->SetProperty(0, "GameOpts", L"2302:16:0:1:1:signature:12345");
        connection->SetProperty(0, "GameDesc", L"A description");
        show("registration");
        connection->SetProperty(0, "GameOpts", L"2302:32:0:1:1:signature:12345");
        connection->SetProperty(0, "GameDesc", L"Another description");
        connection->SetProperty(0, "Extra", L"1");
        connection->SetProperty(0, "GName", L"Second");
        show("changes");
        connect();
        show("no changes");
        connection->RequestPage(7, 1, 2, L"a & b", 5);
        show("page request");
        connection->Disconnect();
        connection->Connect("127.0.0.1", 1);
        connect();
        show("registration again");
        connection->Release();
    }

    std::unique_ptr<GunItemList> MakeItems(std::initializer_list<unsigned long> const ids, wchar_t const* const value)
    {
        std::unique_ptr<GunItemList> items(GunItemList::Create());
        for (unsigned long const id : ids)
        {
            std::unique_ptr<GunAttributeTable> item(GunAttributeTable::Create(id));
            item->SetAttribute("GName", L"same");
            item->SetAttribute("GameV", value);
            item->SetAttribute("NumP", value);
            item->SetAttribute(id < 8 ? "Low" : "High", value);
            items->Insert(std::move(item));
        }
        return items;
    }

    // Items 1 and 9 are in one bucket.
    std::string CompareItems()
    {
        s_Watch.Active = false;
        std::unique_ptr<GunItemList> const old = MakeItems({0, 1, 9, 2, 10}, L"old");
        std::unique_ptr<GunItemList> const current = MakeItems({0, 1, 9, 3, 11}, L"new");
        current->Find(0)->RemoveAttribute("NumP");
        s_Watch.Active = true;
        GunHostData data;
        HRESULT const result = data.Compute(old.get(), current.get());
        s_Watch.Active = false;
        std::wstring out;
        GunWriteHostData(out, "HostData", data);
        return ResultText(result) + " " + Narrow(out);
    }

    void RunHostDataCases()
    {
        RunHostSession();
        Run("host data, difference", CompareItems);
    }

    // Key exchange

    // The public key of a new RSA key pair.
    std::string MakePublicKey()
    {
        HCRYPTPROV provider = 0;
        HCRYPTKEY key = 0;
        BYTE data[0x400];
        DWORD length = sizeof(data);
        if (!CryptAcquireContextA(&provider, nullptr, MS_DEF_PROV_A, PROV_RSA_FULL, CRYPT_VERIFYCONTEXT) ||
            !CryptGenKey(provider, AT_KEYEXCHANGE, (512u << 16) | CRYPT_EXPORTABLE, &key) ||
            !CryptExportKey(key, 0, PUBLICKEYBLOB, 0, data, &length))
        {
            printf("no RSA key: %08lx\n", GetLastError());
            exit(2);
        }
        CryptDestroyKey(key);
        CryptReleaseContext(provider, 0);
        return std::string(reinterpret_cast<char*>(data), length);
    }

    struct Exchange
    {
        std::string Key;
        HRESULT Hr;
        bool Ready;
        HRESULT SendResult;
        int Count;                // exchanges behind each other; the watch covers the last one
    };

    std::string RunExchange(Exchange const& exchange)
    {
        int const failBlock = s_Watch.FailBlock;
        int const failCrypto = s_Watch.FailCrypto;
        s_Watch.Active = false;
        CGunConnection* const connection = new CGunConnection;
        GUID const application = {1, 2, 3, {4, 5, 6, 7, 8, 9, 10, 11}};
        connection->Initialize(&application, L"1", 9, L"key name");
        connection->Connect("127.0.0.1", 1);
        std::string keyBytes = exchange.Key;
        GunBlob const key = {(unsigned long)keyBytes.size(), reinterpret_cast<unsigned char*>(&keyBytes[0])};
        std::string shown;
        for (int number = 1; number <= exchange.Count; ++number)
        {
            CGunConnectResMsg message;
            if (exchange.Ready)
                message.Init(5, exchange.Hr, 6, &key);
            bool const last = number == exchange.Count;
            s_Sent.clear();
            s_SendResult = last ? exchange.SendResult : S_OK;
            // The watch stays on for the end of the connection, which frees the last key.
            if (last)
                StartWatch(failBlock, failCrypto);
            try
            {
                shown = ResultText(connection->OnConnectRes(&message));
            }
            catch (std::bad_alloc const&)
            {
                shown = "bad_alloc";
            }
            if (last)
                TraceEvent(" |", 0);
        }
        s_Watch.Active = false;
        IGunConnection::ConnectStatus status;
        connection->GetStatus(&status);
        shown += " status=" + std::to_string((int)status) + " error=" + ResultText(connection->GetLastError());
        shown += " sent=" + s_Sent;
        connection->Release();
        return shown;
    }

    void RunExchangeCase(char const* const name, Exchange const& exchange)
    {
        Run(name, [&] { return RunExchange(exchange); });
    }

    void RunExchangeCases()
    {
        std::string const key = MakePublicKey();
        RunExchangeCase("exchange", {key, S_OK, true, S_OK, 1});
        RunExchangeCase("exchange, second time", {key, S_OK, true, S_OK, 2});
        RunExchangeCase("exchange, message not ready", {key, S_OK, false, S_OK, 1});
        RunExchangeCase("exchange, refused", {key, E_FAIL, true, S_OK, 1});
        RunExchangeCase("exchange, broken key", {"broken", S_OK, true, S_OK, 1});
        RunExchangeCase("exchange, send fails", {key, S_OK, true, E_FAIL, 1});
        RunExchangeCase("exchange, second send fails", {key, S_OK, true, E_FAIL, 2});
    }

    // The end of a connection

    // ConInfoRes queues a ConnectEv that nothing reads.
    std::string EndWithMessage()
    {
        s_Watch.Active = false;
        CGunConnection* const connection = new CGunConnection;
        GUID const application = {1, 2, 3, {4, 5, 6, 7, 8, 9, 10, 11}};
        connection->Initialize(&application, L"1", 9, L"key name");
        CGunConInfoResMsg message;
        message.Init(5, S_OK, 6);
        s_Watch.Active = true;
        std::string const shown = ResultText(connection->OnConInfoRes(&message));
        TraceEvent(" |", 0);
        connection->Release();
        s_Watch.Active = false;
        return shown;
    }

    void RunEndCases()
    {
        Run("end with a message in the queue", EndWithMessage);
    }
} // namespace

int main()
{
    // The runner shows the last lines after a crash.
    setvbuf(stdout, nullptr, _IONBF, 0);
    // The first table makes the pool of all tables. It stays for the whole test, because a table
    // without the pool is not usable.
    GunItemList* const list = GunItemList::Create();
    RunXMLCases();
    RunMessageCases();
    RunInitCases();
    RunHostDataCases();
    RunExchangeCases();
    RunEndCases();
    delete list;
    return 0;
}
