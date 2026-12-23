#include "Dynamics.h"

namespace livliv {
using std::sin; using std::cos; using std::exp; using std::fabs; using std::pow; using std::min; using std::max;

void stepSpring2(SpringPair& pair, double dt, double k1, double c1, double g, double k2, double c2, const Throw& t,
	double vx, double vy, double ax, double ay, double drive, double wind, double grav, double s, double lim) {
	Spring2 &a = pair[0], &b = pair[1];
	double fx = -k1 * (a.x - wind - grav) - c1 * a.vx - vx * g * k1 * t.vx * s;
	double fy = -k1 * a.y - c1 * a.vy - vy * g * k1 * t.vy * s;
	if (drive != 0) { const double m = drive * s; fx -= ax * m; fy -= ay * m; }
	a.vx += fx * dt; a.vy += fy * dt; a.x += a.vx * dt; a.y += a.vy * dt;
	const double bx = -k2 * (b.x - a.x * t.tipX) - c2 * b.vx, by = -k2 * (b.y - a.y * t.tipY) - c2 * b.vy;
	b.vx += bx * dt; b.vy += by * dt; b.x += b.vx * dt; b.y += b.vy * dt;
	for (Spring2* q : { &a, &b }) { q->x = clampd(q->x, -lim, lim); q->y = clampd(q->y, -lim * 0.6, lim * 0.6); }
}

void stepHairField(HairField& hf, double dt, double time, const Params& P, const Tuning& tuning, const Rig& rig, double windScale,
	double lim, double physicsScale, double hairWave, double vx, double vy, double ax, double ay, bool fullBody) {
	if (!(hairWave > 0)) { hf = HairField(); return; }
	static constexpr Throw T{ 0.085, 0.055, 1.78, 1.52 };
	const double sF = physicsScale * tuning.front() * hairWave, sB = physicsScale * tuning.back() * hairWave;
	const double backLim = fullBody ? lim * 1.35 : lim, fb = fullBody ? 1.25 : 1.0;
	const Spring5 &F = rig.hairFront, &B = rig.hairBack, &S = rig.hairSide ? *rig.hairSide : rig.hairBack;
	const double dF = rig.hairDrive ? (*rig.hairDrive)[0] : 0, dB = rig.hairDrive ? (*rig.hairDrive)[1] : 0, dS = rig.hairDrive ? (*rig.hairDrive)[2] : 0;
	const double flare = (P.angleX / 30) * 0.14 * lim;
	const double trailL = max(0.0, flare) - max(0.0, -flare) * 0.25, trailR = max(0.0, -flare) - max(0.0, flare) * 0.25;
	auto go = [&](SpringPair& p, const Spring5& K, double a, double b, double c, double d, double e, double drive, double wind, double grav, double s, double l) {
		stepSpring2(p, dt, K[0] * a, K[1] * b, K[2] * c, K[3] * d, K[4] * e, T, vx, vy, ax, ay, drive, wind, grav, s, l);
	};
	go(hf.frontL, F, 0.78, 0.80, 1.12, 0.72, 0.78, dF * 1.15, sin(time * 2.35 + 0.9) * 0.85 * sF * windScale - trailL * 0.22 * sF, -P.angleZ * 0.22 * sF, sF, lim);
	go(hf.frontR, F, 0.68, 0.74, 1.20, 0.64, 0.72, dF * 1.22, sin(time * 2.70 + 2.55) * 0.92 * sF * windScale + trailR * 0.22 * sF, -P.angleZ * 0.25 * sF, sF, lim);
	go(hf.sideL, S, 0.86, 0.82, 1.18, 0.78, 0.80, dS * 1.20, (sin(time * 1.65 + 0.4) + 0.30 * sin(time * 3.1 + 1.2)) * 1.35 * sF * windScale - trailL * 0.45 * sF, -P.angleZ * 0.30 * sF, sF, lim);
	go(hf.sideR, S, 0.74, 0.74, 1.28, 0.68, 0.72, dS * 1.30, (sin(time * 1.88 + 2.75) + 0.30 * sin(time * 3.45 + 3.6)) * 1.48 * sF * windScale + trailR * 0.45 * sF, -P.angleZ * 0.34 * sF, sF, lim);
	go(hf.backL, B, 0.88, 0.82, 1.18 * fb, 0.78, 0.78, dB * 1.20 * fb, (sin(time * 1.18 + 0.3) + 0.35 * sin(time * 2.3 + 1.6)) * 1.90 * fb * sB * windScale - trailL * 0.50 * fb * sB, -P.angleZ * 0.28 * fb * sB, sB, backLim);
	go(hf.backR, B, 0.76, 0.74, 1.28 * fb, 0.68, 0.70, dB * 1.30 * fb, (sin(time * 1.35 + 2.75) + 0.35 * sin(time * 2.60 + 4.2)) * 2.05 * fb * sB * windScale + trailR * 0.50 * fb * sB, -P.angleZ * 0.32 * fb * sB, sB, backLim);
}

void sampleHairLR(const HairField& hf, double u, double time, double hairWave, double sFront, double sBack,
	const SpringPair& front, const SpringPair* side, const SpringPair& back, double out[12]) {
	const double hw = min(1.4, hairWave), h1 = min(1.0, hw), r = smooth(-0.68, 0.68, u), au = fabs(u);
	const double wF = min(1.0, (0.28 + 0.72 * smooth(0.10, 0.78, au)) * h1), wS = min(1.0, (0.45 + 0.55 * smooth(0.15, 0.85, au)) * h1), wB = min(1.0, (0.38 + 0.62 * smooth(0.12, 0.82, au)) * h1);
	auto put = [&](int o, const SpringPair& base, const SpringPair& L, const SpringPair& R, double w) {
		for (int k = 0; k < 2; k++) {
			out[o + 2 * k] = base[k].x * (1 - w) + (L[k].x * (1 - r) + R[k].x * r) * w;
			out[o + 2 * k + 1] = base[k].y * (1 - w) + (L[k].y * (1 - r) + R[k].y * r) * w;
		}
	};
	put(0, front, hf.frontL, hf.frontR, wF); put(4, side ? *side : back, hf.sideL, hf.sideR, wS); put(8, back, hf.backL, hf.backR, wB);
	out[2] += sin(time * 2.55 + u * 4.2) * (1.7 + 0.14 * fabs(out[2])) * sFront * hw;
	out[6] += sin(time * 2.1 + u * 3.1) * (1.6 * sFront * hw);
	out[10] += sin(time * 1.55 + u * 2.6) * (2.3 * sBack * hw);
}

double facialReliefZ(double u, double v, double g, double sy) {
	if (!(g > 0) || fabs(u) > 1.18 || v < -0.78 || v > 1.08) return 0;
	auto bell = [](double a, double b) { return exp(-(a * a + b * b)); };
	const double au = fabs(u);
	const double nose = 0.155 * bell(u / 0.23, (v - 0.16) / 0.27), mouth = 0.082 * bell(u / 0.34, (v - 0.56) / 0.26);
	const double cheek = 0.068 * bell((au - 0.52) / 0.34, (v - 0.28) / 0.30), brow = 0.036 * bell(u / 0.64, (v + 0.26) / 0.18);
	double keep = 0;
	if (fabs(sy) > 0.03 && u * sy > 0) keep = 0.075 * min(1.0, fabs(sy) / 0.35) * bell((au - 0.52) / 0.20, (v - 0.02) / 0.20);
	return (nose + mouth + cheek + brow + keep) * g;
}
double glassesReliefZ(double u, double g) {
	if (!(g > 0)) return 0;
	const double au = min(1.1, fabs(u));
	return (0.058 * exp(-(au * au) / (0.48 * 0.48)) - 0.014 * smooth(0.45, 0.90, au)) * g;
}
double shoulderTwistDy(double u, double t, double yaw, double headRy, double gain) {
	if (!(t > 0) || yaw == 0 || !(gain > 0)) return 0;
	return -yaw * u * 0.036 * headRy * pow(t, 1.35) * gain;
}
Vec2 fullBodyTorsoTwist(double u, double t, double yaw, double bw, double headRy, double g) {
	if (!(t > 0) || yaw == 0 || !(g > 0)) return { 0, 0 };
	const double t1 = pow(t, 1.12), t2 = pow(t, 1.35), au = fabs(u);
	const double compress = u * yaw > 0 ? -0.145 * fabs(yaw) * g : 0.042 * fabs(yaw) * g;
	return { yaw * bw * (0.26 * (1 - 0.14 * au * au) * t1) + u * bw * compress * t1, -yaw * u * 0.048 * headRy * t2 * g };
}

void stepEyeJelly(EyeJelly jelly[2], double dt, const Params& P, double fw, double hvx, double hvy, double physicsScale, double gain) {
	const double g = physicsScale * gain;
	if (!(g > 0)) { jelly[0] = jelly[1] = EyeJelly(); return; }
	const double f = max(40.0, fw), kx = clampd(hvx / f, -2.8, 2.8), ky = clampd(hvy / f, -2.8, 2.8);
	for (int side = 0; side < 2; side++) {
		EyeJelly& j = jelly[side]; const double open = side == 0 ? P.eyeLOpen : P.eyeROpen;
		if (!j.started) { j.gx = P.eyeBallX; j.gy = P.eyeBallY; j.open = open; j.started = true; continue; }
		const double dx = clampd(P.eyeBallX - j.gx, -1.5, 1.5), dy = clampd(P.eyeBallY - j.gy, -1.5, 1.5), dO = clampd(open - j.open, -1, 1);
		j.gx = P.eyeBallX; j.gy = P.eyeBallY; j.open = open;
		const double re = open > 0.25 && dO > 0 ? dO : 0, dart = std::hypot(dx, dy);
		j.ivx += (-dx * 0.30 * f - kx * 0.68 * f * dt) * g; j.ivy += (dy * 0.25 * f - ky * 0.68 * f * dt) * g;
		j.ivx += (-260 * j.ix - 11.0 * j.ivx) * dt; j.ivy += (-260 * j.iy - 11.0 * j.ivy) * dt;
		j.ix += j.ivx * dt; j.iy += j.ivy * dt;
		const double il = 0.032 * f * g; j.ix = clampd(j.ix, -il, il); j.iy = clampd(j.iy, -il, il);
		j.vsq += (re * 2.35 - dart * 0.45 - ky * 0.22 * dt) * g; j.vsq += (-295 * j.sq - 10.2 * j.vsq) * dt; j.sq = clampd(j.sq + j.vsq * dt, -0.10, 0.115);
		const double ph = side == 0 ? 1 : -1;
		j.svx += (-dx * 0.46 * f - re * 0.06 * f * ph - kx * 1.05 * f * dt) * g; j.svy += (dy * 0.40 * f - re * 0.24 * f - ky * 1.05 * f * dt) * g;
		j.svx += (-185 * j.sx - 7.4 * j.svx) * dt; j.svy += (-185 * j.sy - 7.4 * j.svy) * dt;
		j.sx += j.svx * dt; j.sy += j.svy * dt;
		const double sl = 0.036 * f * g; j.sx = clampd(j.sx, -sl, sl); j.sy = clampd(j.sy, -sl, sl);
		j.vsp += (re * 2.8 + dart * 1.2) * g; j.vsp += (-240 * j.sp - 9.8 * j.vsp) * dt; j.sp = clampd(j.sp + j.vsp * dt, -0.10, 0.16);
		j.vlo += open > 0.45 && dO > 0 ? dO * 1.25 * g : 0; j.vlo += (-250 * j.lo - 13.0 * j.vlo) * dt; j.lo = clampd(j.lo + j.vlo * dt, -0.02, 0.06);
	}
}

TalkCoupling computeTalkCoupling(const Params& P, double time, double fh, double physicsScale, double talk) {
	TalkCoupling o; const double g = min(1.5, talk * physicsScale);
	if (!(g > 0)) return o;
	const double mo = clamp01(P.mouthOpen), sm = clamp01(P.smile), wide = max(0.0, P.vowel);
	const double warmth = min(1.0, sm * 0.85 + mo * (0.28 + 0.22 * wide));
	o.eyeHappySquint = warmth * 0.075 * g; o.browSpeechLift = (mo * 0.16 + sm * 0.10) * g;
	o.irisEmotionScale = 1 + warmth * 0.026 * g + (time > 0 ? sin(time * 2.2) * 0.008 * g : 0); o.cheekLiftPx = warmth * 0.015 * fh * g;
	return o;
}

FullBody fullBodyOf(const Anchors& A, double cw, double ch) {
	const BodyAnchors& B = *A.body; FullBody f;
	f.fw = max(1.0, A.face[2] - A.face[0]);
	f.hx = (B.hipL[0] + B.hipR[0]) / 2; f.hy = (B.hipL[1] + B.hipR[1]) / 2;
	f.ankleY = max(f.hy + 1, min(B.ankleL[1], B.ankleR[1]));
	f.ax = (B.ankleL[0] + B.ankleR[0]) / 2; f.ay = (B.ankleL[1] + B.ankleR[1]) / 2;
	const Box F = A.frame ? *A.frame : Box{ 0, 0, cw, ch };
	double sum = 0; int n = 0;
	for (const auto& k : { B.kneeL, B.kneeR }) if (k && (*k)[2] >= 0.3 && (*k)[1] > f.hy && (*k)[1] < f.ankleY) { sum += (*k)[1]; n++; }
	f.kneeY = n ? sum / n : f.hy + 0.5 * (f.ankleY - f.hy);
	f.groundY = B.groundY; f.uw = F[2] - F[0]; f.uh = F[3] - F[1];
	return f;
}

void fullBodyHemWave(double x, double y, const FullBody& fb, const BodyAnchors& B, double hemX, double hemV, double breath, double bodyYaw,
	double time, double physicsScale, double waveGain, double out[2], bool split, const double* skirtTop) {
	if (!B.hemY) return;
	const double fw = fb.fw, hem = *B.hemY;
	const double rawTop = skirtTop ? min(*skirtTop, hem - 0.5 * fw) : fb.hy - 1.15 * fw, skirtH = max(0.5 * fw, hem - rawTop);
	const double top = split ? rawTop + 0.18 * skirtH : fb.hy - 0.40 * fw;
	if (y <= top) return;
	const double t = clamp01((y - top) / max(1.0, hem - top));
	const double g = split ? (y <= hem ? pow(t, 2.05) : 1) : (y <= hem ? pow(t, 1.6) : 1 - smooth(hem, hem + 0.45 * fw, y));
	if (!(g > 0)) return;
	const double hx0 = B.hemX ? ((*B.hemX)[0] + (*B.hemX)[1]) / 2 : fb.hx, halfW = B.hemX ? max(0.55 * fw, ((*B.hemX)[1] - (*B.hemX)[0]) / 2) : 0.9 * fw;
	const double rawU = (x - hx0) / halfW, lat = !split && B.hemX ? 1 - smooth(0.95, 1.12, fabs(rawU)) : 1;
	const double mask = g * lat * smooth(fb.ankleY, fb.ankleY - 0.25 * fw, y);
	if (!(mask > 0)) return;
	if (!split) { out[0] += (clampd(hemX, -0.14 * fw, 0.14 * fw) + (x - hx0) * 0.012 * breath) * mask; return; }
	const double u = clampd(rawU, -1.15, 1.15), ws = waveGain * physicsScale, yaw = clampd(bodyYaw / 20, -1, 1);
	const double ds = 0.80 + 0.20 * min(1.35, max(0.9, halfW / (0.95 * fw))), flow = min(1.60, max(1.0, skirtH / (1.45 * fw)));
	const double base = clampd(hemX * ds, -0.135 * fw * ds, 0.135 * fw * ds), dirS = std::tanh(base / max(1.0, 0.035 * fw));
	const double drape = 0.65 + 0.35 * std::tanh(u * dirS * 1.8), cyl = max(0.18, cos(min(1.0, fabs(u)) * PI * 0.5));
	double dx = base * drape + (x - hx0) * 0.010 * breath, dy = 0;
	if (ws > 0) {
		const double phase = u * 6.8 - yaw * 0.9 - (base / max(1.0, halfW)) * 1.6, amp = (0.010 * fw + 0.018 * fw * fabs(yaw) + 0.036 * fabs(base)) * flow * ws;
		const double swing = fabs(base) + fabs(hemV) * 0.022;
		dx += yaw * 0.046 * fw * ds * (0.85 + 0.15 * flow) * cyl * ws + sin(phase + time * 2.2) * amp * (0.28 + 0.72 * cyl) * g + min(0.022 * fw * ds * flow, swing * 0.095 * flow) * u * ws;
		dy += -yaw * u * 0.010 * fw * ws + cos(phase + time * 2.2) * amp * 0.30 * g - min(0.012 * fw * ds, fabs(base) * 0.044 * (0.2 + 0.8 * fabs(u))) * ws;
	}
	out[0] += dx * mask; out[1] += dy * mask;
}

void LashSpring::trigger(double dt, double openL, double openR, bool active, double gain, double ps) {
	if (!active || gain <= 0) { *this = LashSpring(); prevL = openL; prevR = openR; return; }
	if (!(dt > 0)) { prevL = openL; prevR = openR; return; }
	const double inv = 1 / max(dt, 1e-4);
	auto kick = [&](double open, double prev, bool& shut) {
		if (open < 0.35) shut = true;
		const double d = (open - prev) * inv;
		if (shut && open >= 0.85 && prev < 0.85 && d > 1.2) { shut = false; return min(1.0, max(0.45, d / 8.5)) * 3.4 * gain * ps; }
		if (open >= 0.95) shut = false;
		return 0.0;
	};
	lv += kick(openL, prevL, shutL); prevL = openL; rv += kick(openR, prevR, shutR); prevR = openR;
}
void LashSpring::step(double dt) {
	if (!(dt > 0) || (l == 0 && lv == 0 && r == 0 && rv == 0)) return;
	const double w = 2 * PI * 8.5, w2 = w * w, c = 2 * 0.42 * w;
	auto adv = [&](double& x, double& v) {
		if (x == 0 && v == 0) return;
		const double nv = v + (-w2 * x - c * v) * dt, nx = max(-0.04, min(0.07, x + nv * dt));
		if (fabs(nx) < 1e-4 && fabs(nv) < 1e-3) { x = v = 0; return; }
		x = nx; v = nv;
	};
	adv(l, lv); adv(r, rv);
}
double browCurveDelta(double u, const Vec3& q, double up, double down) {
	const double c = q[0] * (1 - u) * (1 - 2 * u) + q[1] * 4 * u * (1 - u) + q[2] * u * (2 * u - 1);
	return c > 0 ? min(1.0, c) * up : max(-1.0, c) * down;
}

void Sway::step(double npx, double dt, double strength, double fw) {
	if (!std::isfinite(npx) || !std::isfinite(dt) || !std::isfinite(strength) || !std::isfinite(fw)) return;
	if (!std::isfinite(x + vx + px + pvx + ax)) *this = Sway();
	const double inv = 1 / max(dt, 1e-4), ks = min(1.0, dt * 25);
	if (!started) { px = npx; pvx = 0; ax = 0; started = true; }
	const double v = pvx + ((npx - px) * inv - pvx) * ks;
	ax += ((v - pvx) * inv - ax) * ks; px = npx; pvx = v;
	if (strength == 0 && fabs(x) < 1e-3 && fabs(vx) < 1e-2) { x = 0; vx = 0; return; }
	const double w = 2 * PI * 1.1, a = -w * w * x - 2 * 0.2 * w * vx - strength * ax;
	vx += a * dt; x += vx * dt;
	const double lim = 0.35 * fw * max(1.0, strength);
	if (fabs(x) > lim) { x = sign(x) * lim; vx = 0; }
}
double swayWeight(double y, double top, double len, double f, double cover) {
	return (1 - f) * pow(smooth(0, 1, (y - top) / max(1.0, len)), 1.3) * (1 - 0.75 * cover);
}
double Field::at(double x, double y) const {
	if (a.empty()) return 0;
	const double fx = min(w - 1.0, max(0.0, x / g - 0.5)), fy = min(h - 1.0, max(0.0, y / g - 0.5));
	const int x0 = (int)fx, y0 = (int)fy, x1 = min(w - 1, x0 + 1), y1 = min(h - 1, y0 + 1); const double u = fx - x0, v = fy - y0;
	auto q = [&](int xx, int yy) { return (double)a[(size_t)yy * w + xx]; };
	return (q(x0, y0) * (1 - u) + q(x1, y0) * u) * (1 - v) + (q(x0, y1) * (1 - u) + q(x1, y1) * u) * v;
}
bool Hang::at(int gx, int gy) const {
	for (int dy = -1; dy <= 0; dy++) for (int dx = -1; dx <= 0; dx++) {
		const int x = gx + dx - ox, y = gy + dy - oy;
		if (x >= 0 && y >= 0 && x < w && y < h && r[(size_t)y * w + x]) return true;
	}
	return false;
}

static std::vector<float> blurField(std::vector<float> cur, int w, int h, int r) {
	std::vector<float> b(cur.size()), c(cur.size());
	for (int pass = 0; pass < 2; pass++) {
		for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) { double s = 0; int n = 0; for (int k = max(0, x - r); k <= min(w - 1, x + r); k++) { s += cur[(size_t)y * w + k]; n++; } b[(size_t)y * w + x] = (float)(s / n); }
		for (int x = 0; x < w; x++) for (int y = 0; y < h; y++) { double s = 0; int n = 0; for (int k = max(0, y - r); k <= min(h - 1, y + r); k++) { s += b[(size_t)k * w + x]; n++; } c[(size_t)y * w + x] = (float)(s / n); }
		cur = c;
	}
	return cur;
}
Field bodyCoverOf(const Image& img, const LayerDef& L, double cw, double ch, double fw) {
	Field F; F.g = max(4.0, fw / 16); F.w = (int)std::ceil(cw / F.g); F.h = (int)std::ceil(ch / F.g);
	F.a = blurField(drawAlpha(img, F.w, F.h, L.x / F.g, L.y / F.g, L.w / F.g, L.h / F.g), F.w, F.h, max(1, (int)jsRound(0.25 * fw / F.g)));
	return F;
}
std::vector<uint8_t> alphaGrid(const std::vector<const Image*>& imgs, int cols, int rows, double ox, double oy, double w, double h) {
	std::vector<uint8_t> occ((size_t)cols * rows, 0);
	for (const Image* i : imgs) { const auto a = drawAlpha(*i, cols, rows, ox, oy, w, h); for (size_t k = 0; k < occ.size(); k++) if (a[k] * 255 >= 0.5) occ[k] = 1; }
	std::vector<uint8_t> out = occ;
	for (int r = 0; r < rows; r++) for (int q = 0; q < cols; q++) { if (!occ[(size_t)r * cols + q]) continue;
		for (int rr = max(0, r - 1); rr <= min(rows - 1, r + 1); rr++) for (int qq = max(0, q - 1); qq <= min(cols - 1, q + 1); qq++) out[(size_t)rr * cols + qq] = 1; }
	return out;
}
std::vector<uint8_t> hangingCells(const std::vector<uint8_t>& cells, int w, int h, int seed, int b) {
	auto widen = [b](const std::vector<uint8_t>& src, int len, int n, int step, int across) {
		std::vector<uint8_t> out(src.size(), 0);
		for (int l = 0; l < n; l++) { const size_t o = (size_t)l * across; int count = 0;
			for (int k = 0; k <= min(len - 1, b); k++) count += src[o + (size_t)k * step];
			for (int k = 0; k < len; k++) { if (count) out[o + (size_t)k * step] = 1; const int add = k + b + 1, drop = k - b;
				if (add < len) count += src[o + (size_t)add * step]; if (drop >= 0) count -= src[o + (size_t)drop * step]; } }
		return out;
	};
	const auto d = widen(widen(cells, w, h, 1, w), h, w, w, 1);
	std::vector<uint8_t> out(cells.size(), 0); std::vector<int> stack;
	for (int i = 0; i < min(h, max(0, seed)) * w; i++) if (cells[i]) { out[i] = 1; stack.push_back(i); }
	while (!stack.empty()) {
		const int i = stack.back(); stack.pop_back(); const int x = i % w, y = i / w;
		for (int j : { x > 0 ? i - 1 : -1, x < w - 1 ? i + 1 : -1, y > 0 ? i - w : -1, y < h - 1 ? i + w : -1 }) if (j >= 0 && d[j] && !out[j]) { out[j] = 1; stack.push_back(j); }
	}
	return out;
}
std::vector<float> coverAt(const Image& img, const LayerDef& L, const Image& under, const LayerDef& U, const std::vector<float>& pts, double cell) {
	const int W = max(1, (int)L.w), H = max(1, (int)L.h);
	const auto a = drawAlpha(img, W, H, 0, 0, L.w, L.h), b = drawAlpha(under, W, H, U.x - L.x, U.y - L.y, U.w, U.h);
	std::vector<float> out(pts.size() / 2);
	for (size_t i = 0; i < out.size(); i++) {
		const double cx = pts[2 * i] - L.x, cy = pts[2 * i + 1] - L.y; double sa = 0, sab = 0, sb = 0; int k = 0;
		for (int y = max(0, (int)jsRound(cy - cell)); y < min(H, (int)jsRound(cy + cell)); y++) for (int x = max(0, (int)jsRound(cx - cell)); x < min(W, (int)jsRound(cx + cell)); x++) {
			const double wa = a[(size_t)y * W + x], wb = b[(size_t)y * W + x]; sa += wa; sab += wa * wb; sb += wb; k++; }
		out[i] = (float)(sa > 1 ? sab / sa : k ? sb / k : 0);
	}
	return out;
}

