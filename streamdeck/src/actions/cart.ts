import { action, type KeyDownEvent } from "@elgato/streamdeck";
import type { JsonObject } from "@elgato/utils";

import { offlineLook, EterKey } from "./base";
import { wrap, type KeyLook } from "../render";
import { service } from "../service";

type CartSettings = { wall?: number; slot?: number } & JsonObject;

@action({ UUID: "hu.eter.streamdeck.cart" })
export class Cart extends EterKey<CartSettings> {
	protected override look(s: CartSettings): KeyLook {
		const st = service.state;
		if (!st) return offlineLook("CART");
		if (typeof s.wall !== "number" || typeof s.slot !== "number") return { fill: "#2b2f36", lines: ["CART"], small: "choose in the panel", dim: true };
		const wall = st.carts?.find((w) => w.id === s.wall);
		const cart = wall?.cartSlots.find((c) => c.s === s.slot);
		if (!cart) return { fill: "#2b2f36", lines: ["—"], small: wall ? "empty" : "no wall", dim: true };
		const allowed = service.client?.rights.has("live") && st.live;
		return { fill: /^#[0-9a-f]{6}$/i.test(cart.color) ? cart.color : "#5cb0ff", lines: wrap(cart.label), small: allowed ? "" : "live off", dim: !allowed };
	}

	override async onKeyDown(ev: KeyDownEvent<CartSettings>): Promise<void> {
		if (!ev.action.isKey()) return;
		const { wall, slot } = ev.payload.settings;
		if (typeof wall !== "number" || typeof slot !== "number") { await ev.action.showAlert(); return; }
		await this.fire(ev.action, "cart", { wall, slot });
	}
}
