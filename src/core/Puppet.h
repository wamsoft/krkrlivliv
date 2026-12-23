// キャラクターの本体: 画像の層を 1 つの格子に載せ、姿勢・ばね・表情で頂点を動かし、描画の列を作る
#pragma once
#include <set>
#include "Dynamics.h"
#include "Parts.h"

namespace livliv {

// 1 層ぶんの画像 (無いものは空)
struct LayerImages { ImagePtr main; std::vector<ImagePtr> frames; ImagePtr mask, talk, brow; };

// ---------------------------------------------------------------- 描画の列
enum class Blend { Normal, Multiply, Add };
enum class Stencil { None, Write, Test };
struct DrawItem {
	int texture = -1;                 // Puppet::textures() の番号
	Blend blend = Blend::Normal;      // Multiply: dst * (1 - α * absorb)
	Stencil stencil = Stencil::None;
	uint32_t ref = 0;
	float cut = 0.5f;                 // Write のとき、これを超える α のところに書く
	float absorb[3] = { 0, 0, 0 };
	uint32_t firstIndex = 0, indexCount = 0;
};
// 色は RGBA8。画像はどれも α を掛けてから使う (Normal の色は α を掛けた値)
struct DrawList {
	std::vector<float> positions, texCoords;
	std::vector<uint32_t> colors, indices;
	std::vector<DrawItem> items;
	double s = 1, tx = 0, ty = 0;     // 頂点を置くところ: x * s + tx, y * s + ty (近づく・跳ねるなどの動き)
	void clear() { positions.clear(); texCoords.clear(); colors.clear(); indices.clear(); items.clear(); }
};

// ---------------------------------------------------------------- 切り替え (toggles)
class ToggleStore {
	struct Slot { std::string id, group, label; bool def; double target, shown; };
	std::vector<Slot> slots;
	Slot* get(const std::string& id) { for (Slot& s : slots) if (s.id == id) return &s; return nullptr; }
public:
	ToggleStore() = default;
	explicit ToggleStore(const std::vector<ToggleDef>& defs);
	struct Info { std::string id, group, label; bool def, on; };
	std::vector<Info> list() const;
	double alpha(const std::string& id) const { for (const Slot& s : slots) if (s.id == id) return s.shown; return 0; }
	bool set(const std::string& id, bool on, bool immediate);
	void step(double dt);
};

// 頬に触れたときの表情
struct TouchReaction {
	std::string expression = "shy"; double weight = 0.8, tap = 1.2, gap = 2;
	std::vector<std::string> pool;
	std::string poke, many, hold; int pokeFrom = 3, manyFrom = 6; double holdAfter = 0.8;
};

class Puppet {
public:
	Params params;
	Tuning tuning;
	std::map<std::string, double> expr;      // 笑顔以外の表情の重み
	double physicsScale = 1;
	std::set<std::string> hidden;
	bool smileChosen = false;                // 笑顔を利用側が選んで出している
	double away = 0;
	std::optional<uint32_t> partsSeed;
	std::optional<TouchReaction> touchReaction = TouchReaction();
	ToggleStore toggles;
	double fbIdle = 1;

	// images は model.layers と同じ並び。keyforms は無くてもよい
	void load(ModelDef model, const std::vector<LayerImages>& images, std::shared_ptr<Keyforms> keyforms);
	void update(double dt);
	void draw(DrawList& out);
	void resetPhysics();
	// turn / nod / fringe などを変えたあとに呼ぶ (keyforms を測り直す)
	void retune();
	void setBrowStyle(const BrowStyle& s) { browStyle_ = s; }
	// 自動の動き (x, y は画面の大きさに対する割合、y は上が正)
	void setMove(double x, double s, double talkHop, double actY, double camY, double actS);
	int poke(double x, double y, double strength = 1);
	enum class Touch { Down, Move, Up, Cancel };
	bool touch(Touch phase, double x, double y);
	bool touching() const { return soft && soft->held(); }
	double touchReactionSmile() const { return reactSmile; }
	bool reacting() const { return !reactFaces.empty(); }

