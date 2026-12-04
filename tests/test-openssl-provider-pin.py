#!/usr/bin/env python3
"""Verify OpenSSL 3 provider pinning prevents concurrent X.509/provider-unload races."""

# Guard direct test/build entrypoints before local imports or output creation.
import sys as _storage_sys
_storage_sys.dont_write_bytecode = True
_storage_sys.path.insert(0, str(__import__('pathlib').Path(__file__).resolve().parents[1] / 'scripts'))
import build_storage as _build_storage
if __name__ == '__main__':
    _build_storage.bootstrap()

import os
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]

cpp_source = r'''
#include "opensslproviders.h"
#include <QCryptographicHash>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <thread>
#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/x509.h>
#if OPENSSL_VERSION_NUMBER >= 0x30000000L
#include <openssl/provider.h>
#endif

namespace {
unsigned char derBuf[4096];
int derLen = 0;

#if OPENSSL_VERSION_NUMBER >= 0x30000000L
int countDefaultProviders(OSSL_PROVIDER* provider, void* arg)
{
    auto* count = static_cast<int*>(arg);
    const char* name = OSSL_PROVIDER_get0_name(provider);
    if (name && std::strcmp(name, "default") == 0) {
        ++(*count);
    }
    return 1;
}
#endif
}

int main()
{
    DeskPortOpenSsl::pinProviders();
    DeskPortOpenSsl::pinProviders();

    if (ERR_peek_error() != 0) {
        std::fprintf(stderr, "Unexpected OpenSSL error after pinProviders()\n");
        return 1;
    }

#if OPENSSL_VERSION_NUMBER >= 0x30000000L
    int defaultCount = 0;
    if (!OSSL_PROVIDER_do_all(nullptr, countDefaultProviders, &defaultCount) || defaultCount != 1) {
        std::fprintf(stderr, "Expected 1 default provider after pinning, got %d\n", defaultCount);
        return 2;
    }
#endif

    EVP_PKEY* pkey = EVP_RSA_gen(2048);
    if (!pkey) return 3;
    X509* cert = X509_new();
    X509_set_version(cert, 2);
    ASN1_INTEGER_set(X509_get_serialNumber(cert), 1);
    X509_gmtime_adj(X509_get_notBefore(cert), 0);
    X509_gmtime_adj(X509_get_notAfter(cert), 3600);
    X509_set_pubkey(cert, pkey);
    X509_sign(cert, pkey, EVP_sha256());
    unsigned char* out = derBuf;
    derLen = i2d_X509(cert, &out);
    X509_free(cert);
    EVP_PKEY_free(pkey);
    if (derLen <= 0) return 4;

    std::atomic<bool> stop{false};
    std::thread churn([&] {
        const QByteArray payload("deskport-openssl-provider-pin");
        while (!stop.load()) {
#if OPENSSL_VERSION_NUMBER >= 0x30000000L
            if (OSSL_PROVIDER* p = OSSL_PROVIDER_try_load(nullptr, "default", 1)) {
                OSSL_PROVIDER_unload(p);
            }
            if (OSSL_PROVIDER* l = OSSL_PROVIDER_try_load(nullptr, "legacy", 1)) {
                OSSL_PROVIDER_unload(l);
            }
            ERR_clear_error();
#endif
            volatile auto h1 = QCryptographicHash::hash(payload, QCryptographicHash::Sha256);
            volatile auto h2 = QCryptographicHash::hash(payload, QCryptographicHash::Md5);
            volatile auto h3 = QCryptographicHash::hash(payload, QCryptographicHash::Md4);
            (void)h1;
            (void)h2;
            (void)h3;
        }
    });

    std::thread decoders[8];
    for (auto& worker : decoders) {
        worker = std::thread([] {
            for (int i = 0; i < 3000; ++i) {
                const unsigned char* p = derBuf;
                X509* parsed = d2i_X509(nullptr, &p, derLen);
                if (parsed) X509_free(parsed);
            }
        });
    }
    for (auto& worker : decoders) worker.join();
    stop.store(true);
    churn.join();

#if OPENSSL_VERSION_NUMBER >= 0x30000000L
    defaultCount = 0;
    if (!OSSL_PROVIDER_do_all(nullptr, countDefaultProviders, &defaultCount) || defaultCount != 1) {
        std::fprintf(stderr, "Expected 1 default provider after churn, got %d\n", defaultCount);
        return 5;
    }
#endif
    return 0;
}
'''

with tempfile.TemporaryDirectory(prefix='deskport-openssl-pin-') as temporary:
    work = Path(temporary)
    (work / 'main.cpp').write_text(cpp_source)
    (work / 'test.pro').write_text(f'''QT += core
QT -= gui
CONFIG += console c++17 link_pkgconfig
CONFIG -= app_bundle
PKGCONFIG += openssl
TARGET = openssl-provider-pin-test
SOURCES += "{work}/main.cpp"
INCLUDEPATH += "{root}/app/backend"
''')
    subprocess.run([os.environ.get('DESKPORT_QMAKE', 'qmake'), 'test.pro'], cwd=work, check=True)
    subprocess.run(['make', '-j4'], cwd=work, check=True)
    subprocess.run([str(work / 'openssl-provider-pin-test')], cwd=work, check=True)
print('OpenSSL provider pin stress test passed.')
