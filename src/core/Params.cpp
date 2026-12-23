#include "Params.h"

namespace livliv {

const std::vector<ParamInfo>& paramInfos() {
	static const std::vector<ParamInfo> t = {
		{ "angleX", &Params::angleX, -30, 30 }, { "angleY", &Params::angleY, -30, 30 }, { "angleZ", &Params::angleZ, -30, 30 },
		{ "eyeLOpen", &Params::eyeLOpen, 0, 1 }, { "eyeROpen", &Params::eyeROpen, 0, 1 },
		{ "eyeBallX", &Params::eyeBallX, -1, 1 }, { "eyeBallY", &Params::eyeBallY, -1, 1 },
		{ "browLY", &Params::browLY, -1, 1 }, { "browRY", &Params::browRY, -1, 1 },
		{ "mouthOpen", &Params::mouthOpen, 0, 1 }, { "smile", &Params::smile, 0, 1 }, { "vowel", &Params::vowel, -1, 1 },
		{ "bodyX", &Params::bodyX, -10, 10 }, { "bodyZ", &Params::bodyZ, -10, 10 }, { "breath", &Params::breath, 0, 1 },
	};
	return t;
}

const std::vector<TuningInfo>& tuningInfos() {
	static const std::vector<TuningInfo> t = {
		{ "turn", "turn", &Tuning::turn }, { "nod", "nod", &Tuning::nod }, { "hair", "hair", &Tuning::hair },
		{ "hairFront", "hair_front", &Tuning::hairFront }, { "hairBack", "hair_back", &Tuning::hairBack },
		{ "hairSway", "hair_sway", &Tuning::hairSway }, { "hairRest", "hair_rest", &Tuning::hairRest },
		{ "blink", "blink", &Tuning::blink }, { "expr", "expr", &Tuning::expr }, { "mouth", "mouth", &Tuning::mouth },
		{ "breath", "breath", &Tuning::breath }, { "gaze", "gaze", &Tuning::gaze }, { "fringe", "fringe", &Tuning::fringe },
		{ "parts", "parts", &Tuning::parts }, { "partsEar", "parts_ear", &Tuning::partsEar },
		{ "partsCheek", "parts_cheek", &Tuning::partsCheek }, { "partsMass", "parts_mass", &Tuning::partsMass },
		{ "lashBounce", "lash_bounce", &Tuning::lashBounce }, { "shading", "shading", &Tuning::shading },
		{ "bangsShadow", "bangs_shadow", &Tuning::bangsShadow }, { "relief", "relief", &Tuning::relief },
		{ "fullBodyWave", "full_body_wave", &Tuning::fullBodyWave }, { "hairWave", "hair_wave", &Tuning::hairWave },
		{ "talkCoupling", "talk_coupling", &Tuning::talkCoupling }, { "eyeJelly", "eye_jelly", &Tuning::eyeJelly },
		{ "eyeShine", "eye_shine", &Tuning::eyeShine },
	};
	return t;
}

void stepSmileEyes(double& e, bool& on, double w, double dt) {
	on = w >= SmileEyes::on ? true : w <= SmileEyes::off ? false : on;
	const double k = std::max(0.0, dt) / SmileEyes::fade;
	e = on ? std::min(1.0, e + k) : std::max(0.0, e - k);
}

double smileEyesShown(double prev, double e, double w, double goal, double dt, double before) {
	const double a = patchAlpha(w);
	const double want = goal >= 0.7 ? std::max(a, prev) : goal <= 0.3 ? std::min(a, prev) : smooth(0, 1, e);
	const double k = (1.5 * std::max(0.0, dt)) / SmileEyes::fade + std::fabs(a - patchAlpha(before));
	return std::min(prev + k, std::max(prev - k, want));
}

double blinkOpen(double t, double hold) {
	const double b = t / 0.075, h = hold / 0.075;
	return clamp01(b < 1 ? 1 - b : b < 1 + h ? 0 : b < 2.6 + h ? (b - 1 - h) / 1.6 : 1);
}

static double partsGain(double v) { return v >= 0 ? std::min(v, 2.0) : 1; }
PartsGains partsGains(const Tuning& t) {
	const double all = partsGain(t.parts);
	auto of = [all](double v) { return std::min(2.0, all * partsGain(v)); };
	return { of(t.partsEar), of(t.partsCheek), of(t.partsMass) };
}

Effects effectsOf(const Tuning& t, bool mascot, bool keyforms, double physicsScale) {
	Effects e;
	if (mascot || !(physicsScale > 0)) return e;
	auto g = [](double v) { return v > 0 ? std::min(1.5, v) : 0.0; };
	e.lash = g(t.lashBounce); e.shading = g(t.shading); e.shadow = g(t.bangsShadow);
	e.twist = g(t.relief); e.relief = keyforms ? 0 : e.twist;
	e.hem = e.waist = g(t.fullBodyWave);
	e.hairWave = g(t.hairWave); e.talk = g(t.talkCoupling); e.jelly = g(t.eyeJelly);
	e.shine = t.eyeShine > 0 ? 1 : 0;
	return e;
}

double fringeScale(double d, double k) {
	const double f = k >= 0 ? k : 1;
	if (f == 1 || !(d > 0)) return 1;
	return std::min(std::max(d, 0.3), d * f) / d;
}

} // namespace livliv
