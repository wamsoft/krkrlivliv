#include "GpuSink.h"
#include <cstring>

#ifndef TVP_HAS_GPU_MESH2D_API
#error "tp_stub が古い: TVPGpuDrawMesh2D (TVP_HAS_GPU_MESH2D_API) を持つ tp_stub が要る"
#endif

using namespace livliv;

namespace { std::map<const Image*, std::weak_ptr<GpuTexture>>& shared() { static std::map<const Image*, std::weak_ptr<GpuTexture>> m; return m; } }

std::shared_ptr<GpuTexture> GpuTexture::get(const ImagePtr& image) {
	if (!image || image->empty()) return nullptr;
	auto& slot = shared()[image.get()]; if (auto t = slot.lock()) return t;
	std::shared_ptr<GpuTexture> t(new GpuTexture(image)); if (!t->upload()) { shared().erase(image.get()); return nullptr; }
	slot = t; return t;
}
GpuTexture::~GpuTexture() { shared().erase(image.get()); if (handle_) TVPGpuReleaseMesh2DTexture(handle_); }
bool GpuTexture::upload() {
	// 縮小して描くことが多いのでミップマップを持たせる。縁がにじまないよう α を掛けてから送る
	const Image& im = *image; if (!handle_) handle_ = TVPGpuCreateMesh2DTexture(im.w, im.h, TVP_MESH2D_TEXTURE_MIPMAPS); if (!handle_) return false;
	std::vector<uint8_t> px(im.rgba.size());
	for (size_t i = 0; i < px.size(); i += 4) { const unsigned a = im.rgba[i + 3]; for (int k = 0; k < 3; k++) { const unsigned v = im.rgba[i + k] * a + 128; px[i + k] = (uint8_t)((v + (v >> 8)) >> 8); } px[i + 3] = (uint8_t)a; }
	return TVPGpuUpdateMesh2DTexture(handle_, 0, 0, im.w, im.h, px.data(), im.w * 4, TVP_MESH2D_PIXEL_RGBA);
}

bool GpuSink::available() {
	// 描画口の有無は関数表で見る。関数表の無い古い本体ではデバイスで見る
	try { return TVPGpuGetHostApi() != nullptr; } catch (...) {}
	try { return TVPGpuGetDevice() != nullptr; } catch (...) { return false; }
}

bool GpuSink::draw(const DrawList& list, const std::vector<std::shared_ptr<GpuTexture>>& textures, const double M[6]) {
	if (list.items.empty()) return true;
	items.clear(); items.reserve(list.items.size());
	for (const DrawItem& d : list.items) {
		tTVPGpuMesh2DItem it; std::memset(&it, 0, sizeof(it)); it.colorScale = 1; it.alphaMul = 1; it.stencilRef = d.ref;
		if (d.stencil == Stencil::Write && d.indexCount == 0) { it.type = TVP_MESH2D_ITEM_CLEAR_STENCIL; it.stencilRef = 0; items.push_back(it); continue; }
		if (d.texture < 0 || d.texture >= (int)textures.size() || !textures[d.texture] || !d.indexCount) continue;
		it.type = TVP_MESH2D_ITEM_DRAW; it.texture = textures[d.texture]->handle(); it.firstIndex = d.firstIndex; it.indexCount = d.indexCount;
		if (d.stencil == Stencil::Write) {
			// 閾値は 1 回の描画で 1 つなので、項目ごとの cut は α をずらして表す
			it.stencil = TVP_MESH2D_STENCIL_WRITE; it.flags = TVP_MESH2D_FLAG_ALPHA_MULADD; it.alphaAdd = 0.5f - d.cut;
		} else if (d.stencil == Stencil::Test) it.stencil = TVP_MESH2D_STENCIL_TEST;
		switch (d.blend) {
		case Blend::Normal: it.blend = TVP_MESH2D_BLEND_PREMULTIPLIED; break;
		case Blend::Add: it.blend = TVP_MESH2D_BLEND_ADD; break;
		case Blend::Multiply:
			it.blend = TVP_MESH2D_BLEND_MULTIPLY; it.filter = TVP_MESH2D_FILTER_BLEND; it.post = TVP_MESH2D_POST_MUL_ALPHA;
			for (int k = 0; k < 3; k++) it.filterColor[k] = 1 - d.absorb[k];
			it.filterColor[3] = 1; break;
		}
		items.push_back(it);
	}
	tTVPGpuMesh2DBatch b; std::memset(&b, 0, sizeof(b)); b.size = sizeof(b); b.itemSize = sizeof(tTVPGpuMesh2DItem); b.opacity = 1; b.maskThreshold = 0.5f;
	const double m[6] = { M[0] * list.s, M[1] * list.s, M[2] * list.s, M[3] * list.s, M[0] * list.tx + M[2] * list.ty + M[4], M[1] * list.tx + M[3] * list.ty + M[5] };
	for (int i = 0; i < 6; i++) b.matrix[i] = (float)m[i];
	b.positions = list.positions.data(); b.texCoords = list.texCoords.data(); b.colors = list.colors.data(); b.vertexCount = (tjs_uint32)(list.positions.size() / 2);
	b.indices = list.indices.data(); b.indexCount = (tjs_uint32)list.indices.size(); b.items = items.data(); b.itemCount = (tjs_uint32)items.size();
	return items.empty() || TVPGpuDrawMesh2D(&b);
}
