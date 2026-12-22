# Insta360 X4 and X4 Air file format

**Desk research (X4 2026-10-15, X4 Air 2026-11-24), three X4 Air files
(2026-11-27 and 28) and 23 X4 files (2026-12-08).** From public specs,
Insta360's manuals, launch coverage and Gyroflow's telemetry-parser, set
against what our code assumes, plus the log of one X4 Air owner who opened
a clip with orbis-reframe 0.10.1, a contributor's X4 Air clips at 8K 30,
6K 30 and 4K 50 (*The X4 Air files we have*, below) and a contributor's X4 clips
in every 360 video mode (*The X4 files we have*). Written as differences
from the X5 ([`insta360-x5.md`](insta360-x5.md), "X5 §n" below). Markers
as in [`README.md`](README.md).

The X4 Air (October 2025) is a lighter, cheaper body of the X4's family, not
an X4 with a new name: other sensors, other modes, replaceable lenses. Its
files are the same kind -- one `.insv` per take with both lenses -- so both
cameras are in this document; where they differ, it says which.

## Files and streams

- 📖 One `.insv` per take holding both lenses, with the same
  `VID_…_00_…` / `LRV_…_01_…` naming as the X5 (X5 §1). Insta360's file
  format pages name the X6, X5, X4 Air and X4 as one-file cameras; the X3 is
  the last that wrote a file per lens.
- ✅ X4: the trailer keeps each file's name on the card (X5 §5.1 field
  26.3, e.g. `/DCIM/Camera01/VID_20261207_155144_00_259.insv`), so its
  videos are named `VID_…_00_…` as the X5's, even on our renamed copies.
- 📖 X4: recordings split every 29 min 59 s, as on the X5 (X5 §1).
- ⚠️ X4 Air: splits too, presumably at the same length (Insta360's X4 Air
  pages don't say). The owner's take is two files, `VID_…_211023_00_038`
  and `…_00_039`, 2003.235 s in all -- about 1799 s and 204 s if it splits
  like the X5. Our reader joined them by the trailer's file group (X5 §5.1
  field 26: same serial, same group, a higher index), so the X4 Air writes
  that group as the X5 does.
