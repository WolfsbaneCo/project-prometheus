#include "stun.hpp"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace p64::net::stun {
namespace {

uint16_t be16(const std::string& s, std::size_t at) {
  return static_cast<uint16_t>(static_cast<uint8_t>(s[at]) << 8 | static_cast<uint8_t>(s[at + 1]));
}
uint32_t be32(const std::string& s, std::size_t at) {
  return static_cast<uint32_t>(be16(s, at)) << 16 | be16(s, at + 2);
}
void put16(std::string& out, uint16_t v) {
  out += static_cast<char>(v >> 8);
  out += static_cast<char>(v & 0xFF);
}
void put32(std::string& out, uint32_t v) {
  put16(out, static_cast<uint16_t>(v >> 16));
  put16(out, static_cast<uint16_t>(v & 0xFFFF));
}
void set16(std::string& s, std::size_t at, uint16_t v) {
  s[at] = static_cast<char>(v >> 8);
  s[at + 1] = static_cast<char>(v & 0xFF);
}

uint32_t rotl(uint32_t v, int n) { return v << n | v >> (32 - n); }

}  // namespace

const std::string* Message::get(uint16_t t) const {
  for (const auto& a : attrs) {
    if (a.type == t) return &a.value;
  }
  return nullptr;
}

int Message::error() const {
  const std::string* e = get(kErrorCode);
  if (!e || e->size() < 4) return 0;
  return (static_cast<uint8_t>((*e)[2]) & 7) * 100 + static_cast<uint8_t>((*e)[3]);
}

std::string encode(uint16_t type, const std::string& transaction, const std::vector<Attr>& attrs, const std::string& key) {
  std::string out;
  put16(out, type);
  put16(out, 0);  // length, filled in below
  put32(out, kCookie);
  out += transaction.substr(0, 12);
  out.resize(20, '\0');
  for (const auto& a : attrs) {
    put16(out, a.type);
    put16(out, static_cast<uint16_t>(a.value.size()));
    out += a.value;
    out.resize(out.size() + (4 - a.value.size() % 4) % 4, '\0');
  }
  if (!key.empty()) {
    // The length counts MESSAGE-INTEGRITY (24 bytes) when it's computed, though it isn't there yet.
    set16(out, 2, static_cast<uint16_t>(out.size() - 20 + 24));
    const std::string mac = hmac_sha1(key, out);
    put16(out, kMessageIntegrity);
    put16(out, 20);
    out += mac;
  }
  set16(out, 2, static_cast<uint16_t>(out.size() - 20));
  return out;
}

bool decode(const std::string& data, Message& out) {
  if (data.size() < 20 || (static_cast<uint8_t>(data[0]) & 0xC0) != 0 || be32(data, 4) != kCookie) return false;
  const std::size_t length = be16(data, 2);
  if (length % 4 != 0 || 20 + length > data.size()) return false;
  out = {};
  out.type = be16(data, 0);
  out.transaction = data.substr(8, 12);
  std::size_t at = 20;
  while (at + 4 <= 20 + length) {
    Attr a;
    a.type = be16(data, at);
    const std::size_t len = be16(data, at + 2);
    if (at + 4 + len > 20 + length) return false;
    a.value = data.substr(at + 4, len);
    out.attrs.push_back(std::move(a));
    at += 4 + (len + 3) / 4 * 4;
  }
  return true;
}

bool integrity_ok(const std::string& data, const std::string& key) {
  Message m;
  if (!decode(data, m)) return false;
  // Find MESSAGE-INTEGRITY and sign what comes before it, with the length up to its end.
  std::size_t at = 20;
  const std::size_t length = be16(data, 2);
  while (at + 4 <= 20 + length) {
    const uint16_t type = be16(data, at);
    const std::size_t len = be16(data, at + 2);
    if (type == kMessageIntegrity) {
      if (len != 20 || at + 24 > data.size()) return false;
      std::string signed_part = data.substr(0, at);
      set16(signed_part, 2, static_cast<uint16_t>(at + 24 - 20));
      return hmac_sha1(key, signed_part) == data.substr(at + 4, 20);
    }
    at += 4 + (len + 3) / 4 * 4;
  }
  return false;
}

std::string long_term_key(const std::string& username, const std::string& realm, const std::string& password) {
  return md5(username + ":" + realm + ":" + password);
}

std::string xor_address(const std::string& text) {
  const auto colon = text.rfind(':');
  if (colon == std::string::npos) return {};
  unsigned a = 0, b = 0, c = 0, d = 0;
  char end = 0;
  if (std::sscanf(text.substr(0, colon).c_str(), "%u.%u.%u.%u%c", &a, &b, &c, &d, &end) != 4 || a > 255 || b > 255 ||
      c > 255 || d > 255) {
    return {};
  }
  const int port = std::atoi(text.c_str() + colon + 1);
  if (port <= 0 || port > 65535) return {};
  std::string out;
  out += '\0';
  out += '\x01';  // IPv4
  put16(out, static_cast<uint16_t>(port ^ (kCookie >> 16)));
  put32(out, (a << 24 | b << 16 | c << 8 | d) ^ kCookie);
  return out;
}

std::string read_xor_address(const std::string& v) {
  if (v.size() < 8 || v[1] != '\x01') return {};
  const uint16_t port = static_cast<uint16_t>(be16(v, 2) ^ (kCookie >> 16));
  const uint32_t ip = be32(v, 4) ^ kCookie;
  return std::to_string(ip >> 24) + "." + std::to_string((ip >> 16) & 255) + "." + std::to_string((ip >> 8) & 255) +
         "." + std::to_string(ip & 255) + ":" + std::to_string(port);
}

