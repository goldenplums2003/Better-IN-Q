# Better-IN-Q

[中文](README.md) | [English](README_EN.md)

『モンスターハンター：ワールド アイスボーン』（PC 版 15.23.00）用の高速リスタートプラグインです。IN-Q をゲーム内で動くようにしたものです。

[Stracker's Loader](https://www.nexusmods.com/monsterhunterworld/mods/1982) で読み込まれ、ゲームと同時に動作するため、別のソフトを起動する必要はありません。
ゲーム中にショートカットキーでパネルを開き、すべてコントローラーで操作できます。

## 謝辞

**リスタートの中核となる処理は、IN-Q の原作者 年糕狗三世 氏によるものです**（bilibili 動画 BV1yz2PBNEWn）。改変版の再配布は原作者が許可しています。
移植元は、QCanon 氏が中国語化・改変した CheatEngine 版です（[QCAY1145/AutoCE-INQ-For-MHW](https://github.com/QCAY1145/AutoCE-INQ-For-MHW)）。

Better-IN-Q は画面、不具合の修正、使い勝手を改善したもので、中核の処理の開発には関わっていません。ぜひ原作者を応援してください。

## 機能

- 現在のクエストをワンボタンでリスタート（初期設定はコントローラーの LB+RB+LT+RT）。直接リスタート / 拠点に戻ってから受注 / 受注のみ から選択可能
- リスタート時にセットを自動で適用：装備マイセット、アイテムマイセット、ネコ飯、クエスト。クエストを「その場で着替え」にすると、リスタートせずその場で適用
- セットのネコ飯に「現在のネコ飯」を選ぶと、自分で食べたネコ飯をリスタート後も引き継ぎ
- ネコ飯のページで「適用」したネコ飯を毎回使用。ゲーム内で自分で食べたものを優先。セットのネコ飯はリスタート時のみ使用
- 拠点へのリセットだけを行うショートカットキー（初期設定では未設定）
- 表示言語：中文 / English / 日本語。「設定」のタイトルの右側で切り替え。初回起動時は Windows の表示言語に従います（ログと設定ファイルの説明も切り替わります）
- パネルのボタン名は Xbox と PlayStation の表記を切り替え可能
- ワンクリック更新：「設定」の一番下のボタンで、このリポジトリの Release から最新版をダウンロードし、ゲームの再起動後に反映。通信はボタンを押したときだけで、設定はそのまま残ります
- ゲーム内パネル（コントローラーは View+Menu、キーボードは Insert）：クエスト変更（名前または ID で検索）、セット変更、ネコ飯変更、設定
- パネルの表示中は、コントローラー、キーボード、マウスの入力がゲームに届かず、マウスでパネルを操作できます。クエストの検索や名前の入力では日本語入力も使えます
- 元の IN-Q との違い：プラグイン化によりゲームを検出できない問題を解消。並べ替えたアイテムマイセットが正しく適用されない問題、黒龍戦の開始時に装衣が脱げる問題、討伐時の演出が終わる前にリスタートすると音が小さくなる・こもる・消える問題を修正

## 導入方法

1. Stracker's Loader を導入します（ゲームフォルダーに `dinput8.dll` と `loader.dll` が必要です）。
2. Release から `Better-IN-Q vX.Y.Z.zip` をダウンロードし、ゲームフォルダーに展開します。
3. ゲームを起動し、拠点でチャット欄に「Better-IN-Q x.y.z 準備完了」と表示されれば導入完了です。

設定は `nativePC\plugins\BetterINQ\BetterINQ.ini` に自動で保存されます。ログは同じフォルダーの `BetterINQ.log` です。
IN-Q.exe と同時に使用しないでください。
パネルは DirectX 11 と DirectX 12 の両方に対応しています。

## ビルド

[w64devkit](https://github.com/skeeto/w64devkit)（MinGW-w64、静的リンク）が必要です。`build.sh` での既定のパスは `D:\w64devkit` です。

```sh
sh build.sh all        # out/BetterINQ.dll をビルドし、すべてのテストを実行
sh install.sh          # ゲームフォルダーに導入（ゲームの起動中は中止）
py -3 tools/make_zip.py   # 配布用 zip を作成
```

`src/quests.inc` は、上記の INQ.CT から `tools/gen_quests.py` で生成したものです（ピンインを含み、Windows 付属の ICU を使用）。
再生成する場合は、CT を `reference_INQ_QCanon.CT` という名前でリポジトリの最上位に置いてください。

## 構成

| パス | 内容 |
| --- | --- |
| `src/main.cpp` | プラグインの入口、メインループ、ショートカットキー |
| `src/inq.*` | リスタートの状態管理とゲームへのフック（INQ.CT から移植） |
| `src/hook.*` | コードのフックと関数ポインターの置換 |
| `src/overlay.*` | DXGI Present をフックし、Dear ImGui でパネルを描画（D3D11 / D3D12） |
| `src/ui.*` | パネルの画面 |
| `src/strings.inc` / `src/logtext.inc` / `src/lang.h` | 画面の文字、ログと設定ファイルの説明（中 / 英 / 日）、言語の切り替え |
| `src/updater.*` | ワンクリック更新：ダウンロード、検証、プラグインの差し替え |
| `src/padfilter.*` / `src/kbmfilter.*` / `src/cursorfilter.*` | パネル表示中にゲームへの入力を遮断し、ゲームによるマウスの移動を防止 |
| `src/config.*` / `src/input.*` / `src/gamedata.*` | 設定ファイル、ショートカットキー、クエスト一覧 |
| `src/earfix.h` | 音が消える問題の修正 |
| `src/filelog.*` | 調査用：ゲームが読み込む音声ファイルをログに記録（初期設定はオフ） |
| `src/audiodiag.*` / `src/akmeter.*` / `src/envinfo.*` | 調査用：音声診断（初期設定はオフ、`AudioDiag=1` で有効） |
| `tests/` | 単体テスト（`build.sh all` で実行） |
| `third_party/imgui/` | [Dear ImGui](https://github.com/ocornut/imgui)（MIT ライセンス。同梱の LICENSE.txt を参照） |

## ライセンス

[MIT](LICENSE)。`third_party/imgui/` は Dear ImGui で、独自の MIT ライセンスに従います（著作権は各作者に帰属）。
