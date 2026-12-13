import { action, type KeyAction, type KeyDownEvent } from "@elgato/streamdeck";
import type { JsonObject } from "@elgato/utils";

import { offlineLook, EterKey } from "./base";
import type { KeyLook } from "../render";
import { service } from "../service";

/** A key is armed for this long after the first press: a second press within it really stops the broadcast. */
const ARM_MS = 3000;

@action({ UUID: "hu.eter.streamdeck.stop" })
export class Stop extends EterKey {
	private armedUntil = 0;
	private timer: ReturnType<typeof setTimeout> | undefined;

	protected override look(): KeyLook {
		const st = service.state;
		if (!st) return offlineLook("STOP");
		const allowed = service.client?.rights.has("stop");
		if (!allowed) return { fill: "#d64545", lines: ["STOP"], small: "no right", dim: true };
		if (Date.now() < this.armedUntil) return { fill: "#ffd54a", text: "#111111", lines: ["PRESS", "AGAIN"], border: "#ffffff" };
		return { fill: "#d64545", lines: ["STOP"], small: st.live ? "" : "live off" };
	}

	override async onKeyDown(ev: KeyDownEvent): Promise<void> {
		if (!ev.action.isKey()) return;
		const action: KeyAction<JsonObject> = ev.action;
		if (Date.now() < this.armedUntil) {
			this.armedUntil = 0;
			clearTimeout(this.timer);
			this.paint(action);
			await this.fire(action, "stop");
			return;
		}
		// First press: only arm. (Éter also gives the studio five seconds to cancel a remote stop.)
		this.armedUntil = Date.now() + ARM_MS;
		this.paint(action);
		clearTimeout(this.timer);
		this.timer = setTimeout(() => this.repaintAll(), ARM_MS + 50);
	}
}
