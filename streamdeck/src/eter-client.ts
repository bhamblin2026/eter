// Client of Éter's remote-control protocol (docs/remote-control.md): pairing, signed commands, signed state.
// No Stream Deck code in here, so it can be tested against a running Éter on its own.

import { createHash, createHmac, createPrivateKey, createPublicKey, generateKeyPairSync, sign, verify, timingSafeEqual } from "node:crypto";
import type { KeyObject } from "node:crypto";

/** What is kept between sessions (in the plugin's global settings). */
export type Pairing = {
	host: string;
	port: number;
	/** Device id: the first 12 hex digits of SHA-256(device public key). */
	id: string;
	/** Device name, as shown in Éter. */
	name: string;
	/** Device private key: PKCS#8 DER, base64. */
	sk: string;
	/** Device public key: raw 32 bytes, base64url. */
	pub: string;
	/** Éter's public key pinned at pairing: raw 32 bytes, base64url. */
	epub: string;
	/** Last command sequence number used. */
	seq: number;
};

export type EterState = {
	v: number;
	ts: number;
	seq: number;
	station?: string;
	live?: boolean;
	auto?: boolean;
	endArmed?: boolean;
	now?: { title?: string; artist?: string; player?: string; durMs?: number; posMs?: number } | null;
	carts?: { id: number; name: string; cartSlots: { s: number; label: string; color: string }[] }[];
	devices?: Record<string, { name: string; rights: string[] }>;
	acks?: { dev: string; seq: number; ok: boolean; msg: string }[];
};

export type Ack = { ok: boolean; msg: string };

const ALPHABET = "23456789ABCDEFGHJKMNPQRSTUVWXYZ";
const SPKI_PREFIX = Buffer.from("302a300506032b6570032100", "hex");

const b64u = (b: Buffer | Uint8Array): string => Buffer.from(b).toString("base64url");
const unb64u = (s: string): Buffer => Buffer.from(s, "base64url");
const sha256 = (data: string | Buffer): Buffer => createHash("sha256").update(data).digest();
const hmac = (secret: string, text: string): string => b64u(createHmac("sha256", secret).update(text).digest());

function publicKeyOf(raw: Buffer): KeyObject {
	return createPublicKey({ key: Buffer.concat([SPKI_PREFIX, raw]), format: "der", type: "spki" });
}

/** The nine-digit check number (three groups) both sides show; the person compares them before approving in Éter. */
export function checkNumber(epub: string, dpub: string): string {
	const h = sha256(`ETR1 check\n${epub}\n${dpub}`);
	const n = h.readUInt32BE(0) % 1_000_000_000;
	const s = String(n).padStart(9, "0");
	return `${s.slice(0, 3)} ${s.slice(3, 6)} ${s.slice(6, 9)}`;
}

function sameText(a: string, b: string): boolean {
	const x = Buffer.from(a), y = Buffer.from(b);
	return x.length === y.length && timingSafeEqual(x, y);
}

function baseUrl(host: string, port: number): string {
	return `http://${host.includes(":") && !host.startsWith("[") ? `[${host}]` : host}:${port}`;
}

async function http(url: string, init: RequestInit = {}): Promise<any> {
	const r = await fetch(url, { ...init, redirect: "error", signal: AbortSignal.timeout(8000), cache: "no-store" });
	let data: any = null;
	try { data = await r.json(); } catch { /* not JSON */ }
	if (!r.ok) throw new Error((data && (data.message || data.error)) || `HTTP ${r.status}`);
	return data;
}

/**
 * Pairing, step by step. `onCheck` gets the check number as soon as Éter answered; the person approves in Éter if it
 * matches the number shown there. Resolves with the pairing once Éter approved, rejects if it was refused or expired.
 */
