// 透かし (LivLiv Player の runtime/brand.ts の寸法と形)。ロゴは線からの距離で塗った画像を 1 度だけ作る
#include "Mark.h"

namespace livliv {
using std::min; using std::max;

namespace {
constexpr double BX = 27, BY = 44, BW = 430, BH = 133;       // ロゴの外枠 (ロゴの単位)
constexpr double PAD = 20, SCALE = 1.5;                      // 影や縁のための余白 (ロゴの単位) と画像の細かさ
constexpr double EX = 145, EY = 67, ER = 13.5;               // 瞬きする目
using Line = std::vector<Vec2>;

void quad(Line& l, Vec2 c, Vec2 e) { const Vec2 s = l.back(); for (int i = 1; i <= 8; i++) { const double t = i / 8.0, u = 1 - t; l.push_back({ u * u * s[0] + 2 * u * t * c[0] + t * t * e[0], u * u * s[1] + 2 * u * t * c[1] + t * t * e[1] }); } }
const std::vector<Line>& letters() {
	static const std::vector<Line> v = [] {
		std::vector<Line> o;
		for (double x : { 101.5, 257.5 }) { Line l{ { x, 62.5 }, { x, 141.5 } }; quad(l, { x, 158.5 }, { x + 14, 158.5 }); o.push_back(l); }
		for (double x : { 145.0, 303.0 }) o.push_back({ { x, 107.5 }, { x, 158.5 } });
		for (double x : { 176.3, 335.3 }) o.push_back({ { x, 107.5 }, { x + 24.2, 158.5 }, { x + 48.4, 107.5 } });
		return o;
	}();
	return v;
}
const std::vector<Line>& blush() {
	static const std::vector<Line> v = { { { 40.5, 122 }, { 49.5, 142.1 } }, { { 60.5, 122 }, { 69.5, 142.1 } }, { { 421.5, 122 }, { 412.5, 142.1 } }, { { 441.5, 122 }, { 432.5, 142.1 } } };
	return v;
}
const std::vector<Line>& wink() { static const std::vector<Line> v = { { { 293.5, 77 }, { 312.5, 77 } } }; return v; }
double distance(const std::vector<Line>& ls, double x, double y) {
	double best = INF;
	for (const Line& l : ls) for (size_t i = 1; i < l.size(); i++) {
		const double ax = l[i - 1][0], ay = l[i - 1][1], dx = l[i][0] - ax, dy = l[i][1] - ay, t = clamp01(((x - ax) * dx + (y - ay) * dy) / (dx * dx + dy * dy));
		best = min(best, std::hypot(x - ax - dx * t, y - ay - dy * t));
	}
	return best;
}
// 色を重ねる (α を掛けていない)
struct Px { double r = 0, g = 0, b = 0, a = 0; void over(double R, double G, double B, double A) { const double o = A + a * (1 - A); if (o <= 0) return; r = (R * A + r * a * (1 - A)) / o; g = (G * A + g * a * (1 - A)) / o; b = (B * A + b * a * (1 - A)) / o; a = o; } };
double cover(double d) { return clamp01(0.5 - d * SCALE); }                   // 内側が負の距離 → 塗りの割合
double shadow(double d) { return 0.55 * 0.5 * std::erfc(d / (BH * 0.06 * sqrt(2.0))); }

ImagePtr paint(double x0, double y0, double w, double h, bool center, bool eyeOnly) {
	auto im = std::make_shared<Image>(); im->w = (int)ceil(w * SCALE); im->h = (int)ceil(h * SCALE); im->rgba.resize((size_t)im->w * im->h * 4);
	for (int j = 0; j < im->h; j++) for (int i = 0; i < im->w; i++) {
		const double x = x0 + (i + 0.5) / SCALE, y = y0 + (j + 0.5) / SCALE;
		const double dl = eyeOnly ? INF : distance(letters(), x, y) - 12.5, da = eyeOnly ? std::hypot(x - EX, y - EY) - ER : min(distance(blush(), x, y) - 6.25, distance(wink(), x, y) - 8), d = min(dl, da);
		Px p;
		if (center) { const double in = cover(d); p.over(0, 0, 0, 0.2 * cover(d - 3.2) * (1 - in)); p.over(1, 1, 1, 0.3 * in); }
		else { p.over(0, 0, 0, shadow(d)); p.over(1, 1, 1, 0.95 * cover(dl)); p.over(1, 0x4d / 255.0, 0x5e / 255.0, cover(da)); }
		uint8_t* q = &im->rgba[4 * ((size_t)j * im->w + i)]; q[0] = (uint8_t)jsRound(p.r * 255); q[1] = (uint8_t)jsRound(p.g * 255); q[2] = (uint8_t)jsRound(p.b * 255); q[3] = (uint8_t)jsRound(p.a * 255);
	}
	return im;
}
double eyeOpen(double ms) { const double f = fmod(ms, 5500) / 5500; return f < 0.93 ? 1 : f < 0.955 ? 1 - (f - 0.93) / 0.025 * 0.88 : 0.12 + (f - 0.955) / 0.045 * 0.88; }
void rect(DrawList& o, int tex, double x0, double y0, double x1, double y1) {
	const uint32_t b = (uint32_t)(o.positions.size() / 2); DrawItem it; it.texture = tex; it.firstIndex = (uint32_t)o.indices.size(); it.indexCount = 6;
	for (int k = 0; k < 4; k++) { const bool r = k & 1, d = k & 2; o.positions.push_back((float)(r ? x1 : x0)); o.positions.push_back((float)(d ? y1 : y0)); o.texCoords.push_back(r ? 1.f : 0.f); o.texCoords.push_back(d ? 1.f : 0.f); o.colors.push_back(0xffffffffu); }
	for (uint32_t k : { 0, 1, 2, 2, 1, 3 }) o.indices.push_back(b + k);
	o.items.push_back(it);
}
}

void Mark::setText(ImagePtr img, double size, double pad) { kind = Kind::Text; tex = { std::move(img) }; textSize = size; textPad = pad; }
void Mark::setLogo(bool c) {
	// 同じ画像なのでキャラクターどうしで共有する
	static const ImagePtr corner = paint(BX - PAD, BY - PAD, BW + 2 * PAD, BH + 2 * PAD, false, false), cornerEye = paint(EX - ER - PAD, EY - ER - PAD, 2 * (ER + PAD), 2 * (ER + PAD), false, true);
	kind = Kind::Logo; center = c; tex = { corner, cornerEye };
	if (c) {
		static const ImagePtr mid = paint(BX - PAD, BY - PAD, BW + 2 * PAD, BH + 2 * PAD, true, false), midEye = paint(EX - ER - PAD, EY - ER - PAD, 2 * (ER + PAD), 2 * (ER + PAD), true, true);
		tex.push_back(mid); tex.push_back(midEye);
	}
}
void Mark::draw(DrawList& o, const Box& F, double unit, double ms) const {
	o.clear(); o.s = 1; o.tx = o.ty = 0; if (kind == Kind::None) return;
	const double w = F[2] - F[0], h = F[3] - F[1], s = min(w, h), margin = max(12 * unit, s * 0.035), right = F[2] - margin, bottom = F[3] - margin;
	if (kind == Kind::Text) {
		if (!tex[0]) return;
		const double k = max(12 * unit, s * 0.026) / textSize, x1 = right + textPad * k, y1 = bottom + textPad * k; rect(o, 0, x1 - tex[0]->w * k, y1 - tex[0]->h * k, x1, y1); return;
	}
	auto logo = [&](int t, double x, double y, double lw) {         // (x, y): 左上
		const double k = lw / BW, e = eyeOpen(ms), ex = x + (EX - BX) * k, ey = y + (EY - BY) * k, r = (ER + PAD) * k;
		rect(o, t, x - PAD * k, y - PAD * k, x + (BW + PAD) * k, y + (BH + PAD) * k); rect(o, t + 1, ex - r, ey - r * e, ex + r, ey + r * e);
	};
	if (center) { const double cw = s * 0.3; logo(2, F[0] + (w - cw) / 2, F[1] + h * 0.62 - cw * BH / BW / 2, cw); }
	const double lw = max(64 * unit, s * 0.13); logo(0, right - lw, bottom - lw * BH / BW, lw);
}

} // namespace livliv
