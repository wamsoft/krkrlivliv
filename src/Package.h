// キャラクターのパッケージ (.livliv / フォルダ) を吉里吉里のストレージから読む
#pragma once
#include "tp_stub.h"
#include "core/Puppet.h"

struct LivLivPackage {
	livliv::ModelDef model;
	std::vector<livliv::LayerImages> images;     // model.layers と同じ並び
	std::shared_ptr<livliv::Keyforms> keyforms;
	livliv::ImagePtr markText;                   // 文字の透かしの画像
	double markSize = 0, markPad = 0;
};

// name は .livliv (ZIP)・フォルダの中の model.json のどちらか。読めなければ livliv::Error
std::shared_ptr<const LivLivPackage> LoadLivLivPackage(const ttstr& name, const std::string& lang);

std::string ToUtf8(const ttstr& s);
ttstr FromUtf8(const std::string& s);
