// 自動の動き: 待機 (まばたき・視線・呼吸・小さな動き)、アクション (うなずき等)、話しているときの動き
#pragma once
#include "Params.h"

namespace livliv {

using Track = std::vector<Vec2>;                 // [秒, 値]。間は 3 次でつなぎ、両端は平ら
double sampleTrack(const Track& k, double t);

enum class Channel { AngleX, AngleY, AngleZ, BodyX, BodyZ, EyeBallX, EyeBallY, Eye, EyeL, EyeR, Brow, BrowL, BrowR, MouthOpen, Vowel, Breath, Y, S };
struct KeyedMove { const char* id; double dur; bool wholeEye, usesFace; std::vector<std::pair<Channel, Track>> tracks; };
const std::vector<KeyedMove>& idleMoves();
const std::vector<KeyedMove>& keyedActions();

// ---------------------------------------------------------------- 待機
class Idle {
public:
	explicit Idle(Random& r) : random(r) { seed = random() * 100; }
	double blinkRate = 1, blinkHold = 0;
	bool busy = false, hold = false, faceFree = true;
	double moves = 1, wander = 1, look = 1;      // 小さな動き・ゆらぎ・視線を追う量
	bool attend = true;                          // 視線の追い方: true は目が先に動き頭は控えめ、false は頭ごと向く
	double smile = 0.4;

	// P のうち待機が受け持つ値 (頭・体・目・眉・呼吸) を書き、笑顔は大きいほうにする
	void apply(Params& P, double t, double dt);
	// 待機を止めていたあと、from の姿勢からなめらかに再開する
	void resume(const Params& from, double t);
	// 見る先。x, y は画面の左右・上下を ±1 とした頭からの向き、d は顔の中心からの距離 (顔の半径が 1)
	struct Pointer { double x = 0, y = 0, d = 99; bool on = false, keep = false; };
	Pointer pointer;
	Vec2 turn{};                                 // attend でないときの向き
	void blink(double t) { nextBlink = std::min(nextBlink, t); }
	void rescaleBlink(double now, double before, double after) { if (blinkT < 0 && nextBlink > now) nextBlink = now + (nextBlink - now) * std::max(0.2, before) / std::max(0.2, after); }

private:
	Random& random;
	Params own;
	double nextBlink = 2, blinkT = -1, blinkAt = -99, nextSaccade = 1; Vec2 gaze{};
	bool smiling = false, doubled = false;
	struct { double px = 0, py = 0; bool on = false; double moved = -99, speed = 0; bool engaged = false; double since = 0, x = 0, y = 0; Vec2 slow{};
		double soft = 0, side = 1, notice = -99, back = -99, smile = -99, smiled = -99; Vec2 jitter{}; } att;
	int move = -1, last = -1; double moveT = 0, moveSide = 1, moveFade = 1, nextMove = 6;
	struct { double x = 0, v = 0; } s[5]; double aim[5]{}; bool aimed = false;
	double breathPhase = 0, breathPeriod = 3.8, seed = 0;
	bool resuming = false; Params from; double resumeT = 0;
	double breathe(double dt);
	void live(Params& P, double t, double dt);
	void stepAttend(double t, double dt);
	double attendBrow(double t) const;
};

// ---------------------------------------------------------------- アクション
class Actions {
public:
	explicit Actions(Random& r) : random(r) {}
	// nod shake tilt hop shy と keyedActions の名前。away は «うとうと» の切り替え。無い名前は false
	bool play(const std::string& id, double strength = 1);
	static std::vector<std::string> names();
	bool away = false, speaking = false, grounded = false;
	double awayW = 0, faceW = 0;                 // うとうとの深さ、顔そのものの動きが表情の絵を抑える強さ
	double y = 0, s = 1; Vec2 gaze{};
	bool busy() const { return !playing.empty() || awayW > 0; }
	const Params& update(double dt);             // このフレームに足す値 (目の開きなども差分)
	void clear() { playing.clear(); away = false; awayW = faceW = 0; }
	void applyAway(Params& P, double t) const;

private:
	struct Playing { int id; double t, out, strength, side; };   // id: 0〜4 は曲線、5〜 は keyedActions
	Random& random;
	std::vector<Playing> playing;
	double quiet = 1;
	Params off;
};
// 視線を目の動ける範囲 (楕円) の中で足す
void addGaze(Params& P, double ax, double ay);

// ---------------------------------------------------------------- 話しているときの動き
class TalkMotion {
public:
	explicit TalkMotion(Random& r) : random(r) { for (double& p : phase) p = random() * 9; }
	double amount = 1; bool bounce = false, grounded = false, pauseBlink = false;
	double act = 0, hop = 0;
	const Params& update(double level, double dt, const Params& P);
	void reset();

private:
	struct Spring { double x = 0, v = 0; void step(double k, double c, double dt) { v += (-k * x - c * v) * dt; x += v * dt; } };
	Random& random;
	bool armed = true; double valley = 0, peak = 0, quiet = 10, sinceNod = 10, sinceBrow = 10, browAge = 10, t = 0;
	Spring nod, lift; Vec2 dir{}, aim{}; double phase[3];
	Params off;
};

} // namespace livliv
