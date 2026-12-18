# Zephyr RTOS for Sharp Zaurus SL-C3200

## Japanese

Sharp Zaurus SL-C3200 向けのビルド済み Zephyr RTOS イメージです。kexecboot 経由で SD カードから起動します。

**kexecboot の導入で NAND のカーネルが書き換わります。先にサービスメニュー (D + M + 電源 ON) で NAND をバックアップしてください。自己責任でお願いします。**

必要なもの: 2GB 以下の SD カード (SDHC 不可、FAT)、AC アダプタ。Microdrive は装着したままにしてください。

### 1. kexecboot の導入

1. https://github.com/greguu/linux-3.10.y-c3x00-f2fs-kexec-r0/releases/tag/r0 から
   `linux-3.10.y-c3x00-f2fs-kexec-r0.tar.gz` をダウンロード (中身は bzip2 なので `tar xjf ...` で展開)
2. 全ファイル (`updater.sh`, `zImage`, `gnu-tar`, `README`) を SD カードのルートにコピー
3. Zaurus の電源を切り、AC アダプタを接続
4. OK を押しながら電源 ON
5. 日本語メニューで 4 → 3 (SD カード) を選択
6. カーネルが書き込まれ、再起動します
7. SD カードを抜くと kexecboot のメニューが起動します

### 2. Zephyr の起動

1. [Releases](../../releases) から `zaurus-sl-c3200-zephyr-<version>.zip` をダウンロード
2. 中の `boot` ディレクトリを SD カードのルートにコピー
3. カードを挿して電源 ON。約 5 秒後に先頭のエントリが自動起動します。他を選ぶ場合は ↓ と OK で選択

| イメージ | 内容 |
|---|---|
| `lvgl_demo` | LVGL の GUI デモ (Tab / ジョグダイヤルで移動、OK で決定) |
| `lcd_console` | LCD とキーボードで使う Zephyr shell (`@` は Fn + `-`) |
| `lcd_check` | LCD のテストパターン |
| `hw_check` | 緑 / オレンジ LED の点滅 |

kexecboot のメニューに戻るには電源を入れ直してください。

### ソースからのビルド

このリポジトリは Zephyr のアプリケーションです。`main` ブランチは LCD とキーボードで使う Zephyr shell
(LCD ターミナル) で、どの機能も実機ではこの上で試します。サンプルは `main` から分岐した `samples/<名前>`
ブランチ、電源や充電のような画面に出すものではない基盤の機能は `features/<名前>` ブランチにあり、
どれも shell のコマンドを足す形で、できたものは `main` に統合します。

| ブランチ | 内容 |
|---|---|
| `main` | LCD とキーボードで使う Zephyr shell (`@` は Fn + `-`)。緑 LED の点滅で動作を示し、電源キー長押しで電源 OFF |
| `samples/usbh_ble_beacon` | `beacon` コマンド: USB の Bluetooth ドングル (CSR8510 など) で BLE の広告を受信し、RSSI から推定した距離を top のように表示。q で shell に戻る |
| `features/power` | AC アダプタでの充電 (`battery` で状態表示)、電源キー短押し / `power sleep` でスリープ、蓋を閉じるとバックライト消灯、`power off` / `power reboot`、RTC (`rtc get rtc@40900000`) |
| `samples/lvgl_clock` | `clock [HH:MM]` コマンド: LVGL のデジタル時計。AM 9:00 から始まり、ボタン (カーソルキー / ジョグと Enter / OK) で時刻を合わせる。q で shell に戻る。時刻は電源を切ると消える |

