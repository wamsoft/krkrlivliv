// TJS のクラス LivLivPlayer (説明は manual.tjs)
#include <ncbind.hpp>
#include "Package.h"
#include "GpuSink.h"
#include "core/Character.h"
#include "core/Mark.h"

using namespace livliv;

namespace {
tTJSVariant own(iTJSDispatch2* o) { tTJSVariant v(o, o); o->Release(); return v; }
void put(iTJSDispatch2* o, const tjs_char* k, tTJSVariant v) { o->PropSet(TJS_MEMBERENSURE, k, nullptr, &v, o); }
tTJSVariant dict(std::initializer_list<std::pair<const tjs_char*, tTJSVariant>> l) { iTJSDispatch2* o = TJSCreateDictionaryObject(); for (const auto& e : l) put(o, e.first, e.second); return own(o); }
template<class T, class F> tTJSVariant array(const std::vector<T>& v, F f) { iTJSDispatch2* o = TJSCreateArrayObject(); for (size_t i = 0; i < v.size(); i++) { tTJSVariant e = f(v[i]); o->PropSetByNum(TJS_MEMBERENSURE, (tjs_int)i, &e, o); } return own(o); }
tTJSVariant strings(const std::vector<std::string>& v) { return array(v, [](const std::string& s) { return tTJSVariant(FromUtf8(s)); }); }
tTJSVariant box(const Box& b) { return dict({ { TJS_W("left"), b[0] }, { TJS_W("top"), b[1] }, { TJS_W("width"), b[2] - b[0] }, { TJS_W("height"), b[3] - b[1] } }); }
tjs_real realArg(tjs_int n, tTJSVariant** p, tjs_int i, tjs_real def) { return n > i && p[i]->Type() != tvtVoid ? p[i]->AsReal() : def; }
bool boolArg(tjs_int n, tTJSVariant** p, tjs_int i, bool def) { return n > i && p[i]->Type() != tvtVoid ? p[i]->operator bool() : def; }
}

class LivLivPlayer {
	std::shared_ptr<const LivLivPackage> pack;
	std::unique_ptr<Character> ch;
	std::vector<std::shared_ptr<GpuTexture>> textures, markTextures; bool ready = false;
	Mark mark; GpuSink sink; DrawList list;
	double M[6] = { 1, 0, 0, 1, 0, 0 };
	ttstr lang = TJS_W("ja"), file;

	Character& need() const { if (!ch) TVPThrowExceptionMessage(TJS_W("LivLivPlayer: no model is loaded")); return *ch; }
	static ParamInfo param(const ttstr& name) {
		const std::string n = ToUtf8(name); for (const ParamInfo& i : paramInfos()) if (n == i.name) return i;
		TVPThrowExceptionMessage(TJS_W("LivLivPlayer: no such parameter: %1"), name); return ParamInfo();
	}
	// 描画先の座標 → モデルの座標 (最後に描いた形の上の点)
	Vec2 toModel(double x, double y) const {
		const double det = M[0] * M[3] - M[1] * M[2]; if (!(fabs(det) > 1e-12)) return { INF, INF };
		x -= M[4]; y -= M[5]; return need().puppet.fromView({ (M[3] * x - M[2] * y) / det, (M[0] * y - M[1] * x) / det });
	}
	Vec2 toScreen(const Vec2& p) const { const Vec2 v = need().puppet.toView(p); return { M[0] * v[0] + M[2] * v[1] + M[4], M[1] * v[0] + M[3] * v[1] + M[5] }; }
	void start() {
		static uint32_t count = 0; const uint32_t seed = randomSeed() + 0x9e3779b9u * ++count;
		std::unique_ptr<Character> c(new Character(seed)); c->load(pack->model, pack->images, pack->keyforms); ch = std::move(c);
		textures.clear(); markTextures.clear(); ready = false; mark = Mark();
		if (pack->model.watermark == "livliv") mark.setLogo(pack->model.watermarkCenter); else if (pack->markText) mark.setText(pack->markText, pack->markSize, pack->markPad);
		ch->update(0);
	}

public:
	LivLivPlayer() {}
	static bool available() { return GpuSink::available(); }

