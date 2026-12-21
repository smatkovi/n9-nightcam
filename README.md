# Nachtkamera — sport and night camera for the Nokia N9

A camera app for MeeGo Harmattan (Nokia N9, N950) with six modes:

| Mode | What it does |
|---|---|
| **Tag** (day) | Lowest noise for daylight: gain 1 up to 1/30 s, then gain up to 4x, then up to 1/15 s, then more gain. Full resolution through FCam's demosaic; its denoiser only above 2x gain (it softens fine detail). |
| **HDR** | A bracket of three full-resolution frames (−2, 0, +2 EV around the metered exposure, each split like Tag), developed by FCam's demosaic and blended by exposure fusion (Mertens, Kautz, Van Reeth 2007; lights clipped in a frame fade to white there instead of the pink the white balance gives them). In the dark, where the Tag limits would leave the bright frame no brighter than the reference, it may take up to 1/8 s, and the fused picture is lifted (linear in light, at most 6x, so its brightest 0.5 % sit near white): every frame is weighted per pixel by how well exposed it is there and the frames are mixed band by band on Laplace pyramids, so the sky comes from the dark frame and the shadows from the bright one without seams. Frames are aligned to the reference (shift only, histogram-equalised brightness, coarse on half size, then ±1 px). No deghosting: things that move between the frames can show twice. |
| **Auto** | Exposure from the viewfinder metering (±2 EV), at most 1/15 s, then gain. Full resolution through FCam's demosaic; if even full gain is not enough, the raw path of the night modes. |
| **Sport** | At most 1/250 s, the rest as gain: for moving subjects, e.g. out of a train window. Fires at once, without waiting for the autofocus. |
| **Sport Nacht** (sport night) | Fixed short exposure (1/30, 1/60 or 1/125 s) with the gain the scene needs (up to 32x), then developed from the raw data: 2x2 Bayer binning, colour noise smoothed, grey-world white balance, levels and gamma. 1640x1232. |
| **Nacht** (night) | 3, 5 or 8 raw frames, aligned (shift only, found on a brightness pyramid) and averaged, then developed like Sport Nacht. *Aufgelegt* (phone put down): up to 1 s per frame. *Hand*: at most 1/8 s per frame, the rest as gain. In the dark it focuses at infinity unless a tap found focus. |

**Natürlich / Hell** (above the bar, in Auto, Sport Nacht and Nacht): how
the raw-developed dark pictures look. *Natürlich* (default) keeps the night
a night: the white balance goes only about a third of the way from daylight
to grey, one white range for all channels and half of the sensor's colour
matrix, a darker target — street lights stay warm, the blue hour stays blue.
*Hell* is the old look: full grey world, per-channel levels, as much visible
as possible, colours neutral and pale.

**Zeit** (bottom right, in Tag, Auto and Nacht): a fixed exposure time from
1/1000 s to 1 s instead of the automatic one; the gain follows the metering,
so EV still works. Sport keeps its 1/250 s cap and Sport Nacht its own
1/30–1/125 s choice.

