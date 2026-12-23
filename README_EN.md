# TGSticker 0.6.2-dev

[简体中文](README.md) · **English**

Download Telegram sticker packs, save individual stickers, or convert local files to transparent PNGs and looping GIFs. TGSticker provides a cross-platform command-line interface (CLI) and an optional native Windows app. Both use the same C17 core.

[Quick start](#quick-start) · [Windows app](#windows-app) · [Downloads](#downloads) · [Offline conversion](#offline-conversion) · [Configuration and proxies](#configuration-and-proxies) · [Troubleshooting](#troubleshooting) · [Build from source](#build-from-source) · [License](#license)

## Quick start

Extract the Windows portable package. Open PowerShell in the extracted folder, or launch `tgsticker-gui.exe` for the [graphical interface](#windows-app). The interface and CLI messages are in Simplified Chinese. This guide includes the Chinese control labels so you can find them in the app.

| Task | What you need |
| --- | --- |
| Convert a local static WebP to PNG | `tgsticker.exe` only |
| Test connectivity to Telegram | Internet access. A bot token is optional. |
| List a pack or download originals | Internet access and your own Telegram bot token |
| Extract a PNG frame from TGS | A TGS-enabled build with `tg-render.exe` next to the main executable |
| Decode WebM or create a GIF | A build with the relevant animation support and a separate [FFmpeg installation](#ffmpeg) |

**Try an offline conversion** with a local WebP file. Replace the example path with your own. The PNG appears next to the source file.

```powershell
.\tgsticker.exe convert ".\sample.webp" --format png
```

**Check your connection** before downloading. Without a token, `check` tests connectivity, proxy tunneling where applicable, and TLS. With a token, it also checks bot authentication.

```powershell
.\tgsticker.exe --version
.\tgsticker.exe download --help
.\tgsticker.exe check
```

**Download a pack** using PowerShell 7. Replace `example` with a real pack name. The following commands prompt for a token without displaying it, list the stickers, and download stickers 1, 3, 4, and 5. Omit `--select "1,3-5"` to download the entire pack.

```powershell
$env:TG_BOT_TOKEN = Read-Host "Bot Token" -MaskInput
try {
    .\tgsticker.exe list https://t.me/addstickers/example
    .\tgsticker.exe download example --select "1,3-5" --output ".\My stickers"
} finally {
    Remove-Item Env:TG_BOT_TOKEN -ErrorAction SilentlyContinue
}
```

The prompt sets `TG_BOT_TOKEN` for the current PowerShell session. The `finally` block removes it. For later `list` and `download` examples, run the commands inside the same `try` block while the token is available.

On Linux or macOS, use `./tgsticker` in place of `.\tgsticker.exe` and use forward slashes in paths. Windows 11 x64 has been tested. The Linux and macOS build instructions have not been verified on those platforms.

**Privacy and content rights.** TGSticker is an independent project unaffiliated with Telegram. Downloads use the Telegram Bot API. Keep credentials out of command arguments, configuration files, screenshots, and issue reports. Use only trusted proxies. Download, convert, and share only content you have permission to use.

## Windows app

The Windows app uses native Win32 controls. Windows 10 version 1607 or later is recommended.

1. Paste a sticker pack link or short name into the top field. Open **网络设置** (Network settings) to load a JSON configuration or choose a proxy mode.
2. Enter your bot token in the masked **Bot Token** field. Click **测试连接** (Test connection). Leave the token empty to skip authentication during the test.
3. Click **解析** (Load pack) or press Enter in the link field. All stickers start checked. Click a thumbnail, number, or checkbox to change the selection. The checkboxes determine what gets downloaded. Reload the pack if you change the link or token.
4. Choose a format and a file conflict policy. For mixed packs, try **自动** (Auto). Use **浏览** (Browse) to choose a destination, then click **下载选中** (Download selected). TGSticker creates a subfolder named after the pack.
5. Click **取消** (Cancel) to stop loading previews or downloading files. The loaded list and files already saved remain available. Closing the window requests cancellation and waits for cleanup.

The GUI does not read credentials from environment variables, save tokens or passwords, or write settings back to disk. Changing the proxy address clears both proxy credential fields.

You can select stickers while previews load. The app requests thumbnails for up to the first 200 stickers. Each preview is limited to 1 MiB and 1024 pixels per side. Network errors can stop preview loading. Stickers without previews are still downloadable by number.

## Downloads

Use a short name of 1–64 ASCII letters, digits, or underscores, or an HTTPS link such as `https://t.me/addstickers/example`. A single trailing slash is allowed. Query strings and fragments are rejected.

```powershell
.\tgsticker.exe download example
.\tgsticker.exe download example --select "2,5-8" --concurrency 4 --format auto
.\tgsticker.exe download example --format png --no-keep-original --output ".\PNG"
```

| `--format` | Result |
| --- | --- |
| `original` | Save the original files without conversion. This is the download default. |
| `png` | Convert static stickers to transparent PNGs or extract one frame from each WebM or TGS sticker. |
| `gif` | Convert WebM or TGS stickers to looping GIFs. Static WebP to GIF is unsupported. |
| `auto` | Use the configured formats. Defaults are PNG for static stickers and GIF for animated or video stickers. |

- **Selection.** Numbers start at 1. Ranges include both endpoints. Duplicate numbers are ignored. An out-of-range selection stops the download.
- **File names.** The default destination is `./stickers/<pack-name>/`. Original numbers are preserved, so downloading only sticker 3 produces a file such as `003.webp`. Windows reserved directory names receive an underscore prefix. Use a directory you control and avoid symbolic links and junctions.
- **Originals.** Conversions keep the original by default. Use `--no-keep-original` for converted files only. If decoding fails or a required component is missing, TGSticker tries to retain the original and reports the conversion as incomplete.
- **Existing files.** `--on-conflict skip` is the default. `rename` appends a numeric suffix. `overwrite` replaces the destination only after successfully writing a temporary file.
- **Progress.** Results go to stdout. Progress and diagnostics go to stderr. Saving both an original and a PNG counts as one sticker. Press Ctrl+C to cancel. Files already saved are kept.

To convert only static stickers in a mixed pack, set `convert.animated_format` to `original` in your [configuration](#configuration-and-proxies) and use `--format auto`.

## Offline conversion

The CLI `convert` command preserves source files, reads no bot token, and opens no network session. It accepts one file or a directory. Directory conversion processes only the top level, skips links and unrelated file types, and continues after individual failures.

```powershell
.\tgsticker.exe convert ".\samples" --format png --output ".\PNG" --on-conflict rename
.\tgsticker.exe convert ".\sample.webm" --format gif --size 256 --fps 15
.\tgsticker.exe convert ".\sample.webm" --format png --frame 5
.\tgsticker.exe convert ".\sample.tgs" --format gif --size 512 --fps 30
.\tgsticker.exe convert ".\sample.tgs" --format png --frame 1
```

Without `--output`, files are written beside their sources. Offline conversion defaults to `auto`. A configured format of `original` skips that type of source file.

### FFmpeg

The full Windows 0.6.2-dev package supports WebM and TGS. Keep `tg-render.exe` in the application folder. **FFmpeg is not bundled.** Use a trusted build with the `libvpx-vp9` decoder, `palettegen` and `paletteuse` filters, and GIF and PNG encoders. FFmpeg 8.1 Full Build has been tested.

On Windows, place `ffmpeg.exe` alongside the TGSticker executables or add its directory to `PATH`. TGSticker checks the application directory first, then local absolute directories on `PATH`. Linux and macOS use `PATH`. Restart the terminal or GUI after changing `PATH`. FFprobe is only needed for optional media tests.

### Output settings and limits

| Option | Meaning |
| --- | --- |
| `--size 256` | Set the longest edge to 256 pixels, preserving aspect ratio. Range 1–1024 for TGS and WebM. |
| `--fps 15` | Set the GIF frame rate. Range 1–60. |
| `--frame 5` | Extract frame 5 with explicit `--format png`. Range 1–300, default 1. A frame beyond the source length is an error. |

Leave size and frame rate unset to preserve the source dimensions and timing where possible.

- **Static WebP** converts to 8-bit RGBA PNG at its original size, preserving partial transparency. Limits are 20 MiB, 4096 pixels per side, and 4,194,304 pixels total. Animated WebP can only be kept in its original format.
- **TGS** must be gzip-compressed vector animation. Limits are 256 KiB compressed, 4 MiB decompressed, 1024 pixels per side, 1–60 fps, and 300 frames. External images and embedded bitmaps are unsupported. Some Lottie effects may render differently from Telegram.
- **WebM** input targets VP9 stickers with a decoding limit of 1,048,576 pixels. Media processing requires a writable temporary directory and has a 60-second timeout. Output must be smaller than 32 MiB.
- **GIF** loops indefinitely and supports up to 300 frames and 256 colors per frame. Alpha is reduced to transparent or opaque at a threshold of 128. Delays are rounded to 10 ms increments. Extract a PNG to preserve partial transparency.

## Configuration and proxies

Copy [config.example.json](config.example.json) to `config.json`, edit the copy, and load it explicitly. Relative paths are resolved from the current working directory. Command-line options override configuration values, which override built-in defaults.

```powershell
.\tgsticker.exe check --config .\config.json
.\tgsticker.exe download example --config .\config.json --format auto
```

Use UTF-8 JSON up to 64 KiB. Keys are case-sensitive. Unknown or duplicate fields and passwords are rejected.

| Setting | Values |
| --- | --- |
| `download.keep_original` | Defaults to `true`. Override with `--keep-original` or `--no-keep-original`. |
| `download.on_conflict` | `skip`, `rename`, or `overwrite`. Also applies to offline conversion. |
| `convert.static_format` | `png` or `original` |
| `convert.animated_format` | `gif`, `png`, or `original` |

### Choose a proxy mode

| `network.proxy_mode` | CLI | Behavior |
| --- | --- | --- |
| `auto` | Default | Follow libcurl environment rules, including `HTTPS_PROXY`, `ALL_PROXY`, and `NO_PROXY`. Windows PAC files are not read. |
| `manual` | `-x URL` or `--proxy URL` | Use the specified proxy for all Telegram requests, overriding `NO_PROXY`. A failed proxy never falls back to a direct connection. |
| `direct` | `--no-proxy` | Ignore proxy environment variables and connect directly. |

For manual mode, set `network.proxy_url` in the configuration or choose **手动代理** (Manual proxy) in the GUI. Use a lowercase scheme, a hostname, IPv4 address, or bracketed IPv6 address, and a port from 1 to 65535. The addresses below are examples.

| Example | How it works |
| --- | --- |
| `http://127.0.0.1:7890` | Establish an HTTP CONNECT tunnel. |
| `https://proxy.example.com:8443` | Verify the proxy certificate, then establish a tunnel and verify Telegram's certificate. Requires HTTPS proxy support in libcurl. |
| `socks5://127.0.0.1:1080` | Resolve Telegram's hostname locally and send the IP address to the proxy. |
| `socks5h://[::1]:1080` | Let the proxy resolve Telegram's hostname. |

If local DNS cannot resolve Telegram, try SOCKS5H. A proxy specified by hostname still requires local DNS. All modes verify the target TLS certificate and hostname.

```powershell
.\tgsticker.exe check -x http://127.0.0.1:7890
.\tgsticker.exe check -x socks5h://127.0.0.1:1080
.\tgsticker.exe check --no-proxy
```

For proxy authentication, use the separate GUI fields or the CLI environment variables `TG_PROXY_USER` and `TG_PROXY_PASSWORD`. Never put credentials in a proxy URL. HTTP and HTTPS proxies use Basic authentication. SOCKS5 and SOCKS5H support anonymous access or a username and password of up to 255 bytes each. Plain HTTP and SOCKS do not encrypt proxy credentials. Use them only on a trusted local or protected network.

### Concurrency and retries

| CLI option | JSON key under `network` | Default | Range |
| --- | --- | --- | --- |
| `--concurrency` | `concurrency` | 1 | 1–8 |
| `--connect-timeout` | `connect_timeout` | 10 seconds | 1–86400 |
| `--timeout` | `transfer_timeout` | 60 seconds per transfer | 1–86400 |
| `--retry` | `retry_count` | 3 retries | 0–10 |

Concurrency applies only to sticker downloads. In the GUI, open **网络设置 → 下载并发**. TGSticker fetches paths and originals in batches, then converts and saves each batch in sticker-number order. A slow request can delay progress updates. At concurrency 8, original files alone can occupy up to 160 MiB. Reduce concurrency if memory is limited or rate limits are frequent.

Each API response is limited to 2 MiB and each original to 20 MiB. On HTTP 429, TGSticker waits for in-flight requests to finish and uses the longest required delay before retrying failed requests. A `retry_after` above 300 seconds stops retries. Exhausted rate-limit retries, authentication failure, or an unrecoverable network error stop the batch. Previously saved files remain. Run the same command again with the default `skip` policy to resume.

## Troubleshooting

In PowerShell, check `$LASTEXITCODE` immediately after a command.

| Exit code | Meaning and next step |
| --- | --- |
| 0 | Success, including files skipped because they already exist. |
| 1 | Internal error. Check available memory and the runtime environment. |
| 2 | Invalid arguments, configuration, or selection. Check the subcommand's `--help`. |
| 3 | DNS, proxy, TLS, timeout, or connection failure. For 407, check proxy credentials. For certificate errors, check the system clock and certificate trust. |
| 4 | Missing or invalid bot token. |
| 5 | Telegram API error, invalid response, unsafe remote path, or unexpected file header. |
| 6 | File error. Check input integrity, size limits, paths, and write permissions. |
| 7 | Partial success. Review per-item diagnostics before retrying. |
| 8 | Unavailable feature or component. Check build options, FFmpeg, `tg-render`, or libcurl proxy support. |
| 130 | Canceled by the user. |

## Build from source

Run these commands from the repository root. You need a C17 compiler, CMake 3.20+, Ninja, libcurl 7.62+ with HTTPS and proxy support, cJSON, libwebp, libpng 1.6, and zlib. CTest comes with CMake. The default build provides the CLI and offline tests. GUI and animation support are optional.

### Windows x64

Use MinGW-w64 GCC and Ninja on `PATH`. The dependency script verifies SHA-256 hashes and builds static libraries under `build-deps/`. For an offline build, put the five archives named in [windows-deps.cmake](cmake/windows-deps.cmake) there first. Normal project configuration does not download dependencies.

```powershell
cmake -P cmake/windows-deps.cmake
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
cmake --install build --prefix dist/cli --strip
```

For the GUI, add `-DTG_BUILD_GUI=ON` and use a separate build directory. MinGW needs `windres`. For the full Windows build, use a matching C++ compiler and prepare rlottie first. Rerun the preparation script when upgrading an older cache so that the required notices and MPL source files are present.

```powershell
cmake -P cmake/rlottie.cmake
cmake -S . -B build-tgs -G Ninja -DCMAKE_BUILD_TYPE=Release -DTG_BUILD_GUI=ON -DTG_ENABLE_ANIMATION=ON -DTG_ENABLE_TGS=ON
cmake --build build-tgs
ctest --test-dir build-tgs --output-on-failure
cmake --install build-tgs --prefix dist/full/TGSticker-0.6.2-dev-win64 --strip
```

For WebM only, skip the rlottie step and set `-DTG_ENABLE_TGS=OFF`. Install each configuration into a separate empty directory. FFmpeg is not required to compile the project.

### Linux and macOS

Install the development libraries first. Ubuntu package names include `libcurl4-openssl-dev`, `libcjson-dev`, `libwebp-dev`, `libpng-dev`, and `zlib1g-dev`. The CLI does not require a graphical desktop.

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
./build/tgsticker --help
```

### Optional tests

- `-DTG_TEST_HTTPS=ON` enables local HTTPS and proxy tests with temporary certificates and simulated credentials. Requires Python 3.9+ and OpenSSL with `-addext` support. Set `-DTG_OPENSSL=<full-path>` if needed.
- `-DTG_TEST_MEDIA=ON` enables animation tests with Python 3.9+, FFmpeg, and FFprobe in an animation-enabled build.
- The reference environment was Windows 11 x64, MinGW-w64 GCC 16.2.0, CMake 4.4.4, and Ninja 1.13.2. Tests used local simulations. Live Telegram accounts and physical multi-monitor setups were not tested.

For more detail, see the [Chinese README](README.md), [learning guide](docs/LEARNING.md), [development history](docs/HANDOFF.md), and [test asset notes](tests/ASSETS.md).

## License

TGSticker's own code, documentation, and original test assets are distributed under the [MIT License](LICENSE). Copyright (c) 2026 TGSticker contributors.

Third-party components retain their own licenses. See [Third-party notices](THIRD_PARTY_NOTICES.md). When redistributing a portable package, keep `LICENSE`, `THIRD_PARTY_NOTICES.md`, and the full `licenses/` directory. TGS-enabled packages include the corresponding MPL-2.0 interpolation source under `licenses/rlottie/src/vector/`. The project license does not cover stickers downloaded from Telegram.
