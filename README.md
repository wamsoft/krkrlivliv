# krkrlivliv

[LivLiv Player](https://github.com/livliv-dev/player) の 2.5D キャラクター ( `model.json` のフォルダ、または `.livliv` ファイル ) を
吉里吉里Z で動かすプラグインです。瞬き・呼吸・視線・髪揺れ・表情・動作・口パクを、1 枚絵を分けた画像から作ります。

`src/core/` は LivLiv Player 0.7.4 の計算部分を C++ へ移植したもので、吉里吉里にも描画 API にも依存しません。
描画は本体の 2D メッシュ描画口 ( `TVPGpuDrawMesh2D` ) だけを使うので、**OpenGL ES 版の本体と SDL_GPU 版の本体
( `KRKRZ_CANVAS_GPU=ON` ) で同じ DLL が動きます**。独自のシェーダーはありません。

## 使い方

`render()` は「いま描いている Canvas」へ描きます。描画デバイスの `onDraw`、または `GLCompositor.capture` の
コールバックの中で呼んでください ( それ以外では何も描かずに false を返します )。

```tjs
Plugins.link("krkrlivliv.dll");

var chara = new LivLivPlayer();
chara.load("chara/model.json");      // .livliv でもよい
chara.fit(0, 0, 640, 960);           // 描画先のこの枠に、下辺を揃えて収める

// レイヤーへ描く
var comp = new GLCompositor(window);
function drawChara(w, h, chara) { chara.render(); }

function onFrame(ms) {               // 毎フレーム。ms = 前回からのミリ秒
    chara.progress(ms);
    comp.capture(layer, drawChara, chara, 0);
}

chara.setExpression("smile");        // chara.expressions の id
chara.act("nod");                    // chara.actions の名前
chara.setMouth(level);               // 音量 0〜1 を毎フレーム渡す
```

描画先の Canvas の行列とクリップも効きます。API の一覧は [manual.tjs](manual.tjs) にあります。

## 透かし

モデルが透かし ( LivLiv のロゴ、または作者の文字 ) を求めている場合は、キャラクターの右下に必ず描きます。
これは形式の仕様が定めるもので、消す設定はありません。

## 原典に無い・違うところ

- 音声の解析、文字からの口パク、カメラによる追従、VRM の表示は含みません。口は `setMouth` に開きと形を渡します
- `progress` は 1 回で最大 1 秒ぶん進めます ( 長く止まったあとに動きが飛びません )

## ビルド

`src/plugins/krkrlivliv` に置いた状態で単体でビルドできます ( vcpkg が必要 )。

```powershell
cmake --preset x64-windows
cmake --build --preset x64-windows --config Release
```

`licenses/` を変えたら `src/LicensesGen.cpp` を作り直します ( krkrz_dev の直下で実行 )。

```powershell
python src/core/licenses/gen_licenses_c.py --mode plugin --manifest src/plugins/krkrlivliv/licenses/manifest.json --out src/plugins/krkrlivliv/src/LicensesGen.cpp --func RegisterKrkrLivLivLicenses
```

## ライセンス

Apache License 2.0 です ( [LICENSE](LICENSE)、[NOTICE](NOTICE) )。
**キャラクターのデータは別です**。LivLiv のリポジトリにあるキャラクターには専用の利用条件があり、
Apache License の対象ではありません。使う前に、それぞれのモデルの条件 ( `license` / `licenseText` ) を確かめてください。
