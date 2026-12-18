# Nachtkamera — sport and night camera for the Nokia N9

A camera app for MeeGo Harmattan (Nokia N9, N950) with four modes:

| Mode | What it does |
|---|---|
| **Auto** | The normal automatic, with exposure compensation (±2 EV). |
| **Sport** | Scene mode *sport*: short exposure for moving subjects, e.g. out of a train window. Fires at once, without waiting for the autofocus. |
| **Sport Nacht** (sport night) | Fixed short exposure (1/30, 1/60 or 1/125 s) at ISO 800, then brightened and denoised in software: 2×2 to 4×4 averaging depending on how dark the frame is, colour noise smoothed, per-channel levels and gamma. Result at half the sensor width (1776×1000). |
| **Nacht** (night) | Scene mode *night*, takes 3, 5 or 8 frames of a still scene, aligns them (shift only, found on a brightness pyramid) and averages them, then the same levels. Full resolution. Put the phone down or lean it against something. |

The processed modes can keep the unprocessed first frame next to the result
(`…_roh.jpg`). Pictures go to `MyDocs/DCIM` as `NK_YYYYMMDD_HHMMSS.jpg`, so
the gallery picks them up. Tap the viewfinder to focus.

The UI is German.

## Why not rho-cam (rawcam)?

rho-cam is built on FCam, whose N9 headers and library are not in the public
SDK sysroot any more, so it cannot be rebuilt today. Its file names also have
the month off by one: FCam's `Time::toString()` prints `tm_mon` without `+1`,
so a December picture is named `…2026.11.…`. This app uses QtMultimediaKit
(`QCamera`, GStreamer camerabin), which every N9 has, and names files from
`QDateTime`.

## Install

Download the `.deb` from the releases and, on the phone:

```
sudo dpkg -i nachtkamera_*_armel.deb
```

The package requests the `GRP::video` and `GRP::pulse-access` credentials for
the camera (in an `_aegis` member, like aegis-builder makes).

## Build

Needs the QtSDK with MADDE and the Harmattan sysroot under `~/QtSDK`.

```
tools/build.sh                 # cross-compile build/nachtkamera
tools/build-deb.sh 0.1.0       # build/nachtkamera_0.1.0_armel.deb
python3 icons/make-icon.py     # redraw the icon
```

On the PC (desktop Qt 4.8 from the QtSDK):

```
tools/test-bildarbeit.sh hell IN.png OUT.png             # sport night processing
tools/test-bildarbeit.sh stapel OUT.png A.png B.png ...  # night stacking
tools/probe.sh BACKGROUND.png OUT.png [mode] [busy]      # screenshot of the UI with a fake camera
```

## Status

Built and tested on the PC (processing on real N9 night pictures, UI with a
stand-in camera). Not yet tested on a device: whether camerabin honours the
manual exposure time of *Sport Nacht* is the main open question.

## License

MIT
