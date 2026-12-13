import { action, type KeyDownEvent } from "@elgato/streamdeck";

import { offlineLook, EterKey } from "./base";
import type { KeyLook } from "../render";
import { service } from "../service";

@action({ UUID: "hu.eter.streamdeck.next" })
export class Next extends EterKey {
	protected override look(): KeyLook {
		const st = service.state;
		if (!st) return offlineLook("NEXT");
		const allowed = service.client?.rights.has("live");
		if (!allowed || !st.live) return { fill: "#5cb0ff", text: "#0d1117", lines: ["NEXT"], small: allowed ? "live off" : "no right", dim: true };
		return { fill: "#5cb0ff", text: "#0d1117", lines: ["NEXT"], small: st.now?.title ? st.now.title.slice(0, 14) : "" };
	}

	override async onKeyDown(ev: KeyDownEvent): Promise<void> {
		if (ev.action.isKey()) await this.fire(ev.action, "next");
	}
}