export async function pair(
	host: string, port: number, rawCode: string, name: string,
	onCheck: (check: string) => void, shouldCancel: () => boolean = () => false,
): Promise<Pairing> {
	const code = rawCode.toUpperCase().replace(/[^0-9A-Z]/g, "");
	if (code.length !== 16 || [...code].some((c) => !ALPHABET.includes(c))) throw new Error("bad code");
	const slot = code.slice(0, 4), secret = code.slice(4);
	const { publicKey, privateKey } = generateKeyPairSync("ed25519");
	const pubRaw = publicKey.export({ format: "der", type: "spki" }).subarray(-32);
	const pub = b64u(pubRaw);
	const mac = hmac(secret, `ETR1 pair-dev\n${slot}\n${pub}\n${name}`);
	const base = baseUrl(host, port);
	const reply = await http(`${base}/api/pair`, {
		method: "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify({ slot, name, pub, mac }),
	});
	// Éter proves it knows the code too: otherwise someone else answered.
	if (typeof reply?.pub !== "string" || typeof reply?.mac !== "string"
		|| !sameText(hmac(secret, `ETR1 pair-eter\n${slot}\n${reply.pub}\n${pub}`), reply.mac)) throw new Error("bad reply");
	onCheck(checkNumber(reply.pub, pub));
	for (let i = 0; i < 700 && !shouldCancel(); ++i) {           // Éter keeps the code for 10 minutes
		await new Promise((r) => setTimeout(r, 1000));
		const st = await http(`${base}/api/pair-status?slot=${slot}&mac=${encodeURIComponent(mac)}`);
		if (st.state === "rejected" || st.state === "expired") throw new Error("rejected");
		if (st.state === "approved") {
			return {
				host, port, id: sha256(pubRaw).toString("hex").slice(0, 12), name,
				sk: privateKey.export({ format: "der", type: "pkcs8" }).toString("base64"), pub, epub: reply.pub, seq: 0,
			};
		}
	}
	throw new Error("cancelled");
}

/** A paired device: reads the signed state and sends signed commands. */
export class EterClient {
	private readonly sk: KeyObject;
	private readonly epub: KeyObject;
	private lastSeq = -1;
	private cmdSeq: number;
	private acks = new Map<number, Ack>();
	state: EterState | null = null;
	gotAt = 0;
	error = "";

	constructor(readonly pairing: Pairing, private readonly saveSeq: (seq: number) => void = () => {}) {
		this.sk = createPrivateKey({ key: Buffer.from(pairing.sk, "base64"), format: "der", type: "pkcs8" });
		this.epub = publicKeyOf(unb64u(pairing.epub));
		this.cmdSeq = pairing.seq || 0;
	}

	private sign(text: string): string { return b64u(sign(null, Buffer.from(text), this.sk)); }

	/** Fetches and verifies the state. Throws if Éter is not reachable or the answer is not genuine. */
	async poll(): Promise<EterState> {
		const ts = String(Date.now());
		const r = await http(`${baseUrl(this.pairing.host, this.pairing.port)}/api/state`, {
			headers: { "X-Eter-Dev": this.pairing.id, "X-Eter-Ts": ts, "X-Eter-Sig": this.sign(`ETR1 read\n${this.pairing.id}\n${ts}`) },
		});
		if (typeof r?.payload !== "string" || typeof r?.sig !== "string") throw new Error("bad state");
		const sig = unb64u(r.sig);
		if (sig.length !== 64 || !verify(null, Buffer.from(`ETR1 state\n${r.payload}`), this.epub, sig)) throw new Error("forged state");
		const st = JSON.parse(r.payload) as EterState;
		if (st.v !== 1 || typeof st.seq !== "number" || st.seq < this.lastSeq) throw new Error("bad state");
		if (Math.abs(Date.now() - st.ts) > 30000) throw new Error("stale state");
		this.lastSeq = st.seq;
		this.state = st;
		this.gotAt = Date.now();
		for (const a of st.acks ?? []) if (a.dev === this.pairing.id) this.acks.set(a.seq, { ok: a.ok, msg: String(a.msg ?? "") });
		if (this.acks.size > 64) this.acks.delete(this.acks.keys().next().value as number);
		return st;
	}

	get rights(): Set<string> { return new Set(this.state?.devices?.[this.pairing.id]?.rights ?? []); }

	/** Sends a command. Returns its sequence number; `result` waits for Éter's verdict (read from the state). */
	async send(cmd: string, args: Record<string, unknown> = {}): Promise<number> {
		this.cmdSeq = Math.max(this.cmdSeq + 1, Date.now());
		this.saveSeq(this.cmdSeq);
		const payload = JSON.stringify({ v: 1, dev: this.pairing.id, seq: this.cmdSeq, ts: Date.now(), cmd, args });
		await http(`${baseUrl(this.pairing.host, this.pairing.port)}/api/cmd`, {
			method: "POST", headers: { "Content-Type": "application/json" },
			body: JSON.stringify({ payload, sig: this.sign(`ETR1 cmd\n${payload}`) }),
		});
		return this.cmdSeq;
	}

	/** Éter's verdict on a command, once a state with its acknowledgement arrived (null after the timeout). */
	async result(seq: number, timeoutMs = 4000): Promise<Ack | null> {
		const until = Date.now() + timeoutMs;
		for (;;) {
			const a = this.acks.get(seq);
			if (a) return a;
			if (Date.now() > until) return null;
			await new Promise((r) => setTimeout(r, 250));
			try { await this.poll(); } catch { /* the regular poll reports it */ }
		}
	}
}
