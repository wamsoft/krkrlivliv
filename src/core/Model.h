// model.json の中身 (形式 v4 livliv-model と v3 livemaker-puppet を同じ形で持つ)
#pragma once
#include "Common.h"
#include "Params.h"

namespace livliv {

enum class Group { Head, Body, HairBack, HairSide, HairFront, HairInner };
inline bool isHair(Group g) { return g != Group::Head && g != Group::Body; }

using Weights = std::map<std::string, double>;
using Labels = std::map<std::string, std::string>;

struct LayerDef {
	std::string id, name, texture;
	std::vector<std::string> frames, visemes, bones;
	std::string mask, talk, browTex;
	double x = 0, y = 0, w = 0, h = 0, depth = 0;
	Group group = Group::Head;
	std::string role, clip, param, brows, toggle;
	std::optional<Vec2> pivot, range, rigid;         // pivot: 目が閉じる高さ、rigid: 吊り下がる層の根元
	bool webp = false;
	std::optional<Weights> blush, show, hide, toggleShow;
	std::optional<double> fall, fallEnd;
	bool roleIs(const char* prefix, const char* side) const { return role == std::string(prefix) + side; }
	bool roleStarts(const char* prefix) const { return role.compare(0, std::char_traits<char>::length(prefix), prefix) == 0; }
};

struct BrowLine { std::vector<double> x, bottom, lid, cap; };
struct Jaw { double top = 0, chin = 0, half = 0, open = 0, round = 0, wide = 0; double of(const std::string& kind) const; };

// 全身モデルの体の点 [x, y, 確度]
struct BodyAnchors {
	Vec3 hipL{}, hipR{}, ankleL{}, ankleR{};
	std::optional<Vec3> kneeL, kneeR;
	double groundY = 0;
	std::optional<double> hemY;
	std::optional<Vec2> hemX;
};

struct Anchors {
	double cx = 0, cy = 0, rx = 1, ry = 1;          // 頭の楕円
	Box face{};
	double neckY = 0, topY = 0, bottomY = 0, hairRootY = 0;
	std::optional<double> hairBottomY, collarY;
	std::vector<Box> eyes;
	std::vector<std::optional<Box>> brows;
	std::vector<std::optional<BrowLine>> browLines;
	bool hasBrows = false;
	std::optional<Jaw> jaw;
	std::optional<Box> chest;                        // cx, cy, rx, ry
	std::optional<BodyAnchors> body;
	std::optional<Box> frame;
};

struct ChainDef {
	std::string id;
	bool toBody = false;
	double depth = 0;
	std::vector<Vec2> points;
	Vec2 k{};
	double damp = 0, drive = 0, hang = 0, wind = 0;
	std::optional<double> freq, limit, sigma, reach;
	Weights bias;
};

// 動く部品 (rig.parts): 耳・頬・やわらかい塊
struct PartCut { bool axisX; double from, to; };
struct PartPin { std::vector<Vec2> line; double near_, far_; };
struct PartMask { double x0, y0, step; int w, h; std::vector<uint8_t> data; };
struct Lobe { Vec2 center, radius; };
enum class PartKind { Ear, Cheek, Mass };
struct PartDef {
	PartKind kind = PartKind::Ear;
	std::string id;
	std::vector<PartCut> cuts; std::vector<PartPin> pins; std::optional<PartMask> mask; std::vector<Group> avoid;
	double hz = 0, damp = 0, drive = 0;
	// 耳
	std::vector<Vec2> spine; Vec2 width{}; double feather = 0, bend = 0, maxAngle = 0, hang = 0, twitch = 0; Vec2 twitchEvery{ 5, 10 };
	// 頬
	Vec2 center{}, radius{}; double core = 0, inward = 0, press = 0, squish = 0, reach = 0;
	// 塊
	std::vector<Lobe> lobes; Vec3 band{}, head{}; double pairHz = 0, pairGain = 0, swing = 0, squash = 0, side = 0, lag = 0, breath = 0, talk = 0, max = 0;
};

using Spring5 = std::array<double, 5>;
struct Rig {
	double yaw = 0.27, pitch = 0.22, roll = 0.5, bulge = 0.6;
	Spring5 hairFront{ 140, 11, 0.022, 70, 7 }, hairBack{ 48, 5.5, 0.06, 24, 3.5 };
	std::optional<Spring5> hairSide;
	double hairLimit = 0.25;
	std::optional<Vec3> hairDrive;
	double wind = 1, breath = 1, sway = 1, brow = 0.06;
	double bodyYaw = 0.35, bodyRoll = 0.3, bodyBreath = 1;
	std::vector<ChainDef> chains;
	double pitchEase = 0.25, bulgeShape = 1;
	Vec2 drift{ 0.12, 0.08 };
	std::vector<double> bulgeExtent;                 // 3〜5 個。空なら 1,1,1
	std::optional<double> neckTwist; double neckReach = 0.45;
	std::optional<double> jaw;
	std::optional<double> lattice;
	std::vector<PartDef> parts;
};

struct ToggleDef { std::string id, group; bool on = true; std::string label; };
struct ExpressionDef { std::string id, label; Labels labels; };
struct BrowStyle { std::optional<double> overBangsAlpha; std::optional<Vec3> curve; };

struct ModelDef {
	std::string name;
	int version = 4;
	double canvasW = 0, canvasH = 0;
	Anchors anchors;
	std::vector<LayerDef> layers;
	Rig rig;
	Tuning tuning;
	BrowStyle browStyle;
	std::vector<ToggleDef> toggles;
	std::vector<ExpressionDef> expressions;
	std::string profileId, profileFacing;
	bool hasProfile = false, profileGlasses = false, openShut = false;
	std::string keyforms;
	// 配布者が求めるしるし: "" 無し / "livliv" / "text"
	std::string watermark, watermarkText;
	bool watermarkCenter = true;
	// 作者とライセンス (表示用)
	std::string author, license, licenseText;
	std::vector<std::string> warnings;

	double lattice() const {
		return rig.lattice ? *rig.lattice : std::max(6.0, jsRound(std::max(canvasW, canvasH) / 128));
	}
	const LayerDef* find(const std::string& id) const;
};

// 向きごとの «実際の形» (keyforms.json)
struct Keyforms {
	struct Key {
		int param = 0;                               // 0 angleX, 1 angleY, 2 diag
		double value = 0;
		std::map<std::string, std::shared_ptr<std::vector<int16_t>>> fields;
		std::vector<std::string> same;
	};
	double cell = 0, units = 0, turn = 1, nod = 1;
	int cols = 0, rows = 0;
	bool hermite = false;
	std::vector<Key> keys;
	std::map<std::string, std::shared_ptr<std::vector<uint8_t>>> mask;
	Vec2 sample(const std::vector<int16_t>& f, double x, double y) const;
	double sampleMask(const std::vector<uint8_t>& m, double x, double y) const;
};

// 不正な入力は Error を投げる
ModelDef readModel(const std::string& json, const std::string& lang);
// 読めない形なら nullptr
std::shared_ptr<Keyforms> readKeyforms(const std::string& json);

struct Limits {
	static constexpr double canvas = 8192;
	static constexpr size_t layers = 512, images = 2048, expressions = 256, eyes = 16, chains = 64, points = 256;
	static constexpr int texture = 8192;
	static constexpr double texels = 64.0 * 1048576, vertices = 2097152, skinned = 1048576;
	static constexpr size_t modelJson = 4u << 20, keyforms = 32u << 20;
	static constexpr double partVertices = 262144, partWork = 4194304;
};

} // namespace livliv
