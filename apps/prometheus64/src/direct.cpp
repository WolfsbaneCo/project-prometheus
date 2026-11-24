#include "direct.hpp"

#include "stun.hpp"

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include <SDL3/SDL_log.h>
#include <SDL3/SDL_timer.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>
#include <random>
#include <set>
#include <thread>

namespace p64::net {
namespace {

#ifdef _WIN32
using socket_t = SOCKET;
constexpr socket_t kNoSocket = INVALID_SOCKET;
void close_socket(socket_t s) { closesocket(s); }
void winsock() {
  static const bool ready = [] {
    WSADATA data;
    return WSAStartup(MAKEWORD(2, 2), &data) == 0;
  }();
  (void)ready;
}
#else
using socket_t = int;
constexpr socket_t kNoSocket = -1;
void close_socket(socket_t s) { close(s); }
void winsock() {}
#endif

// Datagram: "PPD1", kind, the sender's token, the receiver's token, then the payload.
constexpr char kMagic[4] = {'P', 'P', 'D', '1'};
enum : uint8_t { kProbe = 1, kAck = 2, kData = 3, kPing = 4, kPong = 5 };
constexpr std::size_t kHeader = 4 + 1 + 8 + 8;
constexpr uint64_t kProbeEveryNs = 250'000'000ull;
constexpr uint64_t kPingEveryNs = 1'000'000'000ull;
constexpr uint64_t kDownAfterNs = 5'000'000'000ull;
constexpr uint64_t kStunEveryNs = 1'000'000'000ull;
constexpr int kStunTries = 8;
constexpr std::size_t kMaxCandidates = 6;
// The TURN client: requests sent again every half second, five times; an address that couldn't be had
// asked for again after 30 seconds (then 1, 2 and 4 minutes, where nothing gets through); a
// permission (which lasts five minutes) renewed after four; a sign of life to the server every 15
// seconds while nothing else goes there. Data goes through the TURN server as well as straight once
// the straight way has been quiet for a second and a half.
constexpr uint64_t kTurnResendNs = 500'000'000ull;
constexpr int kTurnTries = 5;
constexpr uint64_t kTurnRetryNs = 30'000'000'000ull;
constexpr uint64_t kPermissionRefreshNs = 240'000'000'000ull;
constexpr uint64_t kTurnKeepAliveNs = 15'000'000'000ull;
constexpr uint64_t kQuietNs = 1'500'000'000ull;
// Public STUN servers (they only tell a computer the address they see it at).
constexpr const char* kStunServers[][2] = {
    {"stun.cloudflare.com", "3478"}, {"stun.l.google.com", "19302"}, {"stun1.l.google.com", "19302"}};
constexpr uint32_t kStunCookie = 0x2112A442;

void put64(std::string& out, uint64_t v) {
  for (int i = 0; i < 8; ++i) out += static_cast<char>((v >> (8 * i)) & 0xFF);
}
uint64_t get64(const char* p) {
  uint64_t v = 0;
  for (int i = 0; i < 8; ++i) v |= static_cast<uint64_t>(static_cast<uint8_t>(p[i])) << (8 * i);
  return v;
}

uint64_t random64() {
  std::random_device rd;
  uint64_t v = 0;
  while (v == 0) v = (static_cast<uint64_t>(rd()) << 32) ^ rd();
  return v;
}

// An IPv4 or IPv6 address and port.
struct Addr {
  sockaddr_storage sa{};
  socklen_t len = 0;
  int family() const { return sa.ss_family; }
  const sockaddr* ptr() const { return reinterpret_cast<const sockaddr*>(&sa); }
};

std::string addr_text(const Addr& a) {
  char ip[INET6_ADDRSTRLEN] = {};
  if (a.family() == AF_INET6) {
    const auto* v6 = reinterpret_cast<const sockaddr_in6*>(&a.sa);
    inet_ntop(AF_INET6, &v6->sin6_addr, ip, sizeof ip);
    return "[" + std::string(ip) + "]:" + std::to_string(ntohs(v6->sin6_port));
  }
  const auto* v4 = reinterpret_cast<const sockaddr_in*>(&a.sa);
  inet_ntop(AF_INET, &v4->sin_addr, ip, sizeof ip);
  return std::string(ip) + ":" + std::to_string(ntohs(v4->sin_port));
}

// "1.2.3.4:5678" or "[2001:db8::1]:5678".
bool parse_addr(const std::string& s, Addr& out) {
  const auto colon = s.rfind(':');
  if (colon == std::string::npos) return false;
  const int port = std::atoi(s.c_str() + colon + 1);
  if (port <= 0 || port > 65535) return false;
  out = {};
  if (s.size() > 2 && s[0] == '[' && colon > 1 && s[colon - 1] == ']') {
    auto* v6 = reinterpret_cast<sockaddr_in6*>(&out.sa);
    v6->sin6_family = AF_INET6;
    v6->sin6_port = htons(static_cast<uint16_t>(port));
    out.len = sizeof(sockaddr_in6);
    return inet_pton(AF_INET6, s.substr(1, colon - 2).c_str(), &v6->sin6_addr) == 1;
  }
  auto* v4 = reinterpret_cast<sockaddr_in*>(&out.sa);
  v4->sin_family = AF_INET;
  v4->sin_port = htons(static_cast<uint16_t>(port));
  out.len = sizeof(sockaddr_in);
  return inet_pton(AF_INET, s.substr(0, colon).c_str(), &v4->sin_addr) == 1;
}

bool same(const Addr& a, const Addr& b) {
  return a.family() == b.family() && a.len == b.len && std::memcmp(&a.sa, &b.sa, a.len) == 0;
}

std::string hex64(uint64_t v) {
  char buf[17];
  std::snprintf(buf, sizeof buf, "%016llx", static_cast<unsigned long long>(v));
  return buf;
}

// This computer's own address on its network (IPv4), or its internet address (IPv6, which needs no
// router in between): the one it would use to reach the internet (connecting a UDP socket sends
// nothing).
std::string own_address(int family) {
  const socket_t s = socket(family, SOCK_DGRAM, IPPROTO_UDP);
  if (s == kNoSocket) return {};
  Addr to;
  parse_addr(family == AF_INET6 ? "[2001:4860:4860::8888]:53" : "8.8.8.8:53", to);
  std::string out;
  if (connect(s, to.ptr(), to.len) == 0) {
    Addr me;
    me.len = sizeof me.sa;
    if (getsockname(s, reinterpret_cast<sockaddr*>(&me.sa), &me.len) == 0) {
      const std::string text = addr_text(me);
      out = text.substr(0, text.rfind(':'));
      if (out == "0.0.0.0" || out == "[::]") out.clear();
      // Link-local and private IPv6 (fe80::, fd00::) can't be reached from outside.
      if (family == AF_INET6 && (out.rfind("[fe80", 0) == 0 || out.rfind("[fd", 0) == 0 || out.rfind("[fc", 0) == 0)) out.clear();
    }
  }
  close_socket(s);
  return out;
}

socket_t open_socket(int family, uint16_t port, uint16_t& bound_port) {
  const socket_t s = socket(family, SOCK_DGRAM, IPPROTO_UDP);
  if (s == kNoSocket) return s;
  Addr any;
  if (family == AF_INET6) {
    int only = 1;  // IPv6 only: IPv4 has its own socket
    setsockopt(s, IPPROTO_IPV6, IPV6_V6ONLY, reinterpret_cast<const char*>(&only), sizeof only);
    auto* v6 = reinterpret_cast<sockaddr_in6*>(&any.sa);
    v6->sin6_family = AF_INET6;  // any address: all zeros, as `any` starts
    v6->sin6_port = htons(port);
    any.len = sizeof(sockaddr_in6);
  } else {
    auto* v4 = reinterpret_cast<sockaddr_in*>(&any.sa);
    v4->sin_family = AF_INET;
    v4->sin_addr.s_addr = htonl(INADDR_ANY);
    v4->sin_port = htons(port);
    any.len = sizeof(sockaddr_in);
  }
  Addr bound;
  bound.len = sizeof bound.sa;
  if (bind(s, any.ptr(), any.len) != 0 || getsockname(s, reinterpret_cast<sockaddr*>(&bound.sa), &bound.len) != 0) {
    close_socket(s);
    return kNoSocket;
  }
#ifdef _WIN32
  u_long nonblocking = 1;
  ioctlsocket(s, FIONBIO, &nonblocking);
#else
  fcntl(s, F_SETFL, fcntl(s, F_GETFL, 0) | O_NONBLOCK);
#endif
  const std::string text = addr_text(bound);
  bound_port = static_cast<uint16_t>(std::atoi(text.c_str() + text.rfind(':') + 1));
  return s;
}

// Whether an IPv4 address is one only a home network or this computer can reach (TURN servers
// refuse those as peers).
bool private_v4(const Addr& a) {
  if (a.family() != AF_INET) return false;
  const uint32_t ip = ntohl(reinterpret_cast<const sockaddr_in*>(&a.sa)->sin_addr.s_addr);
  const uint32_t first = ip >> 24, second = (ip >> 16) & 255;
  return first == 10 || first == 127 || first == 0 || (first == 172 && second >= 16 && second < 32) ||
         (first == 192 && second == 168) || (first == 169 && second == 254) || (first == 100 && second >= 64 && second < 128);
}

std::string ip_of(const Addr& a) {
  const std::string t = addr_text(a);
  return t.substr(0, t.rfind(':'));
}

std::string random_transaction() {
  std::random_device rd;
  std::string t(12, '\0');
  for (auto& c : t) c = static_cast<char>(rd());
  return t;
}

}  // namespace

struct DirectPath::Impl {
  socket_t sock = kNoSocket;   // IPv4
  socket_t sock6 = kNoSocket;  // IPv6, when this computer has an internet address of that kind
  uint64_t token = 0;
  uint16_t port = 0;
  std::vector<std::string> local;  // "ip:port" this computer can be reached at without STUN
  std::string public_addr;         // as the internet sees it over IPv4 (STUN)
  bool changed = false;

