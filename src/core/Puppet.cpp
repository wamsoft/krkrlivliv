#include "Puppet.h"

namespace livliv {
using std::sin; using std::cos; using std::fabs; using std::min; using std::max; using std::pow; using std::hypot;
namespace {
constexpr double MOUTH_AT0 = 0.12, MOUTH_AT1 = 0.5, MOUTH_HYST = 0.04, MOUTH_HOLD = 0.055, VOWEL_IN = 0.65, VOWEL_OUT = 0.35, TALK_LATCH = 0.4;
constexpr double NECK_SHADOW = 0.3, PROC_JAW = 0.015, CHIN_NECK = 0.08, CHIN_X0 = 0.2, CHIN_X1 = 0.34;
constexpr double NECK_FOLLOW = 0.2, NECK_FOLLOW_Y = 0.6, NECK_X0 = 0.6, NECK_X1 = 1.3, IRIS_DROP = 0.3, NASAL_NARROW = 0.7;
constexpr double SIDE_AT0 = 0.5, SIDE_AT1 = 0.85;
constexpr double REACT_IN = 0.12, REACT_OUT = 0.2;
constexpr uint32_t REACT_SEED = 0x51ed2701u, FACE_REF = 251;

double interp(const std::vector<double>& xs, const std::vector<double>& ys, double x) {
	if (x <= xs[0]) return ys[0];
	for (size_t i = 1; i < xs.size(); i++) if (x <= xs[i]) return ys[i - 1] + (ys[i] - ys[i - 1]) * (x - xs[i - 1]) / (xs[i] - xs[i - 1]);
	return ys.back();
}
double browWx(const Box& b, double x) { return 1 - smooth(0, (b[2] - b[0]) * 0.45, max({ b[0] - x, x - b[2], 0.0 })); }
double browUp(const Box& b) { return (b[3] - b[1]) * 1.6 + 6; }
double browWeight(const Box& b, const BrowLine& l, double x, double y) {
	if (y < b[1]) return browWx(b, x) * (1 - smooth(0, browUp(b), b[1] - y));
	const double bot = interp(l.x, l.bottom, x);
	return y <= bot ? browWx(b, x) : browWx(b, x) * (1 - smooth(bot, interp(l.x, l.lid, x), y));
}
void browLimits(const Anchors& A, double amp, double& up, double& down) {
	up = down = amp; bool any = false;
	for (size_t s = 0; s < A.brows.size(); s++) {
		if (!A.brows[s] || s >= A.browLines.size() || !A.browLines[s]) continue;
		const Box& b = *A.brows[s]; const BrowLine& l = *A.browLines[s]; any = true; up = min(up, 0.6 * browUp(b));
		for (size_t k = 0; k < l.x.size(); k++) down = min(down, 0.6 * (l.lid[k] - l.bottom[k]) / max(1e-3, browWx(b, l.x[k])));
	}
	if (!any) up = down = 0;
}
double twinkle(double t) {
	const double k = std::floor(t / 5.3), u = t - k * 5.3 - std::fmod(k * 7919, 13.0) / 13 * 3.5;
	return 1 + 0.03 * sin(t * 2.1) + 0.12 * (u > 0 && u < 0.35 ? sin(u / 0.35 * PI) : 0);
}
int sideOf(const std::string& role) { const size_t n = role.size(); return n > 2 && role[n - 2] == '_' ? (role[n - 1] == 'L' ? 0 : role[n - 1] == 'R' ? 1 : -1) : -1; }

// 髪の艶の元になる画像: 線画と白い所を避けた明るい色 (α を掛けた値を rgb に持ち、合成は加算)
ImagePtr shineImage(const Image& src) {
	auto out = std::make_shared<Image>(); out->w = src.w; out->h = src.h; out->rgba.resize(src.rgba.size());
	for (size_t i = 0; i < src.rgba.size(); i += 4) {
		const double a = src.rgba[i + 3] / 255.0; double c[3]; for (int k = 0; k < 3; k++) c[k] = src.rgba[i + k] / 255.0 * a;
		const double lum = 0.299 * c[0] + 0.587 * c[1] + 0.114 * c[2], g = smooth(0.09, 0.24, lum) * (1 - 0.55 * smooth(0.78, 0.98, lum)) * a;
		static const double tint[3] = { 1.0, 0.99, 0.97 };
		for (int k = 0; k < 3; k++) out->rgba[i + k] = (uint8_t)clampd(jsRound((c[k] * 0.54 + tint[k] * 0.46) * g * 255), 0, 255);
		out->rgba[i + 3] = 255;
	}
	return out;
}
}

// ================================================================ 切り替え
ToggleStore::ToggleStore(const std::vector<ToggleDef>& defs) {
	std::set<std::string> groupOn;
	for (const ToggleDef& d : defs) {
		if (get(d.id)) continue;
		bool on = d.on; if (on && !d.group.empty()) on = groupOn.insert(d.group).second;
		slots.push_back({ d.id, d.group, d.label, on, on ? 1.0 : 0.0, on ? 1.0 : 0.0 });
	}
}
std::vector<ToggleStore::Info> ToggleStore::list() const { std::vector<Info> v; for (const Slot& s : slots) v.push_back({ s.id, s.group, s.label, s.def, s.target > 0.5 }); return v; }
bool ToggleStore::set(const std::string& id, bool on, bool immediate) {
	Slot* s = get(id); if (!s) return false;
	s->target = on ? 1 : 0; if (immediate) s->shown = s->target;
	if (on && !s->group.empty()) for (Slot& o : slots) if (&o != s && o.group == s->group) { o.target = 0; if (immediate) o.shown = 0; }
	return true;
}
void ToggleStore::step(double dt) {
	if (!(dt > 0)) return;
	const double d = dt / 0.18;
	for (Slot& s : slots) if (s.shown != s.target) s.shown = fabs(s.target - s.shown) <= d ? s.target : s.shown + sign(s.target - s.shown) * d;
}

// ================================================================ 読み込み
int Puppet::addTexture(const ImagePtr& img) { if (!img || img->empty()) return -1; textures_.push_back(img); return (int)textures_.size() - 1; }

void Puppet::load(ModelDef model, const std::vector<LayerImages>& images, std::shared_ptr<Keyforms> keyforms) {
	if (images.size() != model.layers.size()) throw Error("LivLiv: images do not match the layers");
	double texels = 0;
	auto check = [&](const ImagePtr& i) { if (!i) return; texels += (double)i->w * i->h; if (i->w > Limits::texture || i->h > Limits::texture || texels > Limits::texels) throw Error("LivLiv: this model's images are too large"); };
	for (const LayerImages& i : images) { if (!i.main || i.main->empty()) throw Error("LivLiv: a layer has no image"); check(i.main); check(i.mask); check(i.talk); check(i.brow); for (const auto& f : i.frames) check(f); }
	// 途中で失敗しても前のキャラクターが残るように、別に作ってから入れ替える
	Puppet n;
	n.physicsScale = physicsScale; n.hidden = hidden; n.partsSeed = partsSeed; n.touchReaction = touchReaction; n.time_ = time_; n.fbIdle = fbIdle;
	n.m = std::move(model);
	const ModelDef& M = n.m; const Anchors& A = M.anchors; const double fw = A.face[2] - A.face[0];
	double low = -INF; int bodyIndex = -1;
	for (size_t i = 0; i < M.layers.size(); i++) {
		const LayerDef& L = M.layers[i];
		if ((L.group == Group::HairBack || L.group == Group::HairSide || L.group == Group::HairInner) && !L.rigid) low = max(low, L.y + L.h);
		if (bodyIndex < 0 && L.id == "body") bodyIndex = (int)i;
	}
	n.swayBottom = min(A.body && A.hairBottomY ? *A.hairBottomY : A.bottomY, low > -INF ? low : A.bottomY);
	if (bodyIndex >= 0) n.bodyCover = bodyCoverOf(*images[bodyIndex].main, M.layers[bodyIndex], M.canvasW, M.canvasH, fw);
	n.buildHang(images);
	for (const ChainDef& d : M.rig.chains) {
		ChainRun C; C.def = d; C.m = (int)d.points.size();
		for (const Vec2& p : d.points) { C.R.push_back((float)p[0]); C.R.push_back((float)p[1]); }
		C.p = C.q = C.R; C.len.assign(C.m, 0); C.s.assign(C.m, 0); C.disp.assign(2 * C.m, 0); C.beta.assign(C.m, 0);
		for (int j = 1; j < C.m; j++) { C.len[j] = (float)hypot((double)C.R[2 * j] - C.R[2 * j - 2], (double)C.R[2 * j + 1] - C.R[2 * j - 1]); C.s[j] = (float)((double)C.s[j - 1] + C.len[j]); }
		const double total = C.s[C.m - 1] ? C.s[C.m - 1] : 1; for (int j = 1; j < C.m; j++) C.s[j] = (float)(C.s[j] / total);
		int h = 0; for (unsigned char ch : d.id) h = (h * 31 + ch) % 997; C.phase = h / 997.0 * 2 * PI;
		n.chainRuns.push_back(std::move(C));
	}
	// 口の絵の種類と、それぞれの顎の下がり
	const LayerDef* mouth = nullptr; for (const LayerDef& L : M.layers) if (L.role == "mouth") { mouth = &L; break; }
	static const char* const kinds[] = { "closed", "half", "open" };
	for (size_t i = 0, c = mouth && !mouth->frames.empty() ? mouth->frames.size() : 3; i < c; i++)
		n.frameKind.push_back(mouth && i < mouth->visemes.size() && !mouth->visemes[i].empty() ? mouth->visemes[i] : i < 3 ? kinds[i] : "");
	bool anyJaw = false;
	for (const std::string& k : n.frameKind) { const double j = A.jaw && k != "closed" && (k != "half" || A.jaw->open > 0) ? A.jaw->of(k) : 0; n.frameJaw.push_back(j); anyJaw |= j > 0; }
	const double proc = M.rig.jaw ? *M.rig.jaw : PROC_JAW;
	if (A.jaw && proc > 0 && !anyJaw) for (size_t i = 0; i < n.frameKind.size(); i++) { const std::string& k = n.frameKind[i];
		n.frameJaw[i] = proc * (A.face[3] - A.face[1]) * (k == "half" ? 0.45 : k == "open" ? 1 : k == "round" ? 0.7 : k == "wide" ? 0.35 : 0); }
	for (size_t i = 0; i < n.frameKind.size(); i++) { if (n.frameKind[i] == "round") n.visRound = (int)i; if (n.frameKind[i] == "wide") n.visWide = (int)i; if (n.frameKind[i] == "shut") n.visShut = (int)i; }

	int fi = -1; for (size_t i = 0; i < M.layers.size(); i++) if (M.layers[i].group == Group::HairFront) { fi = (int)i; break; }
	n.bangsDepth = fi >= 0 ? M.layers[fi].depth : 0;
	n.layers.reserve(M.layers.size());
	for (size_t i = 0; i < M.layers.size(); i++) {
		const LayerDef& L = M.layers[i]; const bool over = fi >= 0 && (L.id == "brows" || L.role == "expr_brows" || !L.browTex.empty());
		n.buildLayer(i, images[i], over ? images[fi].main.get() : nullptr, over ? &M.layers[fi] : nullptr);
	}
	double most = -1;
	for (size_t i = 0; i < n.layers.size(); i++) { const LayerDef& d = n.layers[i].def; if (d.group == Group::HairFront && d.w * d.h > most) { most = d.w * d.h; n.bangs = (int)i; } }
	if (n.bangs >= 0) n.layers[n.bangs].shine = n.addTexture(shineImage(*images[n.bangs].main));
	n.tuning = M.tuning;
	n.buildSoft();

	// 虹彩が鼻の側へ動ける幅
	if (A.eyes.size() >= 2) {
		double mid = 0; for (const Box& b : A.eyes) mid += (b[0] + b[2]) / 2; mid /= A.eyes.size();
		for (size_t i = 0; i < M.layers.size(); i++) { const LayerDef& I = M.layers[i]; const int s = I.roleStarts("iris_") ? sideOf(I.role) : -1; const int j = I.clip.empty() ? -1 : n.layerIndex(I.clip);
			if (s < 0 || !I.range || j < 0 || !images[j].mask || n.nasal[s]) continue;
			n.nasal[s] = nasalRoom(*images[i].main, I, *images[j].mask, M.layers[j], mid > I.x + I.w / 2 ? 1 : -1); }
	}
	static const char* const sides[] = { "L", "R" };
	for (const char* s : sides) { int iris = -1; for (size_t i = 0; i < n.layers.size(); i++) if (n.layers[i].def.roleIs("iris_", s)) { iris = (int)i; break; }
		if (iris >= 0) for (Layer& L : n.layers) if (L.def.roleIs("shine_", s)) L.irisRef = iris; }
	// 笑顔の絵の中で、目だけ別に切り替える範囲
	for (Layer& P : n.layers) {
		const LayerDef& d = P.def; if (d.role != "expr" || (!d.param.empty() && d.param != "smile")) continue;
		bool any = false;
		for (int k = 0; k < 2; k++) {
			double x0 = INF, y0 = INF, x1 = -INF, y1 = -INF;
			for (const Layer& E : n.layers) { const LayerDef& e = E.def; if (!e.roleIs("eye_", sides[k]) && !e.roleIs("lid_", sides[k]) && !e.roleIs("iris_", sides[k]) && !e.roleIs("shine_", sides[k])) continue;
				x0 = min(x0, e.x); y0 = min(y0, e.y); x1 = max(x1, e.x + e.w); y1 = max(y1, e.y + e.h); }
			float* z = &P.eyeZone[4 * k];
			if (!(x1 > x0 && y1 > y0)) { z[0] = z[1] = -9; z[2] = z[3] = 1; continue; }
			const double g = 1 + SmileEyes::margin; z[0] = (float)(((x0 + x1) / 2 - d.x) / d.w); z[1] = (float)(((y0 + y1) / 2 - d.y) / d.h); z[2] = (float)((x1 - x0) / 2 * g / d.w); z[3] = (float)((y1 - y0) / 2 * g / d.h); any = true;
		}
		P.hasEyeZone = any;
	}
	if (lidCurveFits(M)) for (const char* s : sides) {
		int i = -1; for (size_t k = 0; k < M.layers.size(); k++) if (M.layers[k].roleIs("lid_", s)) { i = (int)k; break; }
		const auto line = i >= 0 ? closedLashLine(*images[i].main, M.layers[i]) : std::nullopt; if (!line) continue;
		n.lidCurveActive = true;
		for (Layer& L : n.layers) { if (!L.def.roleIs("eye_", s) && !L.def.roleIs("iris_", s) && !L.def.roleIs("shine_", s)) continue;
			L.pivY.resize(L.rest.size() / 2); for (size_t k = 0; k < L.pivY.size(); k++) L.pivY[k] = (float)(*line)(L.rest[2 * k]); L.pivC = (*line)(L.def.x + L.def.w / 2); }
	}
	n.browStyle_ = M.browStyle; n.toggles = ToggleStore(M.toggles);
	n.mouthW.assign(n.frameKind.size(), 0); n.mouthW[0] = 1;
	if (A.body) n.fb = fullBodyOf(A, M.canvasW, M.canvasH);
	for (const Layer& L : n.layers) if (n.fb && L.def.role == "skirt") n.hasSplitSkirt = true;
	n.cutBottom = !n.fb && A.bottomY >= M.canvasH - 4;
	n.resetPhysics();
	n.kfFile = std::move(keyforms); if (n.kfFile) n.prepareKeyforms();
	*this = std::move(n);
}

void Puppet::buildHang(const std::vector<LayerImages>& images) {
	const double cell = m.lattice(); std::vector<size_t> hair; int ox = INT32_MAX, oy = INT32_MAX, ex = INT32_MIN, ey = INT32_MIN;
	auto boxOf = [&](const LayerDef& L) { return std::array<int, 4>{ (int)std::floor(L.x / cell), (int)std::floor(L.y / cell), (int)std::ceil((L.x + L.w) / cell), (int)std::ceil((L.y + L.h) / cell) }; };
	for (size_t i = 0; i < m.layers.size(); i++) { const LayerDef& L = m.layers[i]; if (!isHair(L.group) || L.rigid) continue; hair.push_back(i); const auto b = boxOf(L); ox = min(ox, b[0]); oy = min(oy, b[1]); ex = max(ex, b[2]); ey = max(ey, b[3]); }
	if (hair.empty()) return;
	Hang H; H.ox = ox; H.oy = oy; H.w = ex - ox; H.h = ey - oy; std::vector<uint8_t> cells((size_t)H.w * H.h, 0);
	for (size_t i : hair) {
		const LayerDef& L = m.layers[i]; const auto b = boxOf(L); const int cols = b[2] - b[0], rows = b[3] - b[1];
		std::vector<const Image*> im{ images[i].main.get() }; for (const auto& f : images[i].frames) if (f) im.push_back(f.get());
		const auto occ = alphaGrid(im, cols, rows, (L.x - b[0] * cell) / cell, (L.y - b[1] * cell) / cell, L.w / cell, L.h / cell);
		for (int r = 0; r < rows; r++) for (int c = 0; c < cols; c++) if (occ[(size_t)r * cols + c]) cells[(size_t)(b[1] - oy + r) * H.w + b[0] - ox + c] = 1;
	}
	const double face = min(max(0.0, m.anchors.face[2] - m.anchors.face[0]), m.canvasW);
	H.r = hangingCells(cells, H.w, H.h, (int)std::floor(m.anchors.neckY / cell) - oy, (int)clampd(jsRound(0.12 * face / cell), 1, 64));
	hairHang = std::move(H);
}

void Puppet::buildLayer(size_t index, const LayerImages& im, const Image* bangsImg, const LayerDef* bangsDef) {
	layers.emplace_back(); Layer& G = layers.back(); G.def = m.layers[index]; const LayerDef& L = G.def; const Anchors& A = m.anchors;
	bool browLayer = false; for (const LayerDef& l : m.layers) browLayer |= l.id == "brows";
	const double cell = m.lattice(); const int gx0 = (int)std::floor(L.x / cell), gy0 = (int)std::floor(L.y / cell);
	const int cols = (int)std::ceil((L.x + L.w) / cell) - gx0, rows = (int)std::ceil((L.y + L.h) / cell) - gy0;
	std::vector<const Image*> pics{ im.main.get() }; for (const auto& f : im.frames) if (f) pics.push_back(f.get());
	const auto occ = alphaGrid(pics, cols, rows, (L.x - gx0 * cell) / cell, (L.y - gy0 * cell) / cell, L.w / cell, L.h / cell);
	std::vector<int> vid((size_t)(cols + 1) * (rows + 1), -1);
	auto vert = [&](int c, int r) -> uint32_t {
		int& v = vid[(size_t)r * (cols + 1) + c];
		if (v < 0) { v = (int)(G.rest.size() / 2); const double X = (gx0 + c) * cell, Y = (gy0 + r) * cell; G.rest.push_back((float)X); G.rest.push_back((float)Y); G.uv.push_back((float)((X - L.x) / L.w)); G.uv.push_back((float)((Y - L.y) / L.h)); }
		return (uint32_t)v;
	};
	for (int r = 0; r < rows; r++) for (int c = 0; c < cols; c++) { if (!occ[(size_t)r * cols + c]) continue; const uint32_t a = vert(c, r), b = vert(c + 1, r), d = vert(c, r + 1), e = vert(c + 1, r + 1); G.tri.insert(G.tri.end(), { a, b, d, b, e, d }); }
	const size_t n = G.rest.size() / 2; const std::vector<float>& rest = G.rest; G.out = rest;
	for (auto* v : { &G.wHead, &G.wPhys1, &G.wPhys2, &G.wFront, &G.wSway, &G.dep, &G.wBrow, &G.browU, &G.wJaw }) v->assign(n, 0);
	G.browSide.assign(n, -1); G.browCap.assign(n, std::numeric_limits<float>::infinity());
	if (!bodyCover.a.empty() && isHair(L.group)) G.wHold.assign(n, 0);
	if (L.group == Group::Body) { G.wNeck.assign(n, 0); if (m.rig.neckTwist && *m.rig.neckTwist > 0) G.wTwist.assign(n, 0); }
	if (bangsImg && (L.id == "brows" || L.role == "expr_brows")) G.fol = coverAt(*im.main, L, *bangsImg, *bangsDef, rest, cell);
	if (bangsImg && im.brow) { G.folB = coverAt(*im.brow, L, *bangsImg, *bangsDef, rest, cell); G.outB = rest; }
	const bool hasAlt = !G.fol.empty() || !G.folB.empty(); if (hasAlt) G.alt.assign(5 * n, 0);
	const double fw = A.face[2] - A.face[0], fh = A.face[3] - A.face[1], hairTop = A.neckY - 0.1 * A.ry, hairLen = max(1.0, (A.body && A.hairBottomY ? *A.hairBottomY : A.bottomY) - hairTop);
	const double swayTop = A.neckY + 0.5 * A.ry, swayLen = swayBottom - swayTop;
	bool jawMoves = false; for (double j : frameJaw) jawMoves |= j > 0;
	for (size_t i = 0; i < n; i++) {
		const double x = rest[2 * i], y = rest[2 * i + 1], rr = hypot((x - A.cx) / A.rx, (y - A.cy) / A.ry);
		G.dep[i] = (float)(L.group == Group::Head ? L.depth : L.group == Group::HairFront ? L.depth * smooth(L.fallEnd.value_or(1.0), L.fall.value_or(0.55), rr)
			: L.depth * smooth(L.fallEnd.value_or(1.0), L.fallEnd ? L.fall.value_or(0.7) : 0.7, rr));
		const double longHead = 1 - smooth(A.neckY + 0.05 * A.ry, A.neckY + 1.1 * A.ry, y), tl = clamp01((y - hairTop) / hairLen), lp1 = smooth(0, 0.55, tl), lp2 = pow(smooth(0.25, 1, tl), 1.3);
		const double f = smooth(0.95, 0.7, rr) * (1 - smooth(A.neckY - 0.2 * A.ry, A.neckY + 0.3 * A.ry, y)), tb = smooth(A.hairRootY + 0.25 * A.ry, A.cy + 0.7 * A.ry, y);
		if (L.group == Group::Head) G.wHead[i] = 1;
		else if (L.group != Group::Body) {
			G.wHead[i] = (float)(f + (1 - f) * longHead); G.wPhys1[i] = (float)(f * tb + (1 - f) * lp1); G.wPhys2[i] = (float)(f * tb * tb + (1 - f) * lp2); G.wFront[i] = (float)f;
			if (L.group == Group::HairInner) { G.wHead[i] = (float)(G.wHead[i] * 0.5); G.wPhys1[i] = (float)(G.wPhys1[i] * 0.35); G.wPhys2[i] = (float)(G.wPhys2[i] * 0.35); }
			const double cover = bodyCover.at(x, y);
			if (!G.wHold.empty()) G.wHold[i] = (float)((1 - f) * cover * smooth(A.neckY - 0.1 * A.ry, A.neckY + 0.35 * A.ry, y));
			if (!hairHang || hairHang->at((int)jsRound(x / cell), (int)jsRound(y / cell))) G.wSway[i] = (float)swayWeight(y, swayTop, swayLen, f, cover);
		}
		if (hasAlt) { float* a = &G.alt[5 * i]; a[0] = (float)(bangsDef->depth * smooth(1.0, bangsDef->fall.value_or(0.55), rr)); a[1] = (float)(f + (1 - f) * longHead); a[2] = (float)(f * tb + (1 - f) * lp1); a[3] = (float)(f * tb * tb + (1 - f) * lp2); a[4] = (float)f; }
		const bool hairFront = L.group == Group::HairSide || L.group == Group::HairFront;
		const double vx = 1 - smooth(0.22 * fw, 0.5 * fw, fabs(x - A.cx));
		if ((L.id == "face" || L.role == "expr" || hairFront || L.role == "mouth" || L.role == "neck_shadow") && A.jaw && jawMoves)
			G.wJaw[i] = (float)(smooth(A.jaw->top - 0.02 * A.ry, A.jaw->chin, y) * (hairFront ? 1 - smooth(A.jaw->chin, A.jaw->chin + 0.15 * A.ry, y) : 1) * vx);
		if (L.role == "neck_shadow" && A.jaw) { const double k = 1 - smooth(A.jaw->chin, A.jaw->chin + NECK_SHADOW * fh, y); G.wHead[i] = (float)k; G.wJaw[i] = (float)(G.wJaw[i] * k); }
		const double chinX = 1 - smooth(CHIN_X0 * fw, CHIN_X1 * fw, fabs(x - A.cx));
		if (L.group == Group::Body && A.jaw) { const double w = (1 - smooth(A.jaw->chin, A.jaw->chin + CHIN_NECK * fh, y)) * chinX;
			if (w > 0) { G.wHead[i] = (float)w; if (jawMoves) G.wJaw[i] = (float)(smooth(A.jaw->top - 0.02 * A.ry, A.jaw->chin, y) * vx * w); } }
		if (!G.wNeck.empty()) G.wNeck[i] = (float)max(0.0, NECK_FOLLOW * (1 - smooth(A.neckY, A.neckY + NECK_FOLLOW_Y * fh, y)) * (1 - smooth(NECK_X0 * fw, NECK_X1 * fw, fabs(x - A.cx))) - G.wHead[i]);
		if (!G.wTwist.empty()) { const double cy = A.jaw ? A.jaw->chin : A.neckY; G.wTwist[i] = (float)max(0.0, *m.rig.neckTwist * (1 - smooth(cy, cy + m.rig.neckReach * fh, y)) * chinX - G.wHead[i]); }
		if (A.hasBrows && L.group == Group::Head && !L.roleStarts("iris_") && (!browLayer || L.id == "brows")) for (size_t s = 0; s < A.brows.size(); s++) {
			if (!A.brows[s] || s >= A.browLines.size() || !A.browLines[s]) continue;
			const Box& b = *A.brows[s]; const BrowLine& l = *A.browLines[s]; const double w = browWeight(b, l, x, y);
			if (w > G.wBrow[i]) { G.wBrow[i] = (float)w; G.browSide[i] = (int8_t)s; G.browCap[i] = l.cap.empty() ? std::numeric_limits<float>::infinity() : (float)interp(l.x, l.cap, x);
				const double u = clamp01((x - b[0]) / max(1e-3, b[2] - b[0])); G.browU[i] = (float)((b[0] + b[2]) * 0.5 < A.cx ? 1 - u : u); }
		}
	}
	if (!L.bones.empty()) G.skin = skinOf(L.bones, rest);
	bool reaching = true; for (const std::string& id : L.bones) { bool r = false; for (const ChainRun& c : chainRuns) if (c.def.id == id) { r = c.def.reach.has_value(); break; } reaching &= r; }
	if ((G.skin && !reaching) || L.rigid) { std::fill(G.wPhys1.begin(), G.wPhys1.end(), 0.0f); std::fill(G.wPhys2.begin(), G.wPhys2.end(), 0.0f); }
	if (hasAlt && !bangsDef->bones.empty()) { G.altSkin = skinOf(bangsDef->bones, rest); if (G.altSkin) for (size_t i = 0; i < n; i++) G.alt[5 * i + 2] = G.alt[5 * i + 3] = 0; }
	G.tex = addTexture(im.main); for (const auto& f : im.frames) G.frames.push_back(addTexture(f));
	G.mask = addTexture(im.mask); G.talk = addTexture(im.talk); G.browTex = addTexture(im.brow);
}

std::unique_ptr<Puppet::Skin> Puppet::skinOf(const std::vector<std::string>& ids, const std::vector<float>& rest) const {
	std::vector<int> cs; for (const std::string& id : ids) for (size_t c = 0; c < chainRuns.size(); c++) if (chainRuns[c].def.id == id) { cs.push_back((int)c); break; }
	if (cs.empty()) return nullptr;
	auto P = std::make_unique<Skin>(); Skin& S = *P; const size_t n = rest.size() / 2, B = cs.size(); S.B = (int)B;
	S.c.resize(n * B); S.seg.resize(n * B); for (auto* v : { &S.t, &S.ux, &S.uy, &S.w }) v->resize(n * B); S.sum.assign(n, 0);
	for (size_t i = 0; i < n; i++) {
		const double x = rest[2 * i], y = rest[2 * i + 1]; double sum = 0;
		for (size_t b = 0; b < B; b++) {
			const ChainRun& C = chainRuns[cs[b]]; const auto& R = C.R; double best = INF, bt = 0; int bk = 0;
			for (int k = 0; k < C.m - 1; k++) {
				const double ax = R[2 * k], ay = R[2 * k + 1], dx = R[2 * k + 2] - ax, dy = R[2 * k + 3] - ay, q = dx * dx + dy * dy, L2 = q != 0 ? q : 1;
				double t = ((x - ax) * dx + (y - ay) * dy) / L2; if (k > 0) t = max(0.0, t); if (k < C.m - 2) t = min(1.0, t);
				const double d = hypot(x - ax - dx * t, y - ay - dy * t); if (d < best) { best = d; bk = k; bt = t; }
			}
			const size_t j = i * B + b; const double tt = min(1.0, bt), px = R[2 * bk] + ((double)R[2 * bk + 2] - R[2 * bk]) * tt, py = R[2 * bk + 1] + ((double)R[2 * bk + 3] - R[2 * bk + 1]) * tt, sg = C.def.sigma.value_or(40);
			S.c[j] = cs[b]; S.seg[j] = bk; S.t[j] = (float)bt; S.ux[j] = (float)(x - px); S.uy[j] = (float)(y - py); S.w[j] = (float)(std::exp(-(best / sg) * (best / sg)) + 1e-6); sum += S.w[j];
		}
		double near_ = INF, reach = INF;
		for (size_t b = 0; b < B; b++) { const size_t j = i * B + b; S.w[j] = (float)(S.w[j] / sum); const auto& r = chainRuns[S.c[j]].def.reach; if (r) reach = min(reach, *r); near_ = min(near_, hypot((double)S.ux[j], (double)S.uy[j])); }
		if (reach < INF) { const double k = 1 - smooth(reach, 1.6 * reach, near_); for (size_t b = 0; b < B; b++) S.w[i * B + b] = (float)(S.w[i * B + b] * k); }
		for (size_t b = 0; b < B; b++) S.sum[i] = (float)((double)S.sum[i] + S.w[i * B + b]);
	}
	return P;
}

void Puppet::buildSoft() {
	if (m.rig.parts.empty()) return;
	const double cell = m.lattice(); double vertices = 0, work = 0; std::vector<std::unique_ptr<SoftRun>> runs;
	auto boxOf = [&](const LayerDef& L) { return Box{ std::floor(L.x / cell) * cell, std::floor(L.y / cell) * cell, std::ceil((L.x + L.w) / cell) * cell, std::ceil((L.y + L.h) / cell) * cell }; };
	for (const PartDef& p : m.rig.parts) {
		auto R = std::make_unique<SoftRun>(p); double v = 0; const Box& b = R->field.box;
		for (const LayerDef& L : m.layers) { const Box l = boxOf(L); const double x0 = max(b[0], l[0]), y0 = max(b[1], l[1]), x1 = min(b[2], l[2]), y1 = min(b[3], l[3]); if (x1 < x0 || y1 < y0) continue;
			v += (std::floor(x1 / cell) - std::ceil(x0 / cell) + 1) * (std::floor(y1 / cell) - std::ceil(y0 / cell) + 1); }
		if (vertices + v > Limits::partVertices || work + v * (R->field.cost + 1) > Limits::partWork) { m.warnings.push_back("part " + p.id + " is not played: its field is too large"); continue; }
		vertices += v; work += v * (R->field.cost + 1); runs.push_back(std::move(R));
	}
	if (runs.empty()) return;
	const Anchors& A = m.anchors; double midX = 0; if (A.eyes.size() >= 2) { for (const Box& e : A.eyes) midX += (e[0] + e[2]) / 2; midX /= A.eyes.size(); } else midX = (A.face[0] + A.face[2]) / 2;
	const uint32_t seed = partsSeed ? *partsSeed : randomSeed(); reactRandom = Random(partsSeed ? seed ^ REACT_SEED : randomSeed());
	soft = std::make_unique<SoftRig>(std::move(runs), A.cx, midX, time_, seed);
	std::map<int, double> steep; std::map<int, std::vector<double>> ways;
	for (Layer& L : layers) for (size_t k = 0; k < soft->runs.size(); k++) {
		SoftRun& R = *soft->runs[k]; const Box l = boxOf(L.def), &b = R.field.box;
		if (b[0] > l[2] || b[2] < l[0] || b[1] > l[3] || b[3] < l[1] || std::count(R.def.avoid.begin(), R.def.avoid.end(), L.def.group)) continue;
		InPart s; s.k = (int)k; std::vector<float> w(L.rest.size() / 2, 0);
		for (size_t i = 0; i < w.size(); i++) { const double x = L.rest[2 * i], y = L.rest[2 * i + 1]; if (x < b[0] || x > b[2] || y < b[1] || y > b[3]) continue; const double q = R.field.at(x, y); if (q > 1e-3) { s.i.push_back((int)i); vertexData(R, x, y, q, s.d); w[i] = (float)q; } }
		if (s.i.empty()) continue;
		if (R.isCheek()) pullSlopes(L.rest, L.tri, w, steep[(int)k], ways[(int)k]);
		L.inParts.push_back(std::move(s));
	}
	auto cap = [](double s) { return s > 0 ? FOLD_SHARE / s : INF; };
	for (auto& e : steep) { SoftRun& R = *soft->runs[e.first]; R.cap = cap(e.second); for (double w : ways[e.first]) R.caps.push_back(cap(w)); }
}

void Puppet::prepareKeyforms() {
	const Keyforms& K = *kfFile;
	struct { Params p; double y, r, smile; std::vector<double> mw; SpringPair f, b, s; Effects fx; } save{ params, bodyYaw, bodyRoll, smileShown, mouthW, chainFront, chainBack, chainSide, fx };
	for (size_t ki = 0; ki < K.keys.size(); ki++) {
		const auto& key = K.keys[ki]; params = Params(); if (key.param == 0) params.angleX = key.value; else if (key.param == 1) params.angleY = key.value;
		bodyYaw = params.angleX * m.rig.bodyYaw * tuning.turn; bodyRoll = 0; chainFront = chainBack = chainSide = SpringPair();
		std::fill(mouthW.begin(), mouthW.end(), 0.0); mouthW[0] = 1; smileShown = 0; fx = Effects(); kfOff = true; deform(nullptr); kfOff = false; fx = save.fx;
		auto same = [&](const std::string& g) { return std::count(key.same.begin(), key.same.end(), g) > 0; };
		for (Layer& L : layers) {
			const std::string g = key.fields.count(L.def.id) ? L.def.id : L.def.group == Group::Head ? "head" : isHair(L.def.group) ? "hair" : key.fields.count("torso") || same("torso") ? "torso" : L.def.id;
			auto it = key.fields.find(g); if (it == key.fields.end() && same(g)) it = key.fields.find("head");
			L.kf.emplace_back(); if (it == key.fields.end()) continue;
			auto mk = K.mask.find(g); std::vector<float>& d = L.kf.back(); d.resize(L.rest.size());
			for (size_t i = 0; i < d.size(); i += 2) { const Vec2 s = K.sample(*it->second, L.rest[i], L.rest[i + 1]); const double w = mk != K.mask.end() ? K.sampleMask(*mk->second, L.rest[i], L.rest[i + 1]) : 1;
				d[i] = (float)((L.rest[i] + s[0] - L.out[i]) * w); d[i + 1] = (float)((L.rest[i + 1] + s[1] - L.out[i + 1]) * w); }
		}
		const bool nod = key.param == 1; keys.push_back({ key.param, key.value, tuning.turn * (nod ? tuning.nod : 1) / (K.turn * (nod ? K.nod : 1)) });
	}
	params = save.p; bodyYaw = save.y; bodyRoll = save.r; smileShown = save.smile; mouthW = save.mw; chainFront = save.f; chainBack = save.b; chainSide = save.s;
	kfPair.clear(); if (K.hermite) for (const KeyRef& k : keys) { int j = -1; if (k.param != 2) for (size_t o = 0; o < keys.size(); o++) if (keys[o].param == k.param && keys[o].value == -k.value) { j = (int)o; break; } kfPair.push_back(j); }
	pv = FbPose();
}

void Puppet::retune() {
	if (!kfFile) return;
	// 測るあいだだけ、ばねと部品を止まった状態にする
	const auto runs = chainRuns; const auto f = chainFront, b = chainBack, s = chainSide; const auto hf = hairField; const EyeJelly j0 = jelly[0], j1 = jelly[1];
	const auto lh = lastHead; const auto dr = drive; const double by = bodyYaw, br = bodyRoll, cr = crouch, dp = dip; const auto fm = fbm; const Sway sw = sway; const auto lk = lash; const auto faces = reactFaces; const int pn = pressN; const double rs = reactSmile;
	auto keep = std::move(soft); resetPhysics(); keys.clear(); kfPair.clear(); for (Layer& L : layers) L.kf.clear();
	prepareKeyforms();
	chainRuns = runs; chainFront = f; chainBack = b; chainSide = s; hairField = hf; jelly[0] = j0; jelly[1] = j1; lastHead = lh; drive = dr; bodyYaw = by; bodyRoll = br; crouch = cr; dip = dp; fbm = fm; sway = sw; lash = lk; reactFaces = faces; pressN = pn; reactSmile = rs;
	soft = std::move(keep); pv = FbPose();
}

void Puppet::resetPhysics() {
	for (ChainRun& C : chainRuns) { C.p = C.q = C.R; std::fill(C.disp.begin(), C.disp.end(), 0.0f); std::fill(C.beta.begin(), C.beta.end(), 0.0f); C.started = C.moving = false; }
	chainFront = chainBack = chainSide = SpringPair(); hairField = HairField(); jelly[0] = jelly[1] = EyeJelly(); lastHead = {}; drive.started = false; sway = Sway(); bodyYaw = bodyRoll = 0; fbm = {}; crouch = dip = 0; pv = FbPose();
	if (soft) soft->reset(); reactFaces.clear(); pressN = 0; reactSmile = 0;
	lash = LashSpring(); lash.prevL = drawnOpen(params.eyeLOpen); lash.prevR = drawnOpen(params.eyeROpen);
}

// ================================================================ 変形
const Puppet::Trig& Puppet::headTrig() const {
	Trig& c = trig_; const Rig& R = m.rig; const double tt = tuning.turn, nd = tuning.nod;
	if (c.ax != params.angleX || c.ay != params.angleY || c.az != params.angleZ || c.t != tt || c.n != nd) {
		const double py = params.angleY / 30, yaw = params.angleX / 30 * R.yaw * tt, pitch = py * (1 - R.pitchEase * py * py) * R.pitch * tt * nd, roll = params.angleZ * PI / 180 * R.roll * tt;
		c = { params.angleX, params.angleY, params.angleZ, tt, nd, cos(yaw), sin(yaw), cos(pitch), sin(pitch), cos(roll), sin(roll) };
	}
	return c;
}
Vec2 Puppet::headXform(double x, double y, double depth) const {
	const Anchors& A = m.anchors; const Rig& R = m.rig; const double u = (x - A.cx) / A.rx, v = (y - A.cy) / A.ry, q = R.bulgeShape; const auto& E = R.bulgeExtent;
	double ex = E.empty() ? 1 : E[0]; if (E.size() > 3 && v > 0) { const double t = min(1.0, v / (E[2] * (E.size() > 4 ? E[4] : 1))); ex += (E[3] - E[0]) * t * t * (3 - 2 * t); }
	const double bu = E.empty() ? u : u / ex, bv = E.empty() ? v : v / (v < 0 ? E[1] : E[2]);
	const double bulge = R.bulge * max(0.0, q == 1 ? 1 - bu * bu - bv * bv : 1 - pow(bu * bu + bv * bv, q)), relief = fx.relief; const Trig& c = headTrig();
	const double z = bulge + depth + (relief > 0 && hypot(c.sy, c.sp) > 1e-4 ? facialReliefZ(u, v, relief, c.sy) : 0), z2 = -u * c.sy + z * c.cy;
	double u2 = u * c.cy + z * c.sy, v2 = v * c.cp - z2 * c.sp;
	if (relief > 0 && fabs(c.sy) > 1e-4) {
		const double jaw = max(smooth(0.56, 0.94, fabs(u)), smooth(0.18, 0.62, v)) * (1 - smooth(0.95, 1.25, hypot(u, v)));
		if (jaw > 0) { const double s = 1 / max(0.88, 1 - 0.16 * jaw * relief * clampd(-u * c.sy, -0.45, 0.45)); u2 *= s; v2 *= 1 + 0.14 * (s - 1); }
	}
	u2 += R.drift[0] * c.sy; v2 -= R.drift[1] * c.sp;
	const double dx = A.cx + u2 * A.rx - A.cx, dy = A.cy + v2 * A.ry - A.neckY; return { A.cx + dx * c.cr - dy * c.sr, A.neckY + dx * c.sr + dy * c.cr };
}
double Puppet::fbWaist(double y) const { return smooth(fb->hy + FB_WAIST * fb->fw, fb->hy - FB_WAIST * fb->fw, y); }
double Puppet::fbAnkle(double y) const { return smooth(fb->ankleY - FB_ANKLE_BAND0 * fb->fw, fb->ankleY - FB_ANKLE_BAND1 * fb->fw, y); }
const Puppet::FbPose& Puppet::fbPose() const {
	FbPose& v = pv; if (v.roll == bodyRoll && v.yaw == bodyYaw && v.cr == crouch && v.dp == dip && v.mx == moveX && v.hs == fbm.hs && v.tilt == fbm.tilt) return v;
	const double lean = bodyRoll * FB_GAIN * PI / 180, lim = FB_CAM_SWAY * PI / 180, cam = lim * std::tanh(std::atan2(moveX * fb->uw, max(1.0, fb->ankleY - m.anchors.neckY)) / lim);
	v.roll = bodyRoll; v.yaw = bodyYaw; v.cr = crouch; v.dp = dip; v.mx = moveX; v.hs = fbm.hs; v.tilt = fbm.tilt;
	v.aw = lean * (1 - FB_ANKLE) - FB_SHOULDER_ANSWER * fbm.tilt + bodyYaw / 30 * 0.042 * fx.waist; v.aa = lean * FB_ANKLE + cam;
	v.cw = cos(v.aw); v.sw = sin(v.aw); v.ca = cos(v.aa); v.sa = sin(v.aa); v.x = fbm.hs; v.y = -crouch * fb->uh; v.dip = -dip * fb->uh; return v;
}
Vec2 Puppet::upperOffset(double x, double y, double t, double w, const FbPose& v) const {
	const Anchors& A = m.anchors; const double br = params.breath * tuning.breath * m.rig.breath * m.rig.bodyBreath, yaw = bodyYaw / 30 * FB_GAIN, bw = 1.4 * fb->fw, u = clampd((x - A.cx) / bw, -1.6, 1.6);
	double dx = (x - A.cx) * 0.01 * br * t, dy = -br * 0.024 * A.ry * pow(t, 1.3);
	if (fx.twist > 0 && yaw != 0 && t > 0) { const Vec2 q = fullBodyTorsoTwist(u, t, yaw, bw, A.ry, fx.twist); dx += q[0]; dy += q[1]; }
	else dx += yaw * bw * 0.16 * pow(t, 1.2) * (1 - 0.18 * u * u) + yaw * (x - A.cx) * -0.04 * sign(u) * t;
	if (v.aw != 0 && w > 0) { const double rx = x - fb->hx, ry = y - fb->hy; dx += (rx * (v.cw - 1) - ry * v.sw) * w; dy += (rx * v.sw + ry * (v.cw - 1)) * w; }
	return { dx, dy };
}
Vec2 Puppet::bodyOffset(double x, double y, bool bust) const {
	const Anchors& A = m.anchors; const double br = params.breath * tuning.breath * m.rig.breath * m.rig.bodyBreath; Vec2 o;
	auto chest = [&] { if (!A.chest || !bust) return; const Box& C = *A.chest; const double ux = (x - C[0]) / C[2], uy = (y - C[1]) / C[3], w = 1 - smooth(0.2, 1.15, std::sqrt(ux * ux + uy * uy)); if (w > 0) o[1] -= br * 0.012 * A.ry * w * 0.4; };
	if (fb) {
		const double t = smooth(fb->hy, A.neckY, y), w = fbWaist(y); const FbPose& v = fbPose(); o = upperOffset(x, y, t, w, v); chest();
		if (v.x != 0 || v.y != 0) { const double wl = clamp01((fb->ankleY - y) / (fb->ankleY - fb->hy)); o[0] += v.x * wl; o[1] += v.y * wl; }
		if (v.dip != 0) o[1] += v.dip * w;
		if (fbParts) partsOffset(x, y, o);
		if (v.aa != 0) { const double wa = fbAnkle(y); if (wa > 0) { const double X = x + o[0] - fb->ax, Y = y + o[1] - fb->ay, top = fb->ankleY - FB_ANKLE_BAND1 * fb->fw, wl = clamp01((top - y) / max(1.0, top - fb->hy)); o[0] += (X * (v.ca - 1) - Y * v.sa) * wa; o[1] += (X * v.sa * wl + Y * (v.ca - 1)) * wa; } }
		return o;
	}
	const double t = smooth(A.bottomY, A.neckY, y), yaw = bodyYaw / 30, bw = 1.4 * (A.face[2] - A.face[0]), u = clampd((x - A.cx) / bw, -1.6, 1.6);
	o = { (x - A.cx) * 0.01 * br * t, -br * 0.024 * A.ry * pow(t, 1.3) };
	o[0] += yaw * bw * 0.16 * pow(t, 1.2) * (1 - 0.18 * u * u) + yaw * (x - A.cx) * (-0.04 - 0.055 * fx.twist) * sign(u) * t;
	if (fx.twist > 0 && yaw != 0) o[1] += shoulderTwistDy(u, t, yaw, A.ry, fx.twist);
	const double a = bodyRoll * PI / 180 * t;
	if (a != 0) { const double rx = x - A.cx, ry = y - (A.bottomY + 0.4 * (A.bottomY - A.neckY)), c = cos(a), s = sin(a); o[0] += rx * (c - 1) - ry * s; o[1] += rx * s + ry * (c - 1); }
	chest(); return o;
}
void Puppet::partsOffset(double x, double y, Vec2& o) const {
	const BodyAnchors& B = *m.anchors.body; const double fw = fb->fw;
	if (fbm.tilt != 0) o[1] += fbm.tanTilt * (x - fb->hx) * (y < fb->hy ? smooth(fb->hy - 1.3 * fw, fb->hy - 0.2 * fw, y) : clamp01((fb->ankleY - y) / max(1.0, fb->ankleY - fb->hy)));
	if (fx.hem > 0) { if (fbHemMode != Hem::None) fullBodyHemWave(x, y, *fb, B, fbm.hem, fbm.hemV, fbm.breath, bodyYaw, time_, physicsScale, fx.hem, o.data(), fbHemMode == Hem::Split, fbSkirtTop ? &*fbSkirtTop : nullptr); return; }
	const double top = fb->hy - 0.4 * fw; if (!B.hemY || !(y > top)) return;
	const double hem = *B.hemY, g = y <= hem ? pow(clamp01((y - top) / max(1.0, hem - top)), 1.6) : 1 - smooth(hem, hem + 0.45 * fw, y);
	if (g > 0) o[0] += (fbm.hem + (x - (B.hemX ? ((*B.hemX)[0] + (*B.hemX)[1]) / 2 : fb->hx)) * 0.012 * fbm.breath) * g;
}
void Puppet::skinOffset(const Skin& S, size_t i, double o[2]) const {
	o[0] = o[1] = 0; if (S.sum[i] < 1e-4) return;
	for (int b = 0; b < S.B; b++) {
		const size_t j = i * S.B + b; const ChainRun& C = chainRuns[S.c[j]]; const int k = S.seg[j]; if (!C.moving) continue;
		const double t = clamp01(S.t[j]), e = S.t[j] < 0 ? 0 : 1; auto mix = [t, e](double a, double c) { return (a + (c - a) * t) * e; };
		const double be = mix(C.beta[k], C.beta[k + 1]), c = cos(be), s = sin(be), ux = S.ux[j], uy = S.uy[j];
		const double lx = mix(C.disp[2 * k], C.disp[2 * k + 2]) + ux * c - uy * s - ux, ly = mix(C.disp[2 * k + 1], C.disp[2 * k + 3]) + ux * s + uy * c - uy, cr = cos(C.rho), sr = sin(C.rho);
		o[0] += S.w[j] * (lx * cr - ly * sr); o[1] += S.w[j] * (lx * sr + ly * cr);
	}
}
void Puppet::chainRoot(const ChainDef& d, const Vec2& nb, double o[3]) const {
	const double rx = d.points[0][0], ry = d.points[0][1];
	if (d.toBody) { const Vec2 b = bodyOffset(rx, ry); o[0] = rx + b[0]; o[1] = ry + b[1]; if (fb) { const FbPose& v = fbPose(); o[2] = v.aw * fbWaist(ry) + v.aa * fbAnkle(ry); } else o[2] = bodyRoll * PI / 180 * smooth(m.anchors.bottomY, m.anchors.neckY, ry); }
	else { const Vec2 h = headXform(rx, ry, d.depth); o[0] = h[0] + nb[0]; o[1] = h[1] + nb[1]; o[2] = params.angleZ * PI / 180 * m.rig.roll * tuning.turn; }
}

// ================================================================ 表情の重み
double Puppet::exprOf(const std::string& p) const {
	double w = 0; if (p == "smile") w = smileShown; else { auto it = expr.find(p); if (it != expr.end()) w = it->second; }
	for (const ReactFace& f : reactFaces) if (f.id == p && f.shown > w) w = f.shown; return w;
}
double Puppet::moodAlpha(const LayerDef& d) const {
	if (!d.show && !d.hide && d.toggle.empty() && !d.toggleShow) return 1;
	auto sum = [&](const Weights& w, bool skip) { double a = 0; int n = 0; for (const auto& e : w) if (!skip || e.first != "x_toggle") { n++; a += e.second * exprOf(e.first); } return n || !skip ? clamp01(a) : 1.0; };
	const bool inv = !d.toggle.empty() && d.toggle[0] == '!'; double a = 1; if (!d.toggle.empty()) { a = toggles.alpha(inv ? d.toggle.substr(1) : d.toggle); if (inv) a = 1 - a; }
	if (d.show) a *= sum(*d.show, !d.toggle.empty()); if (d.toggleShow) a *= sum(*d.toggleShow, false); if (d.hide) a *= 1 - sum(*d.hide, false); return a;
}
double Puppet::blushOf(const LayerDef& d) const { double a = 0; if (d.blush) for (const auto& e : *d.blush) a += e.second * exprOf(e.first); return a; }
bool Puppet::shown(const Layer& L) const {
	const LayerDef& d = L.def; if (hidden.count(d.id) || moodAlpha(d) <= 0.01) return false;
	if (d.role == "expr") { const double a = exprAlpha(d); return max(a, eyesAlpha(L, a)) > 0.01; }
	if (d.role == "expr_brows") return exprAlpha(d) > 0.01;
	if (d.roleStarts("lid_")) return 1 - smooth(0.05, 0.35, drawnOpen(d.role == "lid_L" ? params.eyeLOpen : params.eyeROpen)) > 0.01;
	return d.role != "blush" || blushOf(d) > 0.01;
}

// ================================================================ 1 フレーム
void Puppet::stepBody(double dt) {
	const double k = min(1.0, dt * 5), ty = params.bodyX + params.angleX * m.rig.bodyYaw * tuning.turn, tr = params.bodyZ + params.angleZ * m.rig.bodyRoll * tuning.turn;
	bodyYaw += (ty - bodyYaw) * k; bodyRoll += (tr - bodyRoll) * k;
}
void Puppet::stepPhysics(double dt) {
	const Anchors& A = m.anchors; const Rig& R = m.rig; const Params& P = params; const Vec2 ht = headXform(A.cx, A.hairRootY, 0); const double inv = 1 / max(dt, 1e-4), vx = (ht[0] - lastHead[0]) * inv, vy = (ht[1] - lastHead[1]) * inv; lastHead = ht;
	auto& dv = drive;
	if (R.hairDrive) {
		const Vec2 fp = headXform(A.cx, A.cy, 0); if (!dv.started) { dv.x = fp[0]; dv.y = fp[1]; dv.vx = dv.vy = dv.ax = dv.ay = 0; dv.started = true; }
		const double ks = min(1.0, dt * 25), sx = dv.vx + ((fp[0] - dv.x) * inv - dv.vx) * ks, sy = dv.vy + ((fp[1] - dv.y) * inv - dv.vy) * ks;
		dv.ax += ((sx - dv.vx) * inv - dv.ax) * ks; dv.ay += ((sy - dv.vy) * inv - dv.ay) * ks; dv.x = fp[0]; dv.y = fp[1]; dv.vx = sx; dv.vy = sy;
	}
	const double lim = A.ry * R.hairLimit;
	auto run = [&](SpringPair& c, const Spring5& k, int kind) {
		const double s = physicsScale * (kind == 1 ? tuning.back() : tuning.front());
		const double wind = (kind == 2 ? sin(time_ * 1.5 + 0.7) * 1.2 : kind == 0 ? sin(time_ * 1.9) * 0.6 : sin(time_ * 1.15) * 1.8) * s * R.wind, d = R.hairDrive ? (*R.hairDrive)[kind] : 0;
		stepSpring2(c, dt, k[0], k[1], k[2], k[3], k[4], CHAIN_THROW, vx, vy, dv.ax, dv.ay, d, wind, -P.angleZ * 0.2 * s, s, lim);
	};
	run(chainFront, R.hairFront, 0); run(chainBack, R.hairBack, 1); if (R.hairSide) run(chainSide, *R.hairSide, 2);
	stepHairField(hairField, dt, time_, P, tuning, R, R.wind, lim, physicsScale, fx.hairWave, vx, vy, dv.ax, dv.ay, !!fb);
	Params E = P; E.eyeLOpen = drawnOpen(P.eyeLOpen); E.eyeROpen = drawnOpen(P.eyeROpen);
	stepEyeJelly(jelly, dt, E, max(40.0, A.face[2] - A.face[0]), vx, vy, physicsScale, fx.jelly);
	sway.step(0.5 * ht[0] + 0.5 * (A.cx + bodyOffset(A.cx, A.neckY)[0]), dt, physicsScale * tuning.back() * tuning.sway(), A.face[2] - A.face[0]);
}
void Puppet::stepChains(double dt) {
	if (chainRuns.empty() || !(dt > 0)) return;
	const Vec2 nb = bodyOffset(m.anchors.cx, m.anchors.neckY); const double g = physicsScale * tuning.back(); double r[3];
	for (ChainRun& C : chainRuns) {
		const ChainDef& d = C.def; auto &R = C.R, &p = C.p, &q = C.q; const int n = C.m; chainRoot(d, nb, r);
		if (!C.started) { C.W = { r[0], r[1] }; C.V = C.acc = {}; C.started = true; }
		const Vec2 v{ (r[0] - C.W[0]) / dt, (r[1] - C.W[1]) / dt }; const double ks = min(1.0, dt * 30);
		for (int k = 0; k < 2; k++) C.acc[k] += ((v[k] - C.V[k]) / dt - C.acc[k]) * ks; C.W = { r[0], r[1] }; C.V = v; C.rho = r[2];
		const double cr = cos(-C.rho), sr = sin(-C.rho), lax = C.acc[0] * cr - C.acc[1] * sr, lay = C.acc[0] * sr + C.acc[1] * cr; double bias = 0; for (const auto& e : d.bias) bias += e.second * exprOf(e.first);
		const double turn = -C.rho * d.hang + bias * PI / 180, ct = cos(turn), st = sin(turn), wt = 2 * PI * d.freq.value_or(0.5) * time_ + C.phase;
		const double wind = d.wind * g * m.rig.wind * (sin(wt) + 0.4 * sin(1.7 * wt + 2 * C.phase)), damp = max(0.0, 1 - d.damp * dt), lim = d.limit.value_or(INF);
		for (int j = 1; j < n; j++) {
			const double s = C.s[j], k = d.k[0] + (d.k[1] - d.k[0]) * s, tx = (double)R[2 * j] - R[0], ty = (double)R[2 * j + 1] - R[1], gx = R[0] + tx * ct - ty * st + wind * s, gy = R[1] + tx * st + ty * ct;
			const double px = p[2 * j], py = p[2 * j + 1], fx_ = k * (gx - px) - d.drive * g * lax, fy = k * (gy - py) - d.drive * g * lay, nx = px + (px - q[2 * j]) * damp + fx_ * dt * dt, ny = py + (py - q[2 * j + 1]) * damp + fy * dt * dt;
			q[2 * j] = (float)px; q[2 * j + 1] = (float)py; p[2 * j] = (float)nx; p[2 * j + 1] = (float)ny;
		}
		for (int j = 1; j < n; j++) {
			const double dx = (double)p[2 * j] - p[2 * j - 2], dy = (double)p[2 * j + 1] - p[2 * j - 1], h = hypot(dx, dy), l = h != 0 ? h : 1; p[2 * j] = (float)(p[2 * j - 2] + dx / l * C.len[j]); p[2 * j + 1] = (float)(p[2 * j - 1] + dy / l * C.len[j]);
			const double ex = (double)p[2 * j] - R[2 * j], ey = (double)p[2 * j + 1] - R[2 * j + 1], e = hypot(ex, ey); if (e > lim) { p[2 * j] = (float)(R[2 * j] + ex * lim / e); p[2 * j + 1] = (float)(R[2 * j + 1] + ey * lim / e); }
		}
		double mv = 0; for (int j = 0; j < 2 * n; j++) { C.disp[j] = p[j] - R[j]; mv = max(mv, (double)fabs(C.disp[j])); } C.moving = mv > 1e-3;
		std::vector<double> al; for (int k = 0; k < n - 1; k++) { const double rx = (double)R[2 * k + 2] - R[2 * k], ry = (double)R[2 * k + 3] - R[2 * k + 1], cx = (double)p[2 * k + 2] - p[2 * k], cy = (double)p[2 * k + 3] - p[2 * k + 1]; al.push_back(std::atan2(rx * cy - ry * cx, rx * cx + ry * cy)); }
		C.beta[0] = 0; for (int j = 1; j < n - 1; j++) C.beta[j] = (float)(0.5 * (al[j - 1] + al[j])); C.beta[n - 1] = (float)al[n - 2];
	}
}
void Puppet::stepFb(double dt) {
	const FullBody& F = *fb; const double fw = F.fw, k = physicsScale, t = time_, neck = m.anchors.neckY; const FbPose v = fbPose(); const bool split = hasSplitSkirt && fx.hem > 0; const double wave = split ? fx.hem : 0;
	const double slide = bodyYaw / 30 * FB_GAIN * 1.4 * fw * 0.16, lean = sin(v.aw) * (F.hy - neck), idle = FB_HIP_IDLE * fw * (sin(t * 2 * PI / 8.6) * 0.75 + sin(t * 2 * PI / 3.9 + 1.1) * 0.25);
	const double target = k * (FB_HIP_SLIDE * slide - FB_HIP_BACK * lean + fbIdle * idle); fbm.hv += (-FB_HIP_K * (fbm.hs - target) - FB_HIP_C * fbm.hv) * dt; fbm.hs += fbm.hv * dt;
	fbm.tilt = -FB_HIP_TILT * clampd(fbm.hs / (FB_HIP_REACH * fw), -1.2, 1.2); fbm.tanTilt = std::tan(fbm.tilt); if (!m.anchors.body->hemY) return; fbm.breath = sin(t * 1.7) * k;
	const double leg = (F.ankleY - F.hy) * sin(v.aa); double push, wind, lim, K, C, extra = 0;
	if (split) { push = -k * FB_HEM_LAG * (1 + 0.12 * wave) * (fbm.hs + leg * 0.45 + lean * 0.12 * wave + slide * 0.32 * wave); wind = k * FB_HEM_WIND * (1 + 0.10 * wave) * fw * (sin(t * 1.25) + 0.45 * sin(t * 2.7 + 0.6)); lim = FB_HEM_MAX * 0.72 * fw; K = FB_HEM_K * 1.15; C = FB_HEM_C * 1.25; extra = fbm.hv * 0.18 * wave; }
	else { push = -k * FB_HEM_LAG * (fbm.hs + leg * 0.6); wind = k * FB_HEM_WIND * fw * (sin(t * 1.3) + 0.5 * sin(t * 2.9 + 0.6)); lim = FB_HEM_MAX * fw; K = FB_HEM_K; C = FB_HEM_C; }
	fbm.hemV += (-K * (fbm.hem - push - wind) - C * fbm.hemV - extra) * dt; fbm.hem = clampd(fbm.hem + fbm.hemV * dt, -lim, lim);
}
void Puppet::stepMouth(double dt) {
	const double mo = clamp01(params.mouthOpen), v = clampd(params.vowel, -1, 1), h = MOUTH_HYST, t1 = MOUTH_AT0, t2 = MOUTH_AT1; mouthHeld += dt;
	int a = mouthAmp; if (a == 0 && mo > t1 + h) a = mo > t2 + h ? 2 : 1; else if (a == 1 && (mo < t1 - h || mo > t2 + h)) a = mo < t1 - h ? 0 : 2; else if (a == 2 && mo < t2 - h) a = mo < t1 - h ? 0 : 1;
	int s = mouthShape; if (!s || (s < 0 ? v > -VOWEL_OUT : v < VOWEL_OUT)) s = v < -VOWEL_IN ? -1 : v > VOWEL_IN ? 1 : 0;
	const int vis = s < 0 ? visRound : s > 0 ? visWide : -1; int want = a > 0 && vis >= 0 ? vis : a; if (want == 0 && talkLeft > 0 && visShut >= 0) want = visShut;
	if (want == mouthFrame) { mouthAmp = a; mouthShape = s; } else if (mouthHeld >= MOUTH_HOLD) { mouthFrame = want; mouthAmp = a; mouthShape = s; mouthHeld = 0; }
	talkLeft = mouthFrame > 0 && mouthFrame != visShut ? TALK_LATCH : max(0.0, talkLeft - dt);
	for (size_t i = 0; i < mouthW.size(); i++) mouthW[i] += (((int)i == mouthFrame ? 1 : 0) - mouthW[i]) * min(1.0, dt * 28);
}
double Puppet::frameEase(int i, double mo) const { const std::string& k = frameKind[i]; return k == "half" ? smooth(MOUTH_AT0, MOUTH_AT1, mo) : k == "open" ? smooth(MOUTH_AT1, 1, mo) : smooth(MOUTH_AT0, 1, mo); }

void Puppet::stepSoftEars(double dt, double t, double gain) {
	const Vec2 nb = bodyOffset(m.anchors.cx, m.anchors.neckY); const double roll = params.angleZ * PI / 180 * m.rig.roll * tuning.turn;
	for (auto& R : soft->runs) if (R->isEar()) { const Vec2 h = headXform(R->root[0], R->root[1], 0); soft->stepEar(*R, { dt, t, gain, { h[0] + nb[0], h[1] + nb[1] }, roll }); }
	soft->settle();
}
void Puppet::stepShifts(double dt, double t, double cheek, double mass) {
	const double breath = params.breath * tuning.breath * m.rig.breath * m.rig.bodyBreath;
	for (auto& R : soft->runs) { if (R->isEar()) continue; Vec2 w = R->anchor;
		if (R->isMass()) { const Vec2 o = bodyOffset(w[0], w[1], false); const Vec3& h = R->def.head; w[0] += o[0]; w[1] += o[1]; if (!fb) { const Box F = fitBox(Fit::Frame); w[0] += moveX * (F[2] - F[0]); w[1] -= moveY * (F[3] - F[1]); } w[0] += h[0] * params.angleX + h[2] * params.angleZ; w[1] -= h[1] * params.angleY; }
		soft->stepShift(*R, { dt, t, R->isMass() ? mass : cheek, w, 0, params.mouthOpen, breath }); }
}
std::string Puppet::reactionExpression(const std::string& name) const {
	if (name.empty()) return ""; for (const auto& e : m.expressions) if (e.id == name) return name; if (name != "shy") return "";
	auto shy = [](std::string v) { while (!v.empty() && v.back() == ' ') v.pop_back(); while (!v.empty() && v.front() == ' ') v.erase(0, 1); for (char& c : v) if (c >= 'A' && c <= 'Z') c += 32; return v == "shy" || v == "\xe5\xae\xb3\xe7\xbe\x9e" || v == "\xe7\x85\xa7\xe3\x82\x8c"; };
	for (const auto& e : m.expressions) { if (shy(e.label)) return e.id; for (const auto& l : e.labels) if (shy(l.second)) return e.id; } return "";
}
void Puppet::stepReaction(double dt, double cheekGain) {
	reactSmile = 0; if (!soft || !soft->hasCheeks || !(cheekGain > 0)) { reactFaces.clear(); return; }
	const bool held = !!soft->held(); std::string id; double on = 0; auto has = [&](const std::string& e) { for (const auto& x : m.expressions) if (!e.empty() && x.id == e) return true; return false; };
	if (touchReaction) { const TouchReaction& r = *touchReaction; const double dn = soft->touchDownT, up = soft->touchUpT; const bool cancel = soft->touchCancel;
		if (has(r.hold) && !cancel && (held ? time_ - dn : up - dn) >= r.holdAfter) id = r.hold; else if (has(r.many) && pressN >= r.manyFrom) id = r.many; else if (has(r.poke) && pressN >= r.pokeFrom) id = r.poke; else id = !runFace.empty() ? runFace : reactionExpression(r.expression);
		bool other = smileChosen && id != "smile"; for (const auto& e : expr) if (e.first != id && e.second > 0.01) other = true;
		if (!id.empty() && !other && (held || (up >= dn && !cancel && time_ - up < r.tap))) on = clamp01(r.weight) * clamp01(1 - away); }
	if (dt > 0) {
		const bool pick = !id.empty() && on > 0;
		if (pick && (reactFaces.empty() || reactFaces.back().id != id)) { double s = 0; for (size_t i = 0; i < reactFaces.size(); i++) if (reactFaces[i].id == id) { s = reactFaces[i].shown; reactFaces.erase(reactFaces.begin() + i); break; } reactFaces.push_back({ id, s, false }); }
		const double top = pick ? reactFaces.back().shown : 0, now = pick ? (on > top ? min(on, top + dt / REACT_IN) : max(on, top - dt / REACT_OUT)) : 0; std::vector<ReactFace> next;
		for (size_t i = 0; i < reactFaces.size(); i++) { ReactFace f = reactFaces[i]; if (pick && i + 1 == reactFaces.size()) { next.push_back({ f.id, now, false }); continue; } f.going |= !pick || now >= on; if (f.going) f.shown = max(0.0, f.shown - dt / REACT_OUT); if (f.shown > 0) next.push_back(f); }
		reactFaces = std::move(next);
	}
	reactSmile = id == "smile" ? on : 0;
}

void Puppet::update(double dt) {
	if (layers.empty()) return;
	if (!(dt >= 0)) dt = 0;
	time_ += dt; Params& P = params; for (const ParamInfo& i : paramInfos()) if (!std::isfinite(P.*(i.field))) P.*(i.field) = 0;
	smileShown += (P.smile - smileShown) * min(1.0, dt * 7); toggles.step(dt); stepMouth(dt);
	fx = effectsOf(tuning, m.profileId == "mascot", !keys.empty(), physicsScale); lash.trigger(dt, drawnOpen(P.eyeLOpen), drawnOpen(P.eyeROpen), lidCurveActive, fx.lash, physicsScale);
	P.angleX = clampd(P.angleX, -30, 30); P.angleY = clampd(P.angleY, -30, 30); P.angleZ = clampd(P.angleZ, -30, 30);
	const int steps = max(1, (int)std::ceil(dt / (1.0 / 120))); const double sub = dt / steps; fbParts = false;
	const PartsGains g = partsGains(tuning); const bool on = soft && g.on(); if (soft && dt > 0) soft->frame(time_, g.ear); if (soft && !on) soft->reset();
	for (int i = 0; i < steps; i++) { const double t = time_ - dt + (i + 1) * sub; stepBody(sub); stepPhysics(sub); stepChains(sub); if (dt > 0) lash.step(sub); if (on && soft->hasEars) stepSoftEars(sub, t, g.ear); if (fb) stepFb(sub); if (on && soft->hasShifts) stepShifts(sub, t, g.cheek, g.mass); }
	stepReaction(dt, g.cheek);
	const double w = exprOf("smile"); stepSmileEyes(smileEyes, smileEyesOn, w, dt); smileEyesDrawn = smileEyesShown(smileEyesDrawn, smileEyes, w, max(P.smile, reactSmile), dt, smileEyesW); smileEyesW = w;
	deform(&g);
}

void Puppet::deform(const PartsGains* gains) {
	const Params& P = params; const Anchors& A = m.anchors; fbParts = false; const Vec2 neck = bodyOffset(A.cx, A.neckY);
	double up, down; browLimits(A, A.ry * m.rig.brow, up, down); auto lift = [&](double v) { return v > 0 ? min(1.0, v) * up : max(-1.0, v) * down; };
	const bool jellyOn = fx.jelly > 0, shineLive = fx.shine > 0, waveOn = fx.hairWave > 0, sideOn = m.rig.hairSide.has_value(); const TalkCoupling talk = computeTalkCoupling(P, time_, max(40.0, A.face[3] - A.face[1]), physicsScale, fx.talk);
	const double browLift[2] = { lift(P.browLY) + (jellyOn ? max(0.0, jelly[0].lo) * 0.45 * up : 0) + talk.browSpeechLift * up, lift(P.browRY) + (jellyOn ? max(0.0, jelly[1].lo) * 0.45 * up : 0) + talk.browSpeechLift * up };
	const double mo = clamp01(P.mouthOpen); double jawDrop = 0;
	for (size_t i = 0; i < mouthW.size(); i++) if (mouthW[i] > 0 && frameJaw[i] > 0) jawDrop += mouthW[i] * frameJaw[i] * (frameKind[i] == "half" ? 0.6 + 0.4 * frameEase((int)i, mo) : 0.75 + 0.25 * frameEase((int)i, mo));
	const double swayX = kfOff ? 0 : sway.x, sWaveF = physicsScale * tuning.front(), sWaveB = physicsScale * tuning.back();
	auto place = [&](double x, double y, double wh, double dep, double w1, double w2, double f) {
		Vec2 b{}; if (wh < 1) b = bodyOffset(x, y); double X = x + b[0], Y = y + b[1];
		if (wh > 0) { const Vec2 h = headXform(x, y, dep); X = X * (1 - wh) + (h[0] + neck[0]) * wh; Y = Y * (1 - wh) + (h[1] + neck[1]) * wh; }
		if (w1 > 0 || w2 > 0) {
			double h[12]; double sd = 0;
			if (waveOn) { const double u = (x - A.cx) / max(1.0, A.rx); sampleHairLR(hairField, u, time_, fx.hairWave, sWaveF, sWaveB, chainFront, sideOn ? &chainSide : nullptr, chainBack, h); sd = smooth(SIDE_AT0, SIDE_AT1, fabs(u)); }
			else { if (sideOn) sd = smooth(SIDE_AT0, SIDE_AT1, fabs(x - A.cx) / A.rx); int o = 0; for (const SpringPair* c : { &chainFront, &chainSide, &chainBack }) for (int k = 0; k < 2; k++) { h[o++] = (*c)[k].x; h[o++] = (*c)[k].y; } }
			const double ff = f * (1 - sd), fs = f * sd, fb_ = 1 - f; X += (h[0] * ff + h[4] * fs + h[8] * fb_) * w1 + (h[2] * ff + h[6] * fs + h[10] * fb_) * w2; Y += (h[1] * ff + h[5] * fs + h[9] * fb_) * w1 + (h[3] * ff + h[7] * fs + h[11] * fb_) * w2;
		}
		return Vec2{ X, Y };
	};
	std::vector<double> kw; if (!kfOff) for (const KeyRef& k : keys) kw.push_back(k.param == 2 ? 0 : clampd((k.param ? P.angleY : P.angleX) * k.scale / k.value, 0, 2));
	if (!kfPair.empty() && !kw.empty()) { const auto u = kw; for (size_t k = 0; k < u.size(); k++) { const int j = kfPair[k]; if (j < 0 || u[k] <= 0 || u[k] >= 1) continue; const double t = u[k], h = t * t * t - 2 * t * t + t; kw[k] = 3 * t * t - 2 * t * t * t + 0.5 * h + t * t * t - t * t; kw[j] -= 0.5 * h; } }
	const double roll = P.angleZ * PI / 180 * m.rig.roll * tuning.turn, gz = tuning.gaze >= 0 && tuning.gaze < 1 ? tuning.gaze : 1, rc = cos(roll), rs = sin(roll);
	double chinDx = 0; if (m.rig.neckTwist) { const double cy = A.jaw ? A.jaw->chin : A.neckY; chinDx = headXform(A.cx, cy, 0)[0] + neck[0] - (A.cx + bodyOffset(A.cx, cy)[0]); }
	const double fringeB = fringeScale(bangsDepth, tuning.fringe), holdK = tuning.rest(); const PartsGains pg = gains ? *gains : partsGains(tuning); const bool softOn = soft && !kfOff && pg.on() && !soft->still(); if (soft && !kfOff) softRoll = { rc, rs };
	const Vec3* curve = !kfOff && browStyle_.curve ? &*browStyle_.curve : nullptr; const bool splitOn = hasSplitSkirt && fx.hem > 0;
	for (Layer& L : layers) {
		const LayerDef& d = L.def; const bool skirt = d.role == "skirt", body = d.group == Group::Body; fbParts = fb && body; fbHemMode = !fbParts ? Hem::None : splitOn ? (skirt ? Hem::Split : Hem::None) : Hem::Merged; fbSkirtTop.reset(); if (skirt) fbSkirtTop = d.y + 0.08 * d.h;
		if (!kfOff && !shown(L)) continue;
		const double fringeL = d.group == Group::HairFront ? fringeScale(d.depth, tuning.fringe) : 1; const size_t n = L.rest.size() / 2; const int side = sideOf(d.role);
		const bool eye = d.roleStarts("eye_"), iris = d.roleStarts("iris_"), shine = d.roleStarts("shine_"), isEye = eye || iris || shine; const double open = side == 0 ? drawnOpen(P.eyeLOpen) : side == 1 ? drawnOpen(P.eyeROpen) : 1; const EyeJelly* J = jellyOn && side >= 0 ? &jelly[side] : nullptr;
		const double squash = 0.12 + 0.88 * (eye ? drawnOpen(clampd(open - talk.eyeHappySquint * smooth(0.25, 0.75, open), 0, 1.06)) : open); double ix = 0, iy = 0;
		if (d.range && (iris || (shine && (shineLive || !chainRuns.empty())))) { ix = P.eyeBallX * (*d.range)[0] * gz + (J ? iris ? J->ix : J->sx : 0); iy = -P.eyeBallY * (*d.range)[1] * gz + (J ? iris ? J->iy : J->sy : 0); }
		double nx = ix, nk = 0; if (ix != 0 && side >= 0 && nasal[side]) { const Nasal& z = *nasal[side]; if (ix * z.sign > z.room) { const double far_ = min(ix * z.sign, z.room + (1 - NASAL_NARROW) * z.w); nk = -(far_ - z.room) / z.w; nx = z.sign * z.room - nk * z.inner; } }
		auto travels = [](const LayerDef& e) { return e.range && ((*e.range)[0] > 0 || (*e.range)[1] > 0); }; const Layer* sib = shine && L.irisRef >= 0 ? &layers[L.irisRef] : nullptr;
		auto dropOf = [&](const Layer& e) { return IRIS_DROP * (1 - squash) * ((e.pivY.empty() ? (*e.def.pivot)[1] : e.pivC) - (e.def.y + e.def.h / 2)); };
		const bool lidIris = iris && d.pivot && travels(d), lidShine = shine && shineLive && d.pivot && sib && sib->def.pivot && travels(sib->def); if (lidIris) iy += dropOf(L); else if (lidShine) iy += dropOf(*sib);
		const double jSq = iris && J && travels(d) ? J->sq : 0; if (iris) L.soft = min(1.0, hypot(ix, iy) + fabs(jSq) * 12 + (lidIris ? (1 - squash) * d.h / 2 : 0)); else if (sib && shineLive) L.soft = max(sib->soft, J ? min(1.0, hypot(J->sx, J->sy)) : 0);
		const double lashOff = kfOff || !eye ? 0 : !L.pivY.empty() ? (side == 0 ? lash.l : side == 1 ? lash.r : 0) : J ? 0.88 * J->lo * smooth(0.15, 0.55, open) : 0;
		double tw = 1; if (shine) { const double t = time_ + (side == 1 ? 1.3 : 0); if (shineLive ? time_ > 0 : !chainRuns.empty()) tw = twinkle(t); if (J) tw *= 1 + J->sp; }
		const double tcx = d.x + d.w / 2, tcy = d.y + d.h / 2, irEmo = iris && travels(d) ? talk.irisEmotionScale : 1, irSx = (1 - 0.55 * jSq) * irEmo, irSy = (1 + jSq) * irEmo; const bool cheekOn = d.id == "face" && talk.cheekLiftPx > 0; const double glasses = d.id == "glasses" || d.role == "glasses" ? fx.relief : 0;
		Vec2 hang{}; if (d.rigid) { hang = headXform((*d.rigid)[0], (*d.rigid)[1], d.depth); hang[0] += neck[0]; hang[1] += neck[1]; }   // 1 点で吊る層: 根元ごと首の傾きだけ回す
		for (size_t i = 0; i < n; i++) {
			double x = L.rest[2 * i], y = L.rest[2 * i + 1]; if (tw != 1) { x = tcx + (x - tcx) * tw; y = tcy + (y - tcy) * tw; } if (jSq != 0 || irEmo != 1) { x = tcx + (x - tcx) * irSx; y = tcy + (y - tcy) * irSy; }
			if (cheekOn) { const double cu = (fabs((x - A.cx) / max(1.0, A.rx)) - 0.50) / 0.28, cv = ((y - A.cy) / max(1.0, A.ry) - 0.26) / 0.22, cw = std::exp(-(cu * cu + cv * cv)); if (cw > 0.01) y -= talk.cheekLiftPx * cw; }
			if (isEye && d.pivot) { const double py = L.pivY.empty() ? (*d.pivot)[1] : L.pivY[i]; x += nx + nk * L.rest[2 * i]; y += iy; if (!(lidIris || lidShine) || y > py) y = py + (y - py) * (lashOff != 0 && y < py ? squash + lashOff : squash); }
			if (L.browSide[i] >= 0) { double v = browLift[L.browSide[i] & 1]; if (curve) v += browCurveDelta(L.browU[i], *curve, up, down); y -= sign(v) * min(fabs(v), (double)L.browCap[i]) * L.wBrow[i]; }
			if (jawDrop > 0 && L.wJaw[i] > 0) y += jawDrop * L.wJaw[i];
			const double wh = !L.wHold.empty() && holdK > 0 ? L.wHead[i] * (1 - holdK * L.wHold[i]) : L.wHead[i]; double so[2]; Vec2 pt; if (d.rigid) { const double vx = x - (*d.rigid)[0], vy = y - (*d.rigid)[1]; pt = { hang[0] + vx * rc - vy * rs, hang[1] + vx * rs + vy * rc }; }
			else { pt = place(x, y, wh, (fringeL == 1 ? L.dep[i] : L.dep[i] * fringeL) + (glasses > 0 ? glassesReliefZ((x - A.cx) / max(1.0, A.rx), glasses) : 0), L.wPhys1[i], L.wPhys2[i], L.wFront[i]); if (swayX != 0 && L.wSway[i] > 0) pt[0] += swayX * L.wSway[i]; }
			if (L.skin) { skinOffset(*L.skin, i, so); pt[0] += so[0]; pt[1] += so[1]; }
			double X = pt[0], Y = pt[1]; if (!L.wTwist.empty() && L.wTwist[i] > 0) X += chinDx * L.wTwist[i];
			if (!L.wNeck.empty() && L.wNeck[i] > 0) { const double a = roll * L.wNeck[i], c = cos(a), s = sin(a), cx = A.cx + neck[0], cy = A.neckY + neck[1], dx = X - cx, dy = Y - cy; X = cx + dx * c - dy * s; Y = cy + dx * s + dy * c; }
			const double c = L.fol.empty() ? 0 : L.fol[i], cB = L.folB.empty() ? 0 : L.folB[i];
			if (c > 0 || cB > 0) { const float* al = &L.alt[5 * i]; const double X0 = X, Y0 = Y; Vec2 q = place(x, y, al[1], fringeB == 1 ? al[0] : al[0] * fringeB, al[2], al[3], al[4]); if (L.altSkin) { skinOffset(*L.altSkin, i, so); q[0] += so[0]; q[1] += so[1]; } X += (q[0] - X0) * c; Y += (q[1] - Y0) * c; if (!L.outB.empty()) { L.outB[2 * i] = (float)(X0 + (q[0] - X0) * cB); L.outB[2 * i + 1] = (float)(Y0 + (q[1] - Y0) * cB); } }
			else if (!L.outB.empty()) { L.outB[2 * i] = (float)X; L.outB[2 * i + 1] = (float)Y; }
			if (!kw.empty()) { double dx = 0, dy = 0; for (size_t k = 0; k < kw.size(); k++) if (kw[k] != 0 && !L.kf[k].empty()) { dx += kw[k] * L.kf[k][2 * i]; dy += kw[k] * L.kf[k][2 * i + 1]; }
				if (dx != 0 || dy != 0) { const double a = roll * wh, ca = cos(a), sa = sin(a), ox = dx * ca - dy * sa, oy = dx * sa + dy * ca; X += ox; Y += oy; if (!L.outB.empty()) { L.outB[2 * i] += (float)ox; L.outB[2 * i + 1] += (float)oy; } } }
			L.out[2 * i] = (float)X; L.out[2 * i + 1] = (float)Y;
		}
		if (softOn) for (const InPart& s : L.inParts) moveVertices(*soft->runs[s.k], s.i, s.d, L.out, L.outB.empty() ? nullptr : &L.outB, rc, rs);
	}
}

} // namespace livliv
