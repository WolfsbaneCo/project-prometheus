// The direct path (src/direct.cpp): STUN's answer read, two paths on this computer finding each
// other from their offers and carrying data both ways, and a stranger's token refused.
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>
#include <vector>

#include <SDL3/SDL_timer.h>

#include "direct.hpp"
#include "stun.hpp"
using p64::net::DirectPath;
int fails = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++fails; } } while (0)

static std::string hex(const std::string& s) {
  static const char* d = "0123456789abcdef";
  std::string out;
  for (unsigned char c : s) {
    out += d[c >> 4];
    out += d[c & 15];
  }
  return out;
}

// The TURN client's pieces (src/stun.cpp): the hashes against their published test values, a
// message built, read back and checked, and the XOR-coded address.
static void stun_tests() {
  namespace stun = p64::net::stun;
  CHECK(hex(stun::md5("")) == "d41d8cd98f00b204e9800998ecf8427e");
  CHECK(hex(stun::md5("abc")) == "900150983cd24fb0d6963f7d28e17f72");
  CHECK(hex(stun::md5("The quick brown fox jumps over the lazy dog")) == "9e107d9d372bb6826bd81d3542a419d6");
  CHECK(hex(stun::sha1("")) == "da39a3ee5e6b4b0d3255bfef95601890afd80709");
  CHECK(hex(stun::sha1("abc")) == "a9993e364706816aba3e25717850c26c9cd0d89d");
  CHECK(hex(stun::sha1("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq")) ==
        "84983e441c3bd26ebaae4aa1f95129e5e54670f1");
  // RFC 2202, test cases 2 and 6.
  CHECK(hex(stun::hmac_sha1("Jefe", "what do ya want for nothing?")) == "effcdf6ae5eb2fa2d27416d5f184df9c259a7c79");
  CHECK(hex(stun::hmac_sha1(std::string(80, '\xaa'), "Test Using Larger Than Block-Size Key - Hash Key First")) ==
        "aa4ae5e15272d00e95705637ce8a3b55ed402112");

  CHECK(stun::read_xor_address(stun::xor_address("203.0.113.5:51234")) == "203.0.113.5:51234");
  CHECK(stun::xor_address("[2001:db8::1]:5").empty());
  CHECK(stun::xor_address("1.2.3:5").empty());

  const std::string tx = "abcdefghijkl";
  const std::string key = stun::long_term_key("user", "realm", "pass");
  CHECK(key.size() == 16);
  const std::string msg = stun::encode(stun::kAllocateRequest, tx,
                                       {{stun::kRequestedTransport, std::string("\x11\0\0\0", 4)}, {stun::kUsername, "user"}}, key);
  stun::Message m;
  CHECK(stun::decode(msg, m));
  CHECK(m.type == stun::kAllocateRequest && m.transaction == tx);
  CHECK(m.get(stun::kUsername) && *m.get(stun::kUsername) == "user");
  CHECK(m.get(stun::kMessageIntegrity) != nullptr);
  CHECK(stun::integrity_ok(msg, key));
  CHECK(!stun::integrity_ok(msg, stun::long_term_key("user", "realm", "wrong")));
  std::string tampered = msg;
  tampered[25] ^= 1;
  CHECK(!stun::integrity_ok(tampered, key));
  // An error answer: 401 with its realm and nonce.
  std::string code("\0\0\x04\x01", 4);
  const std::string err = stun::encode(stun::kAllocateError, tx, {{stun::kErrorCode, code}, {stun::kNonce, "n1"}});
  CHECK(stun::decode(err, m) && m.error() == 401 && *m.get(stun::kNonce) == "n1");
  CHECK(!stun::decode("not stun at all, not stun", m));
}