  // STUN servers, looked up in the background (a name lookup can take seconds).
  std::mutex mutex;
  std::vector<Addr> stun;
  std::thread resolver;
  std::atomic<bool> resolved{false};
  uint8_t transaction[12] = {};
  uint64_t stun_ns = 0;
  int stun_sent = 0;

  // One way to a player: straight between the two computers, or through Cloudflare's TURN server.
  struct Route {
    bool up = false;
    Addr addr;  // where its datagrams come from (for the TURN route: as the TURN server sees it)
    uint64_t heard_ns = 0, probe_ns = 0, ping_ns = 0;
    int rtt = -1;
  };
  struct Peer {
    uint64_t token = 0;
    std::vector<Addr> candidates;
    std::vector<Addr> relays;  // of those, the ones that are the player's own TURN address
    Route direct, turn;
  };
  std::map<int, Peer> peers;

  // The TURN client (RFC 8656): an address on Cloudflare's TURN server that relays UDP to and from
  // the other players, for when the routers between two computers let nothing straight through.
  struct Request {
    uint16_t type = 0;
    std::vector<stun::Attr> attrs;  // without the credential, which is added when sent
    std::string ip;                 // CreatePermission: for whom
    uint64_t sent_ns = 0;
    int tries = 0, auth_tries = 0;
  };
  struct Turn {
    enum class State { Off, Resolving, Allocating, Ready, Failed };
    State state = State::Off;
    std::string user, pass, realm, nonce, key;
    std::vector<std::pair<std::string, std::string>> servers;  // host, port (UDP)
    std::vector<Addr> addrs;                                   // looked up, in the servers' order
    std::size_t at = 0;                                        // the one being tried
    Addr server;
    std::thread resolver;
    std::atomic<bool> resolved{false};
    std::string relayed;  // our address on the TURN server, "ip:port"
    uint64_t lifetime_s = 600, refresh_ns = 0, sent_ns = 0, failed_ns = 0;
    std::map<std::string, Request> pending;  // by transaction
    std::map<std::string, uint64_t> perms;   // peer IP -> when the server answered (0: asked)
    std::set<std::string> refused;           // peer IPs it won't relay to
    int failures = 0;                        // addresses not had in a row
    bool private_ok = false;                 // the server is on this computer or network (the bench)
  } turn;