- 📖 Codecs H.264 and H.265, both cameras. Maximum bitrate: X4 200 Mb/s,
  X4 Air 180 Mb/s (8K 30 at "high" 180 Mb/s, "standard" 120 Mb/s; 6K 30 at
  140 / 100 Mb/s, the X4 Air manual's file-size FAQ).
- 📖 Colour profiles (in-camera filters) Standard, Vivid and Flat on both;
  **no I-Log**. Insta360's X-series colour page lists both cameras among
  those without a log mode ("applying a LUT will not produce correct
  results") and the X4 Air's video as 8-bit.
- ✅ X4 Air: our clips (8K, 6K, 4K 50) are H.265 Main, **8-bit**, full
  range, BT.709 (ffprobe), as Insta360 says.
- ✅ X4: all 23 of our clips are H.265 Main, **8-bit**, full range,
  BT.709, Standard and Vivid alike (ffprobe; one third-party listing
  claimed 10-bit). No H.264 clip yet.
- 📖 Audio 48 kHz 16-bit AAC on both. Modes: X4 Auto Wind Noise Reduction,
  Active Wind Reduction, Stereo, 360 Direction Focus; X4 Air Auto Wind
  Noise Reduction, Voice Focus, Stereo, 360 Audio.
- ⚠️ Per lens: 3840² at 8K, 2880² at 5.7K, 1920² at 4K (the X5's sizes),
  and on the X4 Air **3008² at 6K** (6016×3008, the X6's 6K). ✅ X4 Air:
  two 3840² streams at 8K, 3008² at 6K, 1920² at 4K in our clips. ✅ X4:
  3840² at 8K, 2880² at 5.7K and 5.7K+ alike, 1920² at 4K, each with one
  stereo 48 kHz AAC track. The app
  names a clip's mode by its lens size, from the model's row in
  `orbiscore::InsvModel`: the X4 Air's names 3008² 6K as the X6's does;
  the X4, without a row, gets the general one, which names it alike.
- ✅ The X4's trailer names the model `Insta360 X4` (firmware
  `v1.9.21_build5` on our clips).
- ✅ The X4 Air's trailer names the model `Insta360 X4 Air` (read by our
  code on the owner's machine: "no table entry for "Insta360 X4 Air";
  using the Insta360 X5's", as the app said then).
- ✅ The X4 Air has its own row (2026-11-28), from our three clips: the
  X5's IMU axes, capture timing, file names and proxy layout, 6K named,
  field 27's 7424 as the focal reference, the guards looked up in the
  file's table, and none of the X5's own corrections: its strings' radial
  models stand as written, no lens correction, and timelapses and photos
  aren't levelled. Since 2026-11-29 it reads its calibration
  blocks reversed and the 13 terms as Gyroflow reads them (the seam,
  below); since 2026-12-14 that is what its field 80 says and how every
  56-token string reads (X5 §5.3). It opens as experimental, not
  untested.
- ✅ The X4 has its own row (2026-12-08), from a contributor's 23 clips:
  the X5's IMU axes, capture timing, file names and mode names (8K, 5.7K
  for 5.7K and 5.7K+ alike, 4K), the focal reference from each file's
  field 27 (it differs by mode, so the row has none), the calibration
  blocks reversed as its field 80 says, its 40-token string read as written,
  none of the X5's own corrections. It opens as experimental. Since
  2026-12-09 the row has its own guard profiles and reads the guard
  setting the X4's way (*Trailer*, the guards). Before it, on the general row,
  it opened untested and stitched wrongly: the lens centres ~485 px off
  and the lenses not meeting at the seam (*Trailer*, the calibration
  frame).

### Hardware

| | X4 | X4 Air |
|---|---|---|
| Released | April 2024 | October 2025 |
| Sensors | 1/2" | 1/1.8" |
| Lens | f/1.9, 6.7 mm equiv. | f/1.95, 6.4 mm equiv. |
| Lenses | fixed; standard and premium lens guards | **replaceable** |
| ISO | 100–6400 | 100–3200 |
| IMU | six-axis | six-axis |
| Battery | 2290 mAh | 2010 mAh |
| Weight | 203 g | 165 g |

📖 Both are described as built on one "5 nm AI chip" (Insta360 says the
same chip powers the X4; the X5 adds two imaging chips).

## Stabilization in the camera

- 📖 X4 Air: Insta360's FlowState table says in-camera stabilization in
  360 mode is **not supported**; 360 video is stabilized afterwards
  ("all video modes" in post), as on the X5. So the `.insv` should hold the
  unstabilized picture and the raw IMU, which is what our stabilizer needs.
  In-camera stabilization exists only for single-lens Video and Loop
  Recording.
- 📖 Horizon Lock is on by default in 360 mode on both and shares the
  FlowState toggle; it is a post-production setting for a 360 clip.

## Trailer

- 📖 The same `inst` trailer as the X5 (X5 §4): telemetry-parser reads X4,
  X4 Air and X5 trailers with one code path -- an Offsets table, records
  back to back, each closed by its six-byte descriptor.
- ✅ X4 Air: both calibration strings, as on the X5 (X5 §5.3): `offset_v3`
  and the 56-token MEI string (telemetry-parser's `offset_v6`), lens type
  **131** (X5 113, X6 193), calibration frame **15360×7680** (7680² per
  lens), ξ 2.31, fx ~7093 / 7107. Field 27: src 7680², **dst 7424²**
  (fields 5 and 6 are 0, as on the X5), so the 6K picture scales the
  focal length by 3008/7424. The two strings disagree more than on the
  X5: lens 0's cy is 3831.2 in the 56-token string and 3845.4 in
  `offset_v3` (X5: within 4 px). Its 13-term block has the thin-prism
  terms the X5's has; it is read as Gyroflow reads it, not as the X5's
  (X5 §5.3, and the seam below), and its two blocks are the lenses the
  other way round. The same strings and the same field 27 in our 8K,
  6K and 4K clips: every mode is described against one 7424² window.
- ✅ **X4: no 56-token string.** Fields 111 / 112 are there but empty; the
  MEI calibration is `offset_v3` alone (field 54, and 56 the same; 19
  tokens per lens:
  `xi fx fy cx cy yaw pitch roll tx ty tz k1 k2 k3 p1 p2 w h type`, X5
  §5.3), as on the ONE X2, which the app falls back to, so the clip opens.
  So the 13 terms and how to read them (the X4 Air's question) don't
  arise. Lens type **71**, xi 1.948, fx ~4609 / 4599, lens 1 31 mm behind
  lens 0 (tz −0.0314). Field 53 (`offset_v2`) and the short string (field
  5, trailing token 1095) are there too. Every one of the 23 clips carries
  the same strings, byte for byte.
- ✅ **X4: the calibration frame isn't square.** It is 16000×6000, two
  **8000×6000** frames side by side (the whole 4:3 sensor; lens 0's centre
  at 3995, 3022, lens 1's at 12008, 3010), and field 27 says so: src
  8000×6000, dst **5632²** at 8K and 5.7K+, **5760²** at 5.7K and 4K. The
  video is a square window **centred** on each lens's frame. Our mapping
  used to scale cx and cy by the stream width over half the frame's width
  from the frame's top-left corner, right for the square frames of the
  X5, X4 Air, X6, ONE X2 and A1, but on the X4 it put each lens centre
  about 485 px too high at 8K (cy 3022 → 1450 where the centred window
  gives ~1935). Since 2026-12-08 the stitch takes the window centred, its
  side the lens frame's shorter side (`orbiscore::VideoWindowOf`; 6000 on
  the X4, the whole frame on every other camera, whose output stays byte
  for byte the same). Measured first with copies of the clips whose
  `offset_v3` is rewritten so that the old mapping sees a centred square
  frame: the seam (`orbis_stitch --seam-offset`, 8 frames over 9.5 s,
  parallax taken out)

  | Clip | as read then | centred window | + blocks reversed |
  |---|---:|---:|---:|
  | 8K 30 | no seam found | 0.63-0.67° | **0.133-0.136°** |
  | 5.7K 30 | 2.71° | 0.50-0.51° | **0.164-0.166°** |
  | 5.7K 50, 5.7K 50 Vivid | | | **0.167°, 0.223°** |

  The window's side (field 27's dst, or the frame's 6000 height) moves the
  centres by under 1 px and the seam by 0.003°: the data can't tell them
  apart. Against the camera's own thumbnail (record 2: a 40-byte header,
  then a 1280×640 NV12 equirect), with the centred window, lens 1 turned
  against lens 0 by 0.91-0.94° with the blocks in order and 0.11-0.18°
  reversed (8K, 5.7K, 4K 30). The radial scales it suggests
  (camera / ours) with the radial models as written: lens 0 +0.52 / −0.01
  / −0.01 %, lens 1 −0.17 / +0.21 / +0.16 %; exchanged as the X5 then
  read its strings: +0.72 / +0.23 / +0.22 % and −0.42 / +0.01 / −0.07 %,
  no better, so the X4 keeps its radial models as written. The readout time (field 25)
  tells the two windows apart: 30.76 ms at 8K and 5.7K+, 8.96 ms at 5.7K
  and 4K (presumably the whole sensor read, against a binned read).
- ✅ **X4: the video window cuts the circle** (measured 2026-12-10, the
  30 fps sample clips): with the calibration's centres a lens leaves its
  square window, off axis, at **95.8°** at 8K and 5.7K+ (5632² of the
  8000×6000 frame) and 98.7° at 5.7K and 4K (5760²); behind a guard, which
  draws the picture larger, at 94.2° (Standard) and 94.0° (Premium) at 8K
  and 5.7K+, 96.9° and 96.6° at 5.7K and 4K. The stitch's blend band
  (90 ± 7.5°, the X4's profiles keep the 200° field of view) reached past
  it in every case but the bare 5.7K and 4K, and a lens sampled past its
  window drops out of the blend at once, a line along the seam. The stitch
  ends its band at the window's edge (`FisheyeStitcher::configure`):
  ±5.8° bare at 8K and 5.7K+, ±4.0-4.2° with a guard, ±6.6-6.9° at 5.7K
  and 4K with a guard; bare 5.7K and 4K keep ±7.5°.
- ✅ X4 Air lens profiles (X5 §5.4, field 145): our clip carries a table
  in the X5's layout -- `bare` 200°, `ProtectorA`, `ProtectorS`,
  `ProtectorAS` 195° (one polynomial for all three), `InvisibleDiveWater`
  and `InvisibleDiveAir` 190° -- and field 68 = 0 (bare). ❓ Whether a
  swapped lens changes the table or the calibration.
- ✅ **X4: no lens profiles; the guard setting names the guard when it
  is set by hand.** No field 145 in any clip. On the 5.7K 50 clips,
  filmed with the camera detecting the guard itself, field 68 is **6**
  and field 104 3 on every clip -- bare, with the Standard or the Premium
  lens guard, and with the Thermal Cover -- and the calibration strings
  are the same in all of them. On the chart clips (2026-12-09, the same
  camera, 8K 30, the guard set by hand): field 68 is 6 bare (104 = 3),
  **4 with the Standard guard and 5 with the Premium**, and those two
  write no field 104. So a clip filmed with the guard set by hand names
  its guard; one filmed under auto can't be told from a bare one by its
  file.
- 📖 In telemetry-parser's names for these fields (`extra_info.rs`, X5
  §5.1), field 68 = 6 is `ProtectAuto` among `Common` (0), `ProtectA`
  (4) and `ProtectS` (5), and field 104 is the camera's guard detection
  (`A` 1, `S` 2, `Off` 3, `AS` 4). ✅ So on the X4 **A is the Standard
  guard and S the Premium**, the reverse of the guess the X5's row made
  before (its three guard profiles carry one curve, so its stitch is the
  same either way). Under auto the detection found none on any clip,
  guards fitted or not, which is also why the camera's thumbnail is
  stitched bare (below). ✅ The detection can find a guard: the HDR video
  clip (*Modes*), filmed under auto with the **Premium guard** (the
  contributor), reads 104 = 4 (`AS`), and its seam lines up at the
  Premium guard's scale (the seam fit's sweep lowest at +1.5 to +1.75 %,
  0.18°, steep past +2 %; at 0 % or less no block matches within the
  search). The X4's row reads 0 (`Common`, not seen on an X4) as bare, 4
  as Standard, 5 as Premium (`InsvModel::guardSettings`), and auto (6) by
  the detection (`guardDetections`): 1, 2 or 4 a guard fitted, not which
  (one clip; which guard `A` and `S` are found as isn't known), anything
  else bare, as the camera's own stitch takes it.
- ✅ **X4: what the guards do to the picture: a constant +1.4 %
  (Standard) and +1.6 % (Premium).** Two methods on one camera, which
  agree within 0.2 percentage points:
  - The per-clip seam fit (`orbiscore::EstimateSeamAlignment`, its radial
    scale's bound widened from ±1 to ±4 % and its prior relaxed, as a
    scratch build) over 32 frames of each 5.7K 50 clip: radial scale
    +0.19 % bare, +0.06 % Thermal Cover, +1.49 % Standard, +1.76 %
    Premium. Swept with lens 1's turn as fitted (`MeasureSeamOffset`),
    the seam offset is lowest at 0 bare and with the Thermal Cover, at
    +1.25 to +1.5 % with the Standard guard and +0.75 to +1.5 % with the
    Premium, and climbs steeply past it (bare 0.07° at +0.25 %, 0.46° at
    +0.5 %). Against the bare clip: +1.3 % Standard, +1.55 % Premium.
  - The chart clips (8K 30, a 44.37 mm square, `lens_calib`'s
    detections): with the file's model alone the two lenses agree on
    where the chart is to 0.31° bare, 2.90° with the Standard guard and
    2.94° with the Premium. Scaling both lenses' focal length, the
    agreement is best at +0.12 % bare, +1.62 % Standard and +1.70 %
    Premium (a V, ~1.7° per %), the lenses then 0.28, 0.38 and 0.34°
    apart. Against the bare clip: +1.50 % Standard, +1.58 % Premium.

  The row's profiles take +1.4 and +1.6 % (`kX4LensProfiles`). A
  constant, since both measure near the seam (~90° off axis) only: the
  chart's per-lens fits can't give the curve (below). So the Thermal
  Cover leaves the picture as bare, and the guards move it **about two
  thirds as far as the X5's** (~2.4 % near 90°). The first estimate,
  +0.75 to +1.25 % without lens 1's turn fitted, was low.
- ⚠️ **X4: the chart calibration doesn't pass** on these chart clips
  (*Calibrate lenses*, `lens_calib`, 44.37 mm): each lens alone fits its
  corners to 1.2-1.8 px (the limit is 0.35; an X5's chart, 0.23 px) and
  the lenses agree on the chart to 0.28-0.46° (limit 0.05°), with every
  square size from 10 to 80 mm alike. Each lens's own fit scatters in
  scale by ~2 % from clip to clip, more than the guards move. Part of it
  is motion: 8K reads out over 30.8 ms, and taking only frames where the
  chart moves under 0.4 px instead of 1.5 brings the bare clip to 1.04 /
  1.43 px. The camera wasn't turned with its sides over the chart, so
  few frames have the chart in both lenses (101-180 a clip). ❓ What
  else holds the corners off; the same with an X4 from another owner.
- ✅ **X4 under auto: the guard shows only in the picture.** Compared on
  the 5.7K 50 clips (bare, Vivid, Standard guard, Premium guard, Thermal
  Cover): the metadata record (type 1) differs only in times, sizes, the
  file counter and the colour profile, its unnamed fields included; the
  anchors record (type 10) and the snapshots' header (type 22) are byte
  for byte the same; the container's tags and stream parameters are the
  same. The camera's own stitch doesn't follow the guard either: its
  thumbnail (record 2) matches our bare-lens render of the first frame
  within -0.3 to +0.3 % of image radius on all five (`thcmp.py`'s radial
  fit), where the guards need about +1.5 %; on the X5 the thumbnail
  follows field 68 (X5 §5.4). The X4 writes the X5's snapshots record
  (type 22, four 1664×832 NV12 fisheye frames, X5 §4.5, the same 8 306
  836 bytes), and in them the Standard and Premium guards show as a
  rainbow-coloured ring just inside the image circle, which the bare
  clips don't have: a guard could be recognised from the picture there,
  as planned for the X5.
- ✅ X4 Air IMU: ~1007 Hz, read with the X5's layouts; at rest the
  accelerometer reads 1.00 g on raw x, so the scaling is right whichever
  layout field 62 picks. Exposure (one sample per frame) and GPS records
  are there too.
- ✅ X4 IMU: raw counts (`is_raw_gyro`, field 62 = 1) with the X5's
  full-scale ranges (field 65: ±32 g, ±2000 °/s; X5 §6.1), ~994 Hz, read
  with the X5's layouts; at rest the accelerometer reads 0.98 g, on raw x.
  The stabilizer's correction matches the gyro's rotation (ratio 1.02, the
  axes below), so the scaling is right.
- 📖 Track order: telemetry-parser lists the X4, X5, X4 Air, X6 and A1 as
  bodies whose lens-to-track order is stated by
  `pano_record_multi_track_order` (field 80: `TRACK0_STREAM10` reversed,
  `TRACK0_STREAM00` in order), and notes that an X4 writes no `stream_type`
  at all. ✅ The X4 Air states the X5's layout in all three of our clips:
  field 79 (`pano_record_type`) 2, field 80 1 (`TRACK0_STREAM10`), field
  131 (`stream_type`) 4, as the 16 X5 clips we checked write them; the X4
  writes field 79 2 and field 80 1 and, as telemetry-parser says, no field
  131, on all 23 clips; the Antigravity A1 writes field 80 2
  (`TRACK0_STREAM00`). Field 80 says which lens each *calibration block*
  describes, and the reader follows it
  (`orbiscore::PlaceInsvCalibrationBlocks`, 2026-12-14): reversed on the
  X4 Air, the X4 and the X5, in order on the A1 -- the order each
  measures best in (the seam and the thumbnail, above; X5 §5.3,
  [`antigravity-a1.md`](antigravity-a1.md)). The video tracks themselves
  are in the same order on all of them: track 0 is lens 0. Until then the
  order was a fact of each model's row, since the X5 seemed to read in
  order (below).

## IMU axes

- 📖 Gyroflow maps the X4's IMU with `yzX`, the same as the X5 (X5 §6.3).
- ✅ X4: the X5's `z,-x,-y` holds, about every axis. On the 5.7K 50
  Thermal Cover clip (1-47 s, hand-held, turned through −76..+12° of roll
  and −48..+26° of pitch under Direction lock), with the corrected
  calibration (*Trailer*), the forward view keeps 0.108 / 0.034 °/frame of
  yaw / pitch pan; with one axis's sign flipped 0.29-0.48 / 0.21-0.44
  (`-z,-x,-y`, `z,x,-y`, `z,-x,y`), with two axes swapped (`y,-x,-z`)
  0.34 / 0.30. Gravity is on raw x at rest, as on the X5. The clips turn
  mostly about the vertical; that one turns most about the other two.
- ✅ X4 capture timing: the X5's (field 28 + the model's −0.5 ms) holds:
  the per-clip sync fine-tune (`residual_stab --auto-sync`) finds +0.2 ms
  on the same stretch, at a 1.3 ms exposure.
- ✅ X4 Air: the X5's `z,-x,-y` holds, about every axis
  (`residual_stab --diagnose`). telemetry-parser's orientation table has
  no X4 Air entry (that library's default `Xyz` is an omission, not a
  measurement). Gravity is on raw x at rest (−1.00 g, the X5's sphere Y ←
  −raw x). On the 6K clip (5-20.5 s) the image-against-gyro sweep picks
  the X5's permutation (two axes swapped: correlation 1.61 -> 1.20 of 2),
  and under Direction lock the forward view keeps 0.084 / 0.023 °/frame of
  yaw / pitch pan; with any one axis's sign flipped, 10-13 times as much
  (the vertical in yaw, the other two in pitch). That clip turns only
  about the vertical; the 8K and 4K 50 clips turn the camera over (the
  correction spans ±171° of roll and ±90° of pitch), and there `z,-x,-y`
  leaves 0.17 / 0.14 (8K) and 0.11 / 0.07 (4K 50) °/frame, any one sign
  flipped 3-8 times as much.
- ✅ X4 Air capture timing: the X5's (field 28 + the model's −0.5 ms, each
  row at mid-exposure, X5 §7.1) holds. The app's per-clip sync fine-tune
  (`residual_stab --auto-sync`) finds −0.2 to 0.0 ms on three 7 s windows
  and on the turn, the image-against-gyro sweep −2.0 to −0.1 ms, at a
  0.5 ms exposure; on the 8K 30 and 4K 50 clips −0.0 to +0.3 ms on three
  7 s windows each, at 0.6-0.7 ms. Exposures that short leave the
  mid-exposure rule itself untested on this camera.

## Split recordings

- ✅ X4: each file has a codec header (`hvcC`) of its own. Measured on eight
  split recordings of one owner's camera, seven in two or four files with
  the same settings and one with others: the two lens streams of a file have
  the same header, a later file's differs from the first's, and may be a
  byte shorter (164 against 165, 169 against 170). The VPS and PPS are the
  same byte for byte; the SPS differs only in its second half, in what
  reads as the VUI's bitrate and buffer limits (HRD), which don't change
  how a picture is decoded: 300 frames of a second file decode to the
  same pictures with either file's header. Five of the eight export
  across a join as one clip (three of two files, two of four, up to 101
  minutes).
- So the reader takes a later part whose header alone differs, and hands
  the decoders each part's header with its first packet, going on into it
  or seeking (`LensDemuxer::giveHeader`). Codec, size, pixel format, colour
  matrix and range, and time base must still match the first part's. Our X5
  split recording has one header throughout (X5 §1), and nothing is handed
  over there.
- ⚠️ X4 Air: the owner's two-file take was refused with *"lens 0 isn't
  coded like the first part's"* (their log, from before the message named
  the field). Most likely the same header; ❓ not confirmed, we don't have
  the files.
- ❓ Nothing in the preview on the owner's machine even with the right GPU;
  the log shows only the part 2 refusal. ✅ A single-file X4 Air clip opens
  and stitches: the owner's `…_039` alone, and the contributor's clips
  (below).

## The X4 Air files we have

A contributor's camera, firmware v1.2.7, bare lenses, H.265 8-bit in both lens streams,
hand-held on a stick next to a building, with its `.lrv` proxy:

| File | Mode | Length | Motion |
|---|---|---|---|
| `VID_20261127_141150_00_040` | 6K 30 (3008²) | 20.7 s | still for 5 s, then turned about the vertical |
| `VID_20261128_143347_00_042` | 8K 30 (3840²) | 22.1 s | turned over: upside down, on its side |
| `VID_20261128_143309_00_041` | 4K 50 (1920²) | 22.3 s | as the 8K clip |

The same scene in all three, so the 8K and 6K clips are the pair the seam
needed.

- ✅ Each opens and stitches on the GPU (Vulkan decode, compute stitch)
  and the CPU, first on the general row, marked untested, and on the X4
  Air's own row identically (a CPU-stitched frame and a 2 s GPU export of
  each clip, byte for byte); the exports work.