	void load(const tjs_char* name) {
		std::string error; std::shared_ptr<const LivLivPackage> next;
		try { next = LoadLivLivPackage(name, ToUtf8(lang)); } catch (const std::exception& e) { error = e.what(); if (error.empty()) error = "unknown error"; }
		if (!next) TVPThrowExceptionMessage(TJS_W("LivLivPlayer: cannot load %1"), ttstr(name) + TJS_W(": ") + FromUtf8(error));
		std::swap(pack, next);
		try { start(); } catch (const std::exception& e) { error = e.what(); if (error.empty()) error = "unknown error"; std::swap(pack, next); }
		if (!error.empty()) TVPThrowExceptionMessage(TJS_W("LivLivPlayer: cannot load %1"), ttstr(name) + TJS_W(": ") + FromUtf8(error));
		file = name; for (const std::string& w : pack->model.warnings) TVPAddLog(TJS_W("LivLivPlayer: ") + file + TJS_W(": ") + FromUtf8(w));
	}
	void clear() { ch.reset(); pack.reset(); textures.clear(); markTextures.clear(); mark = Mark(); ready = false; file.Clear(); }
	// 同じモデルのもう 1 人 (画像は共有。姿勢・表情は初めから)
	static tjs_error clone(tTJSVariant* r, tjs_int, tTJSVariant**, LivLivPlayer* self) {
		if (!r) return TJS_S_OK;
		std::unique_ptr<LivLivPlayer> n(new LivLivPlayer()); n->lang = self->lang; n->file = self->file; std::copy(self->M, self->M + 6, n->M); n->pack = self->pack;
		if (n->pack) { n->start(); for (const TuningInfo& i : tuningInfos()) n->ch->setTuning(i.name, self->ch->puppet.tuning.*i.field); }
		iTJSDispatch2* o = ncbInstanceAdaptor<LivLivPlayer>::CreateAdaptor(n.get()); if (!o) return TJS_E_FAIL;
		n.release(); *r = own(o); return TJS_S_OK;
	}
	bool getLoaded() const { return ch != nullptr; }
	ttstr getStorage() const { return file; }
	ttstr getLanguage() const { return lang; }
	void setLanguage(ttstr v) { lang = v; }

	// ---- 情報
	const ModelDef* def() const { return pack ? &pack->model : nullptr; }
	ttstr getName() const { return def() ? FromUtf8(def()->name) : ttstr(); }
	ttstr getAuthor() const { return def() ? FromUtf8(def()->author) : ttstr(); }
	ttstr getLicense() const { return def() ? FromUtf8(def()->license) : ttstr(); }
	ttstr getLicenseText() const { return def() ? FromUtf8(def()->licenseText) : ttstr(); }
	tjs_int getWidth() const { return def() ? (tjs_int)def()->canvasW : 0; }
	tjs_int getHeight() const { return def() ? (tjs_int)def()->canvasH : 0; }
	bool getFullBody() const { return ch && ch->puppet.grounded(); }
	tTJSVariant getWarnings() const { return strings(def() ? def()->warnings : std::vector<std::string>()); }
	static Puppet::Fit fitOf(const ttstr& m) { return m == TJS_W("whole") ? Puppet::Fit::Whole : m == TJS_W("knee") ? Puppet::Fit::Knee : Puppet::Fit::Frame; }
	static tjs_error getFrame(tTJSVariant* r, tjs_int n, tTJSVariant** p, LivLivPlayer* self) { if (r) *r = box(self->need().puppet.fitBox(fitOf(n > 0 ? ttstr(*p[0]) : ttstr()))); return TJS_S_OK; }

	// ---- 置き場所
	void setMatrix(tjs_real m11, tjs_real m12, tjs_real m13, tjs_real m21, tjs_real m22, tjs_real m23) { M[0] = m11; M[2] = m12; M[4] = m13; M[1] = m21; M[3] = m22; M[5] = m23; }
	static tjs_error fit(tTJSVariant*, tjs_int n, tTJSVariant** p, LivLivPlayer* self) {
		if (n < 4) return TJS_E_BADPARAMCOUNT;
		const Box F = self->need().puppet.fitBox(fitOf(n > 4 ? ttstr(*p[4]) : ttstr())); const double x = p[0]->AsReal(), y = p[1]->AsReal(), w = p[2]->AsReal(), h = p[3]->AsReal(), fw = F[2] - F[0], fh = F[3] - F[1], s = std::min(w / fw, h / fh);
		self->setMatrix(s, 0, x + w / 2 - s * (F[0] + F[2]) / 2, 0, s, y + h - s * F[3]); return TJS_S_OK;
	}
	static tjs_error setMove(tTJSVariant*, tjs_int n, tTJSVariant** p, LivLivPlayer* self) { if (n < 2) return TJS_E_BADPARAMCOUNT; Character& c = self->need(); c.move = { p[0]->AsReal(), p[1]->AsReal() }; c.moveScale = realArg(n, p, 2, 1); return TJS_S_OK; }

