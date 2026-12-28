// ytmcpp - self-contained SHA-1 (FIPS 180-1), used for SAPISIDHASH authorization.
// Public-domain style implementation; avoids an OpenSSL link dependency.
#pragma once

#include <array>
#include <cstdint>
#include <string>

namespace ytmcpp {

/// Raw 20-byte SHA-1 digest of `data`.
std::array<uint8_t, 20> sha1(const std::string& data);

/// Lowercase hex SHA-1 of `data`, e.g. "a9993e364706816aba3e25717850c26c9cd0d89d".
std::string sha1_hex(const std::string& data);

}  // namespace ytmcpp
