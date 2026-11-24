// STUN messages (RFC 5389) and what TURN (RFC 8656) adds to them, for the backup path through
// Cloudflare's TURN servers (direct.hpp): building and reading messages, the long-term credential
// that signs them (MD5 and HMAC-SHA1), and the XOR-coded addresses. No sockets here: the direct
// path sends and receives; this only turns bytes into fields and back, so it can be tested alone.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace p64::net::stun {

constexpr uint32_t kCookie = 0x2112A442;

// Message types (method and class together).
enum : uint16_t {
  kBindingRequest = 0x0001,
  kAllocateRequest = 0x0003,
  kAllocateSuccess = 0x0103,
  kAllocateError = 0x0113,
  kRefreshRequest = 0x0004,
  kRefreshSuccess = 0x0104,
  kRefreshError = 0x0114,
  kCreatePermissionRequest = 0x0008,
  kCreatePermissionSuccess = 0x0108,
  kCreatePermissionError = 0x0118,
  kSendIndication = 0x0016,
  kDataIndication = 0x0017,
};

// Attribute types.
enum : uint16_t {
  kUsername = 0x0006,
  kMessageIntegrity = 0x0008,
  kErrorCode = 0x0009,
  kLifetime = 0x000D,
  kXorPeerAddress = 0x0012,
  kData = 0x0013,
  kRealm = 0x0014,
  kNonce = 0x0015,
  kXorRelayedAddress = 0x0016,
  kRequestedTransport = 0x0019,
  kXorMappedAddress = 0x0020,
};

struct Attr {
  uint16_t type = 0;
  std::string value;
};

struct Message {
  uint16_t type = 0;
  std::string transaction;  // 12 bytes
  std::vector<Attr> attrs;
  // The first attribute of that type, or nullptr.
  const std::string* get(uint16_t type) const;
  // ERROR-CODE as a number (401, 438...), 0 if none.
  int error() const;
};

// A message with these attributes. With `key`, it ends with MESSAGE-INTEGRITY signed with it.
std::string encode(uint16_t type, const std::string& transaction, const std::vector<Attr>& attrs,
                   const std::string& key = {});
// False if `data` isn't a well-formed STUN message (with the magic cookie).
bool decode(const std::string& data, Message& out);
// Whether the message's MESSAGE-INTEGRITY is right for `key` (false if it has none).
bool integrity_ok(const std::string& data, const std::string& key);

// The long-term credential's key: MD5 of "username:realm:password".
std::string long_term_key(const std::string& username, const std::string& realm, const std::string& password);

// XOR-MAPPED-ADDRESS, XOR-PEER-ADDRESS, XOR-RELAYED-ADDRESS: the IPv4 address "1.2.3.4:5678" coded,
// and read back ("" for an IPv6 address or a malformed value).
std::string xor_address(const std::string& ipv4_and_port);
std::string read_xor_address(const std::string& value);

// The hashes, exposed for the tests. Each returns the raw digest.
std::string md5(const std::string& data);
std::string sha1(const std::string& data);
std::string hmac_sha1(const std::string& key, const std::string& data);

}  // namespace p64::net::stun
