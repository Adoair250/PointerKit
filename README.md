# PointerKit

マウス・トラックボール・タッチパッド・キーボードの操作を便利にする、Windows 用の常駐ソフトです。
ボタンの割り当てとトラックボールでのスクロールを 1 本でこなし、インストールは不要です。

**[ダウンロード（最新バージョン）](../../releases/latest)**　｜　Windows 10 / 11（64ビット）　｜　無料

<!-- スクリーンショット：docs/screenshot.png を置いたら下の行を有効にしてください -->
<!-- ![設定画面](docs/screenshot.png) -->

## できること

| 機能 | 内容 |
|---|---|
| ボタン割り当て | 各ボタンを、キー入力（Ctrl+W など）、戻る／進む、ウィンドウ操作、ホイール操作などに変更 |
| 長押し・2回押し | 同じボタンでも、長押し・すばやい2回押しで別の動作に |
| 同時押し | 「左を押しながら進む」のような組み合わせに動作を割り当て（スクロールに使うボタンを押さえる側にもできます） |
| ボールスクロール | ボタンを押しながらボールを動かして縦・横にスクロール（速さ・加速・慣性を調整可能） |
| ジェスチャー | ボタンを押したままマウスを動かして、戻る・進む・タブを閉じるなど |
| 画面の四隅 | カーソルを角に当てて、タスクビューやデスクトップ表示などを実行 |
| タッチパッドの辺 | ノートPCのタッチパッドの辺をなぞって、音量・明るさ・スクロールなどを操作 |
| US配列キーボード | Windows は日本語配列のまま、US配列キーボードで刻印どおりに入力（接続中だけ自動で切り替え） |
| マウスごとの設定 | マウスを何台か使うとき、マウスごとに別の設定を持ち、動かしたマウスに合わせて自動で切り替え（マウスに名前も付けられます） |
| カーソルの速さ | マウスカーソルの速さと加速を変更（マウスごとにも設定可。終了すると Windows の元の設定に戻ります） |
| 新しいバージョンの確認 | 新しいバージョンが出たら知らせ、ボタン1つでダウンロード・確認（SHA-256）・入れ替え・再起動（オンにしたときだけ） |
| そのほか | ボタン確認表示、ダークモード、設定の書き出し・読み込み |

X-Mouse Button Control と W10Wheel、USkey2JP の役割を 1 本にまとめたものです。
マウス・トラックボールの機種は問いません（左・右・中・戻る・進むの5ボタンに対応）。

## 使い方

1. [Releases](../../releases/latest) から zip をダウンロードして展開します。
2. `PointerKit.exe` を好きなフォルダに置いて起動します。
3. タスクトレイの青いアイコンをクリックすると設定画面が開きます。

初回起動時に「Windows によって PC が保護されました」と表示された場合は、「詳細情報」→「実行」を押してください（デジタル署名がないために表示されます）。

PointerKit がファイルや入力した内容を外部へ送ることはありません。インターネットに接続するのは、「新しいバージョンの確認」（初期設定はオフ）と自動更新を使うときだけです。そのときも GitHub に最新バージョンを問い合わせ、zip をダウンロードするだけです。

## ビルド

Linux / WSL の mingw-w64 でビルドできます。

```sh
cd src
sh build.sh build
```

## 不具合の報告・ご要望

[Issues](../../issues) へお願いします。

## 免責・ご注意

- 本ソフトは現状のまま提供します。作者の故意または重大な過失による場合を除き、使用によって生じた損害について作者は責任を負いません。
- PointerKit は X-Mouse Button Control・W10Wheel・USkey2JP とは関係のない、独立したソフトです。
- マウス・キーボードの入力を受け取って動作を変える仕組みですが、入力した内容を保存・送信することはありません。

## ライセンス

[MIT License](LICENSE)

---

### English

PointerKit is a portable Windows utility for mice, trackballs, touchpads and keyboards: button remapping, long-press / double-click actions, chords, trackball scrolling with inertia, mouse gestures, hot corners, per-mouse profiles that switch automatically, pointer speed / acceleration, touchpad edge controls and US-keyboard-on-JIS-layout conversion. The UI is Japanese only. Download the zip from [Releases](../../releases/latest).