bool lidCurveFits(const ModelDef& m) {
	return m.hasProfile && (m.profileId == "anime_half" || m.profileId == "painterly") && m.profileFacing == "front" && !m.profileGlasses && !m.find("glasses");
}
std::optional<Nasal> nasalRoom(const Image& a, const LayerDef& I, const Image& m, const LayerDef& E, double sg) {
	const double ux = I.w / a.w, uy = I.h / a.h;
	auto white = [&](double x, double y) { const int u = (int)std::floor(((x - E.x) / E.w) * m.w), v = (int)std::floor(((y - E.y) / E.h) * m.h);
		return u >= 0 && v >= 0 && u < m.w && v < m.h && m.alpha(u, v) >= 128; };
	struct Row { double y; int n; double near_, far_; }; std::vector<Row> rows; int top = 0;
	for (int v = 0; v < a.h; v++) { const double y = I.y + (v + 0.5) * uy; int n = 0; double lo = INF, hi = -INF;
		for (int u = 0; u < a.w; u++) { const double x = I.x + (u + 0.5) * ux; if (a.alpha(u, v) < 200 || !white(x, y)) continue; n++; lo = min(lo, x); hi = max(hi, x); }
		if (n) { rows.push_back({ y, n, sg > 0 ? hi : lo, sg > 0 ? lo : hi }); top = max(top, n); } }
	if (rows.empty()) return std::nullopt;
	std::vector<double> room, inner, width;
	for (const Row& r : rows) { if (r.n < 0.9 * top) continue; int k = 0; while (white(r.near_ + sg * (k + 1) * ux, r.y)) k++;
		room.push_back(k * ux); inner.push_back(r.near_ + sg * ux / 2); width.push_back(fabs(r.near_ - r.far_) + ux); }
	auto med = [](std::vector<double>& v) { std::sort(v.begin(), v.end()); return v[v.size() >> 1]; };
	return Nasal{ med(room), sg, med(inner), med(width) };
}
std::optional<LashLine> closedLashLine(const Image& img, const LayerDef& L) {
	std::vector<Vec2> pts;
	for (int x = 0; x < img.w; x++) { double best = 255; int by = -1;
		for (int y = 0; y < img.h; y++) { const uint8_t* d = &img.rgba[4 * ((size_t)y * img.w + x)]; if (d[3] < 200) continue; const double l = 0.3 * d[0] + 0.59 * d[1] + 0.11 * d[2]; if (l < best) { best = l; by = y; } }
		if (by >= 0 && best < 110) pts.push_back({ L.x + (x + 0.5) * (L.w / img.w), L.y + (by + 0.5) * (L.h / img.h) }); }
	if (pts.empty() || pts.size() < 0.2 * img.w) return std::nullopt;
	auto fit = [](const std::vector<Vec2>& P) -> std::optional<LashLine> {
		LashLine l{}; for (const Vec2& p : P) l.m += p[0]; l.m /= P.size(); l.sc = max(1.0, (P.back()[0] - P.front()[0]) / 2); l.x0 = P.front()[0]; l.x1 = P.back()[0];
		double S[5] = {}, T[3] = {};
		for (const Vec2& p : P) { const double u = (p[0] - l.m) / l.sc; double q = 1; for (int k = 0; k < 5; k++) { S[k] += q; if (k < 3) T[k] += q * p[1]; q *= u; } }
		using M3 = std::array<Vec3, 3>; const M3 M{ Vec3{ S[0], S[1], S[2] }, Vec3{ S[1], S[2], S[3] }, Vec3{ S[2], S[3], S[4] } };
		auto det = [](const M3& A) { return A[0][0] * (A[1][1] * A[2][2] - A[1][2] * A[2][1]) - A[0][1] * (A[1][0] * A[2][2] - A[1][2] * A[2][0]) + A[0][2] * (A[1][0] * A[2][1] - A[1][1] * A[2][0]); };
		const double D = det(M); if (!(fabs(D) > 1e-9)) return std::nullopt;
		double co[3]; for (int j = 0; j < 3; j++) { M3 Q = M; for (int i = 0; i < 3; i++) Q[i][j] = T[i]; co[j] = det(Q) / D; if (!std::isfinite(co[j])) return std::nullopt; }
		l.c0 = co[0]; l.c1 = co[1]; l.c2 = co[2]; return l;
	};
	auto f = fit(pts); if (!f) return std::nullopt;
	std::vector<double> res; for (const Vec2& p : pts) res.push_back(fabs(p[1] - (*f)(p[0])));
	std::vector<double> sorted = res; std::sort(sorted.begin(), sorted.end()); const double tol = max(1.5, 2.5 * sorted[sorted.size() >> 1]);
	std::vector<Vec2> kept; for (size_t i = 0; i < pts.size(); i++) if (res[i] <= tol) kept.push_back(pts[i]);
	if (kept.size() >= 0.6 * pts.size()) if (auto g = fit(kept)) return g;
	return f;
}

} // namespace livliv
