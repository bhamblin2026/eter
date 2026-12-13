// The one connection to Éter that all the keys share: global settings, polling, a list of listeners.

import streamDeck from "@elgato/streamdeck";
import type { JsonObject } from "@elgato/utils";

import { EterClient, pair, type EterState, type Pairing } from "./eter-client";

type Listener = () => void;

export type PairStatus = { state: "idle" | "waiting" | "check" | "done" | "error"; check?: string; message?: string };

class Service {
	client: EterClient | null = null;
	/** "" when the state is current; otherwise a short reason (not paired, offline, …). */
	problem = "not-paired";
	pairStatus: PairStatus = { state: "idle" };
	private listeners = new Set<Listener>();
	private timer: ReturnType<typeof setTimeout> | undefined;
	private cancelPair = false;
	private pairing: Pairing | null = null;

	async start(): Promise<void> {
		streamDeck.settings.onDidReceiveGlobalSettings<JsonObject>((ev) => this.load(ev.settings as unknown as Partial<Pairing>));
		this.load((await streamDeck.settings.getGlobalSettings<JsonObject>()) as unknown as Partial<Pairing>);
	}

	onChange(fn: Listener): { dispose(): void } {
		this.listeners.add(fn);
		return { dispose: () => this.listeners.delete(fn) };
	}

	private changed(): void {
		for (const fn of this.listeners) {
			try { fn(); } catch (e) { streamDeck.logger.error(`listener: ${String(e)}`); }
		}
	}

	get state(): EterState | null { return this.problem ? null : (this.client?.state ?? null); }

	private load(s: Partial<Pairing>): void {
		if (!s || !s.id || !s.sk || !s.epub || !s.host) {
			this.pairing = null;
			this.client = null;
			this.problem = "not-paired";
			clearTimeout(this.timer);
			this.changed();
			return;
		}
		// Our own sequence-number saves come back as settings: no need to start over for those.
		if (this.client && this.pairing && s.id === this.pairing.id && s.sk === this.pairing.sk && s.host === this.pairing.host
			&& s.port === this.pairing.port && s.epub === this.pairing.epub) {
			this.pairing = { ...this.pairing, seq: Math.max(this.pairing.seq, s.seq ?? 0) };
			return;
		}
		this.pairing = s as Pairing;
		this.client = new EterClient(this.pairing, (seq) => this.saveSeq(seq));
		this.problem = "connecting";
		clearTimeout(this.timer);
		this.changed();
		void this.poll();
	}

	private seqTimer: ReturnType<typeof setTimeout> | undefined;
	private saveSeq(seq: number): void {
		if (!this.pairing) return;
		this.pairing.seq = seq;
		// Saved a moment later: a press does not wait for the disk.
		clearTimeout(this.seqTimer);
		this.seqTimer = setTimeout(() => {
			if (this.pairing) void streamDeck.settings.setGlobalSettings(this.pairing as unknown as JsonObject);
		}, 1500);
	}

	private async poll(): Promise<void> {
		const c = this.client;
		if (!c) return;
		let problem = "";
		try {
			await c.poll();
		} catch (e) {
			problem = e instanceof Error ? e.message : String(e);
		}
		if (c !== this.client) return;                      // paired again in the meantime
		const prev = this.problem;
		this.problem = problem;
		this.changed();
		if (prev !== problem && problem) streamDeck.logger.warn(`Éter: ${problem}`);
		this.timer = setTimeout(() => void this.poll(), problem ? 3000 : 1000);
	}

	/** Pairing started from the property inspector. */
	async startPairing(host: string, port: number, code: string, name: string, report: (s: PairStatus) => void): Promise<void> {
		this.cancelPair = false;
		const set = (s: PairStatus): void => { this.pairStatus = s; report(s); };
		set({ state: "waiting" });
		try {
			const p = await pair(host.trim(), port, code, name.trim() || "Stream Deck",
				(check) => set({ state: "check", check }), () => this.cancelPair);
			await streamDeck.settings.setGlobalSettings(p as unknown as JsonObject);
			this.load(p);
			set({ state: "done" });
		} catch (e) {
			set({ state: "error", message: e instanceof Error ? e.message : String(e) });
		}
	}

	cancel(): void { this.cancelPair = true; }

	async forget(): Promise<void> {
		await streamDeck.settings.setGlobalSettings({});
		this.load({});
	}
}

export const service = new Service();
