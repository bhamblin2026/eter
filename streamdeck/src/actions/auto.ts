import { action, type KeyDownEvent } from "@elgato/streamdeck";

import { offlineLook, EterKey } from "./base";
import type { KeyLook } from "../render";
import { service } from "../service";

@action({ UUID: "hu.eter.streamdeck.auto" })
export class Auto extends EterKey {
	protected override look(): KeyLook {
		const st = service.state;
		if (!st) return offlineLook("AUTO");
		const allowed = service.client?.rights.has("live");
		const on = !!st.auto;
		return on
			? { fill: "#45d483", text: "#0d1117", lines: ["AUTO"], small: allowed && st.live ? "ON" : "ON · live off", dim: !allowed || !st.live }
			: { fill: "#3a3f47", text: "#d7dce2", lines: ["AUTO"], small: allowed && st.live ? "off" : "off · live off", dim: !allowed || !st.live };
	}

	override async onKeyDown(ev: KeyDownEvent): Promise<void> {
		if (!ev.action.isKey()) return;
		await this.fire(ev.action, "auto", { on: !service.state?.auto });
	}
}
