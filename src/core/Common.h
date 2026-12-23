// LivLiv 形式 (.livliv) のキャラクターを動かすコアの共通部品
//
// このフォルダ (core/) は LivLiv Player (https://github.com/livliv-dev/player, Apache-2.0) の
// ランタイム (TypeScript / WebGL2) を C++ へ移植し、描画部をメッシュの列の出力に置き換えたもの。
// 吉里吉里にも描画 API にも依存しない。元の著作権表示とライセンスは licenses/ と NOTICE を参照。
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace livliv {

constexpr double PI = 3.14159265358979323846;
constexpr double INF = std::numeric_limits<double>::infinity();

using Vec2 = std::array<double, 2>;
using Vec3 = std::array<double, 3>;
using Box = std::array<double, 4>;

inline double clampd(double v, double lo, double hi) { return std::min(hi, std::max(lo, v)); }
inline double clamp01(double v) { return clampd(v, 0.0, 1.0); }
inline double sign(double v) { return v > 0 ? 1.0 : v < 0 ? -1.0 : 0.0; }
// JavaScript の Math.round (0.5 は大きいほうへ)
inline double jsRound(double v) { return std::floor(v + 0.5); }

inline double smooth(double a, double b, double x) {
	const double t = clamp01((x - a) / (b - a));
	return t * t * (3 - 2 * t);
}

struct Error : std::runtime_error { using std::runtime_error::runtime_error; };

// 乱数 (まばたき・視線など)。種を与えれば毎回同じ動きになる
class Random {
	uint32_t a;
public:
	explicit Random(uint32_t seed = 0) : a(seed) {}
	double operator()() {
		a += 0x6d2b79f5u;
		uint32_t t = a;
		t = (t ^ (t >> 15)) * (t | 1);
		t ^= t + (t ^ (t >> 7)) * (t | 61);
		return (double)(t ^ (t >> 14)) / 4294967296.0;
	}
};
uint32_t randomSeed();

// RGBA (α を掛けていない) の画像
struct Image {
	int w = 0, h = 0;
	std::vector<uint8_t> rgba;
	bool empty() const { return w <= 0 || h <= 0; }
	uint8_t alpha(int x, int y) const { return rgba[4 * ((size_t)y * w + x) + 3]; }
};
using ImagePtr = std::shared_ptr<Image>;

// 画像の α を cols x rows の升目へ (ox, oy, w, h: 升目の単位での置き場所) 面積平均で落とす (0〜1)
std::vector<float> drawAlpha(const Image& img, int cols, int rows, double ox, double oy, double w, double h);

std::vector<uint8_t> base64Decode(const std::string& s, bool& ok);

} // namespace livliv
