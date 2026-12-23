// Puppet の描画部: 層を順に «メッシュ + 画像 + 合成 + ステンシル» の列へ並べる。触れたときの処理と座標の変換もここ
#include "Puppet.h"

namespace livliv {
using std::min; using std::max; using std::fabs; using std::exp; using std::sin; using std::cos; using std::pow; using std::hypot;
namespace {
constexpr uint32_t FACE_REF = 251;
constexpr int SOFT_LEVELS = 8;          // 白目のぼけた縁を何段で表すか
constexpr double SHADOW_K[3] = { 0.48, 0.76, 0.68 }, TURN_K[3] = { 0.42, 0.72, 0.66 }, LID_K[3] = { 0.52, 0.64, 0.44 };
uint8_t byteOf(double v) { return (uint8_t)clampd(jsRound(v * 255), 0, 255); }
uint32_t grey(double a) { const uint32_t v = byteOf(a); return v | v << 8 | v << 16 | v << 24; }     // α を掛けた白
uint32_t alphaOnly(double a) { return 0x00ffffffu | (uint32_t)byteOf(a) << 24; }
uint32_t rgbOnly(double a) { const uint32_t v = byteOf(a); return v | v << 8 | v << 16; }
}

uint32_t Puppet::pushMesh(DrawList& o, const Layer& L, const std::vector<float>& v, uint32_t color, uint32_t& count) const {
	const uint32_t base = (uint32_t)(o.positions.size() / 2), first = (uint32_t)o.indices.size();
	o.positions.insert(o.positions.end(), v.begin(), v.end()); o.texCoords.insert(o.texCoords.end(), L.uv.begin(), L.uv.end());
	o.colors.insert(o.colors.end(), v.size() / 2, color);
	for (uint32_t t : L.tri) o.indices.push_back(base + t);
	count = (uint32_t)L.tri.size(); return first;
}
void Puppet::emit(DrawList& o, const Layer& L, int tex, double alpha, const std::vector<float>* verts, Stencil st, uint32_t ref, float cut, const double* absorb) const {
	if (tex < 0 || L.tri.empty()) return;
	DrawItem it; it.texture = tex; it.stencil = st; it.ref = ref; it.cut = cut;
	if (absorb) { it.blend = Blend::Multiply; for (int k = 0; k < 3; k++) it.absorb[k] = (float)absorb[k]; }
	it.firstIndex = pushMesh(o, L, verts ? *verts : L.out, st == Stencil::Write ? 0xffffffffu : absorb ? alphaOnly(alpha) : grey(alpha), it.indexCount);
	o.items.push_back(it);
}
// 場所で濃さが変わる重ね塗り。f(x, y, u, v) が濃さ。三角形を sub 等分して頂点の色にする
template<class F> void Puppet::emitShaded(DrawList& o, const Layer& L, int tex, Blend blend, const double* absorb, int sub, F&& f) const {
	if (tex < 0) return;
	DrawItem it; it.texture = tex; it.blend = blend; it.firstIndex = (uint32_t)o.indices.size(); if (absorb) for (int k = 0; k < 3; k++) it.absorb[k] = (float)absorb[k];
	auto color = [&](double a) { return blend == Blend::Multiply ? alphaOnly(a) : blend == Blend::Add ? rgbOnly(a) : grey(a); };
	std::vector<double> at(L.out.size() / 2); for (size_t i = 0; i < at.size(); i++) at[i] = f(L.out[2 * i], L.out[2 * i + 1], L.uv[2 * i], L.uv[2 * i + 1]);
	auto push = [&](double x, double y, double u, double v, double a) { o.positions.push_back((float)x); o.positions.push_back((float)y); o.texCoords.push_back((float)u); o.texCoords.push_back((float)v); o.colors.push_back(color(a)); };
	for (size_t t = 0; t < L.tri.size(); t += 3) {
		const uint32_t* q = &L.tri[t]; double p[3][4]; for (int k = 0; k < 3; k++) { p[k][0] = L.out[2 * q[k]]; p[k][1] = L.out[2 * q[k] + 1]; p[k][2] = L.uv[2 * q[k]]; p[k][3] = L.uv[2 * q[k] + 1]; }
		auto mix = [&](double b, double c, int k) { return p[0][k] + (p[1][k] - p[0][k]) * b + (p[2][k] - p[0][k]) * c; };
		int n = sub;
		if (n > 1) {   // 三角形の中で変わらないところは分けない
			const double a0 = at[q[0]], m[4] = { f(mix(1 / 3., 1 / 3., 0), mix(1 / 3., 1 / 3., 1), mix(1 / 3., 1 / 3., 2), mix(1 / 3., 1 / 3., 3)), f(mix(.5, 0, 0), mix(.5, 0, 1), mix(.5, 0, 2), mix(.5, 0, 3)), f(mix(0, .5, 0), mix(0, .5, 1), mix(0, .5, 2), mix(0, .5, 3)), f(mix(.5, .5, 0), mix(.5, .5, 1), mix(.5, .5, 2), mix(.5, .5, 3)) };
			double d = max(fabs(at[q[1]] - a0), fabs(at[q[2]] - a0)); for (double v : m) d = max(d, fabs(v - a0)); if (d < 0.002) n = 1;
		}
		if (n == 1 && at[q[0]] < 0.002 && at[q[1]] < 0.002 && at[q[2]] < 0.002) continue;
		const uint32_t base = (uint32_t)(o.positions.size() / 2);
		if (n == 1) { for (int k = 0; k < 3; k++) push(p[k][0], p[k][1], p[k][2], p[k][3], at[q[k]]); o.indices.insert(o.indices.end(), { base, base + 1, base + 2 }); continue; }
		for (int r = 0; r <= n; r++) for (int c = 0; c <= n - r; c++) { const double b = (double)c / n, e = (double)r / n, x = mix(b, e, 0), y = mix(b, e, 1), u = mix(b, e, 2), v = mix(b, e, 3); push(x, y, u, v, f(x, y, u, v)); }
		uint32_t row = base;
		for (int r = 0; r < n; r++) { const uint32_t w = n - r + 1, next = row + w; for (uint32_t c = 0; c + 1 < w; c++) { o.indices.insert(o.indices.end(), { row + c, row + c + 1, next + c }); if (c + 2 < w) o.indices.insert(o.indices.end(), { row + c + 1, next + c + 1, next + c }); } row = next; }
	}
	it.indexCount = (uint32_t)o.indices.size() - it.firstIndex; if (it.indexCount) o.items.push_back(it);
}

void Puppet::setMove(double x, double s, double talkHop, double actY, double camY, double aS) {
	moveX = x; moveS = s; actS = aS;
	if (!fb) { moveY = talkHop + actY + camY; crouch = dip = 0; return; }
	moveY = max(0.0, actY); crouch = min(0.0, actY) + max(-CROUCH_CAM, min(0.0, camY)); dip = min(0.0, talkHop);
}
// 自動の動きを «合わせる枠» の中での拡大と移動に直す
Puppet::Mover Puppet::mover() const {
	const Box F = fitBox(m.anchors.frame ? Fit::Frame : Fit::Whole), W{ 0, 0, m.canvasW, m.canvasH }; const Box& B = fb ? W : F; const double h = F[3] - F[1], cy = (B[1] + B[3]) / 2, cx = (B[0] + B[2]) / 2;
	auto place = [&](double s) {
		double ty = cy - cy * s - moveY * h;
		if (cutBottom) ty += max(0.0, m.canvasH - (m.canvasH * s + ty));      // 切れた下の辺を枠の中へ見せない
		if (fb) ty = fb->groundY * (1 - s) - moveY * h;                        // 足元を中心に拡大する
		return ty;
	};
	double s = moveS > 0 ? moveS : 1, ty = place(s);
	if (actS > 1) {   // 近づく動きで頭の上が切れないようにする
		const double top = m.anchors.topY, k0 = s / actS, t0 = top * k0 + place(k0), edge = B[1], lim = min(t0, edge + TOP_ROOM * (B[3] - B[1]));
		if (t0 > edge && top * s + ty < lim) {
			if (fb) { double lo = k0, hi = s; for (int i = 0; i < 20; i++) { const double q = (lo + hi) / 2; if (top * q + place(q) < lim) hi = q; else lo = q; } s = lo; ty = place(s); }
			else ty += lim - (top * s + ty);
		}
	}
	return { s, cx - cx * s + (fb ? 0 : moveX * (F[2] - F[0])), ty };
}
Vec2 Puppet::toView(const Vec2& p) const { const Mover v = mover(); return { p[0] * v.s + v.tx, p[1] * v.s + v.ty }; }
Vec2 Puppet::fromView(const Vec2& p) const { const Mover v = mover(); return { (p[0] - v.tx) / v.s, (p[1] - v.ty) / v.s }; }
Box Puppet::fitBox(Fit fit) const {
	const Box whole{ 0, 0, m.canvasW, m.canvasH }; if (!m.anchors.frame || fit == Fit::Whole) return whole;
	const Box& F = *m.anchors.frame; if (fit == Fit::Frame || !fb) return F;
	const double y0 = F[1], y1 = min(m.canvasH, fb->kneeY + 0.18 * (fb->ankleY - fb->kneeY)); if (!(y1 - y0 > F[3] - F[1])) return F;
	const double cx = (F[0] + F[2]) / 2, w = (y1 - y0) * (F[2] - F[0]) / (F[3] - F[1]); return { cx - w / 2, y0, cx + w / 2, y1 };
}

void Puppet::draw(DrawList& o) {
	o.clear(); const Mover mv = mover(); o.s = mv.s; o.tx = mv.tx; o.ty = mv.ty; if (layers.empty()) return;
	const Params& P = params; const Anchors& A = m.anchors; int lastExpr = -1, lastBrow = -1;
	for (size_t i = 0; i < layers.size(); i++) { const LayerDef& d = layers[i].def; if (talkLeft > 0 && d.role == "expr") lastExpr = (int)i; if (d.id == "brows" || d.role == "expr_brows") lastBrow = (int)i; }
	auto drawMouth = [&](const Layer& L, double a) {
		const double mo = clamp01(P.mouthOpen); const int f = min(mouthFrame, (int)L.frames.size() - 1); if (f <= 0 || f == visShut) { emit(o, L, L.frames[max(f, 0)], a); return; }
		const double py = L.def.pivot ? (*L.def.pivot)[1] : L.def.y, k = frameKind[f] == "half" ? 0.88 + 0.12 * frameEase(f, mo) : 0.9 + 0.1 * frameEase(f, mo); std::vector<float> v = L.out;
		for (size_t i = 1; i < v.size(); i += 2) v[i] = (float)(v[i] + (L.rest[i] - py) * (k - 1) * (1 - (double)L.wJaw[i >> 1])); emit(o, L, L.frames[f], a, &v);
	};
	const Layer* deferred = nullptr; double deferredA = 0; bool newBrows = lastBrow < 0;
	auto drawNewBrows = [&] { newBrows = true; for (const Layer& E : layers) if (E.browTex >= 0 && E.def.role == "expr" && !hidden.count(E.def.id)) { const double a = exprAlpha(E.def) * moodAlpha(E.def); if (a > 0.01) emit(o, E, E.browTex, a, E.outB.empty() ? nullptr : &E.outB); } };
	const double bs = fx.shadow, gs = fx.shading; const bool shadowOn = bs > 0 && bangs >= 0 && layers[bangs].def.depth > 0, glossOn = gs > 0; bool faceStencil = false; uint32_t ref = 0;
	const Vec2 nb = bodyOffset(A.cx, A.neckY), hp = headXform(A.cx, A.cy, 0); const double headX = hp[0] + nb[0], headY = hp[1] + nb[1], ang = P.angleX / 30, angY = P.angleY / 30;
	// 奥へ回った側の陰
	auto far_ = [&](const Layer& L, double x0, double y0, double span, double dir, double amount) { const double q = max(1.0, span); emitShaded(o, L, L.tex, Blend::Multiply, TURN_K, 1, [&](double x, double y, double, double) { return smooth(0.18, 1.05, (x - x0) / q * dir) * (1 - smooth(0.20, 1.30, fabs((y - y0) / q))) * amount; }); };
	for (Layer& L : layers) L.softLevels = 0;
	for (const Layer& L : layers) if (L.def.roleStarts("iris_") && L.soft > 0 && !L.def.clip.empty()) { const int p = layerIndex(L.def.clip); if (p >= 0) layers[p].softLevels = SOFT_LEVELS; }
	{ DrawItem clear; clear.stencil = Stencil::Write; clear.texture = -1; clear.indexCount = 0; o.items.push_back(clear); }   // 三角形の無い Write = ステンシルを消す

	for (int li = 0; li < (int)layers.size(); li++) {
		Layer& L = layers[li]; const LayerDef& d = L.def; const std::string& role = d.role;
		if (deferred && li > lastExpr) { drawMouth(*deferred, deferredA); deferred = nullptr; }
		if (!newBrows && li > lastBrow) drawNewBrows();
		L.stencilRef = 0; if (hidden.count(d.id)) continue; const double ma = moodAlpha(d); if (ma <= 0.01) continue;
		if (li == bangs && shadowOn && faceStencil) {   // 前髪が顔に落とす影
			const double fh = max(40.0, A.face[3] - A.face[1]), fl = 0.5 * (hairField.frontL[0].x + hairField.frontL[1].x + hairField.frontR[0].x + hairField.frontR[1].x), bx = (chainFront[0].x + chainFront[1].x + fl) * 0.5;
			const double sx = (-ang * 0.032 * fh + bx * 0.36) * bs, sy = (0.025 * fh + angY * 0.020 * fh) * bs; std::vector<float> v(L.out.size());
			for (const auto& t : { Vec2{ 0.48, 0.088 * bs }, Vec2{ 1.0, 0.062 * bs } }) { for (size_t i = 0; i < v.size(); i += 2) { v[i] = (float)(L.out[i] + sx * t[0]); v[i + 1] = (float)(L.out[i + 1] + sy * t[0]); } emit(o, L, L.tex, min(0.18, t[1]), &v, Stencil::Test, FACE_REF, 0, SHADOW_K); }
		}
		if (role == "hole" || role == "edge" || role == "edge_wide") continue;
		if (role == "mouth" && L.frames.size() >= 3) { if (li < lastExpr) { deferred = &L; deferredA = ma; } else drawMouth(L, ma); continue; }
		if (role == "expr") {
			const double a = exprAlpha(d), e = eyesAlpha(L, a); const int tex = talkLeft > 0 && L.talk >= 0 ? L.talk : L.tex;
			if (e == a) { if (a > 0.01) emit(o, L, tex, a * ma); }
			else if (max(a, e) > 0.01) { const double a0 = (a > 0.01 ? a : 0) * ma, z1 = e * ma; const auto& Z = L.eyeZone;
				emitShaded(o, L, tex, Blend::Normal, nullptr, 4, [&](double, double, double u, double v) { double z = 0; for (int k = 0; k < 2; k++) { const double x = fabs(u - Z[4 * k]) / Z[4 * k + 2], y = fabs(v - Z[4 * k + 1]) / Z[4 * k + 3]; z = max(z, 1 - smooth(1, SmileEyes::soft, std::sqrt(std::sqrt(x * x * x * x + y * y * y * y)))); } return a0 + (z1 - a0) * z; }); }
			continue;
		}
		if (role == "expr_brows") { const double a = exprAlpha(d); if (a > 0.01) emit(o, L, L.tex, a * ma); continue; }
		if (d.id == "brows") { double fade = 0; for (const Layer& E : layers) if (E.def.role == "expr" && (E.def.brows == "redrawn" || E.browTex >= 0) && !hidden.count(E.def.id)) fade = max(fade, exprAlpha(E.def)); const double a = (1 - fade) * browStyle_.overBangsAlpha.value_or(1); if (a > 0.01) emit(o, L, L.tex, a * ma); continue; }
		if (d.roleStarts("lid_")) { const double a = 1 - smooth(0.05, 0.35, drawnOpen(role == "lid_L" ? P.eyeLOpen : P.eyeROpen)); if (a > 0.01) emit(o, L, L.tex, a * ma); continue; }
		const bool handover = true;
		if (d.roleStarts("eye_")) {
			emit(o, L, L.tex, eyeFade(drawnOpen(role == "eye_L" ? P.eyeLOpen : P.eyeROpen), handover) * ma);
			if (L.mask >= 0) {   // 白目の形をステンシルへ。虹彩が動いているときは縁のぼけを段で書き分ける
				const int n = max(1, L.softLevels); if (ref + n > 250) ref = 0; L.stencilRef = ref + 1;
				if (n == 1) emit(o, L, L.mask, 1, nullptr, Stencil::Write, ++ref, 0.5f);
				else { uint32_t count; const uint32_t first = pushMesh(o, L, L.out, 0xffffffffu, count); for (int k = 1; k <= n; k++) { DrawItem it; it.texture = L.mask; it.stencil = Stencil::Write; it.ref = ++ref; it.cut = (float)((k - 0.5) / n); it.firstIndex = first; it.indexCount = count; o.items.push_back(it); } }
			}
			continue;
		}
		if (role == "blush") { const double a = blushOf(d); if (a > 0.01) emit(o, L, L.tex, min(1.0, a) * ma); continue; }
		if (d.roleStarts("iris_") || d.roleStarts("shine_")) {
			const int pi = d.clip.empty() ? -1 : layerIndex(d.clip); const double open = drawnOpen(role.back() == 'L' ? P.eyeLOpen : P.eyeROpen), alpha = eyeFade(open, handover) * ma;
			if (pi >= 0 && layers[pi].stencilRef) { const Layer& E = layers[pi]; const int n = max(1, E.softLevels);
				if (n == 1) emit(o, L, L.tex, alpha, nullptr, Stencil::Test, E.stencilRef);
				else for (int k = 1; k <= n; k++) { const double c = (double)k / n, a = alpha * ((c >= 0.5 ? 1 : 0) * (1 - L.soft) + c * L.soft); if (a > 0.002) emit(o, L, L.tex, a, nullptr, Stencil::Test, E.stencilRef + k - 1); } }
			if (glossOn && d.roleStarts("iris_") && pi >= 0 && layers[pi].mask >= 0 && !hidden.count(layers[pi].def.id) && open > 0.12) {   // 上まぶたの影
				const Layer& E = layers[pi]; double y0 = INF, y1 = -INF; for (size_t i = 1; i < E.out.size(); i += 2) { y0 = min(y0, (double)E.out[i]); y1 = max(y1, (double)E.out[i]); }
				if (y1 > y0 + 4) { const double h = max(1.0, y1 - y0), a = min(0.065, 0.045 * eyeFade(open, handover) * gs); emitShaded(o, E, E.mask, Blend::Multiply, LID_K, 4, [&](double, double y, double, double) { const double t = (y - y0) / h; return (1 - smooth(0.02, 0.26, t)) * smooth(-0.10, 0.02, t) * a; }); }
			}
			continue;
		}
		emit(o, L, L.tex, ma);
		if (d.group == Group::Body && glossOn && fabs(bodyYaw) > 0.5) { const double hem = fb ? A.body->hemY.value_or(fb->hy) : 0; far_(L, headX, fb ? (A.neckY + hem) * 0.52 : (A.neckY + A.bottomY) * 0.5, max(120.0, (A.face[2] - A.face[0]) * (fb ? 1.75 : 1.45)), bodyYaw < 0 ? -1 : 1, min(0.095, 0.068 * min(1.0, fabs(bodyYaw) / 22) * gs) * ma); }
		if (d.id == "face") {
			if (glossOn && fabs(P.angleX) > 0.5) far_(L, headX, headY, A.rx, P.angleX < 0 ? -1 : 1, min(0.10, 0.072 * min(1.0, fabs(ang)) * gs) * ma);
			if (shadowOn) { emit(o, L, L.tex, 1, nullptr, Stencil::Write, FACE_REF, 0.45f); faceStencil = true; }
		}
		if (li == bangs && glossOn && L.shine >= 0) {   // 髪の艶。首をふると前髪の上を流れる
			const double fl = 0.5 * (hairField.frontL[0].x + hairField.frontR[0].x), gx = headX + ang * 0.34 * A.rx + (chainFront[0].x + fl) * 0.40, gy = headY - 0.47 * A.ry - angY * 0.22 * A.ry, w = A.rx, h = A.ry * 0.76, a = min(0.21, 0.155 * gs) * ma;
			emitShaded(o, L, L.shine, Blend::Add, nullptr, 3, [&](double x, double y, double, double) { const double qx = (x - gx) / w, qy = (y - gy) / h, arch = qy + 0.24 * qx * qx, band = exp(-arch * arch * 44) * exp(-qx * qx * 1.35); if (band < 0.004) return 0.0; return band * (0.22 + 0.78 * pow(max(0.0, 0.5 + 0.5 * sin(qx * 16 + 0.4) * cos(qx * 27 - 0.5)), 1.35)) * a; });
		}
	}
	if (deferred) drawMouth(*deferred, deferredA);
	if (!newBrows) drawNewBrows();
}

// ================================================================ 触れる
bool Puppet::restOn(const Layer& L, double X, double Y, Vec2& out) const {
	const auto &o = L.out, &r = L.rest; const auto& t = L.tri;
	for (size_t i = 0; i < t.size(); i += 3) {
		const size_t a = 2 * t[i], b = 2 * t[i + 1], c = 2 * t[i + 2]; const double ax = o[a], ay = o[a + 1], bx = o[b], by = o[b + 1], cx = o[c], cy = o[c + 1];
		if (X < min({ ax, bx, cx }) || X > max({ ax, bx, cx }) || Y < min({ ay, by, cy }) || Y > max({ ay, by, cy })) continue;
		const double d = (by - cy) * (ax - cx) + (cx - bx) * (ay - cy); if (fabs(d) < 1e-6) continue;
		const double u = ((by - cy) * (X - cx) + (cx - bx) * (Y - cy)) / d, v = ((cy - ay) * (X - cx) + (ax - cx) * (Y - cy)) / d, w = 1 - u - v; if (u < -1e-4 || v < -1e-4 || w < -1e-4) continue;
		out = { u * r[a] + v * r[b] + w * r[c], u * r[a + 1] + v * r[b + 1] + w * r[c + 1] }; return true;
	}
	return false;
}
bool Puppet::touch(Touch phase, double x, double y) {
	if (!soft) return false; SoftRig& S = *soft;
	if (phase == Touch::Down) {
		if (!S.hasCheeks || !std::isfinite(x) || !std::isfinite(y) || !(partsGains(tuning).cheek > 0)) return false;
		Vec2 rest{ x, y }; const int f = layerIndex("face"); if (f >= 0) restOn(layers[f], x, y, rest);
		SoftRun* best = nullptr; int bk = -1; double most = TAKE; for (size_t k = 0; k < S.runs.size(); k++) { if (!S.runs[k]->isCheek()) continue; const double w = S.runs[k]->field.at(rest[0], rest[1]); if (w > most) { most = w; best = S.runs[k].get(); bk = (int)k; } }
		if (!best) return false;
		const double gap = touchReaction ? touchReaction->gap : 2; const bool goesOn = !S.touchCancel && S.touchUpT >= S.touchDownT && time_ - S.touchUpT <= gap;
		if (!goesOn) {
			std::vector<std::string> pool; if (touchReaction) for (const std::string& n : touchReaction->pool) { const std::string id = reactionExpression(n); if (!id.empty() && !std::count(pool.begin(), pool.end(), id)) pool.push_back(id); }
			runFace.clear(); if (!pool.empty()) { if (pool.size() > 1) pool.erase(std::remove(pool.begin(), pool.end(), ownFace), pool.end()); runFace = pool[min(pool.size() - 1, (size_t)(reactRandom() * pool.size()))]; }
			ownFace = !runFace.empty() ? runFace : touchReaction ? reactionExpression(touchReaction->expression) : "";
		}
		pressN = goesOn ? pressN + 1 : 1; S.touchDown(*best, { x, y }, rest, time_);
		const double rp = DENT_R * min(best->def.radius[0], best->def.radius[1]); double bend = 0;
		for (const Layer& L : layers) for (const InPart& s : L.inParts) { if (s.k != bk) continue; std::vector<float> env(L.rest.size() / 2, 0); for (size_t j = 0; j < s.i.size(); j++) env[s.i[j]] = s.d[4 * j + 1]; bend = max(bend, dentNorm(L.rest, L.tri, env, best->pressAt, rp)); }
		if (bend > 0) best->dentNorm = bend; return true;
	}
	SoftRun* R = S.held(); if (!R) return false;
	if (phase == Touch::Move) { const double dx = x - R->hold.at[0], dy = y - R->hold.at[1], c = softRoll[0], s = softRoll[1]; S.touchMove(dx * c + dy * s, -dx * s + dy * c, time_); }
	else S.touchUp(time_, phase == Touch::Cancel);
	return true;
}
int Puppet::poke(double x, double y, double strength) {
	int hit = 0;
	for (ChainRun& C : chainRuns) { const double reach = 1.5 * C.def.sigma.value_or(40) + 20; double near_ = INF; for (int j = 0; j < C.m; j++) near_ = min(near_, hypot(C.R[2 * j] - x, C.R[2 * j + 1] - y)); if (near_ > reach) continue; hit++;
		const double side = x < C.R[0] ? 1 : -1; for (int j = 1; j < C.m; j++) { const double k = (1 - near_ / reach) * C.s[j] * 9 * strength; C.q[2 * j] = (float)(C.q[2 * j] - side * k); C.q[2 * j + 1] = (float)(C.q[2 * j + 1] + k * 0.3); } }
	return hit;
}
bool Puppet::anchor(const std::string& name, Vec2& pos, Vec2& side) const {
	if (layers.empty()) return false; const Anchors& A = m.anchors; const bool body = name == "body"; const Vec2 neck = bodyOffset(A.cx, A.neckY);
	auto point = [&](double x, double y) { Vec2 p; if (body) { p = bodyOffset(x, y); p[0] += x; p[1] += y; } else { p = headXform(x, y, 0); p[0] += neck[0]; p[1] += neck[1]; } return toView(p); };
	if (name == "eyes") { if (A.eyes.empty()) return false; auto cx = [&](int i) { return (A.eyes[i][0] + A.eyes[i][2]) / 2; }; auto cy = [&](int i) { return (A.eyes[i][1] + A.eyes[i][3]) / 2; };
		if (A.eyes.size() >= 2) { const int l = cx(0) <= cx(1) ? 0 : 1, r = 1 - l; pos = point((cx(l) + cx(r)) / 2, (cy(l) + cy(r)) / 2); side = point(cx(r), cy(r)); } else { pos = point(cx(0), cy(0)); side = point(A.eyes[0][2], cy(0)); } return true; }
	double x = A.cx, y = A.cy, r = A.rx;
	if (name == "crown") y = max(A.topY, min(A.cy - A.ry, A.hairRootY)); else if (body) { x = A.chest ? (*A.chest)[0] : A.cx; y = A.chest ? (*A.chest)[1] : (A.neckY + (fb ? fb->hy : A.bottomY)) / 2; r *= 1.5; } else if (name != "head") return false;
	pos = point(x, y); side = point(x + r, y); return true;
}
std::vector<std::string> Puppet::layersAt(double x, double y) const {
	std::vector<std::string> out; int solid = 0;
	auto alphaAt = [&](const Layer& L, int tex) { Vec2 r; if (tex < 0 || !restOn(L, x, y, r)) return 0; const Image& I = *textures_[tex]; const double u = (r[0] - L.def.x) / L.def.w, v = (r[1] - L.def.y) / L.def.h; return u >= 0 && v >= 0 && u < 1 && v < 1 ? (int)I.alpha((int)(u * I.w), (int)(v * I.h)) : 0; };
	for (int i = (int)layers.size() - 1; i >= 0 && solid < 2; i--) { const Layer& L = layers[i]; if (!shown(L)) continue; const int a = alphaAt(L, L.tex); if (a < 8) continue;
		if (!L.def.clip.empty()) { const int p = layerIndex(L.def.clip); if (p >= 0 && alphaAt(layers[p], layers[p].tex) < 128) continue; } out.push_back(L.def.id); if (a >= 128) solid++; }
	return out;
}
std::vector<Puppet::MeshView> Puppet::meshes() const { std::vector<MeshView> v; for (const Layer& L : layers) v.push_back({ &L.def, &L.rest, &L.out, shown(L) }); return v; }

} // namespace livliv
