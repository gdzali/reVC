# reVC on PS5 (homebrew)

This fork builds reVC as a payload for a **jailbroken** PS5, using the open-source
[ps5-payload-sdk](https://github.com/ps5-payload-dev/sdk) and the prebuilt
[pacbrew](https://github.com/ps5-payload-dev/pacbrew-repo) libraries
(SDL2, OpenAL, mpg123 and Mesa's OpenGL over RADV/zink).

No game data is included. You need your own copy of GTA Vice City (PC).

Status: **builds and links**. The game has not been tested on a console yet.

## Host setup (macOS)

```bash
brew install llvm@18 cmake ninja socat
curl -LO https://github.com/ps5-payload-dev/pacbrew-repo/releases/download/v0.41.1/ps5-payload-dev.tar.gz
mkdir x && tar xzf ps5-payload-dev.tar.gz -C x && mv x/opt/ps5-payload-sdk ~/ps5-payload-sdk
```

The pacbrew tarball already contains the SDK itself, so you don't need a separate SDK zip.

## Build

```bash
./scripts/ps5/build.sh          # -> build-ps5/src/reVC.elf
```

The game data directory on the console defaults to `/data/reVC`
(`-DREVC_PS5_DATA_DIR=/other/dir` changes it).

## Console setup

1. Run the jailbreak for your firmware (13.60 works with Relapse) so that
   `elfldr` listens on port 9021, then start `ftpsrv` (port 2121).
2. Copy your GTA Vice City PC install to `/data/reVC/` over FTP.
3. From this repo:

```bash
./scripts/ps5/deploy.sh <ps5-ip> libs        # libGL, libEGL, libGLESv2, libgallium, libvulkan -> /user/homebrew/lib
./scripts/ps5/deploy.sh <ps5-ip> gamefiles   # reVC's extra files -> /data/reVC
./scripts/ps5/deploy.sh <ps5-ip> run         # send reVC.elf to elfldr
```

## Porting notes

- The SDK's toolchain sets `PS5` in CMake and the compiler defines `__PROSPERO__`
  (also `__FreeBSD__`), so most POSIX code builds unchanged.
- librw uses the GL3 backend with SDL2. It tries GL 3.3 core first and falls back to GLES.
- Runtime shared libs are resolved by the SDK loader from `/user/homebrew/lib`, so
  the ELF has no RUNPATH.

## When something goes wrong

reVC writes `revc.log` in the data folder (`/data/reVC/revc.log`); the previous run's log is kept as `revc.log.old`.
It starts with a check of the runtime libraries and game files (lines marked `MISSING`), then the
engine output (OpenGL version, SDL errors). A crash adds a report with offsets from `main`.

```bash
./scripts/ps5/deploy.sh <ps5-ip> log          # downloads into ps5-logs/
utils/ps5/addr2line.sh +123456                  # turn a crash offset into a function name
```

Key lines also go to the kernel log (klog), readable with a klog viewer payload if the file can't be written.

## Controller

The DualSense works through the SDL PS5 joystick driver, which supplies its own mapping
(`gamecontrollerdb.txt` has no FreeBSD entries, so it doesn't interfere).

- Button prompts default to PlayStation icons (Options > Controls > Gamepad type: DualShock 4).
- The touchpad click acts as Select/Back (change camera view), since the DualSense has no Select button.
- Options opens the pause menu. The PS button stays with the system.
- Vibration follows the game's rumble (turn it on in the controller options).

## Frame rate and aspect ratio

- *Frame Limiter* (Options > Display, or Graphics on builds with the graphics menu) cycles 30 / 60 / 120 FPS / off. The PS5 build defaults to 60.
- *Widescreen* offers Auto (from the resolution), 4:3, 5:4, 16:10, 16:9 and 21:9.
- The PS5 SDL video driver outputs 1920x1080 at 60 Hz, so the screen shows at most 60 frames a second.
  The 120 setting runs the game at 120 internally (vsync is skipped for it); true 120 Hz output needs
  120 Hz support in that driver.
- The game was designed for 30 FPS; above that a few timing bugs from the original can show up.
