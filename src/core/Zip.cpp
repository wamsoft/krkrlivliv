#include "Zip.h"
#include <zlib.h>

namespace livliv {

namespace {
constexpr size_t MAX_ENTRIES = 4096, MAX_BYTES = 512u << 20;
uint32_t u16(const std::vector<uint8_t>& d, size_t o) { if (o + 2 > d.size()) throw Error("the package is damaged"); return d[o] | d[o + 1] << 8; }
uint32_t u32(const std::vector<uint8_t>& d, size_t o) { return u16(d, o) | u16(d, o + 2) << 16; }
bool leaves(const std::string& p) {
	if (p.empty() || p[0] == '/' || p.find(':') != std::string::npos) return true;
	for (size_t i = 0; i <= p.size();) { size_t e = p.find('/', i); if (e == std::string::npos) e = p.size(); const std::string s = p.substr(i, e - i); if (s == ".." || s == ".") return true; i = e + 1; }
	return false;
}
}

Zip::Zip(std::vector<uint8_t> data) : d(std::move(data)) {
	size_t e = std::string::npos;
	for (size_t i = d.size() >= 22 ? d.size() - 22 : 0, n = 0; d.size() >= 22 && n <= 0xffff; i--, n++) { if (u32(d, i) == 0x06054b50) { e = i; break; } if (!i) break; }
	if (e == std::string::npos) throw Error("this is not a ZIP (no end record)");
	const size_t count = u16(d, e + 10); size_t o = u32(d, e + 16), total = 0;
	if (count == 0xffff || o == 0xffffffffu) throw Error("ZIP64 packages are not supported");
	if (count > MAX_ENTRIES) throw Error("the package has too many entries");
	for (size_t n = 0; n < count; n++) {
		if (u32(d, o) != 0x02014b50) throw Error("the package is damaged (central directory)");
		const uint32_t flags = u16(d, o + 8), method = u16(d, o + 10); const size_t csize = u32(d, o + 20), usize = u32(d, o + 24), nlen = u16(d, o + 28), extra = u16(d, o + 30), comment = u16(d, o + 32), local = u32(d, o + 42);
		if (o + 46 + nlen > d.size()) throw Error("the package is damaged (central directory)");
		std::string name(d.begin() + o + 46, d.begin() + o + 46 + nlen); std::replace(name.begin(), name.end(), '\\', '/'); o += 46 + nlen + extra + comment;
		if (name.empty() || name.back() == '/' || name.compare(0, 9, "__MACOSX/") == 0) continue;
		if (leaves(name)) throw Error("the package holds a path outside itself");
		if (flags & 1) throw Error(name + " is encrypted");
		if (method != 0 && method != 8) throw Error(name + " is compressed in a way that is not supported");
		if ((total += usize) > MAX_BYTES) throw Error("the package is too large");
		if (u32(d, local) != 0x04034b50) throw Error("the package is damaged (" + name + ")");
		const size_t start = local + 30 + u16(d, local + 26) + u16(d, local + 28);
		if (start > d.size() || csize > d.size() - start || (method == 0 && csize != usize)) throw Error("the package is damaged (" + name + ")");
		if (!files.emplace(name, Entry{ start, csize, usize, method == 8 }).second) throw Error(name + " is in the package twice");
	}
}
std::vector<uint8_t> Zip::read(const std::string& name) const {
	const auto it = files.find(name); if (it == files.end()) throw Error(name + " is not in the package");
	const Entry& f = it->second; if (!f.deflated) return std::vector<uint8_t>(d.begin() + f.start, d.begin() + f.start + f.csize);
	std::vector<uint8_t> out(f.usize + 1); z_stream z{}; if (inflateInit2(&z, -MAX_WBITS) != Z_OK) throw Error("zlib failed");
	z.next_in = const_cast<Bytef*>(d.data() + f.start); z.avail_in = (uInt)f.csize; z.next_out = out.data(); z.avail_out = (uInt)out.size();
	const int r = inflate(&z, Z_FINISH); const size_t n = z.total_out; inflateEnd(&z);
	if (r != Z_STREAM_END || n != f.usize) throw Error("the package is damaged (" + name + ")");
	out.resize(n); return out;
}

} // namespace livliv
