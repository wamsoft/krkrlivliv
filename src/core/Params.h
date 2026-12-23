// 姿勢と表情のパラメータ、動きの好み (tuning)、効果の強さ
#pragma once
#include "Common.h"

namespace livliv {

struct Params {
	double angleX = 0, angleY = 0, angleZ = 0;      // -30〜30 度
	double eyeLOpen = 1, eyeROpen = 1;              // 0〜1
	double eyeBallX = 0, eyeBallY = 0;              // -1〜1
	double browLY = 0, browRY = 0;                  // -1〜1
	double mouthOpen = 0, smile = 0;                // 0〜1
	double vowel = 0;                               // -1 (お・う) 〜 1 (い・え)
	double bodyX = 0, bodyZ = 0;                    // -10〜10 度
	double breath = 0;                              // 0〜1
};
struct ParamInfo { const char* name; double Params::*field; double lo, hi; };
const std::vector<ParamInfo>& paramInfos();

inline double patchAlpha(double w) { return smooth(0.3, 0.7, w); }

// 笑顔の絵の目だけを切り替える境目
struct SmileEyes { static constexpr double on = 0.52, off = 0.48, fade = 0.06, margin = 0.08, soft = 1.3; };
void stepSmileEyes(double& e, bool& on, double w, double dt);
double smileEyesShown(double prev, double e, double w, double goal, double dt, double before);
inline double smileEyesAlpha(double e, double a) { return a >= 1 ? 1 : a <= 0 ? 0 : e; }
inline double eyeFade(double open, bool handover) { return handover ? smooth(0.03, 0.06, open) : smooth(0.02, 0.2, open); }

constexpr double BLINK_HOLD = 0.035, OPEN_SHUT_BELOW = 0.3;
double blinkOpen(double t, double hold = 0);
inline bool blinkOver(double t, double hold = 0) { return t / 0.075 >= 2.6 + hold / 0.075; }

// 動きの好み。負の値は «指定なし»
struct Tuning {
	double turn = 1, nod = 1, hair = 1, blink = 1, expr = 1, mouth = 1, breath = 1, gaze = 1;
	double hairFront = -1, hairBack = -1, fringe = -1, hairSway = -1, hairRest = -1;
	double parts = -1, partsEar = -1, partsCheek = -1, partsMass = -1;
	double lashBounce = -1, shading = -1, bangsShadow = -1, relief = -1, fullBodyWave = -1;
	double hairWave = -1, talkCoupling = -1, eyeJelly = -1, eyeShine = -1;
	double front() const { return hairFront >= 0 ? hairFront : hair; }
	double back() const { return hairBack >= 0 ? hairBack : hair; }
	double sway() const { return hairSway >= 0 ? hairSway : 1; }
	double rest() const { return hairRest >= 0 ? std::min(hairRest, 1.0) : 1; }
};
struct TuningInfo { const char* name; const char* snake; double Tuning::*field; };
const std::vector<TuningInfo>& tuningInfos();

struct PartsGains { double ear, cheek, mass; bool on() const { return ear > 0 || cheek > 0 || mass > 0; } };
PartsGains partsGains(const Tuning& t);

struct Effects {
	double lash = 0, shading = 0, shadow = 0, relief = 0, twist = 0, hem = 0, waist = 0;
	double hairWave = 0, talk = 0, jelly = 0, shine = 0;
};
Effects effectsOf(const Tuning& t, bool mascot, bool keyforms, double physicsScale);

double fringeScale(double d, double k);

} // namespace livliv