"RAW: ja" keeps the raw data of the (first) frame as `…_roh.dng` next to the
JPEG. In the raw-developed modes (Nacht, Sport Nacht, and Auto when it is too
dark) it also keeps `…_stapel.dng`: the averaged, 2x2-binned linear planes the
JPEG was developed from (LinearRaw DNG, 16 bit RGB, 1640x1232, ~12 MB, grey-world
white balance as AsShotNeutral, FCam's N9 colour matrices). That is the stack's
low noise with the raw data's headroom; [Fotoschliff](https://github.com/smatkovi/n9-fotoschliff)
develops from it when it is there, and LibRaw-based converters read it too. Pictures go to `MyDocs/DCIM` as `NK_YYYYMMDD_HHMMSS.jpg`, so the gallery
picks them up. Each JPEG carries a small Exif block: exposure time and ISO of
the (first) frame, time, and the mode in ImageDescription (e.g. "Nacht, 5
Bilder, natürlich, +0,5 EV"). Tap the viewfinder to focus there (a sweep of the lens over
the sharpness map; with no clear peak it parks near hyperfocal).

The UI is German.

## How it talks to the camera

The app drives the sensor through **FCam**, the library the N9 ships as
`/usr/lib/libFCam.so.1` (FCam 1.2.2, the API from Stanford's Frankencamera
project). The N9 headers are not in the public SDK sysroot any more, so
`src/fcam/FCamN9.h` declares the parts the app uses, with class layouts and
virtual order read from the N9 library (see the comment at its top; the
static checks in `tools/fcamtest` guard the offsets). The library itself is
Nokia's and is **not** in this repository; the build links against a copy
from the phone.

Two things the library needs:

* Its worker threads name themselves `fcam-realtime` and wait until they run
  `SCHED_FIFO`. Ordinary apps may not do that themselves (RLIMIT_RTPRIO is 0);
  the policy framework does it for programs that have a rule in
  `/usr/share/policy/etc/syspart.conf.d/`. The package installs
  `packaging/nachtkamera.syspart.conf` there. **Restart the phone once after
  the first install**, so the rule is read.
* It uses libjpeg and librt without recording them, so the app links both.

Earlier versions (0.1.x) used QtMultimediaKit; its viewfinder stayed black
on the N9 for third-party apps (Nokia's own QML Camera element as well).

`tools/fcamtest` is a command line check of the FCam side: sensor and lens
ranges, a viewfinder stream with auto exposure, one full-resolution raw
shot (`fcamtest [-n] [exposure_us [gain]]`, writes `MyDocs/fcamtest_N.jpg/.dng`).

## Install

Download the `.deb` from the releases and, on the phone:

```
sudo dpkg -i nachtkamera_*_armel.deb
```

After the first install of 0.1.4 or later, restart the phone once (see
above: the scheduling rule for FCam's threads is read at boot).

The package requests the `GRP::video` and `GRP::pulse-access` credentials for
the camera (in an `_aegis` member, like aegis-builder makes).

## Build

Needs the QtSDK with MADDE and the Harmattan sysroot under `~/QtSDK`,
`patchelf`, and the phone's `/usr/lib/libFCam.so.1.2.2` copied to
`fcam-ref/` (git-ignored).

The pixel loops (binning, hot pixels, stacking, colour smoothing, levels,
DNG conversion, the pyramids of the HDR fusion) live in `src/kern/nk_kerne.c`, plain C99 built with a
current GCC and NEON (`-O3 -ffast-math -ftree-vectorize -mfpu=neon`): the
SDK's GCC 4.4 leaves float maths on the Cortex-A8's slow, non-pipelined VFP
and hardly vectorises. Both compilers use the hard-float calling convention
and the kernels call no C library functions, so the object links into the
GCC 4.4 binary. `CC_NEON` points at any armv7 hard-float GCC >= 8 (default:
the musl.cc `armv7l-linux-musleabihf-cross` under `/tmp/rust`).

```
tools/build.sh                 # cross-compile build/nachtkamera
tools/fcamtest/build.sh        # build/fcamtest (goes into the package too)
tools/build-deb.sh 0.2.0       # build/nachtkamera_0.2.0_armel.deb
python3 icons/make-icon.py     # redraw the icon
```

On the PC (desktop Qt 4.8 from the QtSDK):

```
tools/test-bildarbeit.sh hell IN.png OUT.png             # sport night processing
tools/test-bildarbeit.sh stapel OUT.png A.png B.png ...  # night stacking
tools/test-bildarbeit.sh roh nacht OUT.png 3280 2464 A.u16 B.u16 ...  # raw development (HELL=1: bright look)
tools/test-bildarbeit.sh exif IN.png OUT.jpg                # the JPEG writer with Exif
tools/test-bildarbeit.sh hdr OUT.png REF.png DARK.png BRIGHT.png   # exposure fusion (absolute paths)
tools/probe.sh BACKGROUND.png OUT.png [mode] [busy]      # screenshot of the UI with a fake camera
```

## Status

FCam works on the N9: viewfinder stream, auto exposure and white balance,
manual exposure and gain, full-resolution raw frames (tested with
`fcamtest`). The raw development is tuned on real N9 night frames on the PC.
The app itself (0.2.0) is not yet tested on the device.

## License

MIT
