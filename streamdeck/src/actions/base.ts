import streamDeck, { SingletonAction, type DidReceiveSettingsEvent, type KeyAction, type WillAppearEvent, type WillDisappearEvent } from "@elgato/streamdeck";
import type { JsonObject } from "@elgato/utils";

import { keyImage, type KeyLook } from "../render";
import { service } from "../service";

/** What every key shows when there is no live state to show. */
export function offlineLook(label: string): KeyLook {
	switch (service.problem) {
		case "not-paired": return { fill: "#2b2f36", lines: [label], small: "not paired", dim: true };
		case "connecting": return { fill: "#2b2f36", lines: [label], small: "…", dim: true };
		default: return { fill: "#2b2f36", lines: [label], small: "offline", border: "#ff8f85", dim: true };
	}
}

/**
 * A key of Éter: it redraws whenever the shared state changes, and presses go through the one shared connection.
 * Subclasses say how a key looks and what a press sends.
 */
export abstract class EterKey<S extends JsonObject = JsonObject> extends SingletonAction<S> {
	private readonly settings = new Map<string, S>();

	constructor() {
		super();
		service.onChange(() => this.repaintAll());
	}

	protected abstract look(settings: S): KeyLook;

	protected settingsOf(action: KeyAction<S>): S { return this.settings.get(action.id) ?? ({} as S); }

	protected repaintAll(): void {
		for (const a of this.actions) if (a.isKey()) this.paint(a);
	}

	protected paint(action: KeyAction<S>): void {
		void action.setImage(keyImage(this.look(this.settingsOf(action))));
	}

	override async onWillAppear(ev: WillAppearEvent<S>): Promise<void> {
		if (!ev.action.isKey()) return;
		this.settings.set(ev.action.id, ev.payload.settings);
		await ev.action.setTitle("");
		this.paint(ev.action);
	}

	override onWillDisappear(ev: WillDisappearEvent<S>): void {
		this.settings.delete(ev.action.id);
	}

	override onDidReceiveSettings(ev: DidReceiveSettingsEvent<S>): void {
		if (!ev.action.isKey()) return;
		this.settings.set(ev.action.id, ev.payload.settings);
		this.paint(ev.action);
	}

	/** Sends a command and tells the person at once whether Éter took it (check mark) or refused it (alert). */
	protected async fire(action: KeyAction<S>, cmd: string, args: Record<string, unknown> = {}): Promise<void> {
		const c = service.client;
		if (!c || service.problem) { await action.showAlert(); return; }
		try {
			const seq = await c.send(cmd, args);
			const res = await c.result(seq);
			if (res && res.ok) await action.showOk();
			else {
				await action.showAlert();
				if (res) streamDeck.logger.warn(`${cmd}: ${res.msg}`);
			}
		} catch {
			await action.showAlert();
		}
	}
}
