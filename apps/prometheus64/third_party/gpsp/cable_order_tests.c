// The cable order fix in gpSP's Pokemon link cable (cable_order.cmake), on the second Game Boy,
// with no game: the first Game Boy's packets are fed in as they would arrive over a long
// connection, and what the second game would see on its link registers is checked.
//   - A state change from the first waits behind the data packets it sent before it.
//   - When the second game re-links first, the first's old packets are dropped and the second
//     doesn't finish re-linking until the first has re-linked too.
#include <stdio.h>
#include <string.h>

#include "common.h"

u16 io_registers[512];
u32 netplay_num_clients = 2, netplay_client_id = 1;
int serial_mode;

static unsigned sent_states[4096];
static unsigned sent_count;
void netpacket_send(uint16_t client_id, const void* buf, size_t len) {
  (void)client_id;
  const u8* b = (const u8*)buf;
  if (len >= 8 && sent_count < 4096) sent_states[sent_count++] = (unsigned)(b[6] << 8 | b[7]);
}

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); ++fails; } } while (0)

enum { PREINIT = 0, HANDSHAKE = 1, CONNECTED = 2 };

static u32 be(u32 v) { return (v >> 24) | ((v >> 8) & 0xFF00) | ((v << 8) & 0xFF0000) | (v << 24); }

// A packet from the first Game Boy: its state and, optionally, 8 words of data.
static void from_master(unsigned state, const u16* words) {
  u32 pkt[6] = {be(0x4d504b31), be(state | (words ? 0x80000000u : 0)), 0, 0, 0, 0};
  if (words)
    for (int i = 0; i < 4; i++) pkt[2 + i] = be((u32)words[2 * i] << 16 | words[2 * i + 1]);
  serialpoke_net_receive(pkt, sizeof pkt, 0);
}

// One transfer clocked by the pretend master (connected pace: 9 a frame). True if it clocked.
static bool transfer(void) { return serialpoke_update(280896 / 9 + 1); }
// Enough cycles for one transfer at the handshake pace (1 a frame).
static bool slow_transfer(void) { return serialpoke_update(280896 + 1); }

static unsigned last_state(void) { return sent_count ? sent_states[sent_count - 1] : 99; }

int main(void) {
  serialproto_reset();
  // The first link: the first Game Boy shakes hands, the second answers, the first connects.
  write_ioreg(REG_SIOMLT_SEND, 0xB9A0);  // the second game's handshake word
  from_master(HANDSHAKE, NULL);
  for (int i = 0; i < 4 && last_state() != HANDSHAKE; i++) slow_transfer();
  CHECK(last_state() == HANDSHAKE);
  from_master(CONNECTED, NULL);
  for (int i = 0; i < 4 && last_state() != CONNECTED; i++) slow_transfer();
  CHECK(last_state() == CONNECTED);

  // Connected. The first sends five packets, then re-links (its handshake state follows them).
  write_ioreg(REG_SIOMLT_SEND, 0x1111);
  u16 words[8];
  for (int p = 0; p < 5; p++) {
    for (int w = 0; w < 8; w++) words[w] = (u16)(0x100 * (p + 1) + w + 1);
    from_master(CONNECTED, words);
  }
  from_master(HANDSHAKE, NULL);
  // All five reach the second game, word by word, before the first's handshake shows.
  int seen = 0;
  for (int t = 0; t < 45; t++) {
    CHECK(transfer());
    const u16 got = read_ioreg(REG_SIOMULTI0);
    if (got >= 0x101 && got <= 0x508) seen++;
  }
  CHECK(seen == 40);
  // Now the handshake: the second game is asked to shake hands (the pretend master's handshake).
  sent_count = 0;
  write_ioreg(REG_SIOMLT_SEND, 0xB9A0);
  for (int i = 0; i < 20 && last_state() != HANDSHAKE; i++) slow_transfer();
  CHECK(last_state() == HANDSHAKE);
  from_master(CONNECTED, NULL);
  for (int i = 0; i < 4 && last_state() != CONNECTED; i++) slow_transfer();
  CHECK(last_state() == CONNECTED);

  // The second game re-links first: the first's last packets of the old link are still on their
  // way (three queued), and the second game sends its handshake word.
  write_ioreg(REG_SIOMLT_SEND, 0x2222);
  for (int p = 0; p < 3; p++) {
    for (int w = 0; w < 8; w++) words[w] = (u16)(0x700 + 0x10 * p + w + 1);
    from_master(CONNECTED, words);
  }
  write_ioreg(REG_SIOMLT_SEND, 0xB9A0);
  int clocked = 0;
  for (int t = 0; t < 30; t++) clocked += transfer();
  // It noticed its own re-link within 19 transfers, then gets no clock: the first hasn't re-linked.
  CHECK(clocked <= 20);
  sent_count = 0;
  clocked = 0;
  for (int t = 0; t < 60; t++) clocked += transfer();
  CHECK(clocked == 0);
  CHECK(sent_count == 0);  // it doesn't pretend to have connected
  // The first re-links: handshake, then connected; the new link's first packet follows.
  from_master(HANDSHAKE, NULL);
  for (int i = 0; i < 4 && last_state() != HANDSHAKE; i++) slow_transfer();
  CHECK(last_state() == HANDSHAKE);
  from_master(CONNECTED, NULL);
  for (int w = 0; w < 8; w++) words[w] = (u16)(0x900 + w + 1);
  from_master(CONNECTED, words);
  for (int i = 0; i < 4 && last_state() != CONNECTED; i++) slow_transfer();
  CHECK(last_state() == CONNECTED);
  // The second game reads the new link's packet, never the old link's.
  write_ioreg(REG_SIOMLT_SEND, 0x3333);
  int fresh = 0, stale = 0;
  for (int t = 0; t < 18; t++) {
    transfer();
    const u16 got = read_ioreg(REG_SIOMULTI0);
    if (got >= 0x901 && got <= 0x908) fresh++;
    if (got >= 0x701 && got <= 0x728) stale++;
  }
  CHECK(fresh == 8);
  CHECK(stale == 0);

  printf("cable order tests: %s (%d failures)\n", fails ? "FAILED" : "all passed", fails);
  return fails ? 1 : 0;
}
