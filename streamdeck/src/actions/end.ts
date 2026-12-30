import { action, type KeyDownEvent } from "@elgato/streamdeck";

import { offlineLook, EterKey } from "./base";
import type { KeyLook } from "../render";
import { service } from "../service";

/** Stop after the playing item. A second press takes it back. */
@action({ UUID: "hu.eter.streamdeck.end" })
export class End extends EterKey {
	protected override look(): KeyLook {
		const st = service.state;
		if (!st) return offlineLook("END");
		const allowed = service.client?.rights.has("live");
		if (!allowed || !st.live) return { fill: "#d64545", lines: ["END"], small: allowed ? "live off" : "no right", dim: true };
		if (st.endArmed) return { fill: "#ffd54a", text: "#111111", lines: ["END"], small: "armed", border: "#ffffff" };
		return { fill: "#d64545", lines: ["END"] };
	}

	override async onKeyDown(ev: KeyDownEvent): Promise<void> {
		if (ev.action.isKey()) await this.fire(ev.action, "end");
	}
}
