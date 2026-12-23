// 描画の列 (livliv::DrawList) を本体の 2D メッシュ描画口 (TVPGpuDrawMesh2D) へ渡す。
// GPU モード (SDL_GPU) と OpenGL ES 版の本体のどちらでも同じ DLL で描ける。
#pragma once
#include "tp_stub.h"
#include "core/Puppet.h"

// 本体に作らせた 1 枚のテクスチャ。同じ画像はプレイヤーどうしで共有する
class GpuTexture {
public:
	static std::shared_ptr<GpuTexture> get(const livliv::ImagePtr& image);
	~GpuTexture();
	bool upload();
	void* handle() const { return handle_; }
private:
	explicit GpuTexture(const livliv::ImagePtr& i) : image(i) {}
	livliv::ImagePtr image; void* handle_ = nullptr;
};

class GpuSink {
public:
	static bool available();
	// matrix: x' = m0*x + m2*y + m4, y' = m1*x + m3*y + m5。描画中の Canvas が無ければ false
	bool draw(const livliv::DrawList& list, const std::vector<std::shared_ptr<GpuTexture>>& textures, const double matrix[6]);
private:
	std::vector<tTVPGpuMesh2DItem> items;
};
