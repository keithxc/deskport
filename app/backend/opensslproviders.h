#pragma once

#include <mutex>
#include <openssl/opensslv.h>
#if OPENSSL_VERSION_NUMBER >= 0x30000000L
#include <openssl/err.h>
#include <openssl/provider.h>
#endif

namespace DeskPortOpenSsl {

// Qt 6.12's QCryptographicHashPrivate::EVP calls
// OSSL_PROVIDER_try_load(NULL, "default", 1) (and "legacy" for MD4) and
// OSSL_PROVIDER_unload() on the global default OSSL_LIB_CTX. Without a
// pinned explicit load, OpenSSL 3.5.x retains a duplicate fallback "default"
// provider and deactivates the transient one on unload, calling
// ossl_method_store_remove_all_provided() while concurrent TLS handshakes
// iterate a shallow-copied IMPLEMENTATION stack inside
// ossl_method_store_do_all() (SIGSEGV in collect_keymgmt / collect_decoder).
//
// Pinning "default" once on the main thread before worker threads start
// replaces the implicit fallback with a single provider whose activation
// count stays >= 1 until OpenSSL's OPENSSL_cleanup() tears it down at exit.
inline void pinProviders()
{
#if OPENSSL_VERSION_NUMBER >= 0x30000000L
    static std::once_flag once;
    static OSSL_PROVIDER* s_default = nullptr;
    static OSSL_PROVIDER* s_legacy = nullptr;
    std::call_once(once, [] {
        // retain_fallbacks=0 disables the duplicate implicit fallback provider.
        s_default = OSSL_PROVIDER_load(nullptr, "default");
        if (!s_default) {
            ERR_clear_error();
        }
        // Optional: pin the legacy provider when installed so transient MD4
        // hashes cannot unload it under concurrent TLS threads either.
        s_legacy = OSSL_PROVIDER_try_load(nullptr, "legacy", 1);
        if (!s_legacy) {
            ERR_clear_error();
        }
    });
#endif
}

} // namespace DeskPortOpenSsl
