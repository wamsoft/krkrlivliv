// 1 人のキャラクターの 1 フレームを組み立てる: 利用側の値 → 待機 → 口パク → アクション → 表情 → Puppet
#pragma once
#include "Motion.h"
#include "Puppet.h"

namespace livliv {

class Character {
public:
	Puppet puppet;
	Params params;                 // 利用側が決める値 (待機が動いている間は、既定値との差が待機の動きに足される)
	bool idle = true;
	double bodyMotion = 1;         // 体の動きの量 (0〜1)
	double talkMotion = 1;         // 話しているときの頭の動きの量 (0 で口だけ)
	bool talkBounce = false;
	Vec2 move{}; double moveScale = 1;   // 絵を動かす量 (画面に対する割合、y は上が正) と拡大

	explicit Character(uint32_t seed);
	void load(ModelDef model, const std::vector<LayerImages>& images, std::shared_ptr<Keyforms> keyforms);
	void update(double dt);
	double time() const { return clock; }

	void setMouth(double level, double vowel) { mouthLevel = level; mouthVowel = vowel; }
	// 表情。speed は切り替わりの速さ (0 で即座)、blink はまばたきを挟む
	bool setExpression(const std::string& id, double weight = 1, double speed = 1, bool blink = false);
	const std::string& expression() const { return exprId; }
	bool act(const std::string& id, double strength = 1) { return actions.play(id, strength); }
	void setAway(bool on) { actions.away = on; }
	bool away() const { return actions.away; }
	bool acting() const { return actions.busy(); }
	void blink() { idler.blink(clock - 1e-3); }
	void setAttend(bool on) { idler.attend = on; }
	bool attend() const { return idler.attend; }
	bool setTuning(const std::string& name, double v);
	bool getTuning(const std::string& name, double& v) const;

	// 見る先。pointer: モデルの座標、lookAt: 枠の中央から ±1 (y は上が正) を見続ける
	void pointer(double x, double y, bool on);
	void lookAt(double x, double y);
	void lookAway();

	const Params& shown() const { return puppet.params; }

private:
	Random random;
	Idle idler; Actions actions; TalkMotion talk;
	double clock = 0, wasMouth = 0, mouthLevel = 0, mouthVowel = 0;
	bool idleGap = false, held = false;
	std::string exprId, exprPrev, exprGoing;
	double exprWeight = 0, exprDelay = 0, exprHold = 0, exprRate = 8;
	void look(double x, double y, bool on);
	void stepExpressions(double dt, bool delayed, double suppress);
};

} // namespace livliv
