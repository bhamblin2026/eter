// Key images: SVG drawn here, so the keys can show Éter's own labels and colours.

const esc = (s: string): string => s.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;").replace(/"/g, "&quot;");

/** Splits a label into at most `lines` lines of about `width` characters, on spaces where possible. */
export function wrap(text: string, width = 9, lines = 3): string[] {
	const out: string[] = [];
	let cur = "";
	for (const word of text.trim().split(/\s+/).filter(Boolean)) {
		let w = word;
		while (w.length > width) {
			if (cur) { out.push(cur); cur = ""; }
			out.push(w.slice(0, width));
			w = w.slice(width);
		}
		if (!cur) cur = w;
		else if ((cur + " " + w).length <= width) cur += " " + w;
		else { out.push(cur); cur = w; }
	}
	if (cur) out.push(cur);
	if (out.length > lines) {
		out.length = lines;
		out[lines - 1] = out[lines - 1].slice(0, Math.max(1, width - 1)) + "…";
	}
	return out;
}

/** Black or white text, whichever reads better on the colour. */
function textOn(hex: string): string {
	const m = /^#?([0-9a-f]{6})$/i.exec(hex);
	if (!m) return "#ffffff";
	const n = parseInt(m[1], 16);
	const y = (0.299 * ((n >> 16) & 255) + 0.587 * ((n >> 8) & 255) + 0.114 * (n & 255)) / 255;
	return y > 0.62 ? "#111111" : "#ffffff";
}

export type KeyLook = { fill: string; text?: string; lines: string[]; small?: string; border?: string; dim?: boolean };

export function keyImage(k: KeyLook): string {
	const fg = k.text ?? textOn(k.fill);
	const size = k.lines.length > 2 ? 20 : k.lines.length === 2 ? 24 : 28;
	const gap = size + 4;
	const top = 72 - ((k.lines.length - 1) * gap) / 2 + size * 0.35 - (k.small ? 8 : 0);
	const text = k.lines
		.map((l, i) => `<text x="72" y="${top + i * gap}" font-size="${size}" font-weight="700" text-anchor="middle" fill="${fg}">${esc(l)}</text>`)
		.join("");
	const small = k.small ? `<text x="72" y="130" font-size="16" text-anchor="middle" fill="${fg}" opacity="0.85">${esc(k.small)}</text>` : "";
	const border = k.border ? `<rect x="3" y="3" width="138" height="138" rx="14" fill="none" stroke="${k.border}" stroke-width="6"/>` : "";
	const svg = `<svg xmlns="http://www.w3.org/2000/svg" width="144" height="144" viewBox="0 0 144 144" font-family="Arial, Helvetica, sans-serif">`
		+ `<rect width="144" height="144" rx="16" fill="${k.fill}"${k.dim ? ' opacity="0.45"' : ""}/>${text}${small}${border}</svg>`;
	return `data:image/svg+xml,${encodeURIComponent(svg)}`;
}
