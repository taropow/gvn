# GVN Image Viewer

Windows 10/11 x64用の軽量な画像ビューアです。C++20・Win32・Direct2Dで実装しています。

[バージョンごとの変更履歴](CHANGELOG.md) · [操作説明](docs/gvn-manual.md)

## 使い始める

リポジトリには[配布用EXE](portable/GVN.exe)と必要な同梱ファイルを`portable/`に含めています。リポジトリのZIPをダウンロードした場合は、`portable`フォルダー内の`GVN.exe`を起動してください。

配布版は **0.88.1** です。配布ZIP `GVN-0.88.1.zip` を受け取った場合は、全体を展開して `GVN.exe` を起動してください。インストーラー、Python、開発ツール、追加プラグインは不要です。

画像をウィンドウへドロップするか、Ctrl+Oで開けます。操作説明はF1またはツールバーの「？」で開きます。[操作説明を読む](docs/gvn-manual.md)。

配布物は実行ファイル・操作説明・アイコン・チェックサム・第三者ライセンスだけです。ソースコード、開発資料、テストデータ、検証画像、個人設定は配布ZIPに含めません。ZIP全体を展開して使用してください。

## 主な機能

- PNG・JPEG・BMP・TIFF・ICO・PSD・WebPの表示、GIF・APNG・WebPのアニメーション再生、ZIP内画像の閲覧。
- PNG・JPEG・BMP・GIF・WebPへの保存。WebPは可逆圧縮と透明度の保持に対応。
- ホイールでズーム、画像送り、手のひら移動、全画面、スライドショー。
- Alphaを保持するコピー・貼り付け、画像ファイルとしてのドラッグ出力。
- 選択範囲、移動・自由変形、トリミング、ペン、文字入れ、色調整、Undo/Redo。
- ライト／ダークテーマ、キー・マウス割り当て、メニューのカスタマイズ。

PSDは保存済みの合成画像を表示します。対応する色モードなどの制限は[操作説明](docs/gvn-manual.md)を参照してください。MassiGraを参考に開発していますが、完全互換ではありません。

設定は`%LOCALAPPDATA%\GVN\settings.ini`に保存します。利用者ごとの設定を配布物へ同梱しません。

## 開発・ビルド

Visual Studio Build Tools 2022の「C++によるデスクトップ開発」、CMake、Python、Rust（MSVC x64、1.86以降）を使用します。AVIF用のlibaomをビルドするには、NASM（またはYasm）とPerlも必要です。ビルドを実行するシェルの `PATH` から `nasm`（または `yasm`）と `perl` を実行できる状態にしてください。

PNG・JPEGなどの依存ライブラリは `third_party` に同梱しています。AVIF用のlibavifとlibaomは、CMakeが固定バージョンのソースを取得します。SVGの描画ライブラリはCargoで取得し、`src/svg_renderer/Cargo.lock` に固定した版を本体へ静的リンクします。

```powershell
powershell -NoProfile -File tools/build.ps1
powershell -NoProfile -File tools/package.ps1 -BuildDirectory ./build -SkipDailyUpdate
```

配布ZIPは`dist/GVN-<バージョン>.zip`に生成します。`-SkipDailyUpdate`を省略すると開発環境の普段使い用フォルダーも更新します。ビルド・検証用のソースや資料はリポジトリに保存します。

- [配布物の構成と検証](docs/gvn-distribution.md)
- [以前の開発記録](docs/gvn-release-history.md)
- [機能対応表](docs/gvn-feature-matrix.md)・[作業リスト](docs/gvn-worklist.md)
- [第三者ライブラリの使用版](third_party/manifest.json)
