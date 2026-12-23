// 自動の動き (LivLiv Player の runtime/idle.ts・follow.ts・actions.ts・keys.ts・talk.ts の移植)
#include "Motion.h"

namespace livliv {
using std::min; using std::max;

namespace {
double ss(double a, double b, double x) { return smooth(a, b, x); }
// k までは v のまま、そこから cap へなだらかに寄せる
double knee(double v, double k, double cap) { const double a = fabs(v); return a <= k ? v : sign(v) * (k + (cap - k) * tanh((a - k) / (cap - k))); }
double env(double s, double a, double h, double d) { return s < 0 || s > a + h + d ? 0 : s < a ? ss(0, a, s) : 1 - ss(a + h, a + h + d, s); }
double noise(double t, double seed) {
	auto h = [seed](double n) { const double x = sin(n * 127.1 + seed * 311.7) * 43758.5453; return x - floor(x); };
	const double i = floor(t), f = t - i, u = f * f * (3 - 2 * f);
	return (h(i) * (1 - u) + h(i + 1) * u) * 2 - 1;
}
double fbm(double t, double seed) { return noise(t, seed) * 0.7 + noise(t * 2.3, seed + 17) * 0.3; }
Params zeros() { Params p; for (const ParamInfo& i : paramInfos()) p.*i.field = 0; return p; }

double Params::* const SPRING_KEY[5] = { &Params::angleX, &Params::angleY, &Params::angleZ, &Params::bodyX, &Params::bodyZ };
constexpr double SPRING[5][2] = { { 55, 0.72 }, { 55, 0.72 }, { 45, 0.75 }, { 14, 0.9 }, { 12, 0.9 } };   // 硬さと減衰
double Params::* const IDLE_KEY[] = { &Params::angleX, &Params::angleY, &Params::angleZ, &Params::eyeLOpen, &Params::eyeROpen, &Params::eyeBallX, &Params::eyeBallY,
	&Params::browLY, &Params::browRY, &Params::bodyX, &Params::bodyZ, &Params::breath };
bool mirrored(Channel c) { return c == Channel::AngleX || c == Channel::AngleZ || c == Channel::BodyX || c == Channel::BodyZ || c == Channel::EyeBallX; }
const Track* trackOf(const KeyedMove& m, Channel c) { for (const auto& t : m.tracks) if (t.first == c) return &t.second; return nullptr; }
constexpr double EYE_X_CAP = 0.78, EYE_Y_CAP = 0.55, ATTEND_HOLD = 2.2;
}

double sampleTrack(const Track& k, double t) {
	if (t <= k[0][0]) return k[0][1];
	const int n = (int)k.size() - 1;
	if (t >= k[n][0]) return k[n][1];
	int i = 0; while (t > k[i + 1][0]) i++;
	auto slope = [&](int j) { return j <= 0 || j >= n ? 0.0 : (k[j + 1][1] - k[j - 1][1]) / (k[j + 1][0] - k[j - 1][0]); };
	const double h = k[i + 1][0] - k[i][0], u = (t - k[i][0]) / h, u2 = u * u, u3 = u2 * u;
	return (2 * u3 - 3 * u2 + 1) * k[i][1] + (u3 - 2 * u2 + u) * slope(i) * h + (-2 * u3 + 3 * u2) * k[i + 1][1] + (u3 - u2) * slope(i + 1) * h;
}

// ---------------------------------------------------------------- 待機
void Idle::apply(Params& P, double t, double dt) {
	const Params base = P, rest;    // 利用側が決めた値は、既定値との差を待機の動きに足す
	live(own, t, dt);
	const double x = resuming ? clamp01((t - resumeT) / 0.4) : 1, w = x * x * (3 - 2 * x);
	if (w >= 1) resuming = false;
	for (auto k : IDLE_KEY) P.*k = (resuming ? from.*k + (own.*k - from.*k) * w : own.*k) + (base.*k - rest.*k);
	P.smile = max(P.smile, own.smile);
}
void Idle::resume(const Params& f, double t) {
	for (int k = 0; k < 5; k++) { s[k].x = f.*SPRING_KEY[k]; s[k].v = 0; }
	aimed = false;
	const double b = clamp01(f.breath); double lo = 0, hi = 1;
	for (int i = 0; i < 24; i++) { const double m = (lo + hi) / 2; if (ss(0, 1, m) < b) lo = m; else hi = m; }
	breathPhase = 0.4 * lo;
	own.eyeBallX = f.eyeBallX; own.eyeBallY = f.eyeBallY; own.browLY = f.browLY; own.browRY = f.browRY;
	from = f; resumeT = t; resuming = true;
}
double Idle::breathe(double dt) {
	breathPhase += dt / breathPeriod;
	if (breathPhase >= 1) { breathPhase -= 1; breathPeriod = 3.2 + random() * 1.4; }
	const double x = breathPhase;
	return x < 0.4 ? ss(0, 0.4, x) : x < 0.88 ? 1 - ss(0.4, 0.88, x) : 0;
}
void Idle::live(Params& P, double t, double dt) {
	dt = dt > 0 ? min(dt, 0.1) : 0;
	if (attend) stepAttend(t, dt);
	const auto& M = idleMoves();
	// 小さな動き: ときどき始め、話し始めたり見る先ができたら 0.4 秒で消す
	const bool quiet = busy || hold || (attend && att.engaged);
	if (move >= 0) {
		moveT += dt; if (quiet) moveFade = max(0.0, moveFade - dt / 0.4);
		if (moveT >= M[move].dur || moveFade <= 0) move = -1;
	} else if (quiet) nextMove = max(nextMove, t + 3);
	else if (moves > 0 && t > nextMove) {
		std::vector<int> ids; for (int i = 0; i < (int)M.size(); i++) if (i != last) ids.push_back(i);
		move = last = ids[(size_t)floor(random() * ids.size())]; moveT = 0; moveSide = random() < 0.5 ? -1 : 1; moveFade = 1;
		nextMove = t + M[move].dur + 10 + random() * 10;
	}
	const double w = move >= 0 ? moveFade * ss(0, 0.15, moveT) * (1 - ss(M[move].dur - 0.25, M[move].dur, moveT)) : 0;
	auto mv = [&](Channel c, double rest = 0) {
		const Track* tr = move >= 0 ? trackOf(M[move], c) : nullptr; if (!tr) return rest;
		return rest + (sampleTrack(*tr, moveT) * (mirrored(c) ? moveSide : 1) - rest) * w * moves;
	};

	// まばたき: 速く閉じ、少し遅く開く。6 回に 1 回ほど続けて 2 回
	double open = 1;
	if (blinkT < 0 && t > nextBlink) { blinkT = 0; blinkAt = t; }
	if (blinkT >= 0) {
		blinkT += dt; open = blinkOpen(blinkT, blinkHold);
		if (blinkOver(blinkT, blinkHold)) {
			blinkT = -1;
			if (!doubled && random() < 0.18) { doubled = true; nextBlink = t + 0.08; }
			else { doubled = false; nextBlink = t + (1.8 + random() * 3.8) / max(0.2, blinkRate); }
		}
	}
	const double eye = clamp01(mv(Channel::Eye, 1)) * open;
	P.eyeLOpen = P.eyeROpen = attend ? eye * (1 - 0.16 * att.soft) : eye;

	double gx, gy, target[5];
	if (attend) {
		// 目が先に見る先へ向き、頭はばねで控えめに追う
		auto& a = att;
		if (t > nextSaccade) { const double jx = (random() - 0.5) * 0.2; a.jitter = { jx, (random() - 0.5) * 0.16 }; nextSaccade = t + 0.6 + random() * 1.6; }
		gaze = { a.x + a.jitter[0], 0.8 * a.y + a.jitter[1] };
		const double ex = gaze[0] + mv(Channel::EyeBallX), ey = gaze[1] + mv(Channel::EyeBallY), e = std::hypot(ex / EYE_X_CAP, ey / EYE_Y_CAP), k = e > 0.7 ? knee(e, 0.7, 1) / e : 1;
		gx = ex * k; gy = ey * k;
		// 視線が大きく動くときはまばたきを伴う
		if (std::hypot(gx - a.slow[0], gy - a.slow[1]) > 0.5) { if (blinkT < 0 && t - blinkAt > 1.2) nextBlink = min(nextBlink, t); a.slow = { gx, gy }; }
		a.slow[0] += (gx - a.slow[0]) * min(1.0, dt / 0.35); a.slow[1] += (gy - a.slow[1]) * min(1.0, dt / 0.35);
		const double nod = moves > 0 ? 3 * env(t - a.notice, 0.12, 0.15, 0.5) - 2.5 * env(t - a.back, 0.15, 0.1, 0.45) : 0;
		target[0] = knee(a.x * 9 * look + fbm(t * 0.17, seed) * 4 * wander + gaze[0] * 2 + mv(Channel::AngleX), 10, 13);
		target[1] = knee(a.y * 5 * look + fbm(t * 0.13, seed + 1) * 3 * wander + gaze[1] * 2 + nod + mv(Channel::AngleY), 6, 10);
		target[2] = knee(a.x * 2 * look + a.side * 3 * a.soft + fbm(t * 0.11, seed + 2) * 5 * wander + mv(Channel::AngleZ), 8, 12);
		target[3] = a.x * 1.5 * look + fbm(t * 0.09, seed + 3) * 3 * wander + mv(Channel::BodyX);
		target[4] = fbm(t * 0.08, seed + 4) * 2.5 * wander + mv(Channel::BodyZ);
	} else {
		if (t > nextSaccade) { const double jx = (random() - 0.5) * 0.25; gaze = { turn[0] + jx, turn[1] * 0.8 + (random() - 0.5) * 0.2 }; nextSaccade = t + 0.6 + random() * 1.6; }
		gx = clampd(gaze[0] * 1.2 + mv(Channel::EyeBallX), -1, 1); gy = clampd(gaze[1] + mv(Channel::EyeBallY), -1, 1);
		target[0] = turn[0] * 20 * look + fbm(t * 0.17, seed) * 7 * wander + gaze[0] * 5 + mv(Channel::AngleX);
		target[1] = turn[1] * 13 * look + fbm(t * 0.13, seed + 1) * 4 * wander + gaze[1] * 3 + mv(Channel::AngleY);
		target[2] = -turn[0] * 4 * look + fbm(t * 0.11, seed + 2) * 6 * wander + mv(Channel::AngleZ);
		target[3] = turn[0] * 4 * look + fbm(t * 0.09, seed + 3) * 3 * wander + mv(Channel::BodyX);
		target[4] = fbm(t * 0.08, seed + 4) * 2.5 * wander + mv(Channel::BodyZ);
	}
	P.eyeBallX += (gx - P.eyeBallX) * min(1.0, dt * 18); P.eyeBallY += (gy - P.eyeBallY) * min(1.0, dt * 18);

	const int n = max(1, (int)ceil(dt / (1.0 / 120)));
	if (!aimed) { std::copy(target, target + 5, aim); aimed = true; }
	for (int k = 0; k < 5; k++) {
		const double K = SPRING[k][0], c = 2 * sqrt(K) * SPRING[k][1], h = dt / n;
		for (int i = 0; i < n; i++) { aim[k] += (target[k] - aim[k]) * min(1.0, h / 0.12); s[k].v += (K * (aim[k] - s[k].x) - c * s[k].v) * h; s[k].x += s[k].v * h; }
		P.*SPRING_KEY[k] = s[k].x;
	}
	P.breath = clamp01(mv(Channel::Breath, breathe(dt)));
	const double bt = (attend ? attendBrow(t) : turn[1] > 0.4 ? 0.5 : 0) - (1 - open) * 0.15 + mv(Channel::Brow);
	P.browLY += (bt - P.browLY) * min(1.0, dt * 10); P.browRY = P.browLY;
	if (attend) { P.smile = faceFree && t >= att.smile && t < att.smile + 1.6 ? 1 : 0; smiling = P.smile > 0; }
	else if (smiling) { P.smile = 0; smiling = false; }
}
void Idle::stepAttend(double t, double dt) {
	auto& a = att; const Pointer& q = pointer;
	if (q.on && !a.on) { a.notice = a.moved = t; a.px = q.x; a.py = q.y; a.side = random() < 0.5 ? -1 : 1; }
	if (q.on) {
		const double step = std::hypot(q.x - a.px, q.y - a.py);
		a.speed += (step / max(dt, 1e-3) - a.speed) * min(1.0, dt / 0.15); if (step > 0.003) a.moved = t;
		a.px = q.x; a.py = q.y;
	} else a.speed *= max(0.0, 1 - dt / 0.15);
	a.on = q.on;
	const bool onFace = q.on && q.d < 1, engaged = q.on && (onFace || q.keep || t - a.moved < ATTEND_HOLD);
	if (engaged != a.engaged) {
		if (!engaged && t - a.since > 0.8) { a.back = t; nextMove = max(nextMove, t + 6); }   // 見ていた先が無くなったら正面へ戻る
		a.since = t; a.engaged = engaged;
	}
	if (onFace && t - a.moved > 1.2 && smile > 0 && faceFree && !busy && !hold && t - a.smiled > 25 && t > a.smile + 1.6) { if (a.smiled < 0 || random() < smile) a.smile = t; a.smiled = t; }
	const bool sm = t >= a.smile && t < a.smile + 1.6;
	const double soft = sm ? 0 : max(onFace && t - a.moved > 0.5 ? 1.0 : 0.0, env(t - a.back, 0.2, 0.6, 0.6));
	a.soft += (soft - a.soft) * min(1.0, dt / 0.25);
	a.x = engaged ? q.x : 0; a.y = engaged ? q.y : 0;
}
double Idle::attendBrow(double t) const {
	const auto& a = att; const double near_ = pointer.on && t - a.moved < 0.3 ? 1 - ss(1, 2.2, pointer.d) : 0;
	return min(0.7, 0.4 * ss(0.35, 0.9, a.y) + 0.3 * ss(1.5, 5, a.speed) + 0.15 * near_ + 0.45 * env(t - a.notice, 0.08, 0.25, 0.35) + 0.2 * env(t - a.back, 0.15, 0.3, 0.5) + 0.12 * a.soft);
}

// ---------------------------------------------------------------- アクション
namespace {
const char* const CURVES[5] = { "nod", "shake", "tilt", "hop", "shy" };
constexpr double CURVE_DUR[5] = { 0.95, 1.05, 1.8, 0.65, 2.4 };
struct Move { Params o = zeros(); double y = 0, eye = 0, eyeL = 0, eyeR = 0, s = 0, mouthOpen = 0, vowel = 0; };

Move curve(int id, double t, bool grounded) {
	const double d = CURVE_DUR[id], e = ss(0, 0.18, t) * (1 - ss(d - 0.22, d, t)); Move m; Params& o = m.o;
	if (id == 0) o.angleY = -(t < 0.45 ? 11 * sin(PI * t / 0.45) : 6 * sin(PI * min(t - 0.45, 0.45) / 0.45)) * e;
	else if (id == 1) { o.angleX = 13 * sin(2 * PI * t / 0.5) * e; o.bodyX = o.angleX * 0.15; }
	else if (id == 2) { o.angleZ = 11 * e; o.angleX = 3 * e; o.angleY = 2 * e; }
	else if (id == 3) {
		m.y = t < 0.2 ? -0.025 * sin(PI * t / 0.2) : t < 0.6 ? 0.04 * sin(PI * (t - 0.2) / 0.4) : grounded ? -0.012 * sin(PI * min(t - 0.6, 0.05) / 0.05) : 0;
		o.angleY = t > 0.2 && t < 0.6 ? 5 * sin(PI * (t - 0.2) / 0.4) * e : 0;
	} else { o.angleY = -12 * e; o.angleX = 9 * e; o.angleZ = -4 * e; o.eyeBallX = 0.7 * e; o.eyeBallY = -0.5 * e; }
	return m;
}
Move keyed(const KeyedMove& K, double t, double side, bool grounded) {
	Move m; Params& o = m.o;
	auto c1 = [](double v) { return clampd(v, -1, 1); };
	for (const auto& e : K.tracks) {
		const double v = sampleTrack(e.second, t) * (mirrored(e.first) ? side : 1);
		switch (e.first) {
		case Channel::Y: m.y = grounded ? min(0.0, v) : v; break;
		case Channel::S: m.s = v; break;
		case Channel::Brow: o.browLY = o.browRY = c1(v); break;
		case Channel::BrowL: (side < 0 ? o.browRY : o.browLY) = c1(v); break;
		case Channel::BrowR: (side < 0 ? o.browLY : o.browRY) = c1(v); break;
		case Channel::Eye: m.eye = c1(v); break;
		case Channel::EyeL: (side < 0 ? m.eyeR : m.eyeL) = c1(v); break;
		case Channel::EyeR: (side < 0 ? m.eyeL : m.eyeR) = c1(v); break;
		case Channel::MouthOpen: m.mouthOpen = clamp01(v); break;
		case Channel::Vowel: m.vowel = c1(v); break;
		case Channel::AngleX: o.angleX = v; break;
		case Channel::AngleY: o.angleY = v; break;
		case Channel::AngleZ: o.angleZ = v; break;
		case Channel::BodyX: o.bodyX = v; break;
		case Channel::BodyZ: o.bodyZ = v; break;
		case Channel::EyeBallX: o.eyeBallX = v; break;
		case Channel::EyeBallY: o.eyeBallY = v; break;
		case Channel::Breath: o.breath = v; break;
		}
	}
	return m;
}
}
std::vector<std::string> Actions::names() {
	std::vector<std::string> n(CURVES, CURVES + 5); for (const KeyedMove& k : keyedActions()) n.push_back(k.id); n.push_back("away"); return n;
}
bool Actions::play(const std::string& id, double strength) {
	if (id == "away") { away = !away; return true; }
	int k = -1;
	for (int i = 0; i < 5; i++) if (id == CURVES[i]) k = i;
	const auto& K = keyedActions(); for (size_t i = 0; i < K.size(); i++) if (id == K[i].id) k = 5 + (int)i;
	if (k < 0) return false;
	for (Playing& p : playing) if (p.id == k && p.out < 0) p.out = 0;    // もう一度: 前のものは消えていく
	playing.push_back({ k, 0, -1, std::isfinite(strength) ? clamp01(strength) : 1, k >= 5 && random() < 0.5 ? -1.0 : 1.0 });
	return true;
}
const Params& Actions::update(double dt) {
	Params& o = off; o = zeros(); y = 0; s = 1; gaze = { 0, 0 };
	quiet = speaking ? 0 : min(1.0, quiet + dt / 0.3);
	if (playing.empty() && !away && awayW == 0 && faceW == 0) return o;
	const double mouth = ss(0.5, 1, quiet); double wantFace = 0;
	auto durOf = [](int id) { return id < 5 ? CURVE_DUR[id] : keyedActions()[id - 5].dur; };
	for (Playing& p : playing) {
		p.t += dt; if (p.out >= 0) p.out += dt;
		const KeyedMove* K = p.id < 5 ? nullptr : &keyedActions()[p.id - 5];
		const double d = durOf(p.id), fade = p.out < 0 ? 1 : 1 - ss(0, 0.15, p.out), f = p.strength * fade;
		const Move m = K ? keyed(*K, min(p.t, d), p.side, grounded) : curve(p.id, min(p.t, d), grounded);
		for (const ParamInfo& i : paramInfos()) o.*i.field += m.o.*i.field * f;
		y += m.y * f; s += m.s * f;
		if (K) { gaze[0] += m.o.eyeBallX * f; gaze[1] += m.o.eyeBallY * f; if (K->usesFace) wantFace = max(wantFace, ss(0, 0.05, p.t) * (1 - ss(d - 0.16, d, p.t)) * fade); }
		const double es = K && K->wholeEye ? fade : f;
		o.eyeLOpen += (m.eye + m.eyeL) * es; o.eyeROpen += (m.eye + m.eyeR) * es;
		if (mouth > 0) { o.mouthOpen += m.mouthOpen * f * mouth; o.vowel += m.vowel * f * mouth; }
	}
	playing.erase(std::remove_if(playing.begin(), playing.end(), [&](const Playing& p) { return !(p.t < durOf(p.id) && p.out < 0.15); }), playing.end());
	awayW += ((away ? 1 : 0) - awayW) * min(1.0, dt * (away ? 2.2 : 4)); if (awayW < 0.002 && !away) awayW = 0;
	faceW += (wantFace - faceW) * min(1.0, dt * (wantFace > faceW ? 24 : 10)); if (faceW < 0.002 && wantFace == 0) faceW = 0;
	return o;
}
void Actions::applyAway(Params& P, double t) const {
	if (!awayW) return;
	auto to = [&](double& v, double g) { v += (g - v) * awayW; };
	to(P.eyeLOpen, 0); to(P.eyeROpen, 0); to(P.angleY, -11); to(P.angleZ, 5); to(P.angleX, 0); to(P.mouthOpen, 0); to(P.smile, 0); to(P.eyeBallX, 0); to(P.eyeBallY, 0);
	to(P.breath, 0.5 + 0.5 * sin(t * 1.15));
}
void addGaze(Params& P, double ax, double ay) {
	if (!ax && !ay) return;
	const double cx = EYE_X_CAP, cy = EYE_Y_CAP, bx = P.eyeBallX, by = P.eyeBallY; auto sq = [](double v) { return v * v; };
	auto e2 = [&](double s) { return sq((bx + s * ax) / cx) + sq((by + s * ay) / cy); };
	const double L2 = max(1.0, e2(0)); double s = 1;
	if (e2(1) > L2) { const double A = sq(ax / cx) + sq(ay / cy), B = 2 * (bx * ax / (cx * cx) + by * ay / (cy * cy)), C = e2(0) - L2; s = clamp01((-B + sqrt(max(0.0, B * B - 4 * A * C))) / (2 * A)); }
	P.eyeBallX = clampd(bx + s * ax, -1, 1); P.eyeBallY = clampd(by + s * ay, -1, 1);
}

// ---------------------------------------------------------------- 話しているときの動き
const Params& TalkMotion::update(double level, double dt, const Params& P) {
	t += dt; quiet += dt; sinceNod += dt; sinceBrow += dt; pauseBlink = false;
	const double was = act; if (level > 0.2) quiet = 0;
	act += ((quiet < 0.35 ? 1 : 0) - act) * min(1.0, dt * (quiet < 0.35 ? 6 : 1.2));
	if (was > 0.6 && act <= 0.6 && quiet > 0.4) pauseBlink = true;
	if (!armed) { peak = max(peak, level); if (level < peak - 0.15) { armed = true; valley = level; } }
	else {
		valley = min(valley, level);
		if (level - valley > 0.25 && level > 0.35) {       // 音節の始まり
			armed = false; peak = level; const bool phrase = act < 0.3;
			if (phrase) { const double x = (random() * 2 - 1) * 5; aim = { x, (random() - 0.3) * 2.5 }; }
			if (sinceNod > 0.35 && (phrase || random() < 0.35)) { nod.v -= (phrase ? 70 : 35 + random() * 30) * amount; sinceNod = 0; }
			if (sinceBrow > 1.2 && random() < (phrase ? 0.5 : 0.18)) { browAge = 0; sinceBrow = 0; }
			if (bounce) lift.v += (0.3 + random() * 0.12) * amount;
		}
	}
	const int n = max(1, (int)ceil(dt / (1.0 / 120))); for (int i = 0; i < n; i++) { nod.step(150, 15, dt / n); lift.step(230, 19, dt / n); }
	browAge += dt;
	const double a = act * amount; const bool talking = quiet < 0.35; const double back = min(1.0, dt * (talking ? 3 : 0.45));
	for (int i = 0; i < 2; i++) dir[i] += ((talking ? aim[i] : 0) - dir[i]) * back;
	Params& o = off; o = zeros();
	o.angleX = dir[0] * amount + (sin(t * 0.9 + phase[0]) * 0.6 + sin(t * 1.7 + phase[1]) * 0.4) * 3.5 * a;
	o.angleY = nod.x + dir[1] * amount;
	o.angleZ = (sin(t * 0.7 + phase[2]) * 0.6 + sin(t * 1.3 + phase[0]) * 0.4) * 2.5 * a;
	o.bodyX = o.angleX * 0.15;
	o.browLY = o.browRY = ss(0, 0.12, browAge) * (1 - ss(0.3, 0.65, browAge)) * 0.55 * amount;
	o.eyeBallX = -P.eyeBallX * 0.7 * act; o.eyeBallY = -P.eyeBallY * 0.7 * act;
	const double cap = 0.02 * amount, up = min(cap, max(0.0, lift.x));
	hop = bounce ? (grounded ? -up : up - cap) : 0;
	return o;
}
void TalkMotion::reset() {
	act = hop = 0; armed = true; valley = peak = 0; quiet = browAge = 10; nod = Spring(); lift = Spring(); dir = aim = { 0, 0 };
}

} // namespace livliv
