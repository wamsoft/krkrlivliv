// 1 フレームの組み立て (LivLiv Player の base.ts・follow.ts・voice.ts の移植)
#include "Character.h"

namespace livliv {
using std::min; using std::max;

namespace {
double factor(double v) { return std::isfinite(v) ? max(0.0, v) : 1; }
void inRange(Params& P) {
	static const Params def;
	for (const ParamInfo& i : paramInfos()) { const double v = P.*i.field; P.*i.field = v == v ? clampd(v, i.lo, i.hi) : def.*i.field; }
}
void add(Params& P, const Params& o) {
	for (const ParamInfo& i : paramInfos()) { const double v = o.*i.field; if (v) P.*i.field = clampd(P.*i.field + v, i.lo, i.hi); }
}
double finite(double v, double d) { return std::isfinite(v) ? v : d; }
}

Character::Character(uint32_t seed) : random(seed), idler(random), actions(random), talk(random) { idler.blinkHold = BLINK_HOLD; puppet.partsSeed = seed ^ 0x9e3779b9u; }

void Character::load(ModelDef model, const std::vector<LayerImages>& images, std::shared_ptr<Keyforms> keyforms) {
	puppet.expr.clear(); exprId.clear(); exprPrev.clear(); exprGoing.clear(); exprWeight = exprDelay = exprHold = 0; exprRate = 8;
	puppet.tuning = model.tuning;
	puppet.load(std::move(model), images, std::move(keyforms));
}

bool Character::setTuning(const std::string& name, double v) {
	for (const TuningInfo& i : tuningInfos()) if (name == i.name || name == i.snake) {
		double& f = puppet.tuning.*i.field; const double was = f;
		f = std::isfinite(v) ? v : puppet.model().tuning.*i.field;
		if (f == was) return true;
		if (name == "blink") idler.rescaleBlink(clock, factor(was), factor(f));
		if (name == "turn" || name == "nod" || name == "fringe") puppet.retune();
		return true;
	}
	return false;
}
bool Character::getTuning(const std::string& name, double& v) const {
	for (const TuningInfo& i : tuningInfos()) if (name == i.name || name == i.snake) { v = puppet.tuning.*i.field; return true; }
	return false;
}

// ---------------------------------------------------------------- 見る先
void Character::look(double x, double y, bool on) {
	if (idler.hold || puppet.touching()) return;
	const Box F = puppet.fitBox(Puppet::Fit::Frame); const double w = max(1.0, F[2] - F[0]), h = max(1.0, F[3] - F[1]); const Anchors& A = puppet.model().anchors;
	idler.pointer = { clampd((x - A.cx) / w * 2, -1, 1), clampd(-(y - A.cy) / h * 1.6, -1, 1), std::hypot((x - A.cx) / A.rx, (y - A.cy) / A.ry), on, false };
	if (on) idler.turn = { clampd(((x - F[0]) / w - 0.5) * 2, -1, 1), clampd(-((y - F[1]) / h - 0.3) * 1.6, -1, 1) };
}
void Character::pointer(double x, double y, bool on) { if (!held) look(x, y, on); }
void Character::lookAt(double x, double y) {
	x = clampd(finite(x, 0), -1, 1); y = clampd(finite(y, 0), -1, 1);
	const Box F = puppet.fitBox(Puppet::Fit::Frame);
	look(F[0] + (x + 1) / 2 * (F[2] - F[0]), F[1] + (1 - y) / 2 * (F[3] - F[1]), true);
	idler.pointer.keep = held = true; idler.turn = { x, y };
}
void Character::lookAway() { held = false; idler.pointer.on = idler.pointer.keep = false; idler.turn = { 0, 0 }; }

// ---------------------------------------------------------------- 表情
bool Character::setExpression(const std::string& id, double weight, double speed, bool wantBlink) {
	if (!id.empty()) { bool known = false; for (const ExpressionDef& e : puppet.model().expressions) known = known || e.id == id; if (!known) return false; }
	const double w = clamp01(finite(weight, 1)); const auto& E = puppet.expr;
	auto shownOf = [&](const std::string& k) { const auto it = E.find(k); return it == E.end() ? 0.0 : it->second; };
	const bool was = exprId == "smile" ? exprWeight > 0.02 : !exprId.empty() && shownOf(exprId) > 0.02, instant = speed == 0;
	const std::string next = w > 0 ? id : std::string();
	exprRate = instant ? INF : 8 * (std::isfinite(speed) && speed > 0 ? clampd(speed, 0.25, 4) : 1);
	// 表情から表情へは、新しい絵が出るまで前の絵を残す (間に素の顔を見せない)
	if (!instant && was && exprId != "smile" && !next.empty() && next != "smile" && next != exprId && w > 0.02) { exprHold = 0.12; exprPrev = exprId; exprGoing.clear(); }
	else { exprHold = 0; exprPrev.clear(); }
	exprDelay = 0;
	if (wantBlink && !instant && idle && !actions.away) {
		if (!was && !next.empty() && w > 0.02) { blink(); exprDelay = 0.08; }
		else if (was && (next.empty() || w <= 0.02)) blink();
	}
	exprId = next; exprWeight = next.empty() ? 0 : w;
	return true;
}
void Character::stepExpressions(double dt, bool delayed, double suppress) {
	auto& E = puppet.expr; const std::string active = delayed || exprId == "smile" ? std::string() : exprId; const double activeW = active.empty() ? 0 : exprWeight;
	if (!active.empty()) E.emplace(active, 0);
	if (exprHold > 0) {
		exprHold = max(0.0, exprHold - dt);
		const bool ready = active.empty() || E[active] >= min(0.72, activeW * 0.9);
		if (ready || exprHold == 0 || suppress > 0.05) { exprGoing = exprPrev; exprHold = 0; exprPrev.clear(); }
	}
	const std::string held_ = exprHold > 0 ? exprPrev : std::string(), coming = held_.empty() ? std::string() : active;
	for (auto it = E.begin(); it != E.end();) {
		const std::string& k = it->first; const bool target = k == active;
		if (!held_.empty() && k == held_ && !target) { ++it; continue; }
		const double goal = target ? activeW * (1 - suppress) : 0, r = !coming.empty() && k == coming ? 3 : k == exprGoing && !target ? 2 : 1;
		const double next = it->second + (goal - it->second) * (exprRate == INF ? 1 : min(1.0, dt * exprRate * r));
		if (k == exprGoing && (next < 0.3 || target)) exprGoing.clear();
		if (!target && next < 0.002) it = E.erase(it); else { it->second = next; ++it; }
	}
}

// ---------------------------------------------------------------- 1 フレーム
void Character::update(double dt) {
	dt = std::isfinite(dt) ? clampd(dt, 0, 0.1) : 0; clock += dt;
	auto& E = puppet.expr; Params P = params; inRange(P);
	idler.blinkRate = factor(puppet.tuning.blink); idler.hold = puppet.touching();
	if (idle) {
		if (idleGap) { idler.resume(Params(), clock); idleGap = false; }
		bool showing = false; for (const auto& e : E) showing = showing || e.second > 0.02;
		idler.busy = actions.busy() || wasMouth > 0.05; idler.faceFree = exprId.empty() && !showing && !puppet.reacting();
		idler.apply(P, clock, dt);
	} else idleGap = true;

	// 口パク: 口の開きと、話しているときの頭・眉・視線
	const double level = clamp01(finite(mouthLevel, 0) * factor(puppet.tuning.mouth)); double hop = 0;
	P.mouthOpen = max(P.mouthOpen, level); if (level > 0 || mouthVowel != 0) P.vowel = clampd(finite(mouthVowel, 0), -1, 1);
	if (talkMotion > 0) {
		talk.amount = min(2.0, talkMotion); talk.bounce = talkBounce; talk.grounded = puppet.grounded();
		add(P, talk.update(level, dt, P)); if (talk.pauseBlink) blink(); hop = talk.hop;
	} else if (talk.act || talk.hop) talk.reset();
	wasMouth = P.mouthOpen;

	actions.grounded = puppet.grounded(); actions.speaking = wasMouth > 0.05;
	Params moved = actions.update(dt); moved.eyeBallX -= actions.gaze[0]; moved.eyeBallY -= actions.gaze[1];
	add(P, moved); addGaze(P, actions.gaze[0], actions.gaze[1]);
	const double body = std::isfinite(bodyMotion) ? clamp01(bodyMotion) : 1; P.bodyX *= body; P.bodyZ *= body;

	exprDelay = max(0.0, exprDelay - dt); const bool delayed = exprDelay > 0;
	const double smileTarget = (delayed || exprId != "smile" ? 0 : exprWeight) * (1 - actions.faceW);
	double cover = 0; for (const auto& e : E) cover = max(cover, patchAlpha(e.second));   // 表情の絵が出ている分だけ笑顔を引っ込める
	P.smile *= 1 - cover; if (smileTarget > 0) P.smile = max(P.smile, smileTarget);
	puppet.smileChosen = smileTarget > 0.02; puppet.away = actions.awayW;
	actions.applyAway(P, clock); inRange(P);
	stepExpressions(dt, delayed, max(actions.awayW, actions.faceW));

	puppet.params = P;
	puppet.setMove(finite(move[0], 0), finite(moveScale, 1) * actions.s, hop, actions.y, finite(move[1], 0), actions.s);
	puppet.update(dt);
}

} // namespace livliv
