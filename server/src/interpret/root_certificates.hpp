#pragma once

#include <boost/asio/ssl/context.hpp>

namespace inkcast::interpret {

/**
 * Trusts the operating system's root certificates. vcpkg's static OpenSSL looks for them under its
 * own install prefix, not where the system keeps them, and never reads the Windows store or the
 * macOS Keychain, so this loads them itself.
 */
void load_root_certificates(boost::asio::ssl::context& context);

}  // namespace inkcast::interpret
