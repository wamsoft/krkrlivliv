#include "Parts.h"

namespace livliv {
using std::sin; using std::cos; using std::sqrt; using std::fabs; using std::min; using std::max;
namespace {
constexpr double TWITCH_PUSH = 0.07, TWITCH_BOTH = 0.35, TWITCH_LAG = 0.06, TWITCH_LAG_SPREAD = 0.03, TWITCH_FIRST = 2, TWITCH_FIRST_SPREAD = 4;
constexpr double HOLD_HZ = 9, HOLD_DAMP = 0.85, PRESS_IN_HZ = 14, PRESS_IN_DAMP = 0.9, MIN_PRESS = 0.09, DRAG_SLOP = 4, DENT_MAX = 0.9, BEND_MAX = 0.95, HOLD_LOST = 10;
constexpr double REST_ANGLE = 1e-5, REST_SPEED = 1e-4, REST_PX = 1e-4, REST_PX_SPEED = 1e-3;

double step01(double e0, double e1, double x) { return !(e1 > e0) ? (x < e0 ? 0 : 1) : smooth(e0, e1, x); }
double sq(double v) { return v * v; }
double lineDist(double x, double y, const std::vector<Vec2>& l) {
	double best = INF;
	for (size_t i = 1; i < l.size(); i++) {
		const double ax = l[i - 1][0], ay = l[i - 1][1], vx = l[i][0] - ax, vy = l[i][1] - ay, L2 = vx * vx + vy * vy;
		const double t = L2 > 0 ? clamp01(((x - ax) * vx + (y - ay) * vy) / L2) : 0;
		best = min(best, sqrt(sq(x - ax - t * vx) + sq(y - ay - t * vy)));
	}
	return best;
}
double maskAt(const PartMask& m, double x, double y) {
	const double fx = clampd((x - m.x0) / m.step, 0, m.w - 1), fy = clampd((y - m.y0) / m.step, 0, m.h - 1);
	const int i = min(max(0, m.w - 2), (int)fx), j = min(max(0, m.h - 2), (int)fy), i2 = min(m.w - 1, i + 1), j2 = min(m.h - 1, j + 1);
	const double u = m.w > 1 ? fx - i : 0, v = m.h > 1 ? fy - j : 0; const auto& D = m.data;
	return ((D[j * m.w + i] * (1 - u) + D[j * m.w + i2] * u) * (1 - v) + (D[j2 * m.w + i] * (1 - u) + D[j2 * m.w + i2] * u) * v) / 255;
}
int substeps(double w, double z, double dt) {
	const double a = w * w * dt * dt, b = 2 * z * w * dt; int n = 1;
	while (a / (n * n) + (2 * b) / n > 1 && n < 32) n++;
	return n;
}
double softLimit(double v, double m) { return m * std::tanh(v / m); }
double cheekDist(const PartDef& c, double x, double y) { return sqrt(sq((x - c.center[0]) / c.radius[0]) + sq((y - c.center[1]) / c.radius[1])); }
double pulseUnit(double hz, double z) {
	const double w = 2 * PI * hz, h = 1.0 / 960; double th = 0, om = 0, peak = 0;
	for (double t = 0; t < 0.6; t += h) { const double f = t < TWITCH_PUSH ? sq(sin(PI * t / TWITCH_PUSH)) : 0; om += (-w * w * th - 2 * z * w * om + f) * h; th += om * h; peak = max(peak, th); }
	return peak > 0 ? 1 / peak : 0;
}
bool all(const double* v, double lim) { for (int i = 0; i < 4; i++) if (!(fabs(v[i]) < lim)) return false; return true; }
bool zero(const double* v) { return v[0] == 0 && v[1] == 0 && v[2] == 0 && v[3] == 0; }
Vec2 dragCap(double dx, double dy, const Vec2& dir, double reach, double inward) {
	const double k = max(1e-3, inward), a = dx * dir[0] + dy * dir[1], tx = dx - a * dir[0], ty = dy - a * dir[1], ia = a > 0 ? a / k : a, L = sqrt(ia * ia + tx * tx + ty * ty);
	if (!(L > 1e-6) || !(reach > 0)) return { 0, 0 };
	const double c = (reach * std::tanh(L / reach)) / L, ca = ia * c * (a > 0 ? k : 1);
	return { ca * dir[0] + tx * c, ca * dir[1] + ty * c };
}
double capAlong(const SoftRun& R, double dx, double dy) {
	if (R.caps.empty() || !(dx * dx + dy * dy > 1e-12)) return R.cap;
	double a = std::atan2(dy, dx) / (2 * PI); a = (a - std::floor(a)) * CAP_WAYS;
	const int i0 = (int)a % CAP_WAYS; return max(R.cap, min(R.caps[i0], R.caps[(i0 + 1) % CAP_WAYS]));
}
// 三角形の上での重みの傾き
bool gradient(const std::vector<float>& r, uint32_t a, uint32_t b, uint32_t c, double db, double dc, double& gx, double& gy) {
	const double ax = r[2 * a], ay = r[2 * a + 1], ux = r[2 * b] - ax, uy = r[2 * b + 1] - ay, vx = r[2 * c] - ax, vy = r[2 * c + 1] - ay, det = ux * vy - uy * vx;
	if (!(fabs(det) > 1e-9)) return false;
	gx = (db * vy - dc * uy) / det; gy = (dc * ux - db * vx) / det; return true;
}
}

SoftField::SoftField(const PartDef& def) : d(&def) {
	double pin = 0; for (const auto& p : def.pins) pin += p.line.size() - 1.0;
	if (def.kind == PartKind::Ear) {
		box = { INF, INF, -INF, -INF };
		for (const Vec2& q : def.spine) { box[0] = min(box[0], q[0]); box[1] = min(box[1], q[1]); box[2] = max(box[2], q[0]); box[3] = max(box[3], q[1]); }
		for (size_t i = 1; i < def.spine.size(); i++) len += sqrt(sq(def.spine[i][0] - def.spine[i - 1][0]) + sq(def.spine[i][1] - def.spine[i - 1][1]));
		const double pad = max(def.width[0], def.width[1]) + def.feather * def.width[0] + 1;
		box[0] -= pad; box[1] -= pad; box[2] += pad; box[3] += pad; cost = def.spine.size() - 1.0 + pin;
	} else if (def.kind == PartKind::Cheek) {
		box = { def.center[0] - def.radius[0], def.center[1] - def.radius[1], def.center[0] + def.radius[0], def.center[1] + def.radius[1] }; cost = 1 + pin;
	} else {
		box = { INF, INF, -INF, -INF }; const double reach = 1 + max(def.band[0], max(def.band[1], def.band[2]));
		for (const Lobe& l : def.lobes) { box[0] = min(box[0], l.center[0] - l.radius[0] * reach); box[2] = max(box[2], l.center[0] + l.radius[0] * reach);
			box[1] = min(box[1], l.center[1] - l.radius[1] * reach); box[3] = max(box[3], l.center[1] + l.radius[1] * reach); }
		cost = (double)def.lobes.size() + pin;
	}
}
double SoftField::shared(double x, double y) const {
	double w = 1;
	for (const PartCut& c : d->cuts) { const double v = c.axisX ? x : y; w *= c.from < c.to ? step01(c.from, c.to, v) : 1 - step01(c.to, c.from, v); if (w <= 0) return 0; }
	for (const PartPin& p : d->pins) { w *= step01(p.near_, p.far_, lineDist(x, y, p.line)); if (w <= 0) return 0; }
	return d->mask ? w * maskAt(*d->mask, x, y) : w;
}
double SoftField::cheekEnv(double x, double y) const { const double q = cheekDist(*d, x, y); if (q >= 1) return 0; const double w = 1 - step01(0.8, 1, q); return w > 0 ? w * shared(x, y) : 0; }
double SoftField::at(double x, double y) const {
	double w = 0;
	if (d->kind == PartKind::Ear) {
		double bd = INF, bs = 0, acc = 0; const auto& s = d->spine;
		for (size_t i = 0; i + 1 < s.size(); i++) {
			const double vx = s[i + 1][0] - s[i][0], vy = s[i + 1][1] - s[i][1], L2 = vx * vx + vy * vy, L = sqrt(L2);
			if (L2 > 0) { const double t = clamp01(((x - s[i][0]) * vx + (y - s[i][1]) * vy) / L2), q = sqrt(sq(x - s[i][0] - t * vx) + sq(y - s[i][1] - t * vy)); if (q < bd) { bd = q; bs = acc + t * L; } }
			acc += L;
		}
		const double u = bs / len, hw = d->width[0] + (d->width[1] - d->width[0]) * u;
		w = step01(0, d->bend, u) * (1 - step01(hw, hw + d->feather * d->width[0], bd));
	} else if (d->kind == PartKind::Cheek) { const double q = cheekDist(*d, x, y); w = q >= 1 ? 0 : 1 - step01(d->core, 1, q); }
	else { double r = 1; for (const Lobe& l : d->lobes) r *= 1 - lobeAt(l, d->band, x, y); w = 1 - r; }
	return w > 0 ? w * shared(x, y) : 0;
}
double lobeAt(const Lobe& l, const Vec3& band, double x, double y, Vec2* uv) {
	const double ux = (x - l.center[0]) / l.radius[0], uy = (y - l.center[1]) / l.radius[1], q = sqrt(ux * ux + uy * uy);
	if (uv) *uv = { ux, uy };
	if (q <= 1) return 1;
	const double v = uy < 0 ? band[0] : band[2], b = band[1] + (v - band[1]) * (uy * uy) / (q * q);
	return 1 - step01(1, 1 + b, q);
}

SoftRig::SoftRig(std::vector<std::unique_ptr<SoftRun>> r, double headCx, double midX, double now, uint32_t seed) : runs(std::move(r)), random(seed) {
	next = now + TWITCH_FIRST + random() * TWITCH_FIRST_SPREAD;
	for (auto& q : runs) {
		SoftRun& R = *q; const PartDef& d = R.def;
		if (R.isEar()) {
			hasEars = true; const Vec2 a = d.spine.front(), t = d.spine.back(); R.root = a; R.reach = std::hypot(t[0] - a[0], t[1] - a[1]); if (!(R.reach > 0)) R.reach = 1;
			R.axis = { (t[0] - a[0]) / R.reach, (t[1] - a[1]) / R.reach }; R.out = sign(-R.axis[1] * (t[0] - headCx)); if (R.out == 0) R.out = 1;
			R.unit = pulseUnit(d.hz, d.damp);
		} else {
			hasShifts = true;
			if (R.isCheek()) { hasCheeks = true; R.anchor = d.center; R.dir = { sign(midX - d.center[0]), 0 }; }
			else { R.lobes = (int)d.lobes.size(); for (const Lobe& l : d.lobes) { R.anchor[0] += l.center[0] / R.lobes; R.anchor[1] += l.center[1] / R.lobes; } }
			R.pressAt = R.anchor;
		}
	}
}
void SoftRig::frame(double time, double gain) {
	if (!hasEars) return;
	if (gain <= 0) pending.clear();
	if (time < next) return;
	std::vector<SoftRun*> tw; SoftRun* ear = nullptr;
	for (auto& r : runs) if (r->isEar()) { if (!ear) ear = r.get(); if (r->def.twitch > 0) tw.push_back(r.get()); }
	if (gain > 0 && !tw.empty()) {
		const bool both = random() < TWITCH_BOTH; const size_t first = (size_t)(random() * tw.size());
		for (size_t k = 0; k < tw.size(); k++) { if (!both && k != first) continue;
			const double deg = tw[k]->def.twitch * (0.8 + 0.4 * random()) * gain, t = time + (both && k != first ? TWITCH_LAG + TWITCH_LAG_SPREAD * random() : 0);
			pending.push_back({ t, tw[k], deg }); }
	}
	const Vec2 ev = (tw.empty() ? ear : tw[0])->def.twitchEvery;
	next = time + ev[0] + random() * (ev[1] - ev[0]);
}
void SoftRig::follow(SoftRun& R, double wx, double wy, double dt) {
	const double inv = 1 / max(dt, 1e-4), ks = min(1.0, dt * 25);
	if (!R.started) { R.p = { wx, wy }; R.v = R.a = { 0, 0 }; R.started = true; }
	const double w[2] = { wx, wy };
	for (int i = 0; i < 2; i++) { const double v = R.v[i] + ((w[i] - R.p[i]) * inv - R.v[i]) * ks; R.a[i] += ((v - R.v[i]) * inv - R.a[i]) * ks; R.p[i] = w[i]; R.v[i] = v; }
}
void SoftRig::stepEar(SoftRun& R, const SoftInput& k) {
	if (!(k.gain > 0) || !std::isfinite(k.root[0] + k.root[1])) { rest(R); return; }
	if (!(k.dt > 0)) return;
	const PartDef& D = R.def; follow(R, k.root[0], k.root[1], k.dt);
	const double w = 2 * PI * D.hz, z = D.damp, at = -min(1.0, D.hang * k.gain) * k.roll, c = cos(k.roll), s = sin(k.roll);
	const double ex = R.axis[0] * c - R.axis[1] * s, ey = R.axis[0] * s + R.axis[1] * c;
	double f = D.drive * k.gain * (-(R.a[0] * -ey + R.a[1] * ex) / R.reach);
	for (Pending& q : pending) if (q.R == &R && q.t <= k.time) { R.pulses.push_back({ q.t, R.out * R.unit * q.deg * PI / 180 }); q.t = INF; }
	if (R.pulses.size() > 4) R.pulses.erase(R.pulses.begin(), R.pulses.end() - 4);
	for (const auto& q : R.pulses) { const double u = k.time - q.t0; if (u > 0 && u < TWITCH_PUSH) f += q.k * sq(sin(PI * u / TWITCH_PUSH)); }
	R.pulses.erase(std::remove_if(R.pulses.begin(), R.pulses.end(), [&](const SoftRun::Pulse& q) { return k.time - q.t0 > TWITCH_PUSH; }), R.pulses.end());
	const int n = substeps(w, z, k.dt); const double h = k.dt / n;
	for (int j = 0; j < n; j++) { R.omega += (-w * w * (R.theta - at) - 2 * z * w * R.omega + f) * h; R.theta += R.omega * h; }
	const double m = D.maxAngle * PI / 180;
	if (R.theta > m + at) { R.theta = m + at; R.omega = min(0.0, R.omega); }
	if (R.theta < -m + at) { R.theta = -m + at; R.omega = max(0.0, R.omega); }
	if (!std::isfinite(R.theta + R.omega + R.a[0] + R.a[1] + R.v[0] + R.v[1])) rest(R);
	else if (fabs(at) < REST_ANGLE && fabs(R.theta) < REST_ANGLE && fabs(R.omega) < REST_SPEED && R.pulses.empty()) R.theta = R.omega = 0;
}
void SoftRig::spring(SoftRun& R, int j, double w, double z, double fx, double fy, double tx, double ty, double dt) {
	const int n = substeps(w, z, dt), i = 2 * j; const double h = dt / n, w2 = w * w, c = 2 * z * w;
	for (int s = 0; s < n; s++) { R.u[i] += (-w2 * (R.x[i] - tx) - c * R.u[i] + fx) * h; R.u[i + 1] += (-w2 * (R.x[i + 1] - ty) - c * R.u[i + 1] + fy) * h; R.x[i] += R.u[i] * h; R.x[i + 1] += R.u[i + 1] * h; }
}
void SoftRig::stepShift(SoftRun& R, const SoftInput& k) {
	if (!(k.gain > 0)) { restShift(R); return; }
	const double dt = k.dt, g = k.gain; const PartDef& D = R.def;
	if (!(dt > 0) || !std::isfinite(k.root[0] + k.root[1])) return;
	if (R.isCheek()) {
		if (R.hold.on && k.time - R.hold.last > HOLD_LOST) touchUp(k.time, true);
		const auto& h = R.hold; const bool held = h.on || (k.time - h.t0 < MIN_PRESS && h.up >= h.t0 && !h.cancel); const double pressT = held && !h.moved ? 1 : 0;
		if (!held && zero(R.x) && zero(R.u) && R.press == 0 && R.pv == 0) { show(R, g); return; }
		const bool drag = h.on && h.moved; const double reach = min(g * D.reach, drag ? capAlong(R, h.drag[0], h.drag[1]) : R.cap);
		const Vec2 q = drag ? dragCap(h.drag[0], h.drag[1], R.dir, reach, D.inward) : Vec2{ 0, 0 }; const double in = pressT * D.squish * min(g * D.reach, R.cap);
		spring(R, 0, 2 * PI * (held ? HOLD_HZ : D.hz), held ? HOLD_DAMP : D.damp, 0, 0, q[0] + in * R.dir[0], q[1] + in * R.dir[1], dt);
		const double wp = 2 * PI * (pressT ? PRESS_IN_HZ : D.hz * 1.3), zp = pressT ? PRESS_IN_DAMP : D.damp; const int m = substeps(wp, zp, dt); const double hp = dt / m;
		for (int j = 0; j < m; j++) { R.pv += (-wp * wp * (R.press - pressT) - 2 * zp * wp * R.pv) * hp; R.press += R.pv * hp; }
		if (!held && all(R.x, REST_PX) && all(R.u, REST_PX_SPEED) && fabs(R.press) < 1e-5 && fabs(R.pv) < 1e-4) { std::fill_n(R.x, 4, 0.0); std::fill_n(R.u, 4, 0.0); R.press = R.pv = 0; }
	} else {
		const double mouth = std::isfinite(k.mouth) ? clamp01(k.mouth) : 0; if (!R.started) R.mouth = mouth;
		follow(R, k.root[0], k.root[1], dt);
		const double w = 2 * PI * D.hz, w2 = w * w, lm = 0.5 * D.max, dm = max(0.0, mouth - R.mouth) / max(dt, 1e-4); R.mouth = mouth;
		const double fx = g * (-D.drive * D.side * R.a[0] - w2 * softLimit(D.lag * R.v[0], lm)), fy = g * (-D.drive * R.a[1] - w2 * softLimit(D.lag * R.v[1], lm) + D.talk * dm);
		const double by = -g * D.breath * (std::isfinite(k.breath) ? k.breath : 0);
		spring(R, 0, w, D.damp, fx, fy, 0, by, dt); if (R.lobes > 1) spring(R, 1, w * D.pairHz, D.damp, fx, fy, 0, by, dt);
		if (by == 0 && all(R.x, REST_PX) && all(R.u, REST_PX_SPEED)) { std::fill_n(R.x, 4, 0.0); std::fill_n(R.u, 4, 0.0); }
	}
	double sum = R.a[0] + R.a[1] + R.v[0] + R.v[1] + R.press + R.pv; for (int i = 0; i < 4; i++) sum += R.x[i] + R.u[i];
	if (!std::isfinite(sum)) { restShift(R); return; }
	show(R, g);
}
void SoftRig::show(SoftRun& R, double gain) {
	const PartDef& D = R.def; const double* X = R.x; double* S = R.shown;
	if (R.isMass()) { S[0] = softLimit(X[0], D.max); S[1] = softLimit(X[1], D.max); if (R.lobes > 1) { S[2] = softLimit(D.pairGain * X[2], D.max); S[3] = softLimit(D.pairGain * X[3], D.max); } return; }
	const double cap = capAlong(R, X[0], X[1]), L = sqrt(X[0] * X[0] + X[1] * X[1]), k = L > cap ? cap / L : 1; S[0] = X[0] * k; S[1] = X[1] * k; S[3] = 0;
	const double most = min(DENT_MAX, max(0.0, BEND_MAX - (cap < INF ? FOLD_SHARE * L * k / cap : 0)) / max(1e-6, R.dentNorm));
	S[2] = R.press == 0 ? 0 : clampd(R.press * D.press * gain, -most, most);
}
void SoftRig::settle() { pending.erase(std::remove_if(pending.begin(), pending.end(), [](const Pending& q) { return q.t == INF; }), pending.end()); }
bool SoftRig::still() const { for (const auto& r : runs) if (r->isEar() ? r->theta != 0 : !zero(r->shown)) return false; return true; }
SoftRun* SoftRig::held() const { for (const auto& r : runs) if (r->hold.on) return r.get(); return nullptr; }
void SoftRig::touchDown(SoftRun& R, const Vec2& at, const Vec2& rst, double time) {
	if (held()) touchUp(time, true);
	R.hold = SoftRun::Hold(); R.hold.on = true; R.hold.at = at; R.hold.t0 = R.hold.last = time; R.pressAt = rst; R.dentNorm = 1; touchDownT = time; touchUpT = -INF; touchCancel = false;
}
void SoftRig::touchMove(double dx, double dy, double time) { SoftRun* R = held(); if (!R || !std::isfinite(dx + dy)) return; R->hold.drag = { dx, dy }; R->hold.last = time; if (std::hypot(dx, dy) > DRAG_SLOP) R->hold.moved = true; }
void SoftRig::touchUp(double time, bool cancel) { SoftRun* R = held(); if (!R) return; R->hold.on = false; R->hold.up = time; R->hold.cancel = cancel; touchUpT = time; touchCancel = cancel; }
void SoftRig::rest(SoftRun& R) { R.theta = R.omega = 0; R.started = false; R.pulses.clear(); }
void SoftRig::restShift(SoftRun& R) {
	std::fill_n(R.x, 4, 0.0); std::fill_n(R.u, 4, 0.0); std::fill_n(R.shown, 4, 0.0); R.started = false; R.mouth = R.press = R.pv = 0;
	if (R.hold.on) { touchUpT = -INF; touchCancel = true; } R.hold = SoftRun::Hold();
}
void SoftRig::reset() { for (auto& r : runs) { if (r->isEar()) rest(*r); else restShift(*r); } pending.clear(); touchDownT = touchUpT = -INF; touchCancel = false; }

void vertexData(const SoftRun& R, double x, double y, double w, std::vector<float>& o) {
	auto put = [&o](std::initializer_list<double> v) { for (double e : v) o.push_back((float)e); };
	const PartDef& D = R.def;
	if (R.isEar()) { put({ w, x - R.root[0], y - R.root[1] }); return; }
	if (R.isCheek()) { put({ w, R.field.cheekEnv(x, y), x, y }); return; }
	Vec2 A{}, B{}; const double a = lobeAt(D.lobes[0], D.band, x, y, &A), b = D.lobes.size() > 1 ? lobeAt(D.lobes[1], D.band, x, y, &B) : 0, n = a + b;
	if (!(n > 1e-6)) { put({ 0, 0, 1, 1, 0, 0 }); return; }
	auto sw = [&](double v) { return 1 + D.swing * clampd(v, -1, 1.5); };
	put({ a / n * w, b / n * w, sw(A[1]), sw(B[1]), clampd(A[0], -1.5, 1.5), clampd(B[0], -1.5, 1.5) });
}
void moveVertices(const SoftRun& R, const std::vector<int>& idx, const std::vector<float>& d, std::vector<float>& out, std::vector<float>* outB, double rc, double rs) {
	auto add = [&](int v, double x, double y) { out[2 * v] += (float)x; out[2 * v + 1] += (float)y; if (outB) { (*outB)[2 * v] += (float)x; (*outB)[2 * v + 1] += (float)y; } };
	const PartDef& D = R.def; const double* S = R.shown;
	if (R.isEar()) {
		if (R.theta == 0) return;
		for (size_t k = 0; k < idx.size(); k++) { const double a = R.theta * d[3 * k]; if (a == 0) continue; const double c = cos(a) - 1, s = sin(a), qx = d[3 * k + 1], qy = d[3 * k + 2], dx = c * qx - s * qy, dy = s * qx + c * qy; add(idx[k], dx * rc - dy * rs, dx * rs + dy * rc); }
		return;
	}
	if (zero(S)) return;
	if (R.isCheek()) {
		const double rp2 = sq(DENT_R * min(D.radius[0], D.radius[1]));
		for (size_t k = 0; k < idx.size(); k++) { const float* e = &d[4 * k]; double ux = S[0] * e[0], uy = S[1] * e[0];
			if (S[2] != 0) { const double qx = e[2] - R.pressAt[0], qy = e[3] - R.pressAt[1], g = std::exp(-(qx * qx + qy * qy) / rp2) * e[1] * S[2]; ux -= g * qx; uy -= g * qy; }
			add(idx[k], ux * rc - uy * rs, ux * rs + uy * rc); }
		return;
	}
	const double X = S[0], Y = S[1], X2 = R.lobes > 1 ? S[2] : X, Y2 = R.lobes > 1 ? S[3] : Y;
	for (size_t k = 0; k < idx.size(); k++) { const float* e = &d[6 * k]; add(idx[k], e[0] * (X * e[2] - D.squash * Y * e[4]) + e[1] * (X2 * e[3] - D.squash * Y2 * e[5]), e[0] * Y * e[2] + e[1] * Y2 * e[3]); }
}
void pullSlopes(const std::vector<float>& rest, const std::vector<uint32_t>& tri, const std::vector<float>& w, double& steepest, std::vector<double>& ways) {
	ways.resize(CAP_WAYS, 0.0);
	for (size_t t = 0; t + 2 < tri.size(); t += 3) { const uint32_t a = tri[t], b = tri[t + 1], c = tri[t + 2]; if (w[a] == w[b] && w[b] == w[c]) continue;
		double gx, gy; if (!gradient(rest, a, b, c, (double)w[b] - w[a], (double)w[c] - w[a], gx, gy)) continue;
		steepest = max(steepest, sqrt(gx * gx + gy * gy));
		for (int k = 0; k < CAP_WAYS; k++) ways[k] = max(ways[k], -(gx * cos(2 * PI * k / CAP_WAYS) + gy * sin(2 * PI * k / CAP_WAYS))); }
}
double dentNorm(const std::vector<float>& rest, const std::vector<uint32_t>& tri, const std::vector<float>& env, const Vec2& at, double rp) {
	const size_t n = env.size(); std::vector<double> dx(n, 0.0), dy(n, 0.0);
	for (size_t i = 0; i < n; i++) if (env[i] > 0) { const double qx = rest[2 * i] - at[0], qy = rest[2 * i + 1] - at[1], g = env[i] * std::exp(-(qx * qx + qy * qy) / (rp * rp)); dx[i] = -g * qx; dy[i] = -g * qy; }
	double most = 0;
	for (size_t t = 0; t + 2 < tri.size(); t += 3) { const uint32_t a = tri[t], b = tri[t + 1], c = tri[t + 2]; if (!env[a] && !env[b] && !env[c]) continue;
		double m00, m01, m10, m11; if (!gradient(rest, a, b, c, dx[b] - dx[a], dx[c] - dx[a], m00, m01) || !gradient(rest, a, b, c, dy[b] - dy[a], dy[c] - dy[a], m10, m11)) continue;
		const double T = m00 * m00 + m01 * m01 + m10 * m10 + m11 * m11, D = m00 * m11 - m01 * m10; most = max(most, sqrt((T + sqrt(max(0.0, T * T - 4 * D * D))) / 2)); }
	return most;
}

} // namespace livliv
