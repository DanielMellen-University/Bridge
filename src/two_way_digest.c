#include "two_way_digest.h"
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <bcrypt.h>
#elif defined(BRIDGE_USE_EVP)
#include <openssl/evp.h>
#endif

int bridge_digest_supported(void) {
#if defined(_WIN32) || defined(BRIDGE_USE_EVP)
    return 1;
#else
    return 0;
#endif
}

int bridge_digest_hex(const char *bytes, size_t size,
                      char out[BRIDGE_DIGEST_HEX_LENGTH + 1]) {
#if defined(_WIN32) || defined(BRIDGE_USE_EVP)
    unsigned char digest[32];
    static const char hex[] = "0123456789abcdef";
#if defined(_WIN32)
    BCRYPT_ALG_HANDLE provider = NULL;
    BCRYPT_HASH_HANDLE hash = NULL;
    int ok = 0;
    if (BCryptOpenAlgorithmProvider(&provider, BCRYPT_SHA256_ALGORITHM, NULL, 0) < 0)
        return -1;
    /* This default provider manages its hash object's storage. */
    if (BCryptCreateHash(provider, &hash, NULL, 0, NULL, 0, 0) >= 0) {
        size_t at = 0;
        while (at < size) {
            ULONG n = (ULONG)(size - at > 65536 ? 65536 : size - at);
            if (BCryptHashData(hash, (PUCHAR)(bytes + at), n, 0) < 0) break;
            at += n;
        }
        ok = at == size && BCryptFinishHash(hash, digest, sizeof digest, 0) >= 0;
        BCryptDestroyHash(hash);
    }
    BCryptCloseAlgorithmProvider(provider, 0);
    if (!ok) return -1;
#else
    unsigned length = 0;
    if (EVP_Digest(bytes, size, digest, &length, EVP_sha256(), NULL) != 1 ||
        length != sizeof digest) return -1;
#endif
    for (size_t i = 0; i < sizeof digest; ++i) {
        out[2 * i] = hex[digest[i] >> 4];
        out[2 * i + 1] = hex[digest[i] & 15];
    }
    out[BRIDGE_DIGEST_HEX_LENGTH] = 0;
    return 0;
#else
    (void)bytes; (void)size; (void)out;
    return -1;
#endif
}
