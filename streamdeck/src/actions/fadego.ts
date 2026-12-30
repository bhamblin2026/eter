import { action, type KeyDownEvent } from "@elgato/streamdeck";

import { offlineLook, EterKey } from "./base";
import type { KeyLook } from "../render";
import { service } from "../service";

@action({ UUID: "hu.eter.streamdeck.fadego" })
export class FadeGo extends EterKey {
	protected override look(): KeyLook {
		const st = service.state;
		if (!st) return offlineLook("FADE+GO");
		const allowed = service.client?.rights.has("live");
		if (!allowed || !st.live) return { fill: "#5cb0ff", text: "#0d1117", lines: ["FADE", "+GO"], small: allowed ? "live off" : "no right", dim: true };
		return { fill: "#5cb0ff", text: "#0d1117", lines: ["FADE", "+GO"] };
	}

	override async onKeyDown(ev: KeyDownEvent): Promise<void> {
		if (ev.action.isKey()) await this.fire(ev.action, "fadego");
	}
}