Zephyr SDK と west を用意して、次のようにビルドします。zephyr は `west.yml` に書かれた
[Corgeek/zephyr-rtos](https://github.com/Corgeek/zephyr-rtos) のブランチから取得します。

```
mkdir zaurus-ws && cd zaurus-ws
git clone https://github.com/Corgeek/zaurus-reborn.git zaurus
git -C zaurus switch samples/lvgl_clock      # サンプルを試すとき。main のままなら shell だけ
west init -l zaurus
west update
west build -b zaurus_sl_c3200 zaurus
```

`build/zephyr/zephyr.bin` を kexecboot から起動します。ブランチを切り替えたら `west update` と `west build -p` をやり直してください。

## English

Prebuilt Zephyr RTOS images for the Sharp Zaurus SL-C3200, booted from an SD card via kexecboot.

**Installing kexecboot overwrites the kernel in NAND. Back up the NAND first (service menu: D + M + Power On). Use at your own risk.**

Requirements: SD card of 2 GB or less (non-SDHC, FAT), AC adapter, microdrive left installed.

### 1. Install kexecboot

1. Download `linux-3.10.y-c3x00-f2fs-kexec-r0.tar.gz` from
   https://github.com/greguu/linux-3.10.y-c3x00-f2fs-kexec-r0/releases/tag/r0
   (it is actually bzip2: `tar xjf ...`).
2. Copy all files (`updater.sh`, `zImage`, `gnu-tar`, `README`) to the root of the SD card.
3. Power off the Zaurus and connect the AC adapter.
4. Hold OK and press Power On.
5. In the Japanese menu select 4, then 3 for SD card.
6. The kernel will be flashed and the Zaurus will reboot.
7. Remove the SD card. The kexecboot menu will start.

### 2. Boot Zephyr

1. Download `zaurus-sl-c3200-zephyr-<version>.zip` from [Releases](../../releases).
2. Copy the `boot` directory in it to the root of the SD card.
3. Insert the card and power on. kexecboot boots the first entry after about 5 seconds;
   use Down and OK to choose another one.

| Image | Description |
|---|---|
| `lvgl_demo` | LVGL GUI demo (Tab / jog dial to move, OK to select) |
| `lcd_console` | Zephyr shell on the LCD and keyboard (`@` is Fn + `-`) |
| `lcd_check` | LCD test pattern |
| `hw_check` | Green / orange LED blink |

Power cycle to return to the kexecboot menu.

### Build from source

This repository is a Zephyr application. The `main` branch is a Zephyr shell on the LCD and keyboard
(the LCD terminal), on which everything is tried on the machine. Samples are on `samples/<name>`
branches and base features that show nothing of their own, such as power and charging, on
`features/<name>` branches, all started from `main` and adding shell commands to it; what is done
is merged back into `main`.

| Branch | Description |
|---|---|
| `main` | Zephyr shell on the LCD and keyboard (`@` is Fn + `-`); the green LED blinks while it runs, and holding the power key powers off |
| `samples/usbh_ble_beacon` | `beacon` command: receives BLE advertisements with a USB Bluetooth dongle (CSR8510 or similar) and shows the distance estimated from the RSSI, like top; q goes back to the shell |
| `features/power` | Charges the battery from the AC adapter (`battery` shows the state); a short press of the power key or `power sleep` sleeps, closing the lid turns the backlight off, `power off` / `power reboot`, RTC (`rtc get rtc@40900000`) |
| `samples/lvgl_clock` | `clock [HH:MM]` command: digital clock on LVGL; starts at 9:00 AM and is set with on-screen buttons (cursor keys or jog dial, Enter or OK); q goes back to the shell; the time is lost at power off |

With the Zephyr SDK and west installed, build as below. zephyr comes from the branch of
[Corgeek/zephyr-rtos](https://github.com/Corgeek/zephyr-rtos) named in `west.yml`.

```
mkdir zaurus-ws && cd zaurus-ws
git clone https://github.com/Corgeek/zaurus-reborn.git zaurus
git -C zaurus switch samples/lvgl_clock      # to try a sample; main alone is the shell
west init -l zaurus
west update
west build -b zaurus_sl_c3200 zaurus
```

Boot `build/zephyr/zephyr.bin` from kexecboot. After switching branches, run `west update` and `west build -p` again.

## License

Zephyr RTOS (Apache-2.0), LVGL (MIT). kexecboot is not redistributed here.