	// ---- 進行と描画
	void progress(tjs_real tick) { if (ch) for (double t = clampd(tick / 1000, 0, 1); t > 0; t -= 1.0 / 30) ch->update(std::min(t, 1.0 / 30)); }
	void prepare() {
		if (!ch || ready) return;
		if (!available()) TVPThrowExceptionMessage(TJS_W("LivLivPlayer: the engine has no 2D mesh drawing (GPU mode or OpenGL ES build required)"));
		textures.clear(); markTextures.clear(); bool ok = true;
		for (const ImagePtr& i : ch->puppet.textures()) { textures.push_back(GpuTexture::get(i)); ok = ok && (textures.back() || !i || i->empty()); }
		for (const ImagePtr& i : mark.textures()) { markTextures.push_back(GpuTexture::get(i)); ok = ok && markTextures.back(); }
		if (!ok) TVPThrowExceptionMessage(TJS_W("LivLivPlayer: a texture cannot be created"));
		ready = true;
	}
	void restoreTextures() { for (auto* v : { &textures, &markTextures }) for (auto& t : *v) if (t) t->upload(); }
	bool render() {
		if (!ch) return false;
		prepare(); ch->puppet.draw(list); bool ok = sink.draw(list, textures, M);
		if (mark.active()) { const double unit = 1 / std::max(1e-6, sqrt(fabs(M[0] * M[3] - M[1] * M[2]))); mark.draw(list, ch->puppet.fitBox(Puppet::Fit::Frame), unit, ch->time() * 1000); ok = sink.draw(list, markTextures, M) && ok; }
		return ok;
	}
	void resetPhysics() { if (ch) ch->puppet.resetPhysics(); }

	// ---- パラメータと好み
	tTJSVariant getParameters() const { return array(paramInfos(), [](const ParamInfo& i) { return dict({ { TJS_W("name"), ttstr(i.name) }, { TJS_W("min"), i.lo }, { TJS_W("max"), i.hi }, { TJS_W("value"), Params().*i.field } }); }); }
	void setParameter(ttstr name, tjs_real v) { need().params.*param(name).field = v; }
	tjs_real getParameter(ttstr name) const { return need().params.*param(name).field; }
	tjs_real getShownParameter(ttstr name) const { return need().shown().*param(name).field; }
	static tjs_error setTuning(tTJSVariant* r, tjs_int n, tTJSVariant** p, LivLivPlayer* self) { if (n < 1) return TJS_E_BADPARAMCOUNT; const bool ok = self->need().setTuning(ToUtf8(ttstr(*p[0])), realArg(n, p, 1, NAN)); if (r) *r = ok; return TJS_S_OK; }
	tTJSVariant getTuning(ttstr name) const { double v = 0; return need().getTuning(ToUtf8(name), v) && v >= 0 ? tTJSVariant(v) : tTJSVariant(); }

