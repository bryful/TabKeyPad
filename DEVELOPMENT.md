# TabKeyPad 開発資料

## 構成

| フォルダー | 内容 |
|---|---|
| `pc/TabKeyPad` | Windows常駐アプリ (C++20 / Win32) |
| `pc/Tests` | キー変換と設定読込のテスト |
| `android` | タブレットアプリ (Kotlin、外部ライブラリなし、Android 8以降) |
| `SampleIcons` | 配布物に添える、ユーザーが選んで使う画像 |
| `mock` | 画面モック。見た目と動作の基準 |

- タブレットは「どのボタンをどの指が押したか」だけを送り、キーの割り当てと判定はPC側の`KeyEngine`が持つ。
- PCは`127.0.0.1:49731`で待ち受け、`adb reverse`でタブレットへ中継する。1行に1つのJSONを送る。
- `AdbMonitor`がUSB接続を監視し、`com.tabkeypad`が入っている端末だけを対象に、中継の設定とアプリの起動を行う。
- 起動時に渡すトークンが一致しない接続は拒否する。

| 送信元 | メッセージ |
|---|---|
| タブレット | `hello`(token), `down`(p, id, v), `up`(p), `cancel`(p), `page`(i, n), `sleep`, `ping` |
| PC | `layout`, `image`(i, data), `page`(i, n, v), `mods`(once, locked), `screen`(on), `pong` |

`page`の`n`はページ要求の番号。PCは最後に処理した番号を返し、タブレットは最後に送った番号が返るまでキー入力を止める。`n`がない`page`を受け取ったタブレットは、番号を見ずに入力を再開する (1.0.1以前のPC用)。

`page`の`v`は、PCがページを切り替えるかレイアウトを送るたびに変わる番号。タブレットは表示中のページの`v`を`down`に付け、PCは今の番号と違う`down`を捨てる。`v`がない`down`は、番号を確かめずに処理する (1.0.2以前のタブレット用)。

切断、または2秒間の無通信で、PC側は押下中のキーをすべて離す。

### USB切換器で複数のPCを使う場合

- PCごとに`TabKeyPad.exe`を常駐させる。トークンと設定はPCごとに別で、タブレットは最後につながったPCのトークンを使う。
- USBが外れるとPC側はキーをすべて離し、つながり直すと中継の設定とアプリの起動をやり直す。準備に失敗した場合は、つながっている間は再試行を続ける。
- Release版はVC++ランタイムを含むため、別途インストールは不要。`adb.exe`はSDKのほか、`TabKeyPad.exe`と同じフォルダーでもよい (`AdbWinApi.dll`と`AdbWinUsbApi.dll`も必要)。
- 切断の再現には`adb usb`を使う。`adb reconnect`は、adbサーバーを再起動するまで端末が戻らないことがある。

## ビルド

PC (Visual Studio 2026、x64):

```
MSBuild pc\TabKeyPad.slnx /p:Configuration=Release /p:Platform=x64 /p:PreferredToolArchitecture=x64
pc\x64\Release\Tests.exe pc\TabKeyPad\default_layout.json
```

Android (`android`フォルダーで実行。JDK 17以降を`JAVA_HOME`に指定):

```
gradlew.bat assembleDebug
adb install -r app\build\outputs\apk\debug\app-debug.apk
```

`local.properties`には、その環境のSDKの場所を書く。

## 配布

- 版数は`android/app/build.gradle.kts`の`versionName`と`versionCode`で決める。更新のたびに`versionCode`を増やす。READMEのファイル名も合わせる。
- APKは`gradlew.bat assembleRelease`で作る。署名鍵は`%USERPROFILE%\.tabkeypad-signing`の`tabkeypad.jks`と`keystore.properties` (`storeFile`、`keyAlias`、`password`) を使い、リポジトリには含めない。鍵をなくすと、同じアプリとして更新できなくなる。
- 開発用 (debug) のAPKとは署名が違うため、入れ替えるときは先にアンインストールする。
- コミット済みの内容を別のフォルダーへ取り出してビルドし、`TabKeyPad.exe`、`TabKeyPad.apk`、`LICENSE`、`THIRD-PARTY-NOTICES.txt`、`SampleIcons`フォルダーをzipにまとめる。

アイコンを変える場合は、`pc\TabKeyPad\makeIcon.ps1`で`TabKeyPad.ico`を作り直す。タブレット側は`ic_launcher_foreground.xml`と`colors.xml`を同じ見た目に揃える。

画面を消す・スリープ・ページ移動・フルキーボード・スクリプト・マウスクリックのボタンに自動で出すアイコンは、`pc\TabKeyPad\makeButtonIcons.ps1`で`icons`フォルダーに作り直す。画像は`TabKeyPad.exe`に埋め込む。同じスクリプトで`SampleIcons`の画像も作る。こちらは`TabKeyPad.exe`に埋め込まない。

## 動作確認

