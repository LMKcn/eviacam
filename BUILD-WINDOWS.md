# Building the Windows x64 community build (eviacam 2.1.4, r2)

This document describes how the Windows x64 binary published for
[cmauri/eviacam#45](https://github.com/cmauri/eviacam/issues/45) was built.

## What changed relative to upstream v2.1.4

- `creavision/crvcamera_cv.cpp` / `.h`: new Windows capture backend based on the
  OpenCV 4 C++ `VideoCapture` API (DirectShow preferred, Media Foundation as
  fallback). It negotiates a high frame-rate mode (prefers 1920x1080@60,
  tries MJPG then YUY2, measures the frame rate) and returns the full native
  frame; no videoInput / DirectShow baseclasses are needed any more.
- `wxcamwindow/capturethread.cpp`: **r2** feeds the native-resolution frame to
  the tracking pipeline, produces a separate small GUI preview (320x240 by
  default) and measures processing time per frame. If processing stays above
  85% of the capture frame interval for 1.2 s, the tracking resolution is
  stepped down along a ladder (e.g. 1080 -> 900 -> 720 -> 600 -> 480 -> 360
  -> 300 -> 240 lines) while the camera keeps its capture mode. `adaptive=off`
  disables this and always tracks at native resolution. `budget_ms=N`
  (or `EVIACAM_CAMERA_BUDGET_MS`) overrides the automatic 85%-of-frame-interval
  budget with a fixed per-frame millisecond budget. Every ~2 s the capture
  thread appends a health line to `%TEMP%\eviacam-camera.log`
  (`[tracker] tracking WxH (native ...): avg X ms/frame, Y frames/s, budget Z
  ms [native|reduced]`); each downscale step is logged too. A camera that only
  delivers ~10 fps therefore gets a ~85 ms budget instead of being judged
  against an artificial 30 fps target.
- `creavision/crvcamera_cv.cpp`: an explicitly configured `mode=` is honoured
  even when the device only reaches a lower frame rate (>= 5 fps) for it, so
  e.g. `mode=1280x720@60` works on a 720p@10 link. Automatic negotiation is
  unchanged (resolution and measured fps must both pass) and now also lists
  1920x1080@30 / 1280x720@30 in preference order.
- `src/visionpipeline.cpp`: displacement is normalised to the original
  320x240 working size so sensitivity/acceleration/calibration settings keep
  the same meaning at any working resolution; the Haar minimum face size is
  scaled with the frame height (65/240 ratio); feature corners and pending
  face locations are reset whenever the working resolution changes, and a
  face detection result computed for an older resolution is discarded.
- `creavision/crvcamera.h`: `CCamera` gained virtual `GetNominalFrameRate`,
  `GetPreviewSize`, `GetAdaptiveTracking`, `GetProcessingBudgetMs` with
  neutral defaults; `CCameraCV` overrides them on Windows.
- `creavision/crvcamera_enum.cpp`: on Windows both driver ids use the new
  `CCameraCV` implementation.
- `CMakeLists.txt`: modern CMake build for MSVC 2022 (x64) against prebuilt
  wxWidgets 3.2.x and OpenCV 4.10 libraries. The old VC++ 2013 Win32 project
  files are left untouched for reference.
- `eviacam-camera.txt`: optional runtime settings (see
  `README-Windows-2.1.4.md`).

## Prerequisites (all installed on the build VM)

- Visual Studio 2022 Build Tools: workload "C++ build tools" (MSVC v143,
  Windows 11 SDK 10.0.26100), tested with MSVC 14.44.35207.
- wxWidgets 3.2.12 prebuilt: `wxMSW-3.2.12_vc14x_x64_Dev.7z`,
  `wxMSW-3.2.12_vc14x_x64_ReleaseDLL.7z` and `wxWidgets-3.2.12-headers.7z`
  extracted into `C:\build\wx`.
- OpenCV 4.10.0 prebuilt: `opencv-4.10.0-windows.exe -y -o"C:\build\opencv"`
  (gives `C:\build\opencv\opencv\build`).
- CMake 3.31.6 and Ninja 1.12.1 (portable zips).

## Build

From a shell with the MSVC x64 environment (run `vcvars64.bat` from
`C:\BuildTools\VC\Auxiliary\Build` first, or build from a "x64 Native Tools
Command Prompt"):

```bat
set PATH=C:\build\cmake\cmake-3.31.6-windows-x86_64\bin;C:\build\ninja;%PATH%
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release ^
  -DWXWIN=C:/build/wx -DCVPATH=C:/build/opencv/opencv/build
cmake --build build
```

The executable and the required runtime DLLs are placed in `build\`.

> Change a header (`crvcamera.h`, `crvcamera_cv.h`, ...) after a previous build?
> Delete `build\` and configure again. Incremental Ninja builds in this project
> were observed not to recompile every translation unit that includes a
> changed header; a stale object with the old `CCamera` vtable layout made
> `CCamera::Open()` fail at startup ("Camera not detected. Aborting").

## Runtime files

Next to `eViacam.exe` the following resources are needed (copied from the
source tree / build output):

- `resources\` (xrc files and xpm icons) — from `src\resources`
- `haarcascade_frontalface_default.xml` — from `src\data` (face detector model)
- `*.png`, `click.wav`, `click2.wav` — from `doc`
- `zh_CN\LC_MESSAGES\eviacam.mo` — optional Simplified Chinese catalog compiled from `po\zh_CN.po`
- optional `doc\`, `help\`

`eviacam-camera.txt` is optional and can be placed next to the exe.

## License

The program is licensed under GNU GPL v3. Modified source is published in
the `eviacam-2.1.4-win64` branch of <https://github.com/LMKcn/eviacam>.