	// ---- 表情・アクション・切り替え
	tTJSVariant getExpressions() const { return array(def() ? def()->expressions : std::vector<ExpressionDef>(), [](const ExpressionDef& e) { return dict({ { TJS_W("id"), FromUtf8(e.id) }, { TJS_W("label"), FromUtf8(e.label) } }); }); }
	static tjs_error setExpression(tTJSVariant* r, tjs_int n, tTJSVariant** p, LivLivPlayer* self) {
		const bool ok = self->need().setExpression(n > 0 && p[0]->Type() != tvtVoid ? ToUtf8(ttstr(*p[0])) : std::string(), realArg(n, p, 1, 1), realArg(n, p, 2, 1), boolArg(n, p, 3, false)); if (r) *r = ok; return TJS_S_OK;
	}
	ttstr getExpression() const { return ch ? FromUtf8(ch->expression()) : ttstr(); }
	tTJSVariant getActions() const { return strings(Actions::names()); }
	static tjs_error act(tTJSVariant* r, tjs_int n, tTJSVariant** p, LivLivPlayer* self) { if (n < 1) return TJS_E_BADPARAMCOUNT; const bool ok = self->need().act(ToUtf8(ttstr(*p[0])), realArg(n, p, 1, 1)); if (r) *r = ok; return TJS_S_OK; }
	bool getActing() const { return ch && ch->acting(); }
	void blink() { need().blink(); }
	tTJSVariant getToggles() const { return array(ch ? ch->puppet.toggles.list() : std::vector<ToggleStore::Info>(), [](const ToggleStore::Info& t) { return dict({ { TJS_W("id"), FromUtf8(t.id) }, { TJS_W("group"), FromUtf8(t.group) }, { TJS_W("label"), FromUtf8(t.label) }, { TJS_W("on"), t.on }, { TJS_W("initial"), t.def } }); }); }
	static tjs_error setToggle(tTJSVariant* r, tjs_int n, tTJSVariant** p, LivLivPlayer* self) { if (n < 2) return TJS_E_BADPARAMCOUNT; const bool ok = self->need().puppet.toggles.set(ToUtf8(ttstr(*p[0])), boolArg(n, p, 1, true), boolArg(n, p, 2, false)); if (r) *r = ok; return TJS_S_OK; }
	tTJSVariant getLayers() const { return array(def() ? def()->layers : std::vector<LayerDef>(), [this](const LayerDef& l) { return dict({ { TJS_W("id"), FromUtf8(l.id) }, { TJS_W("name"), FromUtf8(l.name) }, { TJS_W("visible"), !ch->puppet.hidden.count(l.id) } }); }); }
	void setLayerVisible(ttstr id, bool v) { auto& h = need().puppet.hidden; if (v) h.erase(ToUtf8(id)); else h.insert(ToUtf8(id)); }

	// ---- 口・視線・触れる
	static tjs_error setMouth(tTJSVariant*, tjs_int n, tTJSVariant** p, LivLivPlayer* self) { if (n < 1) return TJS_E_BADPARAMCOUNT; self->need().setMouth(p[0]->AsReal(), realArg(n, p, 1, 0)); return TJS_S_OK; }
	void lookAt(tjs_real x, tjs_real y) { need().lookAt(x, y); }
	static tjs_error pointer(tTJSVariant*, tjs_int n, tTJSVariant** p, LivLivPlayer* self) { if (n < 2) return TJS_E_BADPARAMCOUNT; const Vec2 q = self->toModel(p[0]->AsReal(), p[1]->AsReal()); if (std::isfinite(q[0])) self->need().pointer(q[0], q[1], boolArg(n, p, 2, true)); return TJS_S_OK; }
	void lookAway() { need().lookAway(); }
	static tjs_error poke(tTJSVariant* r, tjs_int n, tTJSVariant** p, LivLivPlayer* self) { if (n < 2) return TJS_E_BADPARAMCOUNT; const Vec2 q = self->toModel(p[0]->AsReal(), p[1]->AsReal()); const int k = std::isfinite(q[0]) ? self->need().puppet.poke(q[0], q[1], realArg(n, p, 2, 1)) : 0; if (r) *r = (tjs_int)k; return TJS_S_OK; }
	bool touch(ttstr phase, tjs_real x, tjs_real y) {
		using T = Puppet::Touch; const Vec2 q = toModel(x, y); if (!std::isfinite(q[0])) return false;
		const T t = phase == TJS_W("down") ? T::Down : phase == TJS_W("move") ? T::Move : phase == TJS_W("up") ? T::Up : T::Cancel; return need().puppet.touch(t, q[0], q[1]);
	}
	tTJSVariant hitTest(tjs_real x, tjs_real y) const { const Vec2 q = toModel(x, y); return strings(std::isfinite(q[0]) ? need().puppet.layersAt(q[0], q[1]) : std::vector<std::string>()); }
	tTJSVariant getAnchor(ttstr name) const {
		Vec2 p, s; if (!need().puppet.anchor(ToUtf8(name), p, s)) return tTJSVariant();
		const Vec2 a = toScreen(p), b = toScreen({ p[0] + s[0], p[1] + s[1] }); return dict({ { TJS_W("x"), a[0] }, { TJS_W("y"), a[1] }, { TJS_W("angle"), atan2(b[1] - a[1], b[0] - a[0]) * 180 / PI }, { TJS_W("scale"), std::hypot(b[0] - a[0], b[1] - a[1]) } });
	}

#define LL_PROP(T, NAME, EXPR) T get##NAME() const { return ch ? (T)(need().EXPR) : T(); } void set##NAME(T v) { need().EXPR = v; }
	LL_PROP(bool, Idle, idle) LL_PROP(tjs_real, BodyMotion, bodyMotion) LL_PROP(tjs_real, TalkMotion, talkMotion) LL_PROP(bool, TalkBounce, talkBounce) LL_PROP(tjs_real, PhysicsScale, puppet.physicsScale)
#undef LL_PROP
	bool getAway() const { return ch && ch->away(); } void setAway(bool v) { need().setAway(v); }
	bool getAttend() const { return ch && ch->attend(); } void setAttend(bool v) { need().setAttend(v); }
};