	const ModelDef& model() const { return m; }
	const std::vector<ImagePtr>& textures() const { return textures_; }
	bool grounded() const { return fb.has_value(); }
	bool hasParts() const { return !!soft; }
	double time() const { return time_; }
	bool talking() const { return talkLeft > 0; }

	enum class Fit { Frame, Whole, Knee };
	Box fitBox(Fit fit) const;
	// 頭・目などのいまの位置 (モデルの座標)
	bool anchor(const std::string& name, Vec2& pos, Vec2& side) const;
	// 点にある層 (手前から)。x, y は最後に描いた形での位置
	std::vector<std::string> layersAt(double x, double y) const;
	Vec2 toView(const Vec2& p) const;
	Vec2 fromView(const Vec2& p) const;

	// 原典との数値比較用
	struct MeshView { const LayerDef* def; const std::vector<float>* rest; const std::vector<float>* out; bool shown; };
	std::vector<MeshView> meshes() const;

private:
	struct Skin { int B = 0; std::vector<int> c, seg; std::vector<float> t, ux, uy, w, sum; };
	struct InPart { int k; std::vector<int> i; std::vector<float> d; };
	struct Layer {
		LayerDef def;
		int tex = -1, mask = -1, talk = -1, browTex = -1, shine = -1; std::vector<int> frames;
		std::vector<float> rest, out, uv, outB; std::vector<uint32_t> tri;
		std::vector<float> wHead, wPhys1, wPhys2, wFront, wSway, wHold, dep, wBrow, browU, browCap, wJaw, wNeck, wTwist, fol, folB, alt;
		std::vector<int8_t> browSide;
		std::vector<float> pivY; double pivC = 0;
		int irisRef = -1;
		double soft = 0; uint32_t stencilRef = 0; int softLevels = 0;
		bool hasEyeZone = false; std::array<float, 8> eyeZone{};
		std::vector<std::vector<float>> kf;
		std::unique_ptr<Skin> skin, altSkin;
		std::vector<InPart> inParts;
	};
	struct ChainRun {
		ChainDef def; int m = 0;
		std::vector<float> R, p, q, len, s, disp, beta;
		Vec2 W{}, V{}, acc{}; double rho = 0, phase = 0; bool started = false, moving = false;
	};
	struct KeyRef { int param; double value, scale; };
	struct ReactFace { std::string id; double shown; bool going; };
	struct FbPose { double roll = NAN, yaw = NAN, cr = NAN, dp = NAN, mx = NAN, hs = NAN, tilt = NAN, aw = 0, cw = 1, sw = 0, aa = 0, ca = 1, sa = 0, x = 0, y = 0, dip = 0; };
	struct Trig { double ax = NAN, ay = NAN, az = NAN, t = NAN, n = NAN, cy = 1, sy = 0, cp = 1, sp = 0, cr = 1, sr = 0; };

	ModelDef m;
	std::vector<ImagePtr> textures_;
	std::vector<Layer> layers;
	std::vector<ImagePtr> layerAlpha;
	int bangs = -1;
	std::shared_ptr<Keyforms> kfFile;
	std::vector<KeyRef> keys; std::vector<int> kfPair; bool kfOff = false;
	std::vector<ChainRun> chainRuns;
	SpringPair chainFront, chainBack, chainSide;
	HairField hairField; EyeJelly jelly[2];
	Vec2 lastHead{};
	struct { double x = 0, y = 0, vx = 0, vy = 0, ax = 0, ay = 0; bool started = false; } drive;
	Sway sway; double swayBottom = 0; Field bodyCover; std::optional<Hang> hairHang;
	double bodyYaw = 0, bodyRoll = 0;
	double time_ = 0;
	double moveX = 0, moveY = 0, moveS = 1, actS = 1, crouch = 0, dip = 0;
	bool cutBottom = false;
	std::optional<FullBody> fb;
	struct { double hs = 0, hv = 0, tilt = 0, tanTilt = 0, hem = 0, hemV = 0, breath = 0; } fbm;
	bool fbParts = false, hasSplitSkirt = false; enum class Hem { None, Merged, Split } fbHemMode = Hem::None; std::optional<double> fbSkirtTop;
	mutable FbPose pv; mutable Trig trig_;
	Effects fx;
	double bangsDepth = 0;
	double smileShown = 0, smileEyes = 0, smileEyesDrawn = 0, smileEyesW = 0, reactSmile = 0; bool smileEyesOn = false;
	BrowStyle browStyle_;
	LashSpring lash; bool lidCurveActive = false;
	int mouthFrame = 0, mouthAmp = 0, mouthShape = 0; double mouthHeld = 1, talkLeft = 0;
	std::vector<double> mouthW, frameJaw; std::vector<std::string> frameKind; int visRound = -1, visWide = -1, visShut = -1;
	std::unique_ptr<SoftRig> soft; Vec2 softRoll{ 1, 0 };
	std::vector<ReactFace> reactFaces; int pressN = 0; std::string runFace, ownFace; Random reactRandom;
	std::optional<Nasal> nasal[2];

