// .livliv (ZIP) の読み込み。無圧縮と deflate だけ。暗号化・ZIP64・外を指すパスは受け付けない
#pragma once
#include "Common.h"

namespace livliv {

class Zip {
public:
	static bool is(const std::vector<uint8_t>& d) { return d.size() > 22 && d[0] == 'P' && d[1] == 'K' && (d[2] == 3 || d[2] == 5); }
	explicit Zip(std::vector<uint8_t> data);
	bool has(const std::string& name) const { return files.count(name) != 0; }
	std::vector<uint8_t> read(const std::string& name) const;
	std::vector<std::string> names() const { std::vector<std::string> n; for (const auto& f : files) n.push_back(f.first); return n; }

private:
	struct Entry { size_t start, csize, usize; bool deflated; };
	std::vector<uint8_t> d;
	std::map<std::string, Entry> files;
};

} // namespace livliv
