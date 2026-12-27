// The CryptoAPI wrappers of the handshake with the list server: import its RSA public key, derive
// the RC4 session key from two random values and wrap it with the server's key.
//
// The functions return a GUN_E_* code or HRESULT_FROM_WIN32(GetLastError()). The latter is a
// success when the last error is 0.
//
// Retail: gundll.dll, CryptContext and CryptKey.

#pragma once

#include "GunMemory.h"

#include <windows.h>
#include <wincrypt.h>

#include <memory>

class CryptKey;

extern const char GUN_CRYPT_PROVIDER_BASE[];
extern const char GUN_CRYPT_PROVIDER_STRONG[];
extern const char* const GUN_CRYPT_CONTAINER_NAME;

constexpr DWORD GUN_SESSION_KEY_BITS = 40;
// The length is in the upper word.
constexpr DWORD GUN_SESSION_KEY_FLAGS = (GUN_SESSION_KEY_BITS << 16) | CRYPT_EXPORTABLE;

// A key container. The provider (PROV_RSA_FULL) is opened on first use: the Base provider with
// m_BaseProvider, which the library always uses, otherwise the Strong provider.
class CryptContext
{
public:
    CryptContext();
    ~CryptContext();

    // name is copied. GUN_E_ALREADYINITIALIZED when there is a name already.
    HRESULT __stdcall SetContainer(const char* name, bool base);
    // Opens the provider if that has not happened. GUN_E_NOTINITIALIZED without a container name.
    // With create a missing container is created. Any other error of the first try is returned as
    // the raw Win32 code, which counts as a success.
    HRESULT __stdcall Acquire(bool create);
    // Fetches the container's own exchange key if there is none yet.
    HRESULT __stdcall GetExchangeKey();
    // Imports a CryptoAPI key blob as the exchange key and destroys the old one.
    HRESULT __stdcall ImportPublicKey(const GunBlob* blob);
    HRESULT __stdcall GenRandom(DWORD length, BYTE* buffer);
    // Derives the key from the four bytes of clientRandom and the four of serverRandom, both
    // little-endian.
    HRESULT __stdcall DeriveSessionKey(std::unique_ptr<CryptKey>* key, DWORD clientRandom, DWORD serverRandom);
    // *key is set only on success.
    HRESULT __stdcall DeriveKeyFromData(std::unique_ptr<CryptKey>* key, DWORD length, const BYTE* data);

    HCRYPTPROV GetProvider() const { return m_Provider; }
    HCRYPTKEY GetExchangeKeyHandle() const { return m_ExchangeKey; }

private:
    unsigned char m_BaseProvider;
    char* m_ContainerName;           // made with GunAlloc
    HCRYPTPROV m_Provider;
    HCRYPTKEY m_ExchangeKey;         // the imported key or the container's own
};

// A symmetric key. It must not outlive its context.
class CryptKey
{
public:
    explicit CryptKey(CryptContext* contextIn);
    ~CryptKey();

    // The RC4 key of the MD5 hash of data.
    HRESULT __stdcall DeriveFromData(const BYTE* data, DWORD length);
    // The key as a SIMPLEBLOB, encrypted with the exchange key of the context, in a new blob.
    HRESULT __stdcall ExportSimpleBlob(GunBlobPtr* blob);
    // Encrypts data in place. bufferSize is the size of its buffer.
    HRESULT __stdcall Encrypt(BYTE* data, DWORD length, DWORD bufferSize, DWORD* written);

private:
    CryptContext* m_Context;
    HCRYPTKEY m_Key;
};
