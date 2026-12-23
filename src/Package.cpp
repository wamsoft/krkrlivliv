#include "Package.h"
#include "core/Zip.h"
#include <atomic>
#include <functional>
#include <map>
#include <system_error>
#include <thread>
#include <png.h>
#include <webp/decode.h>

using namespace livliv;
using Bytes = std::vector<uint8_t>;

std::string ToUtf8(const ttstr& s) {
	const tjs_int n = TVPWideCharToUtf8String(s.c_str(), nullptr); if (n <= 0) return std::string();
	std::string r((size_t)n + 1, '\0'); TVPWideCharToUtf8String(s.c_str(), &r[0]); r.resize(n); return r;
}
ttstr FromUtf8(const std::string& s) {
	const tjs_int n = TVPUtf8ToWideCharString(s.c_str(), nullptr); if (n <= 0) return ttstr();
	std::vector<tjs_char> r((size_t)n + 1, 0); TVPUtf8ToWideCharString(s.c_str(), r.data()); return ttstr(r.data(), n);
}

namespace {

constexpr size_t MAX_FILE = 512u << 20;

Bytes readStorage(const ttstr& name) {
	iTJSBinaryStream* s = TVPCreateStream(name, TJS_BS_READ);
	if (!s) throw Error("cannot open " + ToUtf8(name));
	struct Close { iTJSBinaryStream* s; ~Close() { s->Destruct(); } } close{ s };
	const tjs_uint64 size = s->GetSize(); if (size > MAX_FILE) throw Error(ToUtf8(name) + " is too large");
	Bytes d((size_t)size); size_t at = 0;
	while (at < d.size()) { const tjs_uint n = s->Read(d.data() + at, (tjs_uint)(d.size() - at)); if (!n) throw Error("cannot read " + ToUtf8(name)); at += n; }
	return d;
}

void checkSize(int w, int h, const std::string& name) {
	if (w <= 0 || h <= 0 || w > Limits::texture || h > Limits::texture) throw Error(name + " is too large a picture");
}
ImagePtr decode(const Bytes& d, const std::string& name) {
	auto im = std::make_shared<Image>();
	if (d.size() > 8 && !png_sig_cmp(d.data(), 0, 8)) {
		png_image p{}; p.version = PNG_IMAGE_VERSION;
		if (!png_image_begin_read_from_memory(&p, d.data(), d.size())) throw Error(name + " cannot be read: " + p.message);
		if (p.width > (unsigned)Limits::texture || p.height > (unsigned)Limits::texture) { png_image_free(&p); checkSize(Limits::texture + 1, 1, name); }
		p.format = PNG_FORMAT_RGBA; im->w = (int)p.width; im->h = (int)p.height; im->rgba.resize((size_t)im->w * im->h * 4);
		if (!png_image_finish_read(&p, nullptr, im->rgba.data(), 0, nullptr)) throw Error(name + " cannot be read: " + p.message);
		return im;
	}
	if (!WebPGetInfo(d.data(), d.size(), &im->w, &im->h)) throw Error(name + " is not a WebP or PNG picture");
	checkSize(im->w, im->h, name); im->rgba.resize((size_t)im->w * im->h * 4);
	if (!WebPDecodeRGBAInto(d.data(), d.size(), im->rgba.data(), im->rgba.size(), im->w * 4)) throw Error(name + " cannot be read");
	return im;
}

// 画像の展開は互いに独立なので手分けする (最初の失敗を呼び出し元へ返す)
void parallel(size_t n, const std::function<void(size_t)>& f) {
	const size_t hw = std::max(1u, std::thread::hardware_concurrency()), threads = std::min<size_t>({ n, hw, 8 });
	std::atomic<size_t> next{ 0 }; std::vector<std::exception_ptr> errors(n);
	auto run = [&] { for (size_t i; (i = next++) < n;) try { f(i); } catch (...) { errors[i] = std::current_exception(); } };
	std::vector<std::thread> pool;
	try { for (size_t i = 1; i < threads; i++) pool.emplace_back(run); } catch (const std::system_error&) {}   // 作れなければ残りだけで進める
	run(); for (std::thread& t : pool) t.join();
	for (const auto& e : errors) if (e) std::rethrow_exception(e);
}

// 文字の透かし: 吉里吉里の Font / ImageFunction で白い文字と影の画像にする
void paintMarkText(LivLivPackage& p) {
	tTJSVariant fn, r[4];
	TVPExecuteExpression(TJS_W("function(text) { var f = new Font(); f.height = 48; f.bold = true; var p = 24, w = Math.min(4096, f.getTextWidth(text) + p * 2), h = f.getTextHeight(text) + p * 2;")
		TJS_W(" var b = new Bitmap(w, h, 32); ImageFunction.fillRect(b, 0); ImageFunction.drawText(b, f, p, p, text, 0xffffff, 217, true, dfAlpha, 1024, 0, 12, 0, 0); return b; }"), &fn);
	tTJSVariant text(FromUtf8(p.model.watermarkText)), bmp, *args[] = { &text };
	tTJSVariantClosure c = fn.AsObjectClosureNoAddRef();
	if (TJS_FAILED(c.FuncCall(0, nullptr, nullptr, &bmp, 1, args, nullptr)) || bmp.Type() != tvtObject) throw Error("the text mark cannot be drawn");
	static const tjs_char* const names[4] = { TJS_W("width"), TJS_W("height"), TJS_W("buffer"), TJS_W("bufferPitch") };
	tTJSVariantClosure b = bmp.AsObjectClosureNoAddRef(); for (int i = 0; i < 4; i++) b.PropGet(0, names[i], nullptr, &r[i], nullptr);
	auto im = std::make_shared<Image>(); im->w = (int)r[0].AsInteger(); im->h = (int)r[1].AsInteger(); im->rgba.resize((size_t)im->w * im->h * 4);
	const uint8_t* src = reinterpret_cast<const uint8_t*>((tjs_intptr_t)r[2].AsInteger()); const tjs_int64 pitch = r[3].AsInteger();
	for (int y = 0; y < im->h; y++) for (int x = 0; x < im->w; x++) { const uint8_t* s = src + pitch * y + 4 * x; uint8_t* d = &im->rgba[4 * ((size_t)y * im->w + x)]; d[0] = s[2]; d[1] = s[1]; d[2] = s[0]; d[3] = s[3]; }
	p.markText = im; p.markSize = 48; p.markPad = 24;
}

} // namespace

