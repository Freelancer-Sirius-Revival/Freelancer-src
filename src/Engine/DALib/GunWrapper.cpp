// COM wrapper around the external gundll.dll connection object (IGunConnection): loads the
// DLL, connects to a server name and port with a cd-key, and passes its messages on.
//
// Class CGunWrapper is declared in Net.h. The destructor releases the gundll objects and frees
// the DLL on the calling thread.
//
// Retail: DALib.dll, class CGunWrapper.

#include "DALib/Net.h"

#include <stdlib.h>
#include <string.h>

// Types and helpers local to this file.
namespace
{
    // gundll.dll's class id and interface ids.
    const GUID CLSID_GUN_CONNECTION = {0x76633332, 0x52a2, 0x4460, {0xb0, 0x89, 0x35, 0x41, 0xa8, 0x44, 0x3c, 0x9a}};
    const GUID IID_GUN_CONNECTION = {0xeeeeee21, 0x85ea, 0x40f7, {0x81, 0x57, 0xcd, 0x07, 0xa1, 0x38, 0xb4, 0x9f}};
    const GUID IID_GUN_HOST = {0xeeeeee26, 0x85ea, 0x40f7, {0x81, 0x57, 0xcd, 0x07, 0xa1, 0x38, 0xb4, 0x9f}};
    const GUID IID_GUN_BROWSER = {0xeeeeee27, 0x85ea, 0x40f7, {0x81, 0x57, 0xcd, 0x07, 0xa1, 0x38, 0xb4, 0x9f}};
    // IID_IClassFactory, {00000001-0000-0000-C000-000000000046}.
    const GUID IID_CLASS_FACTORY = {0x00000001, 0x0000, 0x0000, {0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46}};

    // The cd-key used when the caller passes none.
    const wchar_t DEFAULT_CD_KEY[] = L"0";
    const wchar_t CD_KEY_NAME[] = L"CD-KEY";

    typedef HRESULT(__stdcall* DllGetClassObjectFn)(REFCLSID, REFIID, void**);

    // A failed reconnect waits this many milliseconds before the next attempt.
    constexpr unsigned long RECONNECT_DELAY_MS = 10000;
} // namespace

// Load the connection object and start connecting. Early failures leave a partially
// initialized wrapper for the destructor to release.
// Retail: 0x065c5840
CGunWrapper::CGunWrapper(const char* dllPath, GUID& guid, const char* serverNameIn, unsigned long portIn,
                         wchar_t* cdKey)
{
    m_Module = nullptr;
    m_Connection = nullptr;
    m_Host = nullptr;
    m_Browser = nullptr;
    Field_0x08 = 0;
    m_ServerName = _strdup(serverNameIn);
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
    // The factory stays unreleased when CreateInstance fails.
    if (factory->CreateInstance(nullptr, IID_GUN_CONNECTION, (void**)(&m_Connection)) != S_OK)
        return;
    factory->Release();

    if (m_Connection->Initialize(&guid, cdKey != nullptr ? cdKey : (wchar_t*)DEFAULT_CD_KEY, 0,
                               CD_KEY_NAME) != 0)
        return;
    // The caller's server name (not the _strdup copy). Connect reads the low 16 bits of the
    // port.
    m_Connection->Connect(serverNameIn, (unsigned short)portIn);
}

// Retail: 0x065c5b30
long __stdcall CGunWrapper::Read(Gun2::GUNQueueMessage* message)
{
    (void)message;
    return 0;
}

// Releases the host and browser interfaces, disconnects and releases the connection and frees
// gundll.dll, all on the calling thread; the connection's DirectPlay client closes at once
// (CGunDP8Client::Close). Nothing is released when the module exports no DllGetClassObject.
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
    m_Module = nullptr;
    m_Connection = nullptr;
    m_Host = nullptr;
    m_Browser = nullptr;

    if (m_ServerName != nullptr)
    {
        free(m_ServerName);
        m_ServerName = nullptr;
    }
    Field_0x08 = 0;
}

// Retail: 0x065c5b40
IGunConnection::ConnectStatus CGunWrapper::GetStatus()
{
    return m_Status;
}

// Acquire the host and browser on connection. A failed retry delays the next
// attempt by ten seconds.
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
    // Signed compares: only STATUS_DISCONNECTED and STATUS_FAILED reconnect.
    if (currentValue < IGunConnection::STATUS_CONNECTED || currentValue > IGunConnection::STATUS_FAILED)
        return;
    // Unsigned compare.
    if (timeGetTime() <= m_RetryTime)
        return;

    m_Connection->Connect(m_ServerName, (unsigned short)m_Port);
    m_Connection->GetStatus(&current);
    if ((int)current == IGunConnection::STATUS_FAILED)
        m_RetryTime = timeGetTime() + RECONNECT_DELAY_MS;
    else
        m_RetryTime = 0;
}

// Does nothing: the destructor releases on the calling thread, so there is no thread to wait
// for. Kept for its export.
// Retail: 0x065c57d0
void CGunWrapper::Shutdown()
{
}
