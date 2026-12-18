# sendCard

**LocalSend for the M5Stack CardputerZero.** It's a native, keyboard-driven app that speaks the open
[LocalSend v2 protocol](https://github.com/localsend/protocol). It shows up in the official LocalSend
apps (Android, iOS, Windows, macOS and Linux) on the same Wi-Fi network, receives files and messages, and sends
files, whole folders or text back.

<img src="screenshot/home.png" alt="Home" width="320"> <img src="screenshot/incoming.png" alt="Incoming request" width="320">
<img src="screenshot/send-to.png" alt="Choosing a device" width="320"> <img src="screenshot/transfer.png" alt="Transfer finished" width="320">

The official Flutter app doesn't suit a 320×170, keyboard-only, 512 MB device. sendCard is a small C++
program built on M5Stack's [CardputerZero Template](https://github.com/CardputerZero/Template), which provides
LVGL 9.5, fbdev output and evdev input. It installs into the APPLaunch home screen as a `.deb` package.

## Install

> [!IMPORTANT]
> sendCard is distributed through the **ICLX apt repository** at https://apt.icecubelabs.xyz/, and
> **you need that repository set up on the CardputerZero to install it.** The package depends on
> `iclx-archive-keyring`, which only that repository provides. Without it, apt refuses to install
> sendCard, even from a `.deb` you built yourself.

On the CardputerZero (Debian 13 trixie), set up the repository once:

```sh
sudo curl -fsSLo /usr/share/keyrings/iclx-archive-keyring.gpg https://apt.icecubelabs.xyz/iclx-archive-keyring.gpg
gpg --show-keys /usr/share/keyrings/iclx-archive-keyring.gpg   # must show F46D BCC4 C6F9 98CC AD48  55B8 07F1 F103 2119 CCCD
printf 'Types: deb\nURIs: https://apt.icecubelabs.xyz/\nSuites: trixie\nComponents: main\nSigned-By: /usr/share/keyrings/iclx-archive-keyring.gpg\nArchitectures: amd64 arm64 riscv64\n' \
  | sudo tee /etc/apt/sources.list.d/iclx.sources
sudo apt update
sudo apt install iclx-archive-keyring
```

The full instructions are on https://apt.icecubelabs.xyz/. Then install sendCard:

```sh
sudo apt install --no-install-recommends sendcard
```

It appears in the CardputerZero launcher as **sendCard**. Updates come with `sudo apt upgrade`.

## Features

- Discovery uses UDP multicast on `224.0.0.167:53317`. It announces itself, answers other devices over
  HTTP `/register`, and can also sweep the subnet (**S** on the device list) on networks that block multicast.
- Receiving runs an HTTPS server, using a self-signed certificate that is generated on first run. The
  fingerprint is the certificate's SHA-256, as in the official apps.
  - Each request shows an accept or decline prompt, or you can turn on auto-accept.
  - File bodies are streamed straight to disk through a `.part` file, so even multi-GB transfers use
    little RAM.
  - Folder names are kept, and `..` path tricks are stripped.
- Sending:
  - Pick files or folders in a file browser, or type a text message.
  - Choose the target device.
  - Uploads stream with live progress and speed, and Esc cancels.
  - Each peer's TLS certificate is pinned to the fingerprint it advertises.
- Text messages work in both directions. Incoming messages appear on screen and are kept in History.
- Settings: device name, download folder, HTTPS on/off, auto-accept and dark mode. They are saved to
  `~/.config/sendcard/sendcard.conf`.

## Keys

| Where | Keys |
| --- | --- |
| Everywhere | arrows (**Fn+F/X/Z/C**, or plain **F/X/Z/C** on list pages), **Enter**, **Esc** back, **Fn+1** help |
| Home | **1–4** shortcuts, **R** re-announce, **hold Esc** exit |
| Files | **Enter** open folder / mark file, **Space** mark (folders too), **Backspace** up, **S** or **Tab** continue, **H** home, **M** `/media` |
| Send to | **Enter** send, **R** refresh, **S** subnet scan |
| Incoming | **Enter**/**Y** accept, **Esc**/**N** decline |
| Transfer | **Esc** cancel, then **Enter** to close |

The launcher also stops the app when Esc is held for 3 s. sendCard handles that SIGTERM cleanly.

## Layout

```
src/localsend/   protocol core, no UI. Reusable and testable on its own
  protocol.*     v2 JSON types           identity.*   self-signed cert and fingerprint
  discovery.*    multicast and subnet scan  server.*     /register /info /prepare-upload /upload /cancel
  client.*       HTTP(S) client and pinning service.*    sessions, send/receive state machine, history
src/view/screens/ Home, Files, Peers, Text, Transfer, Incoming, History, Settings, Message
src/app/         app lifecycle, screen manager (auto-switches on incoming requests), config
src/platform/    evdev keyboard: full CardputerZero keymap incl. Fn arrows and Sym layer
tools/sendcard_cli.cpp  headless peer on the same core (desktop or SSH)
```

Dependencies are fetched by CMake: LVGL 9.5.0, cpp-httplib 0.26.0 and nlohmann/json 3.12.0.
OpenSSL 3 comes from the system on desktop, and from the BSP sysroot when cross-building.

## Build

### Desktop simulator and CLI (Linux)

```sh
sudo apt install build-essential ninja-build cmake libsdl2-dev libfreetype-dev libpng-dev \
                 libjpeg-dev zlib1g-dev libssl-dev        # libfmt-dev optional (fetched if missing)
cmake --preset linux-x86-64
cmake --build --preset linux-x86-64-dbg
./build/linux-x86-64/Debug/sendcard        # simulator window
./build/linux-x86-64/Debug/sendcard_cli    # headless peer; commands: peers, send N PATH, text N MSG, y/n
```

If the official LocalSend app runs on the same PC, start sendCard on another TCP port with
`SENDCARD_PORT=53318`. Discovery still uses UDP 53317, which both apps can share.

### CardputerZero package

```sh
sudo apt install crossbuild-essential-arm64
cmake --workflow --preset cp0-cross-package          # downloads the BSP sysroot on first run
# -> dist/sendCard_<version>_rev1_arm64.deb
REMOTE_USER=<user> REMOTE_HOST=<device-ip> ./deploy.sh # optional: build and scp
```

That package is for the ICLX apt repository. The CardputerZero store installs `.deb` files without
that repository, so its build leaves out the `iclx-archive-keyring` dependency:

```sh
cmake --workflow --preset cp0-cross-store-package    # -> dist/sendCard_<version>_store1_arm64.deb
czdev publish --deb dist/sendCard_<version>_store1_arm64.deb   # from github.com/CardputerZero/AppBuilder
```

On the device, with the ICLX repository set up (see [Install](#install)), run:

```sh
sudo apt install --no-install-recommends ./sendCard_<version>_rev1_arm64.deb
```

The package installs these files:

| Path | Purpose |
| --- | --- |
| `/usr/bin/sendcard` | the app |
| `/usr/share/APPLaunch/applications/sendcard.desktop` | launcher entry |
| `/usr/share/APPLaunch/share/images/sendcard*.png` | launcher icon |
| `/usr/share/sendcard/` | fonts and images |
| `/etc/sendcard.conf` | system defaults (conffile) |

Received files go to `~/Downloads/LocalSend` by default. You can change the folder in Settings.

## Testing and automation

- `sendcard_cli` is a complete peer. Two instances on one machine find each other. Use `--http` to test
  plain-HTTP peers, and `--yes` to auto-accept.
- Setting `SENDCARD_CONTROL=/tmp/sendcard.fifo` makes the GUI read commands from a FIFO:
  `key ENTER|ESC|UP|DOWN|TAB|BS|SPACE|HELP|<char>`, `type <text>`, `hold ESC` and `shot [file.png]`.
  This lets you script the UI over SSH, or headless with `SDL_VIDEODRIVER=offscreen` on a desktop.
- You can poke the server directly with curl:
  `curl -k https://<ip>:53317/api/localsend/v2/info`.

## Not supported (yet)

- PIN-protected receivers. These are reported as "Receiver requires a PIN".
- The "Share via link" web download (`download: false` is advertised).
- Protocol v1 peers, which means LocalSend releases older than 1.9.

## License

Copyright 2026 Ice Cube Labs. Licensed under the [Apache License 2.0](LICENSE).

sendCard is based on M5Stack's [CardputerZero Template](https://github.com/CardputerZero/Template),
which is MIT-licensed ([its license](LICENSES/MIT-CardputerZero-Template.txt)). Files that came from
the Template keep their MIT headers. See [NOTICE](NOTICE) for third-party components.

LocalSend is a trademark of its authors. sendCard is an independent implementation of their open
protocol.
