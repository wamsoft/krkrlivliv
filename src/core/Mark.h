// キャラクターのパッケージが指定する透かし (meta.watermark)。準拠プレイヤーは必ず描く
#pragma once
#include "Puppet.h"

namespace livliv {

class Mark {
public:
	// 作者の文字の透かし (白 0.85 + 影)。img は文字の画像、size は文字の高さ、pad は文字の周りの余白 (どれも画像の px)
	void setText(ImagePtr img, double size, double pad);
	void setLogo(bool center);
	bool active() const { return kind != Kind::None; }
	const std::vector<ImagePtr>& textures() const { return tex; }
	// frame: 合わせる枠 (モデルの座標)、unit: 画面の 1px がモデルの座標でいくつか、ms: 時刻 (ロゴの目が瞬く)
	void draw(DrawList& out, const Box& frame, double unit, double ms) const;

private:
	enum class Kind { None, Logo, Text } kind = Kind::None;
	bool center = false; double textSize = 1, textPad = 0;
	std::vector<ImagePtr> tex;
};

} // namespace livliv
