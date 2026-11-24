# Project Prometheus: the cable's state changes kept in order with its data (gpSP's serial_proto.c).
# Included by CMakeLists.txt, which explains why; each piece must be found exactly as written, or the
# build stops (gpSP's file changed: re-check the fix).

p64_gpsp_patch(P64_SERIAL_PATCHED "      u8 count;                  // Number of queued packets
      u8 recvd;                  // Whether we are sending any data
      u8 timeout;                // Number of frames since last heard from.
    } peer[4];                   // One of them not used really

    u16 checksum;"
  "      u8 count;                  // Number of queued packets
      u8 recvd;                  // Whether we are sending any data
      u8 timeout;                // Number of frames since last heard from.
      u16 pstate[8];             // Project Prometheus: state changes not applied yet, in order,
      u8 pafter[8];              // each behind this many of the queued packets
      u8 pcount;
    } peer[4];                   // One of them not used really

    u16 checksum;")

p64_gpsp_patch(P64_SERIAL_PATCHED "    unsigned frcnt;              // Frame counter for events.
  } poke;"
  "    unsigned frcnt;              // Frame counter for events.
    u8 master_left;              // Project Prometheus: the master re-linked since we last connected
  } poke;")

p64_gpsp_patch(P64_SERIAL_PATCHED "static void serialpoke_senddata(u16 state, const u16 *packet) {"
  "// Project Prometheus: a peer's cable state changes in the order it sent them, after the data
// packets it sent before them. Applied at once, a change overtook the packets still queued here
// (a long connection queues several): when the games re-link to enter the trade room, the second
// Game Boy's pretend master stopped clocking while its game still had the first's last packets
// to read (\"Communication error\" within ten frames), or the second Game Boy finished re-linking
// on its own and read the old link's packets as the new link's.
static void poke_apply_due(u32 i) {
  while (serstate.poke.peer[i].pcount && serstate.poke.peer[i].pafter[0] == 0) {
    serstate.poke.peer[i].state = serstate.poke.peer[i].pstate[0];
    if (i == 0 && serstate.poke.peer[0].state != STATE_CONNECTED)
      serstate.poke.master_left = 1;
    serstate.poke.peer[i].pcount--;
    memmove(&serstate.poke.peer[i].pstate[0], &serstate.poke.peer[i].pstate[1],
            serstate.poke.peer[i].pcount * sizeof(serstate.poke.peer[i].pstate[0]));
    memmove(&serstate.poke.peer[i].pafter[0], &serstate.poke.peer[i].pafter[1],
            serstate.poke.peer[i].pcount * sizeof(serstate.poke.peer[i].pafter[0]));
  }
}

// One of peer i's data packets was used: the state changes behind it come closer.
static void poke_consumed(u32 i) {
  unsigned k;
  for (k = 0; k < serstate.poke.peer[i].pcount; k++)
    if (serstate.poke.peer[i].pafter[k])
      serstate.poke.peer[i].pafter[k]--;
  poke_apply_due(i);
}

// Drops peer i's data packets that came before its next state change (all of them if none is
// waiting): the old link's last packets, once this game has left that link.
static void poke_drop_old(u32 i) {
  unsigned k, n = serstate.poke.peer[i].pcount ? serstate.poke.peer[i].pafter[0] : serstate.poke.peer[i].count;
  if (n > serstate.poke.peer[i].count)
    n = serstate.poke.peer[i].count;
  if (n) {
    serstate.poke.peer[i].count -= n;
    memmove(serstate.poke.peer[i].data[0], serstate.poke.peer[i].data[n],
            serstate.poke.peer[i].count * 8 * sizeof(u16));
    for (k = 0; k < serstate.poke.peer[i].pcount; k++)
      serstate.poke.peer[i].pafter[k] = serstate.poke.peer[i].pafter[k] > n ? serstate.poke.peer[i].pafter[k] - n : 0;
  }
  poke_apply_due(i);
}

// Drops all of peer i's data packets; its state changes all apply.
static void poke_drop_all(u32 i) {
  unsigned k;
  serstate.poke.peer[i].count = 0;
  for (k = 0; k < serstate.poke.peer[i].pcount; k++)
    serstate.poke.peer[i].pafter[k] = 0;
  poke_apply_due(i);
}

static void serialpoke_senddata(u16 state, const u16 *packet) {")

p64_gpsp_patch(P64_SERIAL_PATCHED "  else if (serstate.poke.peer[0].state == STATE_HANDSHAKE) {
    // Check if our peers are ready.
    for (i = 1; i <= 3; i++)"
  "  else if (serstate.poke.peer[0].state == STATE_HANDSHAKE) {
    // Project Prometheus: the peers' packets from the old link go, so their handshake shows.
    for (i = 1; i <= 3; i++)
      poke_drop_old(i);
    // Check if our peers are ready.
    for (i = 1; i <= 3; i++)")

p64_gpsp_patch(P64_SERIAL_PATCHED "        serstate.poke.peer[i].count = 0;    // Drop data packets"
  "        poke_drop_all(i);    // Drop data packets")

p64_gpsp_patch(P64_SERIAL_PATCHED "        // Consume data packet.
        for (i = 1; i <= 3; i++) {
          if (serstate.poke.peer[i].recvd) {
            if (--serstate.poke.peer[i].count) {
              memmove(serstate.poke.peer[i].data[0],
                      serstate.poke.peer[i].data[1],
                      serstate.poke.peer[i].count * 8 * sizeof(u16));
            }
          }
        }"
  "        // Consume data packet.
        for (i = 1; i <= 3; i++) {
          if (serstate.poke.peer[i].recvd) {
            if (--serstate.poke.peer[i].count) {
              memmove(serstate.poke.peer[i].data[0],
                      serstate.poke.peer[i].data[1],
                      serstate.poke.peer[i].count * 8 * sizeof(u16));
            }
            poke_consumed(i);
          }
        }")

p64_gpsp_patch(P64_SERIAL_PATCHED "            serstate.poke.offset = 0;
            for (i = 0; i <= 3; i++) {
              if (serstate.poke.peer[i].recvd) {
                if (--serstate.poke.peer[i].count)
                  memmove(serstate.poke.peer[i].data[0],
                          serstate.poke.peer[i].data[1],
                          serstate.poke.peer[i].count * 8 * sizeof(u16));
              }
            }"
  "            serstate.poke.offset = 0;
            for (i = 0; i <= 3; i++) {
              if (serstate.poke.peer[i].recvd) {
                if (--serstate.poke.peer[i].count)
                  memmove(serstate.poke.peer[i].data[0],
                          serstate.poke.peer[i].data[1],
                          serstate.poke.peer[i].count * 8 * sizeof(u16));
                if (i != netplay_client_id)
                  poke_consumed(i);
              }
            }")

p64_gpsp_patch(P64_SERIAL_PATCHED "    // Check which state the master is in and try to act accordingly.
    if (serstate.poke.peer[0].state == STATE_PREINIT)"
  "    // Project Prometheus: while this game is out of the link and the master hasn't re-linked since,
    // the master's packets still queued are the old link's last ones: they go, so the master's
    // state changes behind them come through.
    if (serstate.poke.peer[netplay_client_id].state != STATE_CONNECTED && !serstate.poke.master_left)
      poke_drop_old(0);

    // Check which state the master is in and try to act accordingly.
    if (serstate.poke.peer[0].state == STATE_PREINIT)")

p64_gpsp_patch(P64_SERIAL_PATCHED "      // Connected mode, if we are still in handshake, simulate a MASTER sync
      if (serstate.poke.peer[netplay_client_id].state == STATE_HANDSHAKE) {
        SRPT_DEBUG_LOG(\"Triggering IRQ for master handshake (handshake->connected).\\n\");
        serstate.poke.peer[netplay_client_id].state = STATE_CONNECTED;"
  "      // Connected mode, if we are still in handshake, simulate a MASTER sync
      // Project Prometheus: only once the real master has re-linked too (since this game was last
      // connected); until then no clock, as from a master that isn't sending.
      if (serstate.poke.peer[netplay_client_id].state == STATE_HANDSHAKE && !serstate.poke.master_left)
        return false;
      if (serstate.poke.peer[netplay_client_id].state == STATE_HANDSHAKE) {
        SRPT_DEBUG_LOG(\"Triggering IRQ for master handshake (handshake->connected).\\n\");
        serstate.poke.master_left = 0;
        serstate.poke.peer[netplay_client_id].state = STATE_CONNECTED;")

p64_gpsp_patch(P64_SERIAL_PATCHED "    serstate.poke.peer[client_id].state = flags & 0xFFFF;"
  "    {
      // Project Prometheus: in order, behind the packets that came before it.
      const u16 st = flags & 0xFFFF;
      const u8 pc = serstate.poke.peer[client_id].pcount;
      const u16 latest = pc ? serstate.poke.peer[client_id].pstate[pc - 1] : serstate.poke.peer[client_id].state;
      if (st != latest) {
        if (pc >= 8) {
          serstate.poke.peer[client_id].pafter[0] = 0;  // never expected: the oldest change applies now
          poke_apply_due(client_id);
        }
        serstate.poke.peer[client_id].pstate[serstate.poke.peer[client_id].pcount] = st;
        serstate.poke.peer[client_id].pafter[serstate.poke.peer[client_id].pcount] = serstate.poke.peer[client_id].count;
        serstate.poke.peer[client_id].pcount++;
        poke_apply_due(client_id);
      }
    }")