std::shared_ptr<const LivLivPackage> LoadLivLivPackage(const ttstr& name, const std::string& lang) {
	Bytes first = readStorage(name); std::function<Bytes(const std::string&)> read; std::string json;
	if (Zip::is(first)) {
		auto zip = std::make_shared<Zip>(std::move(first)); std::string base; bool found = false;
		for (const std::string& n : zip->names()) {      // パッケージの根元 (いちばん浅い model.json のあるところ)
			const size_t cut = n.find_last_of('/'); if (n.substr(cut == std::string::npos ? 0 : cut + 1) != "model.json") continue;
			const std::string b = cut == std::string::npos ? std::string() : n.substr(0, cut + 1); if (!found || b.size() < base.size()) base = b; found = true;
		}
		if (!found) throw Error("it has no model.json");
		const Bytes j = zip->read(base + "model.json"); json.assign(j.begin(), j.end());
		read = [zip, base](const std::string& f) { return zip->read(base + f); };
	} else {
		json.assign(first.begin(), first.end());
		ttstr dir = TVPExtractStoragePath(TVPGetPlacedPath(name)); read = [dir](const std::string& f) { return readStorage(dir + FromUtf8(f)); };
	}
	auto p = std::make_shared<LivLivPackage>(); p->model = readModel(json, lang);

	// 読み込みは順に、展開は手分けして行う。同じ画像は 1 度だけ展開する
	std::map<std::string, size_t> index; std::vector<std::string> names; std::vector<Bytes> raw;
	auto want = [&](const std::string& f) { if (!f.empty() && index.emplace(f, names.size()).second) { names.push_back(f); raw.push_back(read(f)); } };
	for (const LayerDef& L : p->model.layers) { want(L.texture); for (const std::string& f : L.frames) want(f); want(L.mask); want(L.talk); want(L.browTex); }
	std::vector<ImagePtr> images(names.size()); parallel(names.size(), [&](size_t i) { images[i] = decode(raw[i], names[i]); Bytes().swap(raw[i]); });
	auto image = [&](const std::string& f) { return f.empty() ? ImagePtr() : images[index[f]]; };
	for (const LayerDef& L : p->model.layers) { LayerImages q; q.main = image(L.texture); for (const std::string& f : L.frames) q.frames.push_back(image(f)); q.mask = image(L.mask); q.talk = image(L.talk); q.brow = image(L.browTex); p->images.push_back(std::move(q)); }

	if (!p->model.keyforms.empty()) try { const Bytes k = read(p->model.keyforms); p->keyforms = readKeyforms(std::string(k.begin(), k.end())); } catch (const std::exception& e) { p->model.warnings.push_back(std::string("keyforms are not used: ") + e.what()); }
	if (p->model.watermark == "text" && !p->model.watermarkText.empty()) paintMarkText(*p);
	return p;
}
