# kit

The app kit, copied from [idrive7-apps](https://github.com/cauliflowermossgrape/idrive7-apps)
(MIT, see `LICENSE.idrive7-apps`), only the parts a build needs:

- `runtime/`, `platform/`, `localization/fonts/`: what `tools/build.py` packs into the app.
- `tools/`: `build.py` and its helpers, `preview.js` + `hu-stub.js` (run an app on a PC),
  `extract_sdk.js` (the oap-sdk from your own head unit, never committed).
- `renderd/js/mgu_render_client.js`: the renderer's client, for the video surface (stage B).

No BMW SDK is in this repository: the head unit builds the app against its own (`"sdk": "oap-sdk"`
in `mgu-repo.json`). To update the kit, copy the same folders again from idrive7-apps.
