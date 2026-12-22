// The list server's side of the key exchange: one RSA key pair for all connections, made at
// start-up, and the check of the client's ConInfo.
//
// Decomp-only: the original game has no list server program.

#pragma once

#include <windows.h>
#include <wincrypt.h>

#include <string>
#include <vector>

// The key length the clients' Base provider imports on every Windows version (384 to 1024 bits).
const unsigned long RSA_KEY_BITS = 1024;
// The sizes of ConInfo's binary values: the SIMPLEBLOB (its header, the ALG_ID of the wrapping key
// and the RSA cipher text) and the encrypted key name.
const size_t WRAPPED_KEY_BYTES = sizeof(BLOBHEADER) + sizeof(ALG_ID) + RSA_KEY_BITS / 8;
const size_t MAX_CD_KEY_BYTES = 64;

class KeyExchange
{
public:
    ~KeyExchange();

    // False with a reason when CryptoAPI refuses.
    bool Start(std::string* error);
    void Stop();

    // The PUBLICKEYBLOB in the 64-character coding (the value of <RSAKey Val/>).
    const std::string& GetPublicKeyText() const { return m_PublicKeyText; }

    // The Random of ConnectRes.
    long GetRandom() const;

    // ConInfo's check: true when the CdKey, decrypted with the unwrapped session key, is the
    // game's key name "CD-KEY" with its NUL. Otherwise why names the step that failed.
    bool CheckKeyName(const std::vector<unsigned char>& wrappedKey, const std::vector<unsigned char>& cdKey, const char** why) const;

private:
    HCRYPTPROV m_Provider = 0;
    HCRYPTKEY m_KeyPair = 0;
    std::string m_PublicKeyText;
};
