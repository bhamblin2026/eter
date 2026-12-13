// End-to-end test of the built plugin with a stand-in for the Stream Deck application (the WebSocket protocol), against a
// running Éter (ETER_RCTL_TEST=<dir> ETER_RCTL_FILL=1, remote control on). Usage: node test/plugin-test.mjs <dir with code.txt>
import { spawn } from "node:child_process";
import { readFileSync } from "node:fs";
import { WebSocketServer } from "ws";

const dir = process.argv[2];
const code = readFileSync(`${dir}/code.txt`, "utf8").trim();
let fails = 0;
const ok = (c, m) => { console.log(`${c ? "OK  " : "FAIL"} ${m}`); if (!c) fails++; };
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

const wss = new WebSocketServer({ port: 0 });
const port = wss.address().port;
const log = [];                       // every message from the plugin
let ws;
const send = (m) => ws.send(JSON.stringify(m));
const last = (pred) => [...log].reverse().find(pred);
const waitFor = async (pred, ms = 8000) => { const t = Date.now(); for (;;) { const m = last(pred); if (m) return m; if (Date.now() - t > ms) return null; await sleep(100); } };
const svg = (m) => decodeURIComponent((m?.payload?.image ?? "").replace("data:image/svg+xml,", ""));
const GLOBAL = { settings: {} };

wss.on("connection", (sock) => {
	ws = sock;
	sock.on("message", (data) => {
		const m = JSON.parse(data.toString());
		log.push(m);
		if (m.event === "getGlobalSettings") send({ event: "didReceiveGlobalSettings", payload: { settings: GLOBAL.settings } });
		if (m.event === "setGlobalSettings") GLOBAL.settings = m.payload;
	});
});

const plugin = spawn("node", ["bin/plugin.js", "-port", String(port), "-pluginUUID", "PLUGIN1", "-registerEvent", "registerPlugin",
	"-info", JSON.stringify({ application: { font: "Arial", language: "en", platform: "windows", platformVersion: "10.0", version: "7.1.0.1" }, plugin: { uuid: "hu.eter.streamdeck", version: "0.1.0.0" }, devicePixelRatio: 1, colors: {}, devices: [{ id: "DEV1", name: "Test", size: { columns: 5, rows: 3 }, type: 0 }] })],
	{ cwd: "hu.eter.streamdeck.sdPlugin", stdio: ["ignore", "inherit", "inherit"] });

await waitFor((m) => m.event === "registerPlugin" || m.event === "getGlobalSettings");
send({ event: "deviceDidConnect", device: "DEV1", deviceInfo: { name: "Test", type: 0, size: { columns: 5, rows: 3 } } });
const U = "hu.eter.streamdeck.";
const ctx = { next: "C1", auto: "C2", stop: "C3", cart: "C4" };
let col = 0;
for (const k of Object.keys(ctx)) send({ event: "willAppear", action: U + k, context: ctx[k], device: "DEV1", payload: { settings: {}, coordinates: { column: col++, row: 0 }, controller: "Keypad", isInMultiAction: false, state: 0 } });
await sleep(800);
const img = (k) => svg(last((m) => m.event === "setImage" && m.context === ctx[k]));
ok(img("next").includes("not paired"), "unpaired: NEXT key says not paired");
ok(img("cart").includes("not paired"), "unpaired: CART key says not paired");

// Pairing from the property inspector (the panel of the NEXT key is open).
send({ event: "propertyInspectorDidAppear", action: U + "next", context: "C1", device: "DEV1" });
send({ event: "sendToPlugin", action: U + "next", context: "C1", payload: { event: "pair", host: "127.0.0.1", port: 8770, code, name: "Stream Deck plugin test" } });
const chk = await waitFor((m) => m.event === "sendToPropertyInspector" && m.payload?.pair?.state === "check", 8000);
ok(!!chk, `plugin shows the check number: ${chk?.payload?.pair?.check}`);
const sg = await waitFor((m) => m.event === "setGlobalSettings" && m.payload?.id, 15000);
ok(!!sg && !!sg.payload.sk, "pairing stored in the global settings");
await sleep(2500);
ok(img("next").includes("NEXT") && !img("next").includes("not paired"), "paired: NEXT key shows NEXT");
ok(img("auto").includes("off") || img("auto").includes("ON"), "AUTO key shows its state");