- `TabKeyPad.exe --dry-run`: キーを実際には送らず、ログへ書き出す。アプリの切り替えは行う。
- 設定とログの場所: `%LOCALAPPDATA%\TabKeyPad` (`layout.json`, `layout.bak.json`, `images`, `token.txt`, `log.txt`)
- `layout.json`は初回起動時に`default_layout.json`から作られる。編集画面で保存するとすぐに反映される。ファイルを直接書き換えた場合は、アプリの再起動後に反映される。
- 自動起動はトレイメニューで切り替える。`HKCU\Software\Microsoft\Windows\CurrentVersion\Run`の`TabKeyPad`に、実行中のexeの場所を登録する。exeを移動した場合は登録し直す。

## 編集画面

- トレイメニューの「編集画面を開く」、または起動中に`TabKeyPad.exe`をもう一度実行すると開く。
- `LayoutDocument`が編集データと配置の規則、`EditorWindow`が画面と操作を受け持つ。描画はGDI+、設定欄はWindows標準の部品を使う。
- 保存時は`parseLayout`で検証し、直前の内容を`layout.bak.json`に残してから`layout.json`を置き換える。接続中のタブレットへはすぐに送り直す。
- 画像は`images`へ複製し、ライブラリとして使い回す (`ImageLibrary`)。内容が同じ画像は複製せず、すでに重複しているものは選択画面 (`ImagePicker`) で1つだけ見せる。使わなくなった画像は自動では消さない。選択画面で削除すると、内容が同じファイルもまとめてごみ箱へ移す。編集中か保存済みの配置で使っている画像は削除させない。
- 「押して登録」の間だけキーボードフックを使い、すべてのキーが離れるまで他のアプリへ渡さない。

## layout.jsonの主な項目

| 項目 | 内容 |
|---|---|
| `autoPage` | 使用中のアプリに応じてページを切り替えるか (省略時true) |
| `modifierLatch` | 修飾キーのタップを次の1打に効かせ、2回で固定するか (省略時true)。`false`では押している間だけ効く |
| `dimMinutes` | 触れない時間がこの分数を超えるとタブレットを暗くする (省略時5、0は暗くしない) |
| `offMinutes` | 触れない時間がこの分数を超えるとタブレットを消灯する (省略時10、0は消灯しない)。画面を黒くして明るさを0にするだけで、端末はスリープさせない |
| `sleepMinutes` | タブレットを操作しない時間がこの分数を超えるとスリープさせる (省略時180、0はスリープさせない)。タブレットが`sleep`を送り、PCがadbでスリープさせる。未接続のときは画面の点灯維持をやめ、端末の画面消灯の設定に任せる |
| `vibration` | ボタンを押したときの振動。0:なし、1:弱、2:標準 (省略時)、3:強 |
| `sound` | ボタンを押したときのクリック音。0:なし、1:小、2:標準 (省略時)、3:大 |
| `kind`の`screenOff` | タブレットを消灯するボタン。タブレット側だけで処理し、PCへは送らない |
| `kind`の`sleep` | タブレットをスリープさせるボタン。動作は`sleepMinutes`の時間が過ぎたときと同じ |
| `kind`の`url` | `target`のURLを既定のブラウザで開くボタン。`https://`は省略でき、読み込み時に補う |
| `kind`の`script` | `target`の`.ps1`・`.bat`・`.cmd`を実行するボタン。`arguments`は引数、`window`は`hidden` (省略時)・`show`・`keep`。`pwsh.exe`がなければWindows PowerShellを使い、実行ポリシーは変更しない。`hidden`は終了コードが0以外のとき通知する |
| `kind`の`keyboard` | フルキーボードを開くボタン。開閉はタブレット側だけで行う。キーの配置と割り当てはPC側の`FullKeyboard.cpp`が持ち、`layout`メッセージの`keyboard`で送る |
| `kind`の`leftClick`・`rightClick`・`middleClick` | 今のカーソルの位置でクリックするボタン。`KeyEngine`ではマウスボタンの仮想キーを持つ通常のキーとして扱い、指を離すまで押し続ける。Windowsで左右を入れ替えている場合も、名前どおりの働きになる |
| `fixedRow` | 上1列を全ページ共通にするか |
| ページの`app` | そのページを自動表示する実行ファイル名。複数は`;`で区切る |
| `target` | 起動先。実行ファイル名、フルパス、フォルダー、URL。`https://`だけなら既定のブラウザ |
| `process` | 起動用と実際のウィンドウで実行ファイル名が違う場合に指定 (`wt.exe`など) |
| `image` | 画像ファイル。相対パスは`%LOCALAPPDATA%\TabKeyPad\images`が基準。1割以上が透明な画像は、PC側で正方形にそろえ、`layout`メッセージの`icon`を`true`にしてアイコンと同じ描き方にする。それ以外はボタンいっぱいに描く |
| `showLabel` | 画像と一緒に文字を出すか |
| `icon` | `false`にすると、アプリや機能のアイコンを自動表示しない |

実行ファイル名だけの`target`は、レジストリの`App Paths`、PATHの順に探す。