- ✅ The `.lrv` proxy is 1664×832 H.264, the two lenses side by side at
  832² each, at 30 fps for the 30 fps clips and **25 fps for the 50 fps
  one** (the X5's 60 and 120 fps clips have 30 fps proxies). Playback from
  the proxy lines up with the full file in all three modes
  (`stitch_source_smoke --proxy`: PSNR highest unshifted); at 50 fps each
  frame shows the proxy's frame at or before its time.
- ✅ **The calibration string's blocks are the lenses the other way
  round, and its 13-term block reads as Gyroflow reads it** (2026-11-29;
  since 2026-12-14 from field 80, `orbiscore::PlaceInsvCalibrationBlocks`,
  and for every 56-token string). Block 0 is track 1's lens and block 1 track 0's;
  each block's yaw and pitch are then given in its lens's frame turned a
  half turn about the optical axis, so they change sign, and roll doesn't
  (telemetry-parser's per-block lens convention, which this reproduces
  exactly). Seam (RMS over 8 frames, parallax taken out; `orbis_stitch
  --seam-offset 0 20000 --seam-frames 8`):

  | Clip | Blocks in order, our reading | Gyroflow's reading | + blocks reversed, angles as lens i's | + yaw and pitch turned (the app) |
  |---|---:|---:|---:|---:|
  | 6K 30 `_040` | 1.292° | 1.018° | 0.554° | 0.147° |
  | 4K 50 `_041` | 1.378° | 1.086° | 0.463° | 0.087° |
  | 8K 30 `_042` | 1.362° | 1.107° | 0.412° | 0.073° |

  Nothing is fitted. With the blocks reversed and our reading the seam
  stays at 0.41 / 0.32° (6K / 8K), so both are needed. The camera's own
  stitched thumbnail (record 2, X5 §4) agrees: it placed lens 1
  1.51-1.57° differently against lens 0 than our stitch did, now
  0.24-0.29°, and the radial scales it suggests fall from ∓0.5 % to
  −0.20..−0.24 % (lens 0) and −0.06..+0.01 % (lens 1), so the X5's radial
  exchange is no longer suggested. On the app's own path (`seam_regress`,
  the new stitcher, GPU) the seam offset falls from 1.22 / 1.14° to
  0.34 / 0.45° on single frames of `_040` / `_042`, with 4 and 2 times as
  many seam blocks matched. Found by Codex's probe (Gyroflow's
  telemetry-parser for the conventions); the earlier lens-centre shifts
  below were a stand-in for it.