send({ event: "sendToPlugin", action: U + "cart", context: "C1", payload: { event: "getCarts" } });
const carts = await waitFor((m) => m.event === "sendToPropertyInspector" && m.payload?.event === "carts" && m.payload.carts?.length);
ok(!!carts, `cart list for the panel: ${carts?.payload?.carts?.[0]?.name}`);
const wall = carts.payload.carts[0];
send({ event: "willAppear", action: U + "cart", context: "C5", device: "DEV1", payload: { settings: { wall: wall.id, slot: wall.cartSlots[1].s }, coordinates: { column: 4, row: 1 }, controller: "Keypad", isInMultiAction: false, state: 0 } });
await sleep(1500);
const cartImg = svg(last((m) => m.event === "setImage" && m.context === "C5"));
ok(cartImg.includes(wall.cartSlots[1].color) && cartImg.includes(wall.cartSlots[1].label.split(" ")[0]), `cart key shows Éter's label and colour (${wall.cartSlots[1].label})`);

const press = async (k, c) => {
	const before = log.length;
	send({ event: "keyDown", action: U + k, context: c, device: "DEV1", payload: { settings: {}, coordinates: { column: 0, row: 0 }, state: 0, isInMultiAction: false } });
	send({ event: "keyUp", action: U + k, context: c, device: "DEV1", payload: { settings: {}, coordinates: { column: 0, row: 0 }, state: 0, isInMultiAction: false } });
	const t = Date.now();
	while (Date.now() - t < 6000) {
		const m = log.slice(before).find((x) => (x.event === "showOk" || x.event === "showAlert") && x.context === c);
		if (m) return m.event;
		await sleep(100);
	}
	return "none";
};
ok((await press("auto", "C2")) === "showOk", "AUTO press: Éter accepted (check mark)");
await sleep(1500);
ok(img("auto").includes("ON"), "AUTO key now shows ON");
ok((await press("auto", "C2")) === "showOk", "AUTO press again: off");
ok((await press("next", "C1")) === "showOk", "NEXT press accepted");
send({ event: "willAppear", action: U + "cart", context: "C5", device: "DEV1", payload: { settings: { wall: wall.id, slot: wall.cartSlots[1].s }, coordinates: { column: 4, row: 1 }, controller: "Keypad", isInMultiAction: false, state: 0 } });
const cartPress = async () => {
	const before = log.length;
	send({ event: "keyDown", action: U + "cart", context: "C5", device: "DEV1", payload: { settings: { wall: wall.id, slot: wall.cartSlots[1].s }, coordinates: { column: 4, row: 1 }, state: 0, isInMultiAction: false } });
	const t = Date.now();
	while (Date.now() - t < 6000) { const m = log.slice(before).find((x) => (x.event === "showOk" || x.event === "showAlert") && x.context === "C5"); if (m) return m.event; await sleep(100); }
	return "none";
};
ok((await cartPress()) === "showOk", "CART press accepted");
// Stop needs two presses.
const b0 = log.length;
send({ event: "keyDown", action: U + "stop", context: "C3", device: "DEV1", payload: { settings: {}, coordinates: { column: 2, row: 0 }, state: 0, isInMultiAction: false } });
await sleep(400);
ok(!log.slice(b0).some((m) => m.event === "showOk" || m.event === "showAlert"), "STOP: first press only arms");
ok(img("stop").includes("AGAIN"), "STOP key asks for a second press");
ok((await press("stop", "C3")) === "showOk", "STOP second press accepted");

plugin.kill();
wss.close();
console.log(fails ? `${fails} FAILED` : "all passed");
process.exit(fails ? 1 : 0);
