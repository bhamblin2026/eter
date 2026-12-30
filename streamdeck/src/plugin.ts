import streamDeck from "@elgato/streamdeck";
import type { JsonValue } from "@elgato/utils";

import { Auto } from "./actions/auto";
import { Cart } from "./actions/cart";
import { End } from "./actions/end";
import { FadeGo } from "./actions/fadego";
import { Next } from "./actions/next";
import { Stop } from "./actions/stop";
import { service, type PairStatus } from "./service";

streamDeck.logger.setLevel("info");

streamDeck.actions.registerAction(new Next());
streamDeck.actions.registerAction(new FadeGo());
streamDeck.actions.registerAction(new End());
streamDeck.actions.registerAction(new Auto());
streamDeck.actions.registerAction(new Stop());
streamDeck.actions.registerAction(new Cart());

// The one property inspector for all keys: pairing with Éter (and, for a cart key, the choice of the button).
const status = (): JsonValue => ({
	event: "status", problem: service.problem, paired: service.problem !== "not-paired",
	pair: service.pairStatus as unknown as JsonValue, station: service.state?.station ?? "",
	host: service.client?.pairing.host ?? "", port: service.client?.pairing.port ?? 8770,
	rights: service.client ? [...service.client.rights] : [], live: !!service.state?.live,
});

const push = (): void => { void streamDeck.ui.sendToPropertyInspector(status()).catch(() => {}); };
service.onChange(push);

streamDeck.ui.onSendToPlugin<JsonValue>((ev) => {
	const m = ev.payload as { event?: string; host?: string; port?: number; code?: string; name?: string } | null;
	switch (m?.event) {
		case "getStatus":
			push();
			break;
		case "getCarts":
			void streamDeck.ui.sendToPropertyInspector({ event: "carts", carts: (service.state?.carts ?? []) as unknown as JsonValue }).catch(() => {});
			break;
		case "pair":
			void service.startPairing(String(m.host ?? ""), Number(m.port) || 8770, String(m.code ?? ""), String(m.name ?? ""), () => push());
			break;
		case "cancel":
			service.cancel();
			break;
		case "forget":
			void service.forget();
			break;
	}
});

void service.start();
streamDeck.connect();
