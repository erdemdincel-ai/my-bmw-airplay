# airplayd (stage C, not built yet)

The root tool that will receive AirPlay from the iPhone. Nothing here is installable yet: the Store
lists a tool only once its `component.json` and prebuilt files are committed.

Planned shape (see `docs/FAISABILITE.md`):

- Based on UxPlay's protocol library (`lib/`: RAOP/AirPlay, the FairPlay handshake "playfair",
  mirroring stream decryption), GPL-3.0, without its GStreamer renderers.
- mDNS: advertises `_airplay._tcp` and `_raop._tcp` on the interface the iPhone shares with the head unit.
- Decode: H.264 through Intel Media SDK / VAAPI on `/dev/dri/renderD128`, as waze-on-cluster does
  (built in Docker against stubs of the unit's `libmfxhw64`, `libva`, glibc 2.27).
- Output: decoded I420 frames into `/dev/shm/mgu-video-mybmw_airplay`, the renderer's video file
  (idrive7-apps `kit/renderd/PROTOCOL.md`, "Video"), owned by `nobody`.
- Status: `/run/mybmw-airplay/status.json` for the app, `/run/mybmw-airplay/control` (start/stop)
  from it (`apps/mybmw_airplay/status.js`).
- Head-up display (app setting "hudMirror", off by default): the same picture scaled to the HUD,
  a video layer on cluster-render's `hud` target (idrive-apps `native/cluster-render`, 800x480, or
  480x240 on the F Series HUD; `requires: {"cluster-render": ...}`). Shown only while the app's
  `/run/mybmw-airplay/hud` says `on` and is younger than 1.5 s (the app writes it every 0.5 s, only
  at a standstill held 3 s in P, `apps/mybmw_airplay/drive_gate.js`); otherwise the layer is
  dropped at once. Expect about 5 to 15 frames a second: the HUD gets at most half of the link's
  upload budget to the KOMBI (2000 to 5500 KB/s), and an 800x480 frame is 576 KB exact, about a
  third of it packed (`always_packed`).
- Packaged as a tool: `component.json` with its systemd unit, `"mguHmi": ["ID7"]`,
  `"requires": {"mgu-deploy": "..."}`, listed in `mgu-repo.json` "tools".
