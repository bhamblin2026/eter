// Protocol test against a running Éter (started with ETER_RCTL_TEST=<dir> ETER_RCTL_FILL=1, remote control on).
// Usage: node test/client-test.mjs <dir with code.txt> [host] [port]
import { readFileSync } from "node:fs";
import { pair, EterClient, checkNumber } from "./build/eter-client.js";

const [dir, host = "127.0.0.1", port = "8770"] = process.argv.slice(2);
const code = readFileSync(`${dir}/code.txt`, "utf8").trim();
let fails = 0;
const ok = (c, m) => { console.log(`${c ? "OK  " : "FAIL"} ${m}`); if (!c) fails++; };

let check = "";
const p = await pair(host, Number(port), code, "Stream Deck teszt", (c) => { check = c; });
const shown = readFileSync(`${dir}/check.txt`, "utf8").trim();
ok(check === shown, `check number matches Éter (${check})`);
ok(p.id.length === 12, `device id ${p.id}`);

const c = new EterClient(p);
const st = await c.poll();
ok(st.v === 1 && typeof st.seq === "number", "signed state verified");
ok(c.rights.has("live") && c.rights.has("stop"), `rights: ${[...c.rights]}`);
ok((st.carts ?? []).length > 0 && st.carts[0].cartSlots.length > 0, `carts: ${st.carts?.[0]?.name} (${st.carts?.[0]?.cartSlots.length} buttons)`);

let seq = await c.send("auto", { on: true });
let r = await c.result(seq);
ok(r && r.ok, `auto on acknowledged: ${r?.msg}`);
await c.poll();
ok(c.state.auto === true, "state shows auto on");

seq = await c.send("cart", { wall: st.carts[0].id, slot: st.carts[0].cartSlots[0].s });
r = await c.result(seq);
ok(r && r.ok, `cart acknowledged: ${r?.msg}`);

seq = await c.send("next");
r = await c.result(seq);
ok(r && r.ok, `next acknowledged: ${r?.msg}`);

seq = await c.send("cart", { wall: 999999, slot: 0 });
r = await c.result(seq);
ok(r && !r.ok, `unknown cartwall refused: ${r?.msg}`);

seq = await c.send("auto", { on: false });
r = await c.result(seq);
ok(r && r.ok, "auto off acknowledged");
console.log(fails ? `${fails} FAILED` : "all passed");
process.exit(fails ? 1 : 0);