- Before (kept for its numbers): near content at the seam was doubled (a
  window on a nearby wall: its edges and bars twice, also *across* the
  seam, which parallax can't do there); lens 1's picture shifted against
  lens 0's all round the seam, along it `1.38°·cos(az)`, across it
  `1.80°·sin(az)` (az: the azimuth around lens 0's axis), the same in
  every mode. What didn't fit: the radial models exchanged as on the X5;
  `offset_v3` instead of the 56-token string; cx and cy transposed or
  mirrored; field 27; the two lenses' intrinsics and poses exchanged
  without turning the angles (a 1.4° tilt left). Lens 0's centre moved by
  about (−13, +83) calibration-frame pixels fitted the seam (0.10-0.13°)
  but not the thumbnail.
- The X5 reads the same way after all (X5 §5.3, 2026-12-14). A first
  check (chart clip `_008`'s first 20 s, where little lines up across the
  seam) had reversed blocks at 0.44-0.51° against 0.214° in order, and
  the X5 kept its own reading until a fuller measurement.
- ❓ Whether every X4 Air writes its blocks so: one camera measured. The
  lenses are replaceable, so a clip from a second X4 Air, or one after a
  lens swap, would tell.

## The X4 files we have

One camera, firmware v1.9.21, a contributor's: 23 takes of 19-55 s,
hand-held, in every 360 video mode, each `.insv` with its `.lrv` proxy
(both renamed alike; no `MISC` folder):

| Mode | Frame rates | Window (field 27 dst) | Readout (field 25) |
|---|---|---|---|
| 8K (3840²) | 24, 25, 30 | 5632² | 30.76 ms |
| 5.7K+ (2880²) | 24, 25, 30 | 5632² | 30.76 ms |
| 5.7K (2880²) | 24, 25, 30, 48, 50, 60 | 5760² | 8.96 ms |
| 4K (1920²) | 24, 25, 30, 48, 50, 60, 100 | 5760² | 8.96 ms |

and four more at 5.7K 50, Vivid colour: bare, with the Standard lens
guard, with the Premium lens guard, with the Thermal Cover. All Standard
colour otherwise, H.265 8-bit.

- ✅ Each opens on the X4's row and stitches on the GPU (Vulkan decode,
  the app's stitch) and the CPU. The seam on the unedited files, as the
  app now reads them (`orbis_stitch --seam-offset`, 2-11.5 s): 8K 30
  0.133°, 5.7K+ 30 0.188°, 5.7K 30 0.164°, 5.7K 50 0.162°, 4K 100 0.198°,
  as the edited copies measured.
- ✅ The `.lrv` proxy is the X4 Air's: 1664×832 H.264 (`yuvj420p`), the
  two lenses side by side at 832² each, lens 0 on the right, with an AAC
  track. It runs at the clip's rate up to 30 fps, at half of it at 48, 50
  and 60 fps (24, 25, 29.97), and at a quarter at 100 fps (**25 fps**).
  Each starts with its clip and ends within one proxy frame of it. Every
  take opens from its proxy, found beside the renamed clip by its stem
  and the trailer's take, and playback from it lines up with the full file
  (`stitch_source_smoke --proxy --range`, 8K 30, 5.7K+ 30, 5.7K 60, 4K
  100, 4K 48, 5.7K 50 Thermal Cover, against the full file stitched at
  1664: PSNR 24-29 dB, highest unshifted). At 100, 60 and 48 fps each
  proxy picture matches the full frame at its own time, none one frame
  either side (25 of 25); each frame shows the proxy's picture at or
  before its time.

## Modes and sample clips

All the modes 📖 from Insta360's shooting specs, product pages and launch
coverage (Sources). We have 23 X4 files (*The X4 files we have*) and three
X4 Air files (*The X4 Air files we have*). The status words are the X5's
(X5 §3.4).

### X4

| Mode | Spec | Files | Our clips | Status |
|---|---|---|---|---|
| 360 Video 8K | 7680×3840, 30 / 25 / 24 | `VID_…_00_` `.insv` + `.lrv` | each rate, with its `.lrv` | **partial**: opens, stitches (the seam 0.13-0.20°), plays from the proxy, stabilizes (IMU axes and timing measured); one camera |
| 360 Video 5.7K+ | 5760×2880, 30 / 25 / 24 | as above | each rate | **partial**: as 8K |
| 360 Video 5.7K | 5760×2880, 60 / 50 / 48 / 30 / 25 / 24 | as above | each rate | **partial**: as 8K |
| 360 Video 4K | 3840×1920, 100 / 60 / 50 / 48 / 30 / 25 / 24 | as above | each rate | **partial**: as 8K |
| HDR video | 5.7K 25 seen; ❓ which other resolutions | as above | one at 5.7K 25 (1.5 s, the contributor's, 2026-11-29) | **partial**: opens and stitches as 5.7K, stabilized from the gyro; two 8-bit BT.709 HEVC streams as the other modes, so the HDR is merged in the camera; field 26's file group 6 (5.7K video otherwise 0) and an empty quaternions record (type 18) beside the ~994 Hz IMU, neither of which the app needs; one short clip |
| Filters Vivid / Flat | | as above | Vivid at 5.7K 50 | Vivid: the same streams and strings, field 22 `vivid`, baked into the picture; Flat wanted, low |
| H.264 encoding | | as above | none | **wanted**: one clip in each codec |
| Timelapse, TimeShift | ❓ | ❓ | none | wanted |
| Bullet Time | ❓ | ❓ | none | wanted |
| Loop Recording, Pre-recording, Dashcam | | ❓ | none | wanted, low |
| Split recording (over 29 min 59 s) | | two or more `.insv`, each with its `.lrv` | none; one owner's headers and 300 frames of one lens measured (*Split recordings*) | **partial**: the parts join; **wanted**: one take over the split length, all parts |
| Single-lens Video | 4K 3840×2160, 60 / 50 / 30 / 25 / 24 | `.mp4` | none | wanted, low |
| Single-lens FreeFrame | ❓ | `PRO_VID_….mp4` | none | wanted, low |
| Me Mode | 4K 3840×2160 30 / 25 / 24; 2.7K and 1080p at higher rates | `.insv` | none | wanted |
| 360 Photo | 72 MP 11904×5952, 18 MP 5888×2944 | `.insp`, `.dng` | none | wanted, low |
| Lens guards (standard, premium), Thermal Cover | | | one clip each at 5.7K 50 under auto, and one bare; a chart clip at 8K 30 bare and with each guard set by hand | **partial**: the row's own profiles, +1.4 / +1.6 % (above); the guard set by hand is read, under auto it isn't recorded; a second camera wanted |
| IMU axes | | | every clip; the Thermal Cover clip turns about every axis | **enough**: the X5's map and timing hold (above) |

### X4 Air

| Mode | Spec | Files | Our clips | Status |
|---|---|---|---|---|
| 360 Video 8K | 7680×3840, 30 / 25 / 24; Active HDR up to 8K 30 | `VID_…_00_` `.insv` + `.lrv` | one at 30, bare, turned over (above) | **partial**: opens, stitches (the seam 0.07°), plays from the proxy; one camera |
| 360 Video 6K | 6016×3008, 50 / 48 / 30 / 25 / 24 | as above | one at 30, bare (above) | **partial**: as 8K; at 50 wanted |
| 360 Video 4K | 3840×1920, 50 / 48 / 30 / 25 / 24 (one retailer says 60) | as above | one at 50, bare, turned over (above); one owner's take at 30, split in two files (log only) | **partial**: as 8K, the proxy at 25 fps; the split take's files wanted |
| Filters Vivid / Flat | | as above | none | wanted, low |
| H.264 encoding | | as above | none | **wanted**: one clip in each codec |
| InstaFrame | 360 6K + flat 1080p, 30 / 25 / 24 | `.insv` (360) + `.mp4` (flat) | none | wanted |
| Timelapse, TimeShift | ❓ | ❓ | none | wanted |
| Bullet Time | ❓ | ❓ | none | wanted |
| Loop Recording, Dashcam | | ❓ | none | wanted, low |
| Split recording | | two `.insv` + two `.lrv` | the owner's take above | **wanted**: both parts, to confirm they join as the X4's do |
| Single-lens Video | 4K 3840×2160 16:9 60…24, 9:16 30 / 25 / 24; 2.7K 2720×1536 60…24; 1080p 120…24 | `.mp4` | none | wanted, low |
| Single-lens FreeFrame | 3840² 30 / 25 / 24, 2720² 60…24, 1920² 120…24 | `PRO_VID_….mp4` | none | wanted, low |
| Me Mode | 4K 3840×2160 30 / 25 / 24, 2.7K 2720×1536 60…24, 1080p 120 / 100 | `.insv` | none | wanted |
| 360 Photo (HDR, Interval, Starlapse, Burst; PureShot, RAW) | 29 MP 7680×3840 | `.insp`; `.jpg` with in-camera stitching; `.dng` with RAW | none | wanted, low |
| Replaceable lenses | | | none | **a clip before and after a lens swap**: does the calibration change, is there a profile per lens |
| IMU axes | | | all three clips; the 8K and 4K ones turn about every axis | **enough**: the X5's map and timing hold (above) |
| A second camera | | | none | **wanted**: any clip from another X4 Air, to tell whether every one writes its calibration blocks reversed (above) |

The most useful first set, 10–30 s each, straight from the card with the
whole folder (`DCIM` and `MISC`), as in "Sample clips wanted"
([`README.md`](README.md#sample-clips-wanted)):

1. X4 Air: any clip from a second camera, with something within a metre
   or two near the seam (the seam, above). X4: the same from a second
   camera, to tell whether every X4 writes its blocks reversed.
2. X4: a clip from a second camera with the Standard or the Premium
   guard set by hand, and something far away along the seam, to check
   the guard profiles; and a clip under auto with a guard fitted where
   the camera's detection says it found one (field 104 not 3).
3. X4 Air: 6K 50.
4. A take just over 30 minutes, both parts (any resolution; 4K fills the
   card least).

## Before they're supported

How far each camera is from the checks in
[*When a camera is supported*](README.md#when-a-camera-is-supported): each
stays experimental until all five hold.

| Check | X4 | X4 Air |
|---|---|---|
| Run by the maintainer | ✅ | ✅ |
| Stitch measured | ✅ the seam 0.13-0.20° in every 360 mode, the camera's thumbnail agreeing | ✅ the seam 0.07-0.15°, the camera's thumbnail agreeing |
| Motion axes | ✅ the X5's map, on the Thermal Cover clip turned about every axis | ✅ the X5's map, on the 8K and 4K clips turned about every axis |
| Modes | ✅ every 360 mode opens, plays in real time, plays from its `.lrv` proxy and exports | **open**: a recording the camera split into two files, refused before, not tried since the X4's join (*Split recordings*) |
| Lens guards | **partial**: the row's own profiles, measured on the seam and on the chart of one camera (+1.4 % Standard, +1.6 % Premium); a guard set by hand is read from the file, one under auto is the user's to pick (*Trailer*); a second camera's guarded clip to confirm | **open**: no clip with a lens guard yet |

The modes without a clip are in *Modes and sample clips* above.

## Sources

- Insta360 X4 manual, shooting specs:
  <https://onlinemanual.insta360.com/x4/en-us/specs/shooting-specs>
- Insta360 X4 Air manual, shooting specs (a table of every X model) and
  hardware:
  <https://onlinemanual.insta360.com/x4air/en-us/specs/shooting-specs>,
  <https://onlinemanual.insta360.com/x4air/en-us/specs/hardware>
- Insta360 X4 manual, hardware:
  <https://onlinemanual.insta360.com/x4/en-us/specs/hardware>
- Insta360 X4 Air manual, file format (one-file cameras, naming, photo
  formats):
  <https://onlinemanual.insta360.com/x4air/en-us/operating-tutorials/storage/file-format>
- Insta360 X4 Air manual, FlowState (in-camera and post stabilization per
  model):
  <https://onlinemanual.insta360.com/x4air/en-us/operating-tutorials/capture-preview/shooting-parameters/flowstate>
- Insta360 X-series colour (bit depth, which models have no log mode):
  <https://onlinemanual.insta360.com/x6/en-us/specs/color-chroma>
- Insta360 X6 manual, file formats (one-file cameras):
  <https://onlinemanual.insta360.com/x6/en-us/operating-tutorials/storage/fileformat>
- Insta360, X5 vs X4 (the 5 nm chip):
  <https://www.insta360.com/blog/insta360-x5-vs-x4.html>
- Newsshooter, X4 Air launch (every video mode with frame rates):
  <https://www.newsshooter.com/2025/10/28/insta360-x4-air/>
- DPReview, X4 Air announcement (Active HDR at 8K, replaceable lenses):
  <https://www.dpreview.com/news/7450240546/insta360-x4-air-announcement/>
- Australian Photography, X4 Air review (sensor, lens, single processor):
  <https://www.australianphotography.com/gear/review-insta360-x4-air>
- Gyroflow, `src/core/stabilization/distortion_models/insta360_v6.rs`
  (the 13-term lens model of the 56-token string):
  <https://github.com/gyroflow/gyroflow>
- Gyroflow telemetry-parser, `src/insta360/mod.rs` (trailer layouts, IMU
  orientation table), `src/insta360/rig.rs` (track order, file groups)
  and `src/insta360/extra_info.rs` (the names of fields 68 and 104 and
  their values):
  <https://github.com/AdrianEddy/telemetry-parser>
