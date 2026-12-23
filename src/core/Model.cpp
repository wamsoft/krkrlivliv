// model.json / keyforms.json の読み込み。中身は信頼できない入力として扱い、範囲外・型違いは Error にする
#include "Model.h"
#include <picojson/picojson.h>
#include <regex>
#include <set>

namespace livliv {
namespace {

using J = picojson::value;
using JO = picojson::object;
using JA = picojson::array;
constexpr double BIG = 1e6;

[[noreturn]] void bad(const std::string& why) { throw Error("LivLiv: model is not valid: " + why); }
std::string cut(const std::string& s) { return s.substr(0, 60); }

const J* get(const J& o, const char* k) {
	if (!o.is<JO>()) return nullptr;
	const auto& m = o.get<JO>(); auto it = m.find(k);
	return it == m.end() || it->second.is<picojson::null>() ? nullptr : &it->second;
}
bool isNum(const J& v) { return v.is<double>() && std::isfinite(v.get<double>()); }
bool inRange(const J& v) { return isNum(v) && std::fabs(v.get<double>()) <= BIG; }
double num(const J& v, const std::string& what) {
	if (!inRange(v)) bad(what + " is not a number in range");
	return v.get<double>();
}
double need(const J& o, const char* k, const std::string& what) {
	const J* v = get(o, k);
	if (!v) bad(what + "." + k + " is missing");
	return num(*v, what + "." + k);
}
void opt(const J& o, const char* k, double& out, const std::string& what) { if (const J* v = get(o, k)) out = num(*v, what + "." + k); }
void opt(const J& o, const char* k, std::optional<double>& out, const std::string& what) { if (const J* v = get(o, k)) out = num(*v, what + "." + k); }
std::vector<double> nums(const J& v, size_t lo, size_t hi, const std::string& what) {
	if (!v.is<JA>()) bad(what + " is not a list");
	const JA& a = v.get<JA>();
	if (a.size() < lo || a.size() > hi) bad(what + " has a wrong count of numbers");
	std::vector<double> out;
	for (const J& e : a) out.push_back(num(e, what));
	return out;
}
template <size_t N> std::array<double, N> fixed(const J& v, const std::string& what) {
	const auto a = nums(v, N, N, what); std::array<double, N> r; std::copy(a.begin(), a.end(), r.begin()); return r;
}
template <size_t N> void optFixed(const J& o, const char* k, std::optional<std::array<double, N>>& out, const std::string& what) {
	if (const J* v = get(o, k)) out = fixed<N>(*v, what + "." + k);
}
const JA& list(const J* v, size_t most, const std::string& what) {
	static const JA empty;
	if (!v) return empty;
	if (!v->is<JA>() || v->get<JA>().size() > most) bad(what + " is not a list of at most " + std::to_string(most));
	return v->get<JA>();
}
std::string str(const J& o, const char* k, const std::string& what) {
	const J* v = get(o, k);
	if (!v) return "";
	if (!v->is<std::string>()) bad(what + "." + k + " is not text");
	return v->get<std::string>();
}
std::vector<std::string> strs(const J& o, const char* k, size_t most, const std::string& what) {
	std::vector<std::string> out;
	for (const J& e : list(get(o, k), most, what + "." + k)) { if (!e.is<std::string>()) bad(what + "." + k + " is not text"); out.push_back(e.get<std::string>()); }
	return out;
}
std::optional<Weights> weights(const J& o, const char* k, const std::string& what) {
	const J* v = get(o, k);
	if (!v) return std::nullopt;
	if (!v->is<JO>()) bad(what + "." + k + " is not an object");
	Weights w;
	for (const auto& e : v->get<JO>()) if (!e.second.is<picojson::null>()) w[e.first] = num(e.second, what + "." + k + "." + cut(e.first));
	return w;
}
// パッケージの中を指すパスか (.. や絶対パスを通さない)
bool insidePath(const std::string& p) {
	static const std::regex re("[A-Za-z0-9_][A-Za-z0-9_.-]*(/[A-Za-z0-9_][A-Za-z0-9_.-]*)*");
	return p.size() <= 512 && std::regex_match(p, re);
}
bool imagePath(const std::string& p) {
	static const std::regex re("textures/[A-Za-z0-9_][A-Za-z0-9_.-]*\\.(webp|png)");
	return p.size() <= 512 && std::regex_match(p, re);
}
bool parseGroup(const std::string& s, Group& g) {
	static const std::map<std::string, Group> t = { { "head", Group::Head }, { "body", Group::Body }, { "hair_back", Group::HairBack },
		{ "hair_side", Group::HairSide }, { "hair_front", Group::HairFront }, { "hair_inner", Group::HairInner } };
	auto it = t.find(s); if (it == t.end()) return false; g = it->second; return true;
}
std::string lower(std::string s) { for (char& c : s) if (c >= 'A' && c <= 'Z') c += 32; return s; }

std::string pickLabel(const Labels& labels, const std::string& lang, const std::string& fallback) {
	if (labels.empty()) return fallback;
	const std::string tag = lower(lang.empty() ? "en" : lang), base = tag.substr(0, tag.find('-'));
	const bool hant = base == "zh" && std::regex_search(tag, std::regex("-(hant|tw|hk|mo)\\b"));
	std::vector<std::string> order{ tag };
	if (base == "zh") order.push_back(hant ? "zh-hant" : "zh-hans");
	order.push_back(base); if (hant) order.push_back("zh");
	order.push_back("en"); order.push_back("zh");
	for (const auto& t : order) for (const auto& e : labels) if (lower(e.first) == t && !e.second.empty()) return e.second;
	return labels.begin()->second;
}
Labels labelsOf(const J* v) {
	Labels out;
	if (v && v->is<JO>()) for (const auto& e : v->get<JO>()) if (e.second.is<std::string>()) out[e.first] = e.second.get<std::string>();
	return out;
}

void readAnchors(const J& a, ModelDef& m) {
	Anchors& A = m.anchors;
	const J* head = get(a, "head"); const J* face = get(a, "face");
	if (!head || !face) bad("its anchors are missing");
	A.cx = need(*head, "cx", "anchors.head"); A.cy = need(*head, "cy", "anchors.head");
	A.rx = need(*head, "rx", "anchors.head"); A.ry = need(*head, "ry", "anchors.head");
	if (!(A.rx > 1e-3 && A.ry > 1e-3)) bad("anchors.head has no size");
	A.face = fixed<4>(*face, "anchors.face");
	A.neckY = need(a, "neck_y", "anchors"); A.topY = need(a, "top_y", "anchors");
	A.bottomY = need(a, "bottom_y", "anchors"); A.hairRootY = need(a, "hair_root_y", "anchors");
	opt(a, "collar_y", A.collarY, "anchors"); opt(a, "hair_bottom_y", A.hairBottomY, "anchors");
	optFixed<4>(a, "frame", A.frame, "anchors");
	const double w = m.canvasW, h = m.canvasH;
	if (A.frame) {
		const Box& f = *A.frame;
		if (!(f[0] >= -w && f[1] >= -h && f[2] <= 2 * w && f[3] <= 2 * h && f[2] - f[0] >= 16 && f[3] - f[1] >= 16)) bad("anchors.frame is not a box on the canvas");
	}
	if (const J* b = get(a, "body")) {
		BodyAnchors B; const std::string at = "anchors.body.";
		auto point = [&](const char* k) { const J* v = get(*b, k); if (!v) bad(at + k + " is missing"); return fixed<3>(*v, at + k); };
		B.hipL = point("hip_l"); B.hipR = point("hip_r"); B.ankleL = point("ankle_l"); B.ankleR = point("ankle_r");
		optFixed<3>(*b, "knee_l", B.kneeL, "anchors.body"); optFixed<3>(*b, "knee_r", B.kneeR, "anchors.body");
		B.groundY = need(*b, "ground_y", "anchors.body"); opt(*b, "hem_y", B.hemY, "anchors.body"); optFixed<2>(*b, "hem_x", B.hemX, "anchors.body");
		if (std::max(B.hipL[1], B.hipR[1]) >= std::min(B.ankleL[1], B.ankleR[1])) bad("anchors.body has its hips below its ankles");
		if (std::min(B.hipL[1], B.hipR[1]) <= A.neckY + 1) bad("anchors.body has its hips above its neck");
		if (!(A.face[2] > A.face[0])) bad("anchors.face has no width");
		if (!A.frame) bad("anchors.body comes without anchors.frame");
		A.body = B;
	}
	if (const J* j = get(a, "jaw")) {
		Jaw q; opt(*j, "top", q.top, "anchors.jaw"); opt(*j, "chin", q.chin, "anchors.jaw"); opt(*j, "half", q.half, "anchors.jaw");
		opt(*j, "open", q.open, "anchors.jaw"); opt(*j, "round", q.round, "anchors.jaw"); opt(*j, "wide", q.wide, "anchors.jaw");
		A.jaw = q;
	}
	if (const J* c = get(a, "chest")) A.chest = Box{ need(*c, "cx", "anchors.chest"), need(*c, "cy", "anchors.chest"), need(*c, "rx", "anchors.chest"), need(*c, "ry", "anchors.chest") };
	for (const J& e : list(get(a, "eyes"), Limits::eyes, "anchors.eyes")) A.eyes.push_back(fixed<4>(e, "anchors.eyes"));
	A.hasBrows = get(a, "brows") != nullptr;
	for (const J& e : list(get(a, "brows"), Limits::eyes, "anchors.brows")) {
		if (e.is<picojson::null>()) A.brows.push_back(std::nullopt); else A.brows.push_back(fixed<4>(e, "anchors.brows"));
	}
	for (const J& e : list(get(a, "brow_lines"), Limits::eyes, "anchors.brow_lines")) {
		if (e.is<picojson::null>()) { A.browLines.push_back(std::nullopt); continue; }
		BrowLine l; const std::string what = "a brow line";
		const J *x = get(e, "x"), *b = get(e, "bottom"), *d = get(e, "lid"), *c = get(e, "cap");
		if (!x || !b || !d) bad("a brow line has no points");
		l.x = nums(*x, 1, Limits::points, what); const size_t n = l.x.size();
		l.bottom = nums(*b, n, n, what); l.lid = nums(*d, n, n, what);
		if (c) l.cap = nums(*c, n, n, what);
		A.browLines.push_back(l);
	}
}

// ---------------------------------------------------------------- rig.parts
struct Range { const char* name; double PartDef::*field; double def, lo, hi; };
const std::vector<Range>& rangesOf(PartKind k) {
	static const std::vector<Range> ear = { { "feather", &PartDef::feather, 0.35, 0, 2 }, { "bend", &PartDef::bend, 1, 0.05, 1 }, { "hz", &PartDef::hz, 5, 0.5, 20 },
		{ "damp", &PartDef::damp, 0.5, 0, 2 }, { "drive", &PartDef::drive, 4, 0, 20 }, { "max_angle", &PartDef::maxAngle, 12, 0, 45 },
		{ "hang", &PartDef::hang, 0, 0, 1 }, { "twitch", &PartDef::twitch, 7, 0, 30 } };
	static const std::vector<Range> cheek = { { "core", &PartDef::core, 0.4, 0.05, 0.95 }, { "hz", &PartDef::hz, 5, 0.5, 20 }, { "damp", &PartDef::damp, 0.3, 0.05, 2 },
		{ "inward", &PartDef::inward, 0.4, 0, 1 }, { "press", &PartDef::press, 0.45, 0, 1 }, { "squish", &PartDef::squish, 0.5, 0, 1 } };
	static const std::vector<Range> mass = { { "hz", &PartDef::hz, 2, 0.5, 6 }, { "damp", &PartDef::damp, 0.3, 0.05, 1.5 }, { "swing", &PartDef::swing, 0.12, 0, 0.5 },
		{ "squash", &PartDef::squash, 0.15, 0, 0.5 }, { "drive", &PartDef::drive, 0.5, 0, 3 }, { "side", &PartDef::side, 1, 0, 1.5 }, { "lag", &PartDef::lag, 0.05, 0, 0.3 } };
	return k == PartKind::Ear ? ear : k == PartKind::Cheek ? cheek : mass;
}
bool knownField(PartKind k, const std::string& f) {
	static const std::set<std::string> shared = { "kind", "id", "needs", "cuts", "pins", "mask", "avoid" };
	static const std::set<std::string> extra[3] = { { "spine", "width", "twitch_every" }, { "center", "radius", "reach" },
		{ "lobes", "band", "pair", "head", "breath", "talk", "max" } };
	if (shared.count(f) || extra[(int)k].count(f)) return true;
	for (const Range& r : rangesOf(k)) if (f == r.name) return true;
	return false;
}

PartDef readPart(const J& d, PartKind kind, const std::string& id, double W, double H) {
	const double side = std::max(W, H);
	PartDef p; p.kind = kind; p.id = id;
	auto fail = [&](const char* why) -> void { throw Error("part " + id + " is not played: " + why); };
	auto finite = [&](const J& v, const char* why) { if (!isNum(v)) fail(why); return v.get<double>(); };
	auto point = [&](const J* v, const char* why) { if (!v || !v->is<JA>() || v->get<JA>().size() != 2) fail(why);
		return Vec2{ finite(v->get<JA>()[0], why), finite(v->get<JA>()[1], why) }; };
	auto onCanvas = [&](const Vec2& q, const char* why) { if (!(q[0] >= -W && q[0] <= 2 * W && q[1] >= -H && q[1] <= 2 * H)) fail(why); return q; };
	auto above = [&](const Vec2& q, const char* why) { if (!(q[0] > 0 && q[1] > 0)) fail(why); return q; };
	auto line = [&](const J* v, const char* why) { std::vector<Vec2> out;
		if (!v || !v->is<JA>() || v->get<JA>().size() < 2 || v->get<JA>().size() > 16) fail(why);
		for (const J& e : v->get<JA>()) out.push_back(onCanvas(point(&e, why), why));
		return out; };
	auto listOf = [&](const char* k, size_t most) -> const JA& { static const JA none; const J* v = get(d, k); if (!v) return none;
		if (!v->is<JA>() || v->get<JA>().size() > most) fail("a list is wrong"); return v->get<JA>(); };

	for (const J& c : listOf("cuts", 4)) {
		const J *ax = get(c, "axis"), *f = get(c, "from"), *t = get(c, "to");
		if (!ax || !ax->is<std::string>() || !f || !t || (ax->get<std::string>() != "x" && ax->get<std::string>() != "y")) fail("a cut is wrong");
		PartCut q{ ax->get<std::string>() == "x", finite(*f, "a cut is wrong"), finite(*t, "a cut is wrong") };
		if (q.from == q.to) fail("a cut is wrong");
		p.cuts.push_back(q);
	}
	for (const J& c : listOf("pins", 8)) {
		PartPin q; q.line = line(get(c, "line"), "a pin's line is wrong");
		const J *n = get(c, "near"), *f = get(c, "far"); if (!n || !f) fail("a pin has no near and far");
		q.near_ = finite(*n, "a pin is wrong"); q.far_ = finite(*f, "a pin is wrong");
		if (!(q.near_ >= 0 && q.far_ > q.near_)) fail("a pin's near and far are wrong");
		p.pins.push_back(q);
	}
	if (const J* m = get(d, "mask")) {
		const Vec2 o = onCanvas(point(get(*m, "origin"), "its mask is wrong"), "its mask is wrong"), size = point(get(*m, "size"), "its mask is wrong");
		const J *st = get(*m, "step"), *data = get(*m, "data");
		if (!st || !data || !data->is<std::string>()) fail("its mask is wrong");
		const double n = size[0] * size[1];
		if (!(size[0] >= 1 && size[1] >= 1 && size[0] == std::floor(size[0]) && size[1] == std::floor(size[1]) && n <= 16384)) fail("its mask's size is wrong");
		const std::string& text = data->get<std::string>(); bool ok = false;
		if (text.size() == 4 * (size_t)std::ceil(n / 3)) { PartMask q{ o[0], o[1], clampd(finite(*st, "its mask is wrong"), 2, 64), (int)size[0], (int)size[1], base64Decode(text, ok) };
			if (ok && q.data.size() == (size_t)n) p.mask = std::move(q); else ok = false; }
		if (!ok) fail("its mask's data is not base64 of its size");
	}
	for (const J& g : listOf("avoid", 6)) { Group q; if (!g.is<std::string>() || !parseGroup(g.get<std::string>(), q)) fail("its avoid is wrong"); p.avoid.push_back(q); }

	for (const Range& r : rangesOf(kind)) { const J* v = get(d, r.name); p.*(r.field) = v ? clampd(finite(*v, "a field is not a number"), r.lo, r.hi) : r.def; }
	if (kind == PartKind::Ear) {
		p.spine = line(get(d, "spine"), "its spine is wrong");
		double len = 0; for (size_t i = 1; i < p.spine.size(); i++) len += std::hypot(p.spine[i][0] - p.spine[i - 1][0], p.spine[i][1] - p.spine[i - 1][1]);
		if (!(len >= 4)) fail("its spine is shorter than 4 px");
		p.width = above(point(get(d, "width"), "its width is wrong"), "its width is wrong");
		for (double& v : p.width) v = std::min(v, side);
		if (const J* ev = get(d, "twitch_every")) { const Vec2 q = point(ev, "its twitch_every is wrong"); const double a = clampd(q[0], 1, 120); p.twitchEvery = { a, clampd(q[1], a, 120) }; }
	} else if (kind == PartKind::Cheek) {
		p.center = onCanvas(point(get(d, "center"), "its center is wrong"), "its center is wrong");
		p.radius = above(point(get(d, "radius"), "its radius is wrong"), "its radius is wrong");
		for (double& v : p.radius) v = clampd(v, 1, side);
		const J* r = get(d, "reach"); const double q = r ? finite(*r, "its reach is wrong") : 0.16 * p.radius[0];
		if (!(q > 0)) fail("its reach is wrong");
		p.reach = std::min(q, side);
	} else {
		const JA& L = listOf("lobes", 2); if (L.empty()) fail("it has no lobes");
		for (const J& l : L) { Lobe q; q.center = onCanvas(point(get(l, "center"), "a lobe is wrong"), "a lobe is wrong"); q.radius = above(point(get(l, "radius"), "a lobe is wrong"), "a lobe is wrong");
			for (double& v : q.radius) v = clampd(v, 1, side); p.lobes.push_back(q); }
		std::stable_sort(p.lobes.begin(), p.lobes.end(), [](const Lobe& a, const Lobe& b) { return a.center[0] < b.center[0]; });
		const J* mx = get(d, "max"); if (!mx || !(finite(*mx, "its max is wrong") > 0)) fail("its max is wrong");
		p.max = std::min(mx->get<double>(), side);
		if (const J* v = get(d, "breath")) p.breath = clampd(finite(*v, "its breath is wrong"), 0, side / 50);
		if (const J* v = get(d, "talk")) p.talk = clampd(finite(*v, "its talk is wrong"), 0, side / 2);
		auto three = [&](const char* k, Vec3 def, double lo, double hi) { const J* v = get(d, k); if (!v) return def;
			if (!v->is<JA>() || v->get<JA>().size() != 3) fail("three numbers are wrong"); Vec3 q; for (int i = 0; i < 3; i++) q[i] = clampd(finite(v->get<JA>()[i], "three numbers are wrong"), lo, hi); return q; };
		p.head = three("head", { 0, 0, 0 }, 0, side / 50); p.band = three("band", { 1.2, 0.9, 0.9 }, 0.2, 3);
		p.pairHz = 0.92; p.pairGain = 0.9;
		if (const J* v = get(d, "pair")) { if (!v->is<JO>()) fail("its pair is wrong");
			if (const J* q = get(*v, "hz")) p.pairHz = clampd(finite(*q, "its pair is wrong"), 0.7, 1);
			if (const J* q = get(*v, "gain")) p.pairGain = clampd(finite(*q, "its pair is wrong"), 0.5, 1); }
	}
	return p;
}

void readParts(const J* raw, ModelDef& m) {
	if (!raw) return;
	if (!raw->is<JA>() || raw->get<JA>().size() > 32) { m.warnings.push_back("rig.parts is not a list of at most 32: none of it is played"); return; }
	static const std::regex idRe("[A-Za-z][A-Za-z0-9_]{0,63}");
	std::set<std::string> ids; int count[3] = { 0, 0, 0 }; const int most[3] = { 8, 4, 2 }; size_t maskBytes = 0;
	for (const J& d : raw->get<JA>()) {
		const J *k = get(d, "kind"), *i = get(d, "id"), *n = get(d, "needs");
		if (!k || !k->is<std::string>()) continue;
		const std::string& ks = k->get<std::string>();
		PartKind kind; if (ks == "ear") kind = PartKind::Ear; else if (ks == "cheek") kind = PartKind::Cheek; else if (ks == "mass") kind = PartKind::Mass; else continue;
		if (n) {
			bool known = n->is<JA>() && n->get<JA>().size() <= 16;
			if (known) for (const J& f : n->get<JA>()) if (!f.is<std::string>() || !knownField(kind, f.get<std::string>())) known = false;
			if (!known) continue;    // 新しいプレイヤー向けの部品
		}
		if (!i || !i->is<std::string>() || !std::regex_match(i->get<std::string>(), idRe) || ids.count(i->get<std::string>())) { m.warnings.push_back("a part has no valid id"); continue; }
		try {
			PartDef p = readPart(d, kind, i->get<std::string>(), m.canvasW, m.canvasH);
			const size_t bytes = maskBytes + (p.mask ? p.mask->data.size() : 0);
			if (count[(int)kind] >= most[(int)kind] || bytes > 65536) throw Error("part " + p.id + " is not played: too many parts");
			maskBytes = bytes; count[(int)kind]++; ids.insert(p.id); m.rig.parts.push_back(std::move(p));
		} catch (const Error& e) { m.warnings.push_back(e.what()); }
	}
}

void readRig(const J* r, ModelDef& m) {
	if (!r) return;
	if (!r->is<JO>()) bad("rig is not an object");
	Rig& R = m.rig;
	opt(*r, "yaw", R.yaw, "rig"); opt(*r, "pitch", R.pitch, "rig"); opt(*r, "roll", R.roll, "rig"); opt(*r, "bulge", R.bulge, "rig");
	opt(*r, "bulge_shape", R.bulgeShape, "rig"); opt(*r, "hair_limit", R.hairLimit, "rig"); opt(*r, "wind", R.wind, "rig"); opt(*r, "breath", R.breath, "rig");
	opt(*r, "sway", R.sway, "rig"); opt(*r, "brow", R.brow, "rig"); opt(*r, "pitch_ease", R.pitchEase, "rig"); opt(*r, "jaw", R.jaw, "rig");
	if (const J* v = get(*r, "bulge_extent")) R.bulgeExtent = nums(*v, 3, 5, "rig.bulge_extent");
	if (const J* v = get(*r, "drift")) R.drift = fixed<2>(*v, "rig.drift");
	optFixed<3>(*r, "hair_drive", R.hairDrive, "rig");
	if (const J* b = get(*r, "body")) { opt(*b, "yaw", R.bodyYaw, "rig.body"); opt(*b, "roll", R.bodyRoll, "rig.body"); opt(*b, "breath", R.bodyBreath, "rig.body"); }
	if (const J* n = get(*r, "neck")) { opt(*n, "twist", R.neckTwist, "rig.neck"); opt(*n, "reach", R.neckReach, "rig.neck"); }
	opt(*r, "lattice", R.lattice, "rig");
	if (R.lattice && !(*R.lattice == std::floor(*R.lattice) && *R.lattice >= 6 && *R.lattice <= 256)) bad("rig.lattice is not a whole number from 6 to 256");
	if (const J* h = get(*r, "hair")) {
		if (const J* v = get(*h, "front")) R.hairFront = fixed<5>(*v, "rig.hair.front");
		if (const J* v = get(*h, "back")) R.hairBack = fixed<5>(*v, "rig.hair.back");
		if (const J* v = get(*h, "side")) R.hairSide = fixed<5>(*v, "rig.hair.side");
	}
	for (const J& c : list(get(*r, "chains"), Limits::chains, "rig.chains")) {
		ChainDef C; C.id = str(c, "id", "a chain"); if (C.id.empty()) bad("a chain has no id");
		const std::string what = "chain " + cut(C.id);
		for (const J& p : list(get(c, "points"), Limits::points, what + "'s points")) C.points.push_back(fixed<2>(p, what + "'s points"));
		if (C.points.size() < 2) bad(what + " has fewer than two points");
		const J* k = get(c, "k"); if (!k) bad(what + " has no k"); C.k = fixed<2>(*k, what + "'s k");
		C.damp = need(c, "damp", what); C.drive = need(c, "drive", what); C.hang = need(c, "hang", what); C.wind = need(c, "wind", what);
		opt(c, "depth", C.depth, what); opt(c, "freq", C.freq, what); opt(c, "limit", C.limit, what); opt(c, "sigma", C.sigma, what); opt(c, "reach", C.reach, what);
		C.toBody = str(c, "attach", what) == "body";
		if (auto w = weights(c, "bias", what)) C.bias = *w;
		R.chains.push_back(std::move(C));
	}
	readParts(get(*r, "parts"), m);
}

void readLayers(const J& root, bool v4, ModelDef& m) {
	const J* a = get(root, "layers");
	const JA& layers = list(a, Limits::layers, "layers");
	if (layers.empty()) bad("it has no layers");
	const double w = m.canvasW, h = m.canvasH, cell = m.lattice();
	size_t images = 0;
	for (const J& l : layers) {
		LayerDef L; L.id = str(l, "id", "a layer"); if (L.id.empty()) bad("a layer has no id");
		const std::string what = "layer " + cut(L.id);
		L.name = v4 ? pickLabel(labelsOf(get(l, "label")), "en", L.id) : str(l, "name", what);
		L.x = need(l, "x", what); L.y = need(l, "y", what); L.w = need(l, "w", what); L.h = need(l, "h", what);
		if (!(L.w > 0 && L.h > 0) || L.x < -w || L.y < -h || L.x + L.w > 2 * w || L.y + L.h > 2 * h) bad(what + "'s box is out of range");
		L.texture = str(l, "texture", what); L.mask = str(l, "mask", what); L.talk = str(l, "talk", what); L.browTex = str(l, "brow_tex", what);
		L.frames = strs(l, "frames", Limits::images, what); L.visemes = strs(l, "visemes", Limits::images, what);
		if (L.texture.empty()) bad(what + " has no texture");
		std::vector<std::string> paths{ L.texture, L.mask, L.talk, L.browTex }; paths.insert(paths.end(), L.frames.begin(), L.frames.end());
		for (const auto& p : paths) { if (p.empty()) continue;
			if (!(v4 ? imagePath(p) : insidePath(p))) bad(what + ": \"" + p.substr(0, 80) + "\" is not a path inside the package");
			if (++images > Limits::images) bad("it names too many images"); }
		if (!parseGroup(str(l, "group", what), L.group)) bad(what + "'s group is not one a player knows");
		L.role = str(l, "role", what); L.clip = str(l, "clip", what); L.brows = str(l, "brows", what); L.toggle = str(l, "toggle", what);
		L.param = str(l, v4 ? "expression" : "param", what);
		opt(l, "depth", L.depth, what); opt(l, "fall", L.fall, what); opt(l, "fall_end", L.fallEnd, what);
		optFixed<2>(l, "range", L.range, what); optFixed<2>(l, "rigid", L.rigid, what); optFixed<2>(l, "pivot", L.pivot, what);
		L.blush = weights(l, "blush", what); L.show = weights(l, "show", what); L.hide = weights(l, "hide", what); L.toggleShow = weights(l, "toggle_show", what);
		if (const J* q = get(l, "webp")) L.webp = q->is<bool>() && q->get<bool>();
		L.bones = strs(l, "bones", Limits::chains, what);
		if (std::set<std::string>(L.bones.begin(), L.bones.end()).size() != L.bones.size()) bad(what + " names a chain twice");
		m.layers.push_back(std::move(L));
	}
	size_t bangs = 0; for (const LayerDef& L : m.layers) if (L.group == Group::HairFront) { bangs = L.bones.size(); break; }
	double vertices = 0, skinned = 0, read = 0;
	for (const LayerDef& L : m.layers) {
		const double v = (std::ceil((L.x + L.w) / cell) - std::floor(L.x / cell) + 1) * (std::ceil((L.y + L.h) / cell) - std::floor(L.y / cell) + 1);
		const bool over = L.id == "brows" || L.role == "expr_brows" || !L.browTex.empty();
		vertices += v; skinned += v * (L.bones.size() + (over ? bangs : 0)); if (over) read += L.w * L.h;
	}
	if (vertices > Limits::vertices || skinned > Limits::skinned || read > Limits::texels) bad("its layers are too large");
}

} // namespace

double Jaw::of(const std::string& k) const { return k == "half" ? half : k == "open" ? open : k == "round" ? round : k == "wide" ? wide : 0; }
const LayerDef* ModelDef::find(const std::string& id) const { for (const auto& L : layers) if (L.id == id) return &L; return nullptr; }

ModelDef readModel(const std::string& json, const std::string& lang) {
	if (json.size() > Limits::modelJson) bad("model.json is too large");
	J root; const std::string err = picojson::parse(root, json);
	if (!err.empty() || !root.is<JO>()) throw Error("LivLiv: model.json is not JSON: " + err.substr(0, 200));
	ModelDef m;
	const std::string format = get(root, "format") ? str(root, "format", "model") : "livemaker-puppet";
	const bool v4 = format == "livliv-model";
	if (!v4 && format != "livemaker-puppet") throw Error("LivLiv: not a LivLiv model (format \"" + cut(format) + "\")");
	double version = v4 ? 0 : 3; opt(root, "version", version, "model");
	if (v4 ? !(version >= 1) : version > 3) bad("its version is wrong");
	if (version > 4) throw Error("LivLiv: this model is a newer format version than this player reads");
	m.version = (int)version;
	if (v4) for (const auto& f : strs(root, "requires", 256, "model")) if (f != "full_body" && f != "toggles") throw Error("LivLiv: this model needs " + cut(f) + ", which this player does not have");
	m.name = str(root, "name", "model");
	const J* c = get(root, "canvas"); if (!c) bad("it has no canvas");
	const Vec2 size = fixed<2>(*c, "canvas"); m.canvasW = size[0]; m.canvasH = size[1];
	if (!(size[0] > 0 && size[1] > 0 && size[0] <= Limits::canvas && size[1] <= Limits::canvas)) bad("its canvas is out of range");
	const J* a = get(root, "anchors"); if (!a) bad("it has no anchors");
	readAnchors(*a, m); readRig(get(root, "rig"), m); readLayers(root, v4, m);

	if (const J* t = get(root, "tuning")) for (const auto& i : tuningInfos()) {
		const J* v = get(*t, v4 ? i.snake : i.name); if (!v) continue;
		const double q = num(*v, std::string("tuning.") + i.name); if (q >= 0) m.tuning.*(i.field) = q;
	}
	if (const J* b = get(root, "brow_style")) {
		if (const J* v = get(*b, "over_bangs_alpha")) { const double q = num(*v, "brow_style.over_bangs_alpha"); if (q < 0 || q > 1) bad("brow_style.over_bangs_alpha is not a number in 0..1"); if (q < 1) m.browStyle.overBangsAlpha = q; }
		if (const J* v = get(*b, "curve")) { const Vec3 q = fixed<3>(*v, "brow_style.curve"); for (double e : q) if (e < -1 || e > 1) bad("brow_style.curve values must be in -1..1"); if (q[0] || q[1] || q[2]) m.browStyle.curve = q; }
	}
	for (const J& t : list(get(root, "toggles"), Limits::expressions, "toggles")) {
		ToggleDef d; d.id = str(t, "id", "a toggle"); d.group = str(t, "group", "a toggle"); if (d.id.empty() || d.id.size() > 64) bad("a toggle has no valid id");
		if (const J* v = get(t, "default")) { if (!v->is<bool>()) bad("a toggle's default is not a boolean"); d.on = v->get<bool>(); }
		d.label = pickLabel(labelsOf(get(t, "label")), lang, d.id); m.toggles.push_back(d);
	}
	for (const J& e : list(get(root, "expressions"), Limits::expressions, "expressions")) {
		ExpressionDef d; d.id = str(e, "id", "an expression"); if (d.id.empty()) bad("an expression has no id");
		const J* l = get(e, "label"); d.labels = labelsOf(v4 ? l : get(e, "labels"));
		d.label = v4 ? pickLabel(d.labels, lang, d.id) : l && l->is<std::string>() ? l->get<std::string>() : d.id;
		m.expressions.push_back(d);
	}
	if (const J* p = get(root, "profile")) {
		m.hasProfile = true; m.profileId = str(*p, "id", "profile"); m.openShut = str(*p, "eyelids", "profile") == "open_shut";
		const J* in = p; if (!v4) { in = get(*p, "class"); if (in) in = get(*in, "input"); }
		if (in) { m.profileFacing = str(*in, "facing", "profile"); const J* g = get(*in, "glasses"); m.profileGlasses = g && g->is<bool>() && g->get<bool>(); }
	}
	if (v4) {
		if (const J* f = get(root, "files")) m.keyforms = str(*f, "keyforms", "files");
		if (const J* meta = get(root, "meta")) {
			if (const J* w = get(*meta, "watermark")) { const std::string k = str(*w, "kind", "watermark"); if (k == "livliv" || k == "text") m.watermark = k;
				m.watermarkText = str(*w, "text", "watermark"); const J* q = get(*w, "center"); m.watermarkCenter = !(q && q->is<bool>() && !q->get<bool>()); }
			if (const J* w = get(*meta, "author")) m.author = str(*w, "name", "author");
			if (const J* w = get(*meta, "license")) { m.license = str(*w, "id", "license"); m.licenseText = str(*w, "text", "license"); }
		}
	} else {
		m.keyforms = str(root, "keyforms", "model"); m.watermarkText = str(root, "watermark", "model");
		m.watermark = m.watermarkText.empty() ? "" : m.watermarkText == "LivLiv" ? "livliv" : "text";
	}
	if (m.watermark == "text" && m.watermarkText.empty()) m.watermark.clear();
	if (!m.keyforms.empty() && !insidePath(m.keyforms)) bad("keyforms is not a path inside the package");
	return m;
}

std::shared_ptr<Keyforms> readKeyforms(const std::string& json) {
	if (json.empty() || json.size() > Limits::keyforms) return nullptr;
	J root; if (!picojson::parse(root, json).empty() || !root.is<JO>()) return nullptr;
	try {
		auto K = std::make_shared<Keyforms>(); const std::string at = "keyforms";
		if (need(root, "version", at) != 1) return nullptr;
		const double cols = need(root, "cols", at), rows = need(root, "rows", at);
		if (!(cols >= 2 && rows >= 2 && cols <= 4096 && rows <= 4096 && cols * rows <= 4194304 && cols == std::floor(cols) && rows == std::floor(rows))) return nullptr;
		K->cols = (int)cols; K->rows = (int)rows;
		K->cell = need(root, "cell", at); K->units = need(root, "units", at); K->turn = need(root, "turn", at); K->nod = need(root, "nod", at);
		if (!(K->cell > 0 && K->units > 0 && K->turn > 0 && K->nod > 0)) return nullptr;
		K->hermite = str(root, "interp", at) == "hermite";
		const size_t n = (size_t)K->cols * K->rows;
		std::map<std::string, std::shared_ptr<std::vector<int16_t>>> seen;   // 同じ文字列は 1 度だけ展開する
		auto field = [&](const J& v) {
			if (!v.is<std::string>()) throw Error("field");
			const std::string& s = v.get<std::string>();
			auto& slot = seen[s];
			if (!slot) { bool ok; const auto b = base64Decode(s, ok); if (!ok || b.size() != 4 * n) throw Error("field");
				slot = std::make_shared<std::vector<int16_t>>(2 * n);
				for (size_t i = 0; i < 2 * n; i++) (*slot)[i] = (int16_t)(b[2 * i] | (b[2 * i + 1] << 8)); }
			return slot;
		};
		for (const J& k : list(get(root, "keys"), 32, at)) {
			Keyforms::Key q; const std::string p = str(k, "param", at);
			if (p == "angleX") q.param = 0; else if (p == "angleY") q.param = 1; else if (p == "diag") q.param = 2; else return nullptr;
			q.value = need(k, "value", at); if (q.param != 2 && q.value == 0) return nullptr;
			const J* f = get(k, "fields"); if (!f || !f->is<JO>()) return nullptr;
			for (const auto& e : f->get<JO>()) q.fields[e.first] = field(e.second);
			q.same = strs(k, "same", 1024, at); K->keys.push_back(std::move(q));
		}
		if (const J* mk = get(root, "mask")) { if (!mk->is<JO>()) return nullptr;
			for (const auto& e : mk->get<JO>()) { if (!e.second.is<std::string>()) return nullptr; bool ok; auto b = base64Decode(e.second.get<std::string>(), ok); if (!ok || b.size() != n) return nullptr;
				K->mask[e.first] = std::make_shared<std::vector<uint8_t>>(std::move(b)); } }
		return K;
	} catch (const Error&) { return nullptr; }
}

namespace {
struct Bilinear { int c, r; double tx, ty; };
Bilinear at(const Keyforms& K, double x, double y) {
	const double gx = std::min(K.cols - 1.001, std::max(0.0, x / K.cell)), gy = std::min(K.rows - 1.001, std::max(0.0, y / K.cell));
	Bilinear b; b.c = (int)std::floor(gx); b.r = (int)std::floor(gy); b.tx = gx - b.c; b.ty = gy - b.r; return b;
}
}
Vec2 Keyforms::sample(const std::vector<int16_t>& f, double x, double y) const {
	const Bilinear b = at(*this, x, y); Vec2 o;
	for (int k = 0; k < 2; k++) {
		auto v = [&](int c, int r) { return (double)f[2 * ((size_t)r * cols + c) + k]; };
		o[k] = ((v(b.c, b.r) * (1 - b.tx) + v(b.c + 1, b.r) * b.tx) * (1 - b.ty) + (v(b.c, b.r + 1) * (1 - b.tx) + v(b.c + 1, b.r + 1) * b.tx) * b.ty) * units;
	}
	return o;
}
double Keyforms::sampleMask(const std::vector<uint8_t>& m, double x, double y) const {
	const Bilinear b = at(*this, x, y);
	auto v = [&](int c, int r) { return (double)m[(size_t)r * cols + c]; };
	return ((v(b.c, b.r) * (1 - b.tx) + v(b.c + 1, b.r) * b.tx) * (1 - b.ty) + (v(b.c, b.r + 1) * (1 - b.tx) + v(b.c + 1, b.r + 1) * b.tx) * b.ty) / 255;
}

} // namespace livliv
