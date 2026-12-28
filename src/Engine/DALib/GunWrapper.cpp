// CGunWrapper (Net.h), the connection to the matchmaking service in gundll.dll: loads the DLL,
// connects to a server name and port with a cd-key, and reads its messages.
//
// Retail: DALib.dll, class CGunWrapper.

#include "DALib/Net.h"

#include <stdlib.h>
#include <string.h>

// Types and helpers local to this file.
namespace
{
    const GUID CLSID_GUN_CONNECTION = {0x76633332, 0x52a2, 0x4460, {0xb0, 0x89, 0x35, 0x41, 0xa8, 0x44, 0x3c, 0x9a}};
    const GUID IID_GUN_CONNECTION = {0xeeeeee21, 0x85ea, 0x40f7, {0x81, 0x57, 0xcd, 0x07, 0xa1, 0x38, 0xb4, 0x9f}};
    const GUID IID_GUN_HOST = {0xeeeeee26, 0x85ea, 0x40f7, {0x81, 0x57, 0xcd, 0x07, 0xa1, 0x38, 0xb4, 0x9f}};
    const GUID IID_GUN_BROWSER = {0xeeeeee27, 0x85ea, 0x40f7, {0x81, 0x57, 0xcd, 0x07, 0xa1, 0x38, 0xb4, 0x9f}};
    const GUID IID_CLASS_FACTORY = {0x00000001, 0x0000, 0x0000, {0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46}};

    const wchar_t DEFAULT_CD_KEY[] = L"0";
    const wchar_t CD_KEY_NAME[] = L"CD-KEY";

    typedef HRESULT(__stdcall* DllGetClassObjectFn)(REFCLSID, REFIID, void**);

    // Milliseconds between two connection attempts.
    constexpr unsigned long RECONNECT_DELAY_MS = 10000;
} // namespace

// Errors are not reported; GetStatus tells whether the connection is there.
// Retail: 0x065c5840
CGunWrapper::CGunWrapper(const char* dllPath, GUID const& guid, const char* serverNameIn, unsigned long portIn,
                         wchar_t const* cdKey)
{
    m_Connection = nullptr;
    m_Host = nullptr;
    m_Browser = nullptr;
    m_ServerName = serverNameIn;
    m_Port = portIn;
    m_Status = IGunConnection::STATUS_NONE;
    m_RetryTime = 0;

    m_Module = LoadLibraryA(dllPath);
    if (m_Module == nullptr)
        return;
    DllGetClassObjectFn getClassObject =
        (DllGetClassObjectFn)(GetProcAddress(m_Module, "DllGetClassObject"));
    if (getClassObject == nullptr)
        return;

    IClassFactory* factory = nullptr;
    if (getClassObject(CLSID_GUN_CONNECTION, IID_CLASS_FACTORY, (void**)(&factory)) != S_OK)
        return;
    const HRESULT created = factory->CreateInstance(nullptr, IID_GUN_CONNECTION, (void**)(&m_Connection));
    factory->Release();
    if (created != S_OK)
        return;

    if (m_Connection->Initialize(&guid, cdKey != nullptr ? cdKey : (wchar_t*)DEFAULT_CD_KEY, 0,
                               CD_KEY_NAME) != 0)
        return;
    m_Connection->Connect(serverNameIn, (unsigned short)portIn);
}

// Retail: 0x065c5b30
long __stdcall CGunWrapper::Read(Gun2::GUNQueueMessage const* /*message*/)
{
    return 0;
}

// Releases on the calling thread. At the exit of the process another thread would wait for the
// loader lock, and the process would not end.
// Retail: 0x065c5920
CGunWrapper::~CGunWrapper()
{
    if (m_Module != nullptr && GetProcAddress(m_Module, "DllGetClassObject") != nullptr)
    {
        if (m_Host != nullptr)
            m_Host->Release();
        if (m_Browser != nullptr)
            m_Browser->Release();
        if (m_Connection != nullptr)
        {
            m_Connection->Disconnect();
            m_Connection->Release();
        }
        FreeLibrary(m_Module);
    }
}

// Retail: 0x065c5b40
IGunConnection::ConnectStatus CGunWrapper::GetStatus() const
{
    return m_Status;
}

// Gets the host and browser interfaces once connected. A failed connection is tried again, after
// RECONNECT_DELAY_MS if the last attempt failed at once.
// Retail: 0x065c5b50
void CGunWrapper::Update()
{
    if (m_Connection == nullptr)
        return;
    IGunConnection::ConnectStatus current = IGunConnection::STATUS_NONE;
    m_Connection->GetStatus(&current);
    const int currentValue = (int)current;
    if (currentValue != IGunConnection::STATUS_FAILED && m_Status == current)
        return;
    m_Status = current;

    if (currentValue == IGunConnection::STATUS_CONNECTED)
    {
        if (m_Host == nullptr)
            m_Connection->QueryInterface(IID_GUN_HOST, (void**)(&m_Host));
        if (m_Browser == nullptr)
            m_Connection->QueryInterface(IID_GUN_BROWSER, (void**)(&m_Browser));
        return;
    }
    if (currentValue < IGunConnection::STATUS_CONNECTED || currentValue > IGunConnection::STATUS_FAILED)
        return;
    if (timeGetTime() <= m_RetryTime)
        return;

    m_Connection->Connect(m_ServerName.c_str(), (unsigned short)m_Port);
    m_Connection->GetStatus(&current);
    if ((int)current == IGunConnection::STATUS_FAILED)
        m_RetryTime = timeGetTime() + RECONNECT_DELAY_MS;
    else
        m_RetryTime = 0;
}

// Does nothing; kept for its export.
// Retail: 0x065c57d0
void CGunWrapper::Shutdown()
{
}