NCB_REGISTER_CLASS(LivLivPlayer) {
	NCB_CONSTRUCTOR(());
	NCB_METHOD(available); NCB_METHOD(load); NCB_METHOD(clear); NCB_METHOD_RAW_CALLBACK(clone, &Class::clone, 0);
	NCB_PROPERTY_RO(loaded, getLoaded); NCB_PROPERTY_RO(storage, getStorage); NCB_PROPERTY(language, getLanguage, setLanguage);
	NCB_PROPERTY_RO(name, getName); NCB_PROPERTY_RO(author, getAuthor); NCB_PROPERTY_RO(license, getLicense); NCB_PROPERTY_RO(licenseText, getLicenseText);
	NCB_PROPERTY_RO(width, getWidth); NCB_PROPERTY_RO(height, getHeight); NCB_PROPERTY_RO(fullBody, getFullBody); NCB_PROPERTY_RO(warnings, getWarnings);
	NCB_METHOD_RAW_CALLBACK(getFrame, &Class::getFrame, 0);
	NCB_METHOD(setMatrix); NCB_METHOD_RAW_CALLBACK(fit, &Class::fit, 0); NCB_METHOD_RAW_CALLBACK(setMove, &Class::setMove, 0);
	NCB_METHOD(progress); NCB_METHOD(prepare); NCB_METHOD(restoreTextures); NCB_METHOD(render); NCB_METHOD(resetPhysics);
	NCB_PROPERTY_RO(parameters, getParameters); NCB_METHOD(setParameter); NCB_METHOD(getParameter); NCB_METHOD(getShownParameter);
	NCB_METHOD_RAW_CALLBACK(setTuning, &Class::setTuning, 0); NCB_METHOD(getTuning);
	NCB_PROPERTY_RO(expressions, getExpressions); NCB_METHOD_RAW_CALLBACK(setExpression, &Class::setExpression, 0); NCB_PROPERTY_RO(expression, getExpression);
	NCB_PROPERTY_RO(actions, getActions); NCB_METHOD_RAW_CALLBACK(act, &Class::act, 0); NCB_PROPERTY_RO(acting, getActing); NCB_METHOD(blink);
	NCB_PROPERTY_RO(toggles, getToggles); NCB_METHOD_RAW_CALLBACK(setToggle, &Class::setToggle, 0);
	NCB_PROPERTY_RO(layers, getLayers); NCB_METHOD(setLayerVisible);
	NCB_METHOD_RAW_CALLBACK(setMouth, &Class::setMouth, 0); NCB_METHOD(lookAt); NCB_METHOD(lookAway); NCB_METHOD_RAW_CALLBACK(pointer, &Class::pointer, 0);
	NCB_METHOD_RAW_CALLBACK(poke, &Class::poke, 0); NCB_METHOD(touch); NCB_METHOD(hitTest); NCB_METHOD(getAnchor);
	NCB_PROPERTY(idle, getIdle, setIdle); NCB_PROPERTY(away, getAway, setAway); NCB_PROPERTY(attend, getAttend, setAttend);
	NCB_PROPERTY(bodyMotion, getBodyMotion, setBodyMotion); NCB_PROPERTY(talkMotion, getTalkMotion, setTalkMotion); NCB_PROPERTY(talkBounce, getTalkBounce, setTalkBounce);
	NCB_PROPERTY(physicsScale, getPhysicsScale, setPhysicsScale);
}

extern void RegisterKrkrLivLivLicenses();
NCB_PRE_REGIST_CALLBACK(RegisterKrkrLivLivLicenses);
