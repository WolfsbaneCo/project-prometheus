// Checks that the relay hands out TURN credentials when it has a TURN key, against a stand-in for
// Cloudflare's TURN API on port 8788. Run the relay with:
//   npx wrangler dev --port 8787 --var GROUP_KEY:dev-group-key --var TURN_KEY_ID:test-key-id \
//     --var TURN_KEY_TOKEN:test-key-token --var TURN_API:http://127.0.0.1:8788
// and then `npm run test:turn`.
import assert from "node:assert/strict";
import http from "node:http";

const RELAY = process.env.RELAY || "ws://127.0.0.1:8787";
const KEY = process.env.KEY || "dev-group-key";
let asked = 0;

const api = http.createServer((req, res) => {
  let body = "";
  req.on("data", (c) => (body += c));
  req.on("end", () => {
    asked++;
    assert.equal(req.method, "POST");
    assert.equal(req.url, "/v1/turn/keys/test-key-id/credentials/generate-ice-servers");
    assert.equal(req.headers.authorization, "Bearer test-key-token");
    assert.equal(JSON.parse(body).ttl, 172800);
    res.writeHead(201, { "Content-Type": "application/json" });
    res.end(
      JSON.stringify({
        iceServers: [
          { urls: ["stun:stun.cloudflare.com:3478"] },
          {
            urls: ["turn:turn.cloudflare.com:3478?transport=udp", "turns:turn.cloudflare.com:443?transport=tcp"],
            username: "u-1",
            credential: "c-1",
          },
        ],
      }),
    );
  });
});
await new Promise((r) => api.listen(8788, "127.0.0.1", r));

function open(path) {
  return new Promise((resolve, reject) => {
    const ws = new WebSocket(`${RELAY}${path}`);
    const queue = [];
    const waiters = [];
    ws.onmessage = (e) => {
      const msg = JSON.parse(e.data);
      const w = waiters.shift();
      if (w) w(msg);
      else queue.push(msg);
    };
    ws.next = () => new Promise((r) => (queue.length ? r(queue.shift()) : waiters.push(r)));
    ws.onopen = () => resolve(ws);
    ws.onerror = () => reject(new Error(`could not open ${path}`));
  });
}

const q = `?app=prometheus64&key=${KEY}&v=2`;
const host = await open(`/v1/host${q}&name=Alex`);
const welcome = await host.next();
assert.equal(welcome.t, "welcome");
// The credentials follow the welcome; only the TURN addresses are passed on.
assert.deepEqual(await host.next(), {
  t: "turn",
  urls: ["turn:turn.cloudflare.com:3478?transport=udp"],
  username: "u-1",
  credential: "c-1",
});
const guest = await open(`/v1/rooms/${welcome.code}${q}&name=Sam`);
assert.equal((await guest.next()).t, "welcome");
assert.equal((await guest.next()).t, "turn");
assert.equal((await host.next()).t, "join");
// One room asks Cloudflare once.
assert.equal(asked, 1);
host.close();
guest.close();
api.close();
console.log("turn: all checks passed");