  // Test modes. P64_DIRECT_MUTE="40-100": from 40 to 100 seconds after start the path neither sends
  // nor hears anything, as if the routers had stopped letting it through. P64_DIRECT_ONLY_TURN=1:
  // nothing goes straight to another player's computer, only through the TURN server (as between
  // two routers that let nothing through).
  uint64_t started_ns = 0, mute_from_ns = 0, mute_to_ns = 0;
  bool only_turn = false;
  bool muted(uint64_t now) const { return mute_to_ns && now - started_ns >= mute_from_ns && now - started_ns < mute_to_ns; }

  std::string datagram_bytes(uint8_t kind, uint64_t their_token, const std::string& payload) const {
    std::string d(kMagic, 4);
    d += static_cast<char>(kind);
    put64(d, token);
    put64(d, their_token);
    d += payload;
    return d;
  }

  void send_raw(const Addr& to, const std::string& d) {
    const socket_t s = to.family() == AF_INET6 ? sock6 : sock;
    if (s != kNoSocket) sendto(s, d.data(), static_cast<int>(d.size()), 0, to.ptr(), to.len);
  }

  // A datagram to a player, straight or through the TURN server.
  void datagram(const Addr& to, bool via_turn, uint8_t kind, uint64_t their_token, const std::string& payload = {}) {
    if (muted(SDL_GetTicksNS())) return;
    const std::string d = datagram_bytes(kind, their_token, payload);
    if (!via_turn) {
      if (!only_turn) send_raw(to, d);
      return;
    }
    if (turn.state != Turn::State::Ready || to.family() != AF_INET) return;
    turn.sent_ns = SDL_GetTicksNS();
    send_raw(turn.server, stun::encode(stun::kSendIndication, random_transaction(),
                                       {{stun::kXorPeerAddress, stun::xor_address(addr_text(to))}, {stun::kData, d}}));
  }

  // --- TURN ---

  void turn_request(uint16_t type, std::vector<stun::Attr> attrs, const std::string& ip, uint64_t now) {
    Request r;
    r.type = type;
    r.attrs = std::move(attrs);
    r.ip = ip;
    const std::string tx = random_transaction();
    turn_send(tx, r, now);
    turn.pending[tx] = std::move(r);
  }

  void turn_send(const std::string& tx, Request& r, uint64_t now) {
    std::vector<stun::Attr> attrs = r.attrs;
    std::string key;
    if (!turn.nonce.empty()) {
      attrs.push_back({stun::kUsername, turn.user});
      attrs.push_back({stun::kRealm, turn.realm});
      attrs.push_back({stun::kNonce, turn.nonce});
      key = turn.key;
    }
    r.sent_ns = now;
    ++r.tries;
    turn.sent_ns = now;
    if (!muted(now)) send_raw(turn.server, stun::encode(r.type, tx, attrs, key));
  }

  void turn_allocate(uint64_t now) {
    turn.pending.clear();
    turn.perms.clear();
    turn.state = Turn::State::Allocating;
    turn.server = turn.addrs[turn.at];
    // REQUESTED-TRANSPORT: UDP (17).
    turn_request(stun::kAllocateRequest, {{stun::kRequestedTransport, std::string("\x11\0\0\0", 4)}}, {}, now);
    SDL_Log("direct path: asking the TURN server %s for an address", addr_text(turn.server).c_str());
  }

