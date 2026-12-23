#include "Common.h"
#include <random>

namespace livliv {

uint32_t randomSeed() { std::random_device rd; return rd(); }

std::vector<float> drawAlpha(const Image& img, int cols, int rows, double ox, double oy, double w, double h) {
	std::vector<float> out((size_t)cols * rows, 0.0f);
	if (img.empty() || !(w > 0 && h > 0)) return out;
	const double sx = img.w / w, sy = img.h / h;
	// 横に落としてから縦に落とす (面積平均。拡大のときは最近傍になる)
	const int c0 = std::max(0, (int)std::floor(ox)), c1 = std::min(cols, (int)std::ceil(ox + w));
	const int r0 = std::max(0, (int)std::floor(oy)), r1 = std::min(rows, (int)std::ceil(oy + h));
	if (c1 <= c0 || r1 <= r0) return out;
	struct Span { int a, b; double wa, wb; };
	auto spanOf = [](double from, double to, int n) {
		from = clampd(from, 0, n); to = clampd(to, 0, n);
		Span s; s.a = std::min(n - 1, (int)std::floor(from)); s.b = std::min(n - 1, std::max(s.a, (int)std::ceil(to) - 1));
		if (!(to > from)) { s.b = s.a; s.wa = s.wb = 0; return s; }
		if (s.a == s.b) { s.wa = to - from; s.wb = 0; } else { s.wa = s.a + 1 - from; s.wb = to - s.b; }
		return s;
	};
	std::vector<Span> xs(c1 - c0);
	for (int c = c0; c < c1; c++) xs[c - c0] = spanOf((c - ox) * sx, (c + 1 - ox) * sx, img.w);
	std::vector<double> acc(c1 - c0);
	for (int r = r0; r < r1; r++) {
		const Span ys = spanOf((r - oy) * sy, (r + 1 - oy) * sy, img.h);
		std::fill(acc.begin(), acc.end(), 0.0);
		for (int y = ys.a; y <= ys.b; y++) {
			const double wy = y == ys.a ? ys.wa : y == ys.b ? ys.wb : 1.0;
			if (wy <= 0) continue;
			const uint8_t* p = &img.rgba[4 * (size_t)y * img.w + 3];
			for (size_t c = 0; c < xs.size(); c++) {
				const Span& s = xs[c];
				double v = p[4 * s.a] * s.wa;
				for (int x = s.a + 1; x < s.b; x++) v += p[4 * x];
				if (s.b > s.a) v += p[4 * s.b] * s.wb;
				acc[c] += v * wy;
			}
		}
		for (size_t c = 0; c < xs.size(); c++) out[(size_t)r * cols + c0 + c] = (float)(acc[c] / (sx * sy) / 255.0);
	}
	return out;
}

std::vector<uint8_t> base64Decode(const std::string& s, bool& ok) {
	static const auto table = [] {
		std::array<int8_t, 256> t; t.fill(-1);
		const char* a = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
		for (int i = 0; i < 64; i++) t[(uint8_t)a[i]] = (int8_t)i;
		return t;
	}();
	std::vector<uint8_t> out; ok = false;
	if (s.size() % 4) return out;
	size_t n = s.size();
	while (n && s[n - 1] == '=') n--;
	if (s.size() - n > 2) return out;
	out.reserve(s.size() / 4 * 3);
	uint32_t acc = 0; int bits = 0;
	for (size_t i = 0; i < n; i++) {
		const int v = table[(uint8_t)s[i]];
		if (v < 0) { out.clear(); return out; }
		acc = (acc << 6) | (uint32_t)v; bits += 6;
		if (bits >= 8) { bits -= 8; out.push_back((uint8_t)(acc >> bits)); }
	}
	ok = true;
	return out;
}

} // namespace livliv