std::string md5(const std::string& data) {
  static const uint32_t k[64] = {
      0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee, 0xf57c0faf, 0x4787c62a, 0xa8304613, 0xfd469501,
      0x698098d8, 0x8b44f7af, 0xffff5bb1, 0x895cd7be, 0x6b901122, 0xfd987193, 0xa679438e, 0x49b40821,
      0xf61e2562, 0xc040b340, 0x265e5a51, 0xe9b6c7aa, 0xd62f105d, 0x02441453, 0xd8a1e681, 0xe7d3fbc8,
      0x21e1cde6, 0xc33707d6, 0xf4d50d87, 0x455a14ed, 0xa9e3e905, 0xfcefa3f8, 0x676f02d9, 0x8d2a4c8a,
      0xfffa3942, 0x8771f681, 0x6d9d6122, 0xfde5380c, 0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70,
      0x289b7ec6, 0xeaa127fa, 0xd4ef3085, 0x04881d05, 0xd9d4d039, 0xe6db99e5, 0x1fa27cf8, 0xc4ac5665,
      0xf4292244, 0x432aff97, 0xab9423a7, 0xfc93a039, 0x655b59c3, 0x8f0ccc92, 0xffeff47d, 0x85845dd1,
      0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1, 0xf7537e82, 0xbd3af235, 0x2ad7d2bb, 0xeb86d391};
  static const int r[64] = {7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 5, 9,  14, 20, 5, 9,
                            14, 20, 5, 9,  14, 20, 5, 9,  14, 20, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23,
                            4, 11, 16, 23, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21};
  uint32_t h[4] = {0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476};
  std::string m = data;
  const uint64_t bits = static_cast<uint64_t>(data.size()) * 8;
  m += '\x80';
  while (m.size() % 64 != 56) m += '\0';
  for (int i = 0; i < 8; ++i) m += static_cast<char>((bits >> (8 * i)) & 0xFF);
  for (std::size_t chunk = 0; chunk < m.size(); chunk += 64) {
    uint32_t w[16];
    for (int i = 0; i < 16; ++i) {
      const auto* p = reinterpret_cast<const uint8_t*>(m.data() + chunk + i * 4);
      w[i] = static_cast<uint32_t>(p[0]) | p[1] << 8 | p[2] << 16 | static_cast<uint32_t>(p[3]) << 24;
    }
    uint32_t a = h[0], b = h[1], c = h[2], d = h[3];
    for (int i = 0; i < 64; ++i) {
      uint32_t f;
      int g;
      if (i < 16) {
        f = (b & c) | (~b & d);
        g = i;
      } else if (i < 32) {
        f = (d & b) | (~d & c);
        g = (5 * i + 1) % 16;
      } else if (i < 48) {
        f = b ^ c ^ d;
        g = (3 * i + 5) % 16;
      } else {
        f = c ^ (b | ~d);
        g = (7 * i) % 16;
      }
      const uint32_t t = d;
      d = c;
      c = b;
      b = b + rotl(a + f + k[i] + w[g], r[i]);
      a = t;
    }
    h[0] += a;
    h[1] += b;
    h[2] += c;
    h[3] += d;
  }
  std::string out;
  for (uint32_t v : h) {
    for (int i = 0; i < 4; ++i) out += static_cast<char>((v >> (8 * i)) & 0xFF);
  }
  return out;
}

std::string sha1(const std::string& data) {
  uint32_t h[5] = {0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0};
  std::string m = data;
  const uint64_t bits = static_cast<uint64_t>(data.size()) * 8;
  m += '\x80';
  while (m.size() % 64 != 56) m += '\0';
  for (int i = 7; i >= 0; --i) m += static_cast<char>((bits >> (8 * i)) & 0xFF);
  for (std::size_t chunk = 0; chunk < m.size(); chunk += 64) {
    uint32_t w[80];
    for (int i = 0; i < 16; ++i) w[i] = be32(m, chunk + static_cast<std::size_t>(i) * 4);
    for (int i = 16; i < 80; ++i) w[i] = rotl(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
    uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
    for (int i = 0; i < 80; ++i) {
      uint32_t f, k;
      if (i < 20) {
        f = (b & c) | (~b & d);
        k = 0x5A827999;
      } else if (i < 40) {
        f = b ^ c ^ d;
        k = 0x6ED9EBA1;
      } else if (i < 60) {
        f = (b & c) | (b & d) | (c & d);
        k = 0x8F1BBCDC;
      } else {
        f = b ^ c ^ d;
        k = 0xCA62C1D6;
      }
      const uint32_t t = rotl(a, 5) + f + e + k + w[i];
      e = d;
      d = c;
      c = rotl(b, 30);
      b = a;
      a = t;
    }
    h[0] += a;
    h[1] += b;
    h[2] += c;
    h[3] += d;
    h[4] += e;
  }
  std::string out;
  for (uint32_t v : h) put32(out, v);
  return out;
}

std::string hmac_sha1(const std::string& key, const std::string& data) {
  std::string k = key.size() > 64 ? sha1(key) : key;
  k.resize(64, '\0');
  std::string inner(64, '\0'), outer(64, '\0');
  for (int i = 0; i < 64; ++i) {
    inner[i] = static_cast<char>(k[i] ^ 0x36);
    outer[i] = static_cast<char>(k[i] ^ 0x5c);
  }
  return sha1(outer + sha1(inner + data));
}

}  // namespace p64::net::stun
