// 動く部品 (rig.parts): 耳のばねとぴくつき、頬のつまみ、やわらかい塊のゆれ
#pragma once
#include "Model.h"

namespace livliv {

// 部品の効く範囲 (止まっているときの位置 → 重み 0〜1)
class SoftField {
	const PartDef* d;
	double len = 0;
public:
	Box box{};          // この外は 0
	double cost = 1;
	explicit SoftField(const PartDef& def);
	double at(double x, double y) const;
	double shared(double x, double y) const;
	double cheekEnv(double x, double y) const;
};
double lobeAt(const Lobe& l, const Vec3& band, double x, double y, Vec2* uv = nullptr);

struct SoftRun {
	PartDef def; SoftField field;
	Vec2 p{}, v{}, a{}; bool started = false;
	// 耳
	Vec2 root{}, axis{}; double reach = 1, out = 1, theta = 0, omega = 0, unit = 0;
	struct Pulse { double t0, k; }; std::vector<Pulse> pulses;
	// 頬・塊
	Vec2 anchor{}; int lobes = 1; double x[4]{}, u[4]{}, shown[4]{}; double mouth = 0;
	struct Hold { bool on = false; Vec2 at{}, drag{}; bool moved = false; double t0 = -INF, up = -INF; bool cancel = false; double last = -INF; } hold;
	double press = 0, pv = 0; Vec2 pressAt{}, dir{}; double cap = INF; std::vector<double> caps; double dentNorm = 1;
	explicit SoftRun(const PartDef& d) : def(d), field(def) {}
	SoftRun(const SoftRun&) = delete; SoftRun& operator=(const SoftRun&) = delete;
	bool isEar() const { return def.kind == PartKind::Ear; }
	bool isCheek() const { return def.kind == PartKind::Cheek; }
	bool isMass() const { return def.kind == PartKind::Mass; }
};
struct SoftInput { double dt, time, gain; Vec2 root; double roll = 0, mouth = 0, breath = 0; };

class SoftRig {
public:
	std::vector<std::unique_ptr<SoftRun>> runs;
	bool hasEars = false, hasCheeks = false, hasShifts = false;
	double touchDownT = -INF, touchUpT = -INF; bool touchCancel = false;

	SoftRig(std::vector<std::unique_ptr<SoftRun>> r, double headCx, double midX, double now, uint32_t seed);
	void frame(double time, double gain);
	void stepEar(SoftRun& R, const SoftInput& k);
	void stepShift(SoftRun& R, const SoftInput& k);
	void settle();
	bool still() const;
	SoftRun* held() const;
	void touchDown(SoftRun& R, const Vec2& at, const Vec2& rest, double time);
	void touchMove(double dx, double dy, double time);
	void touchUp(double time, bool cancel);
	void reset();
private:
	Random random; double next = 0;
	struct Pending { double t; SoftRun* R; double deg; }; std::vector<Pending> pending;
	static void follow(SoftRun& R, double wx, double wy, double dt);
	static void spring(SoftRun& R, int j, double w, double z, double fx, double fy, double tx, double ty, double dt);
	static void show(SoftRun& R, double gain);
	static void rest(SoftRun& R);
	void restShift(SoftRun& R);
};

// 頂点が部品から受け取るもの (耳 3 個、頬 4 個、塊 6 個の数)
void vertexData(const SoftRun& R, double x, double y, double w, std::vector<float>& out);
void moveVertices(const SoftRun& R, const std::vector<int>& i, const std::vector<float>& d, std::vector<float>& out, std::vector<float>* outB, double rc, double rs);

constexpr int CAP_WAYS = 32;
constexpr double DENT_R = 0.4, TAKE = 0.15, FOLD_SHARE = 0.65;
// 引っぱってもメッシュが裏返らない限度を測る
void pullSlopes(const std::vector<float>& rest, const std::vector<uint32_t>& tri, const std::vector<float>& w, double& steepest, std::vector<double>& ways);
double dentNorm(const std::vector<float>& rest, const std::vector<uint32_t>& tri, const std::vector<float>& env, const Vec2& at, double rp);

} // namespace livliv
