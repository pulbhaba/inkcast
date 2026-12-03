#include "interpret/root_certificates.hpp"

#include <openssl/ssl.h>
#include <openssl/x509.h>

// After OpenSSL: wincrypt.h defines macros such as X509_NAME that OpenSSL's headers undefine.
#ifdef _WIN32
#include <windows.h>
#include <wincrypt.h>
#else
#include <array>
#include <filesystem>
#endif

namespace inkcast::interpret {

#ifdef _WIN32

void load_root_certificates(boost::asio::ssl::context& context) {
  HCERTSTORE store = CertOpenSystemStoreW(0, L"ROOT");
  if (store == nullptr) {
    return;
  }
  X509_STORE* trusted = SSL_CTX_get_cert_store(context.native_handle());
  PCCERT_CONTEXT certificate = nullptr;
  while ((certificate = CertEnumCertificatesInStore(store, certificate)) != nullptr) {
    const unsigned char* der = certificate->pbCertEncoded;
    X509* x509 = d2i_X509(nullptr, &der, static_cast<long>(certificate->cbCertEncoded));
    if (x509 != nullptr) {
      X509_STORE_add_cert(trusted, x509);
      X509_free(x509);
    }
  }
  CertCloseStore(store, 0);
}

#else

void load_root_certificates(boost::asio::ssl::context& context) {
  boost::system::error_code ignored;
  context.set_default_verify_paths(ignored);
  // Debian and Ubuntu, then Fedora and RHEL, then macOS, Alpine and the BSDs.
  constexpr std::array bundles{"/etc/ssl/certs/ca-certificates.crt", "/etc/pki/tls/certs/ca-bundle.crt", "/etc/ssl/cert.pem"};
  for (const char* bundle : bundles) {
    std::error_code missing;
    if (std::filesystem::exists(bundle, missing)) {
      context.load_verify_file(bundle, ignored);
    }
  }
}

#endif

}  // namespace inkcast::interpret