	int addTexture(const ImagePtr& img);
	void buildLayer(size_t index, const LayerImages& im, const Image* bangsImg, const LayerDef* bangsDef);
	std::unique_ptr<Skin> skinOf(const std::vector<std::string>& ids, const std::vector<float>& rest) const;
	void buildSoft();
	void buildHang(const std::vector<LayerImages>& images);
	void prepareKeyforms();
	void skinOffset(const Skin& S, size_t i, double o[2]) const;
	void chainRoot(const ChainDef& d, const Vec2& nb, double o[3]) const;
	const Trig& headTrig() const;
	Vec2 headXform(double x, double y, double depth) const;
	Vec2 bodyOffset(double x, double y, bool bust = true) const;
	Vec2 upperOffset(double x, double y, double t, double w, const FbPose& v) const;
	double fbWaist(double y) const; double fbAnkle(double y) const;
	const FbPose& fbPose() const;
	void partsOffset(double x, double y, Vec2& out) const;
	double drawnOpen(double open) const { return m.openShut ? (open < OPEN_SHUT_BELOW ? 0 : 1) : open; }
	double exprOf(const std::string& p) const;
	double exprAlpha(const LayerDef& d) const { return patchAlpha(d.param.empty() ? exprOf("smile") : exprOf(d.param)); }
	double eyesAlpha(const Layer& L, double a) const { return L.hasEyeZone ? smileEyesAlpha(smileEyesDrawn, a) : a; }
	double moodAlpha(const LayerDef& d) const;
	double blushOf(const LayerDef& d) const;
	bool shown(const Layer& L) const;
	void stepBody(double dt); void stepPhysics(double dt); void stepChains(double dt); void stepFb(double dt); void stepMouth(double dt);
	void stepSoftEars(double dt, double t, double gain); void stepShifts(double dt, double t, double cheek, double mass);
	void stepReaction(double dt, double cheekGain);
	double frameEase(int i, double m) const;
	void deform(const PartsGains* gains);
	struct Mover { double s = 1, tx = 0, ty = 0; };
	uint32_t pushMesh(DrawList& o, const Layer& L, const std::vector<float>& verts, uint32_t color, uint32_t& count) const;
	void emit(DrawList& o, const Layer& L, int tex, double alpha, const std::vector<float>* verts = nullptr, Stencil st = Stencil::None, uint32_t ref = 0, float cut = 0.5f, const double* absorb = nullptr) const;
	template<class F> void emitShaded(DrawList& o, const Layer& L, int tex, Blend blend, const double* absorb, int sub, F&& f) const;
	Mover mover() const;
	int layerIndex(const std::string& id) const { for (size_t i = 0; i < layers.size(); i++) if (layers[i].def.id == id) return (int)i; return -1; }
	std::string reactionExpression(const std::string& name) const;
	bool restOn(const Layer& L, double x, double y, Vec2& out) const;
};

} // namespace livliv