int main() {
  stun_tests();
  // A Binding success response with XOR-MAPPED-ADDRESS 203.0.113.5:51234.
  uint8_t txn[12];
  for (int i = 0; i < 12; ++i) txn[i] = static_cast<uint8_t>(i * 7 + 1);
  const std::string req = DirectPath::stun_request(txn);
  CHECK(req.size() == 20 && req[1] == 1);
  std::string resp = {'\x01', '\x01', '\x00', '\x0C', '\x21', '\x12', '\xA4', '\x42'};
  resp.append(reinterpret_cast<const char*>(txn), 12);
  const uint16_t port = 51234 ^ 0x2112;
  const uint32_t ip = ((203u << 24) | (0u << 16) | (113u << 8) | 5u) ^ 0x2112A442u;
  resp += std::string{'\x00', '\x20', '\x00', '\x08', '\x00', '\x01'};
  resp += static_cast<char>(port >> 8);
  resp += static_cast<char>(port & 0xFF);
  for (int i = 3; i >= 0; --i) resp += static_cast<char>((ip >> (8 * i)) & 0xFF);
  CHECK(DirectPath::stun_mapped_address(resp, txn) == "203.0.113.5:51234");
  uint8_t other[12] = {};
  CHECK(DirectPath::stun_mapped_address(resp, other).empty());  // not our question

  // Two apps on this computer.
  DirectPath a, b;
  CHECK(a.start());
  CHECK(b.start());
  CHECK(!a.offer().empty());
  a.set_peer(1, b.offer());
  b.set_peer(0, a.offer());
  std::vector<std::pair<int, std::string>> ra, rb;
  for (int i = 0; i < 200 && !(a.up(1) && b.up(0)); ++i) {
    a.update(ra);
    b.update(rb);
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  CHECK(a.up(1));
  CHECK(b.up(0));
  CHECK(a.send(1, "hello b"));
  CHECK(b.send(0, "hello a"));
  CHECK(!a.send(1, std::string(DirectPath::kMaxPayload + 1, 'x')));  // too big for a datagram
  for (int i = 0; i < 100 && (ra.empty() || rb.empty()); ++i) {
    a.update(ra);
    b.update(rb);
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  CHECK(rb.size() == 1 && rb[0].first == 0 && rb[0].second == "hello b");
  CHECK(ra.size() == 1 && ra[0].first == 1 && ra[0].second == "hello a");

  // A third app that knows b's address but not its token is ignored.
  DirectPath c;
  CHECK(c.start());
  std::string fake = b.offer();
  fake.replace(3, 16, "0123456789abcdef");
  c.set_peer(1, fake);
  std::vector<std::pair<int, std::string>> rc;
  rb.clear();
  for (int i = 0; i < 60; ++i) {
    c.update(rc);
    b.update(rb);
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  CHECK(!c.up(1));
  CHECK(rb.empty());

  // Through a TURN server, when one is given (the bench runs coturn on this computer):
  // P64_TEST_TURN="turn:127.0.0.1:3478?transport=udp|user|password". Nothing goes straight between
  // the two (P64_DIRECT_ONLY_TURN), as between two routers that let nothing through.
  if (const char* turn = std::getenv("P64_TEST_TURN")) {
#ifdef _WIN32
    _putenv_s("P64_TURN", turn);
    _putenv_s("P64_DIRECT_ONLY_TURN", "1");
#else
    setenv("P64_TURN", turn, 1);
    setenv("P64_DIRECT_ONLY_TURN", "1", 1);
#endif
    DirectPath x, y;
    CHECK(x.start());
    CHECK(y.start());
    std::vector<std::pair<int, std::string>> rx, ry;
    // The TURN addresses come first; then each takes the other's offer (with its TURN address).
    for (int i = 0; i < 400 && (x.turn_state().rfind("ready", 0) != 0 || y.turn_state().rfind("ready", 0) != 0); ++i) {
      x.update(rx);
      y.update(ry);
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    CHECK(x.turn_state().rfind("ready at ", 0) == 0);
    CHECK(y.turn_state().rfind("ready at ", 0) == 0);
    CHECK(x.offer().find(";r") != std::string::npos);
    x.set_peer(1, y.offer());
    y.set_peer(0, x.offer());
    for (int i = 0; i < 600 && !(x.up(1) && y.up(0)); ++i) {
      x.update(rx);
      y.update(ry);
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    CHECK(x.up(1) && x.relayed(1));
    CHECK(y.up(0) && y.relayed(0));
    CHECK(x.send(1, "through turn"));
    CHECK(y.send(0, "and back"));
    for (int i = 0; i < 200 && (rx.empty() || ry.empty()); ++i) {
      x.update(rx);
      y.update(ry);
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    CHECK(ry.size() == 1 && ry[0].second == "through turn");
    CHECK(rx.size() == 1 && rx[0].second == "and back");
    std::printf("TURN: %s / %s\n", x.describe(1).c_str(), y.describe(0).c_str());
  }

  std::printf("direct path tests: %s (%d failures)\n", fails ? "FAILED" : "all passed", fails);
  return fails ? 1 : 0;
}