  void turn_lost(const char* why, uint64_t now) {
    if (!turn.relayed.empty()) changed = true;
    turn.relayed.clear();
    turn.pending.clear();
    turn.perms.clear();
    turn.refused.clear();
    for (auto& [id, p] : peers) p.turn.up = false;
    turn.state = Turn::State::Failed;
    turn.failed_ns = now;
    ++turn.failures;
    SDL_Log("direct path: TURN %s; trying again in %llu s", why,
            static_cast<unsigned long long>(turn_retry_ns() / 1'000'000'000ull));
  }

  uint64_t turn_retry_ns() const { return kTurnRetryNs << std::min(std::max(turn.failures - 1, 0), 3); }

  // The server may relay to and from this address (a player's), for the next five minutes.
  void turn_permit(const Addr& a, uint64_t now) {
    if (turn.state != Turn::State::Ready || a.family() != AF_INET || (private_v4(a) && !turn.private_ok)) return;
    const std::string ip = ip_of(a);
    const auto it = turn.perms.find(ip);
    if (it != turn.perms.end() && (it->second == 0 || now - it->second < kPermissionRefreshNs)) return;
    turn.perms[ip] = 0;
    turn_request(stun::kCreatePermissionRequest, {{stun::kXorPeerAddress, stun::xor_address(ip + ":1")}}, ip, now);
  }

  // What came from the TURN server. False when it isn't TURN's (a STUN answer to the address question).
  bool turn_message(const std::string& data, uint64_t now, std::vector<std::pair<int, std::string>>& received) {
    stun::Message m;
    if (!stun::decode(data, m)) return false;
    if (m.type == stun::kDataIndication) {
      const std::string* peer = m.get(stun::kXorPeerAddress);
      const std::string* payload = m.get(stun::kData);
      Addr from;
      if (peer && payload && parse_addr(stun::read_xor_address(*peer), from)) on_datagram(*payload, from, true, now, received);
      return true;
    }
    const auto it = turn.pending.find(m.transaction);
    if (it == turn.pending.end()) return false;
    Request r = it->second;
    turn.pending.erase(it);
    const int error = m.error();
    if (error == 401 || error == 438) {
      // Asked to sign with the server's realm and a (new) nonce.
      const std::string* realm = m.get(stun::kRealm);
      const std::string* nonce = m.get(stun::kNonce);
      if (nonce && r.auth_tries < 2) {
        if (realm) turn.realm = *realm;
        turn.nonce = *nonce;
        turn.key = stun::long_term_key(turn.user, turn.realm, turn.pass);
        ++r.auth_tries;
        r.tries = 0;
        const std::string tx = random_transaction();
        turn_send(tx, r, now);
        turn.pending[tx] = std::move(r);
        return true;
      }
    }
    const bool ok = (m.type & 0x0110) == 0x0100;
    if (ok && m.get(stun::kMessageIntegrity) && !stun::integrity_ok(data, turn.key)) {
      SDL_Log("direct path: an answer from the TURN server isn't signed right; ignored");
      return true;
    }
    switch (r.type) {
      case stun::kAllocateRequest:
        if (ok) {
          const std::string* rel = m.get(stun::kXorRelayedAddress);
          turn.relayed = rel ? stun::read_xor_address(*rel) : std::string();
          if (turn.relayed.empty()) {
            turn_lost("gave no address", now);
            break;
          }
          if (const std::string* life = m.get(stun::kLifetime); life && life->size() == 4) {
            uint32_t secs = 0;
            for (int i = 0; i < 4; ++i) secs = secs << 8 | static_cast<uint8_t>((*life)[i]);
            turn.lifetime_s = std::max<uint32_t>(secs, 60);  // refreshed at half of it
          }
          turn.state = Turn::State::Ready;
          turn.failures = 0;
          turn.refresh_ns = now;
          changed = true;
          SDL_Log("direct path: the TURN server relays for this computer at %s (for %llu s at a time)",
                  turn.relayed.c_str(), static_cast<unsigned long long>(turn.lifetime_s));
          for (auto& [id, p] : peers) {
            for (const auto& c : p.candidates) turn_permit(c, now);
          }
        } else {
          SDL_Log("direct path: the TURN server refused an address (error %d)", error);
          turn_lost("refused", now);
        }
        break;
      case stun::kRefreshRequest:
        if (ok) {
          turn.refresh_ns = now;
        } else {
          turn_lost("dropped this computer's address", now);
        }
        break;
      case stun::kCreatePermissionRequest:
        turn.perms[r.ip] = now;  // asked again when the permission runs out
        if (ok) {
          turn.refused.erase(r.ip);
        } else if (turn.refused.insert(r.ip).second) {
          SDL_Log("direct path: the TURN server won't relay to %s (error %d)", r.ip.c_str(), error);
        }
        break;
      default:
        break;
    }
    return true;
  }

  void turn_update(uint64_t now) {
    if (turn.state == Turn::State::Resolving && turn.resolved) {
      if (turn.resolver.joinable()) turn.resolver.join();
      if (turn.addrs.empty()) {
        turn_lost("server's name couldn't be looked up", now);
      } else {
        turn.at = 0;
        turn_allocate(now);
      }
    }
    if (turn.state == Turn::State::Failed && now - turn.failed_ns >= turn_retry_ns() && !turn.addrs.empty()) {
      turn.at = 0;
      turn_allocate(now);
    }
    // Requests not answered are sent again; an address request that keeps failing tries the next
    // server address (another port).
    for (auto it = turn.pending.begin(); it != turn.pending.end();) {
      Request& r = it->second;
      if (now - r.sent_ns < kTurnResendNs) {
        ++it;
        continue;
      }
      if (r.tries < kTurnTries) {
        turn_send(it->first, r, now);
        ++it;
        continue;
      }
      const Request gone = r;
      it = turn.pending.erase(it);
      if (gone.type == stun::kAllocateRequest) {
        if (++turn.at < turn.addrs.size()) {
          turn_allocate(now);
        } else {
          turn_lost("server didn't answer", now);
        }
        return;
      }
      if (gone.type == stun::kRefreshRequest) {
        turn_lost("server stopped answering", now);
        return;
      }
      if (gone.type == stun::kCreatePermissionRequest) turn.perms.erase(gone.ip);
    }
    if (turn.state != Turn::State::Ready) return;
    if (now - turn.refresh_ns >= turn.lifetime_s * 1'000'000'000ull / 2 &&
        std::none_of(turn.pending.begin(), turn.pending.end(), [](const auto& p) { return p.second.type == stun::kRefreshRequest; })) {
      turn.refresh_ns = now;  // asked; set again by the answer
      turn_request(stun::kRefreshRequest, {}, {}, now);
    }
    for (auto& [id, p] : peers) {
      for (const auto& c : p.candidates) turn_permit(c, now);
    }
    // Keeps this router's door to the TURN server open while nothing else goes through it.
    if (now - turn.sent_ns >= kTurnKeepAliveNs) {
      turn.sent_ns = now;
      send_raw(turn.server, stun::encode(stun::kBindingRequest, random_transaction(), {}));
    }
  }

  // --- datagrams from the other players ---

  void on_datagram(const std::string& data, const Addr& from, bool via_turn, uint64_t now,
                   std::vector<std::pair<int, std::string>>& received) {
    if (data.size() < kHeader || std::memcmp(data.data(), kMagic, 4) != 0) return;
    const uint8_t kind = static_cast<uint8_t>(data[4]);
    const uint64_t from_token = get64(data.data() + 5), to_token = get64(data.data() + 13);
    if (to_token != token) return;
    auto it = std::find_if(peers.begin(), peers.end(), [&](const auto& p) { return p.second.token == from_token; });
    if (it == peers.end()) return;
    Peer& p = it->second;
    Route& route = via_turn ? p.turn : p.direct;
    route.heard_ns = now;
    if (!route.up || !same(route.addr, from)) {
      if (!route.up) {
        SDL_Log("direct path: player %d reached %s at %s", it->first, via_turn ? "through the TURN server" : "directly",
                addr_text(from).c_str());
      }
      route.addr = from;
      route.up = true;
      route.ping_ns = 0;
    }
    if (kind == kProbe) {
      datagram(from, via_turn, kAck, p.token);
    } else if (kind == kPing) {
      datagram(from, via_turn, kPong, p.token, data.substr(kHeader));
    } else if (kind == kPong && data.size() >= kHeader + 8) {
      const uint64_t sent = get64(data.data() + kHeader);
      if (sent <= now) route.rtt = static_cast<int>((now - sent) / 1'000'000ull);
    } else if (kind == kData) {
      received.emplace_back(it->first, data.substr(kHeader));
    }
  }

  void keep_route(int id, Peer& p, Route& route, bool via_turn, uint64_t now) {
    if (route.up && now > route.heard_ns && now - route.heard_ns > kDownAfterNs) {
      route.up = false;
      SDL_Log("direct path: player %d silent %s for %llu s", id, via_turn ? "through the TURN server" : "directly",
              static_cast<unsigned long long>((now - route.heard_ns) / 1'000'000'000ull));
    }
    if (!route.up && now - route.probe_ns >= kProbeEveryNs) {
      route.probe_ns = now;
      for (const auto& c : p.candidates) {
        if (!via_turn) {
          datagram(c, false, kProbe, p.token);
        } else if (c.family() == AF_INET) {
          const std::string ip = ip_of(c);
          const auto perm = turn.perms.find(ip);
          if (perm != turn.perms.end() && perm->second != 0 && !turn.refused.count(ip)) datagram(c, true, kProbe, p.token);
        }
      }
    }
    if (route.up && now - route.ping_ns >= kPingEveryNs) {
      route.ping_ns = now;
      std::string ts;
      put64(ts, now);
      datagram(route.addr, via_turn, kPing, p.token, ts);
    }
  }
};

DirectPath::DirectPath() : impl_(std::make_unique<Impl>()) {}
DirectPath::~DirectPath() { stop(); }

bool DirectPath::start() {
  stop();
  winsock();
  Impl& d = *impl_;
  d.sock = open_socket(AF_INET, 0, d.port);
  if (d.sock == kNoSocket) return false;
  d.started_ns = SDL_GetTicksNS();
  d.mute_from_ns = d.mute_to_ns = 0;
  if (const char* mute = std::getenv("P64_DIRECT_MUTE")) {
    double a = 0, b = 0;
    if (std::sscanf(mute, "%lf-%lf", &a, &b) == 2 && b > a) {
      d.mute_from_ns = static_cast<uint64_t>(a * 1e9);
      d.mute_to_ns = static_cast<uint64_t>(b * 1e9);
    }
  }
  const char* only = std::getenv("P64_DIRECT_ONLY_TURN");
  d.only_turn = only && *only && *only != '0';
  d.token = random64();
  d.local.clear();
  // IPv6 first: no router changes the address on the way, so it is the likeliest to get through.
  if (const std::string v6 = own_address(AF_INET6); !v6.empty()) {
    uint16_t port6 = 0;
    d.sock6 = open_socket(AF_INET6, d.port, port6);
    if (d.sock6 == kNoSocket) d.sock6 = open_socket(AF_INET6, 0, port6);
    if (d.sock6 != kNoSocket) d.local.push_back(v6 + ":" + std::to_string(port6));
  }
  if (const std::string lan = own_address(AF_INET); !lan.empty() && lan != "127.0.0.1") d.local.push_back(lan + ":" + std::to_string(d.port));
  d.local.push_back("127.0.0.1:" + std::to_string(d.port));  // two apps on one computer
  d.public_addr.clear();
  d.changed = true;
  d.stun_sent = 0;
  d.stun_ns = 0;
  std::random_device rd;
  for (auto& b : d.transaction) b = static_cast<uint8_t>(rd());
  d.resolved = false;
  d.resolver = std::thread([&d] {
    std::vector<Addr> found;
    for (const auto& server : kStunServers) {
      addrinfo hints{};
      hints.ai_family = AF_INET;
      hints.ai_socktype = SOCK_DGRAM;
      addrinfo* res = nullptr;
      if (getaddrinfo(server[0], server[1], &hints, &res) == 0 && res) {
        Addr a;
        std::memcpy(&a.sa, res->ai_addr, res->ai_addrlen);
        a.len = static_cast<socklen_t>(res->ai_addrlen);
        found.push_back(a);
        freeaddrinfo(res);
      }
    }
    std::lock_guard<std::mutex> lock(d.mutex);
    d.stun = std::move(found);
    d.resolved = true;
  });
  std::string where;
  for (const auto& a : d.local) where += (where.empty() ? "" : ", ") + a;
  SDL_Log("direct path: listening (%s)%s", where.c_str(), d.only_turn ? " [test: only through TURN]" : "");
  // The bench sets a TURN server of its own: "turn:127.0.0.1:3478?transport=udp|user|password".
  if (const char* t = std::getenv("P64_TURN")) {
    const std::string v = t;
    const auto a = v.find('|'), b = v.rfind('|');
    if (a != std::string::npos && b > a) set_turn({v.substr(0, a)}, v.substr(a + 1, b - a - 1), v.substr(b + 1));
  }
  return true;
}

void DirectPath::stop() {
  Impl& d = *impl_;
  if (d.resolver.joinable()) d.resolver.join();
  if (d.turn.resolver.joinable()) d.turn.resolver.join();
  if (d.sock != kNoSocket) close_socket(d.sock);
  if (d.sock6 != kNoSocket) close_socket(d.sock6);
  d.sock = d.sock6 = kNoSocket;
  d.peers.clear();
  d.stun.clear();
  d.public_addr.clear();
  d.local.clear();
  d.turn.state = Impl::Turn::State::Off;
  d.turn.pending.clear();
  d.turn.perms.clear();
  d.turn.refused.clear();
  d.turn.failures = 0;
  d.turn.relayed.clear();
  d.turn.addrs.clear();
  d.turn.user.clear();
  d.turn.nonce.clear();
  d.turn.key.clear();
}

bool DirectPath::running() const { return impl_->sock != kNoSocket; }

void DirectPath::set_turn(const std::vector<std::string>& urls, const std::string& username, const std::string& credential) {
  Impl& d = *impl_;
  if (d.sock == kNoSocket || username.empty() || credential.empty()) return;
  // An address the server gave stays tied to the credentials it was asked with: new ones (handed out
  // again after a reconnection) are used only once it is lost.
  if (d.turn.state == Impl::Turn::State::Allocating || d.turn.state == Impl::Turn::State::Ready) return;
  if (d.turn.resolver.joinable()) d.turn.resolver.join();
  d.turn.user = username;
  d.turn.pass = credential;
  d.turn.realm.clear();
  d.turn.nonce.clear();
  d.turn.key.clear();
  d.turn.servers.clear();
  // "turn:host:port?transport=udp" (UDP only: the relay itself is the path over TCP).
  for (const auto& u : urls) {
    if (u.rfind("turn:", 0) != 0) continue;
    std::string rest = u.substr(5);
    const auto q = rest.find('?');
    const std::string query = q == std::string::npos ? std::string() : rest.substr(q + 1);
    if (q != std::string::npos) rest.resize(q);
    if (!query.empty() && query.find("transport=udp") == std::string::npos) continue;
    const auto colon = rest.rfind(':');
    const std::string host = colon == std::string::npos ? rest : rest.substr(0, colon);
    const std::string port = colon == std::string::npos ? "3478" : rest.substr(colon + 1);
    if (!host.empty() && host.size() < 256) d.turn.servers.emplace_back(host, port);
  }
  if (d.turn.servers.empty()) return;
  d.turn.state = Impl::Turn::State::Resolving;
  d.turn.resolved = false;
  d.turn.addrs.clear();
  auto servers = d.turn.servers;
  d.turn.resolver = std::thread([&d, servers] {
    std::vector<Addr> found;
    for (const auto& [host, port] : servers) {
      addrinfo hints{};
      hints.ai_family = AF_INET;
      hints.ai_socktype = SOCK_DGRAM;
      addrinfo* res = nullptr;
      if (getaddrinfo(host.c_str(), port.c_str(), &hints, &res) == 0 && res) {
        Addr a;
        std::memcpy(&a.sa, res->ai_addr, res->ai_addrlen);
        a.len = static_cast<socklen_t>(res->ai_addrlen);
        found.push_back(a);
        freeaddrinfo(res);
      }
    }
    std::lock_guard<std::mutex> lock(d.mutex);
    d.turn.addrs = std::move(found);
    d.turn.private_ok = !d.turn.addrs.empty() && private_v4(d.turn.addrs[0]);
    d.turn.resolved = true;
  });
  SDL_Log("direct path: TURN credentials received (%zu server address%s)", d.turn.servers.size(),
          d.turn.servers.size() == 1 ? "" : "es");
}

std::string DirectPath::turn_state() const {
  const Impl::Turn& t = impl_->turn;
  switch (t.state) {
    case Impl::Turn::State::Off: return "off";
    case Impl::Turn::State::Resolving: return "looking up the server";
    case Impl::Turn::State::Allocating: return "asking " + addr_text(t.server);
    case Impl::Turn::State::Ready: return "ready at " + t.relayed;
    case Impl::Turn::State::Failed: return "not available for now";
  }
  return {};
}

std::string DirectPath::offer() const {
  const Impl& d = *impl_;
  if (d.sock == kNoSocket) return {};
  std::string out = "v1;" + hex64(d.token);
  if (!d.public_addr.empty()) out += ";" + d.public_addr;
  // The TURN address, marked "r" (apps before 0.5.0 can't read it and skip it).
  if (!d.turn.relayed.empty()) out += ";r" + d.turn.relayed;
  for (const auto& a : d.local) out += ";" + a;
  return out;
}

bool DirectPath::offer_changed() {
  const bool c = impl_->changed;
  impl_->changed = false;
  return c && running();
}

void DirectPath::set_peer(int id, const std::string& offer) {
  Impl& d = *impl_;
  // "v1;<token>;<address>;<address>..."
  std::vector<std::string> parts;
  std::size_t at = 0;
  while (at <= offer.size()) {
    const auto semi = offer.find(';', at);
    parts.push_back(offer.substr(at, semi == std::string::npos ? std::string::npos : semi - at));
    if (semi == std::string::npos) break;
    at = semi + 1;
  }
  if (parts.size() < 3 || parts[0] != "v1") return;
  const uint64_t token = std::strtoull(parts[1].c_str(), nullptr, 16);
  if (!token) return;
  Impl::Peer& p = d.peers[id];
  if (p.token != token) p = Impl::Peer{};  // a new link from that player
  p.token = token;
  p.candidates.clear();
  p.relays.clear();
  for (std::size_t i = 2; i < parts.size() && p.candidates.size() < kMaxCandidates; ++i) {
    const bool relay = !parts[i].empty() && parts[i][0] == 'r';
    Addr a;
    if (parse_addr(relay ? parts[i].substr(1) : parts[i], a) && (a.family() == AF_INET || d.sock6 != kNoSocket)) {
      p.candidates.push_back(a);
      if (relay) p.relays.push_back(a);
    }
  }
  p.direct.probe_ns = p.turn.probe_ns = 0;  // probe now
  const uint64_t now = SDL_GetTicksNS();
  for (const auto& c : p.candidates) d.turn_permit(c, now);
}

void DirectPath::remove_peer(int id) { impl_->peers.erase(id); }
void DirectPath::clear_peers() { impl_->peers.clear(); }

void DirectPath::update(std::vector<std::pair<int, std::string>>& received) {
  Impl& d = *impl_;
  if (d.sock == kNoSocket) return;
  const uint64_t now = SDL_GetTicksNS();

  // This computer's public IPv4 address, from STUN, asked from the socket the games will use (so the
  // router's door it opens is the one the other app needs).
  if (d.resolved && d.public_addr.empty() && d.stun_sent < kStunTries && now - d.stun_ns >= kStunEveryNs) {
    d.stun_ns = now;
    ++d.stun_sent;
    const std::string req = stun_request(d.transaction);
    std::lock_guard<std::mutex> lock(d.mutex);
    for (const auto& s : d.stun) sendto(d.sock, req.data(), static_cast<int>(req.size()), 0, s.ptr(), s.len);
  }
  d.turn_update(now);

  char buf[2048];
  for (const socket_t sock : {d.sock, d.sock6}) {
    if (sock == kNoSocket) continue;
    for (int n = 0; n < 256; ++n) {
      Addr from;
      from.len = sizeof from.sa;
      const auto got = recvfrom(sock, buf, sizeof buf, 0, reinterpret_cast<sockaddr*>(&from.sa), &from.len);
      if (got <= 0) break;
      if (d.muted(now)) continue;
      const std::string data(buf, static_cast<std::size_t>(got));
      const bool from_turn = d.turn.state != Impl::Turn::State::Off && d.turn.state != Impl::Turn::State::Resolving &&
                             same(from, d.turn.server);
      if (from_turn && d.turn_message(data, now, received)) continue;
      if (data.size() >= 20 && static_cast<uint8_t>(data[0]) == 0x01 && static_cast<uint8_t>(data[1]) == 0x01) {
        const std::string mapped = stun_mapped_address(data, d.transaction);
        if (!mapped.empty() && mapped != d.public_addr) {
          d.public_addr = mapped;
          d.changed = true;
          SDL_Log("direct path: the internet sees this computer at %s", mapped.c_str());
        }
        continue;
      }
      if (d.only_turn) continue;
      d.on_datagram(data, from, false, now, received);
    }
  }

  for (auto& [id, p] : d.peers) {
    d.keep_route(id, p, p.direct, false, now);
    if (d.turn.state == Impl::Turn::State::Ready) {
      d.keep_route(id, p, p.turn, true, now);
    } else if (p.turn.up) {
      p.turn.up = false;
    }
  }
}

bool DirectPath::up(int id) const {
  const auto it = impl_->peers.find(id);
  return it != impl_->peers.end() && (it->second.direct.up || it->second.turn.up);
}

bool DirectPath::relayed(int id) const {
  const auto it = impl_->peers.find(id);
  return it != impl_->peers.end() && !it->second.direct.up && it->second.turn.up;
}

bool DirectPath::send(int id, const std::string& payload) {
  Impl& d = *impl_;
  const auto it = d.peers.find(id);
  if (d.sock == kNoSocket || it == d.peers.end() || payload.size() > kMaxPayload) return false;
  Impl::Peer& p = it->second;
  const uint64_t now = SDL_GetTicksNS();
  bool sent = false;
  if (p.direct.up) {
    d.datagram(p.direct.addr, false, kData, p.token, payload);
    sent = true;
  }
  // Through the TURN server too while the straight way is down or has gone quiet for a moment.
  if (p.turn.up && (!p.direct.up || now - p.direct.heard_ns > kQuietNs)) {
    d.datagram(p.turn.addr, true, kData, p.token, payload);
    sent = true;
  }
  return sent;
}

int DirectPath::rtt_ms(int id) const {
  const auto it = impl_->peers.find(id);
  if (it == impl_->peers.end()) return -1;
  const Impl::Peer& p = it->second;
  if (p.direct.up && p.direct.rtt >= 0) return p.direct.rtt;
  return p.turn.up ? p.turn.rtt : p.direct.rtt;
}

std::string DirectPath::describe(int id) const {
  const Impl& d = *impl_;
  const auto it = d.peers.find(id);
  if (!running()) return "off";
  if (it == d.peers.end()) return "no offer yet";
  const Impl::Peer& p = it->second;
  const auto ms = [](int rtt) { return rtt >= 0 ? " " + std::to_string(rtt) + " ms" : std::string(); };
  std::string out;
  if (p.direct.up) {
    const bool their_turn = std::any_of(p.relays.begin(), p.relays.end(), [&](const Addr& r) { return same(r, p.direct.addr); });
    out = "up" + ms(p.direct.rtt) + " via " + addr_text(p.direct.addr) + (their_turn ? " (their TURN address)" : "");
  } else {
    out = "trying " + std::to_string(p.candidates.size()) + " address" + (p.candidates.size() == 1 ? "" : "es");
  }
  if (d.turn.state != Impl::Turn::State::Off) {
    out += "; TURN: ";
    out += p.turn.up ? "up" + ms(p.turn.rtt) + " via " + addr_text(p.turn.addr) : turn_state();
  }
  return out;
}

std::string DirectPath::stun_request(const uint8_t transaction[12]) {
  std::string r;
  r += static_cast<char>(0x00);
  r += static_cast<char>(0x01);  // Binding request
  r += static_cast<char>(0x00);
  r += static_cast<char>(0x00);  // no attributes
  for (int i = 3; i >= 0; --i) r += static_cast<char>((kStunCookie >> (8 * i)) & 0xFF);
  r.append(reinterpret_cast<const char*>(transaction), 12);
  return r;
}

std::string DirectPath::stun_mapped_address(const std::string& response, const uint8_t transaction[12]) {
  const auto u8 = [&](std::size_t i) { return static_cast<uint8_t>(response[i]); };
  if (response.size() < 20 || u8(0) != 0x01 || u8(1) != 0x01) return {};  // Binding success response
  const uint32_t cookie = static_cast<uint32_t>(u8(4)) << 24 | u8(5) << 16 | u8(6) << 8 | u8(7);
  if (cookie != kStunCookie || std::memcmp(response.data() + 8, transaction, 12) != 0) return {};
  const std::size_t length = static_cast<std::size_t>(u8(2) << 8 | u8(3));
  std::size_t at = 20;
  std::string plain;
  while (at + 4 <= response.size() && at + 4 <= 20 + length) {
    const unsigned type = static_cast<unsigned>(u8(at) << 8 | u8(at + 1));
    const std::size_t len = static_cast<std::size_t>(u8(at + 2) << 8 | u8(at + 3));
    if (at + 4 + len > response.size()) break;
    // XOR-MAPPED-ADDRESS (0x0020), or the older MAPPED-ADDRESS (0x0001); IPv4 only.
    if ((type == 0x0020 || type == 0x0001) && len >= 8 && u8(at + 5) == 0x01) {
      uint16_t port = static_cast<uint16_t>(u8(at + 6) << 8 | u8(at + 7));
      uint32_t ip = static_cast<uint32_t>(u8(at + 8)) << 24 | u8(at + 9) << 16 | u8(at + 10) << 8 | u8(at + 11);
      if (type == 0x0020) {
        port ^= static_cast<uint16_t>(kStunCookie >> 16);
        ip ^= kStunCookie;
      }
      const std::string text = std::to_string(ip >> 24) + "." + std::to_string((ip >> 16) & 255) + "." +
                               std::to_string((ip >> 8) & 255) + "." + std::to_string(ip & 255) + ":" + std::to_string(port);
      if (type == 0x0020) return text;
      plain = text;
    }
    at += 4 + (len + 3) / 4 * 4;
  }
  return plain;
}

}  // namespace p64::net
