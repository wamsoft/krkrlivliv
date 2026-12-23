// ばね・ゆれ・立体感などの副次的な動き
#pragma once
#include "Model.h"

namespace livliv {

struct Spring2 { double x = 0, y = 0, vx = 0, vy = 0; };
using SpringPair = std::array<Spring2, 2>;
struct Throw { double vx, vy, tipX, tipY; };
constexpr Throw CHAIN_THROW{ 0.06, 0.04, 1.6, 1.4 };

void stepSpring2(SpringPair& pair, double dt, double k1, double c1, double g, double k2, double c2, const Throw& t,
	double vx, double vy, double ax, double ay, double drive, double wind, double grav, double s, double lim);

struct HairField { SpringPair frontL, frontR, sideL, sideR, backL, backR; };
void stepHairField(HairField& hf, double dt, double time, const Params& P, const Tuning& tuning, const Rig& rig, double windScale,
	double lim, double physicsScale, double hairWave, double vx, double vy, double ax, double ay, bool fullBody);
void sampleHairLR(const HairField& hf, double u, double time, double hairWave, double sFront, double sBack,
	const SpringPair& front, const SpringPair* side, const SpringPair& back, double out[12]);

struct EyeJelly {
	double gx = 0, gy = 0, open = 1; bool started = false;
	double ix = 0, ivx = 0, iy = 0, ivy = 0, sq = 0, vsq = 0, sx = 0, svx = 0, sy = 0, svy = 0, sp = 0, vsp = 0, lo = 0, vlo = 0;
};
void stepEyeJelly(EyeJelly jelly[2], double dt, const Params& P, double fw, double hvx, double hvy, double physicsScale, double gain);

double facialReliefZ(double u, double v, double g, double sy);
double glassesReliefZ(double u, double g);
double shoulderTwistDy(double u, double t, double yaw, double headRy, double gain);
Vec2 fullBodyTorsoTwist(double u, double t, double yaw, double bw, double headRy, double g);

struct TalkCoupling { double eyeHappySquint = 0, browSpeechLift = 0, irisEmotionScale = 1, cheekLiftPx = 0; };
TalkCoupling computeTalkCoupling(const Params& P, double time, double fh, double physicsScale, double talk);

// 全身モデル
struct FullBody { double hx, hy, ankleY, ax, ay, groundY, fw, uw, uh, kneeY; };
FullBody fullBodyOf(const Anchors& A, double canvasW, double canvasH);
void fullBodyHemWave(double x, double y, const FullBody& fb, const BodyAnchors& B, double hemX, double hemV, double breath, double bodyYaw,
	double time, double physicsScale, double waveGain, double out[2], bool split, const double* skirtTop);

constexpr double FB_ANKLE = 0.5, FB_GAIN = 0.7, FB_WAIST = 0.5, FB_ANKLE_BAND0 = 0, FB_ANKLE_BAND1 = 0.3, FB_CAM_SWAY = 3, CROUCH_CAM = 0.04, TOP_ROOM = 0.01;
constexpr double FB_HIP_SLIDE = 0.7, FB_HIP_BACK = 0.35, FB_HIP_IDLE = 0.035, FB_HIP_K = 9, FB_HIP_C = 4.2;
constexpr double FB_HIP_REACH = 0.11, FB_HIP_TILT = 2.2 * PI / 180, FB_SHOULDER_ANSWER = 0.5;
constexpr double FB_HEM_LAG = 0.4, FB_HEM_K = 16, FB_HEM_C = 3.2, FB_HEM_WIND = 0.018, FB_HEM_MAX = 0.3;

// まばたきの終わりにまつげがはねる
struct LashSpring {
	double l = 0, lv = 0, prevL = 1, r = 0, rv = 0, prevR = 1; bool shutL = false, shutR = false;
	void trigger(double dt, double openL, double openR, bool active, double gain, double physicsScale);
	void step(double dt);
};
double browCurveDelta(double u, const Vec3& curve, double up, double down);

// 肩から下の長い髪のゆれ (振り子)
struct Sway {
	double x = 0, vx = 0, px = 0, pvx = 0, ax = 0; bool started = false;
	void step(double px, double dt, double strength, double fw);
};
struct Field { double g = 1; int w = 0, h = 0; std::vector<float> a; double at(double x, double y) const; };
struct Hang { int ox, oy, w, h; std::vector<uint8_t> r; bool at(int gx, int gy) const; };
double swayWeight(double y, double top, double len, double f, double cover);
Field bodyCoverOf(const Image& img, const LayerDef& L, double canvasW, double canvasH, double fw);
std::vector<uint8_t> alphaGrid(const std::vector<const Image*>& imgs, int cols, int rows, double ox, double oy, double w, double h);
std::vector<uint8_t> hangingCells(const std::vector<uint8_t>& cells, int w, int h, int seed, int bridge);
std::vector<float> coverAt(const Image& img, const LayerDef& L, const Image& under, const LayerDef& U, const std::vector<float>& pts, double cell);

// 目の画像から読み取るもの
struct Nasal { double room, sign, inner, w; };
bool lidCurveFits(const ModelDef& m);
std::optional<Nasal> nasalRoom(const Image& iris, const LayerDef& I, const Image& mask, const LayerDef& E, double sign);
struct LashLine { double m, sc, c0, c1, c2, x0, x1; double operator()(double x) const { const double u = (clampd(x, x0, x1) - m) / sc; return c0 + c1 * u + c2 * u * u; } };
std::optional<LashLine> closedLashLine(const Image& img, const LayerDef& L);

} // namespace livliv
