# airplayd — le récepteur AirPlay de My Bmw AirPlay (étape C)

Outil natif root pour la tête iDrive 7 (MGU, x86-64 Atom, Linux 4.14). Le Store l'installe avec
l'app (`"requires": {"mybmw-airplayd": ...}`), comme service systemd décrit dans `mgu-repo.json`
(`"tools"` : `prebuilt/airplayd`, lancé en root avec `--group 12202`, dossier
`/run/mybmw-airplay`).

```
iPhone ──Wi-Fi (wlan_bridge)──► mDNS + AirPlay (UxPlay lib) ──H.264──► décodeur Media SDK (GPU)
                                                                            │ atlas 4:2:0
                         /dev/shm/mgu-video-mybmw_airplay (I420, 3 emplacements) ◄──┤
                         l'app le dessine sur l'écran central (renderer, op 19)     │
                         HUD : cluster-render, cible "hud", ≤ 12 images/s ◄─────────┘ (si l'app dit « on »)
```

## Ce qu'il fait

- **Commande par l'app** (`apps/mybmw_airplay/status.js`) : `control` = `start`, `stop` ou
  `selftest` ; il répond dans `status.json` (état, iPhone, taille, images/s, interface réseau,
  pare-feu, HUD, détail de la dernière erreur, ports occupés, fichiers `/dev/shm/mgu-video-*` tels
  que le service les voit, 14 dernières lignes du journal : l'écran Diagnostic de l'app). Au démarrage du service il attend : c'est l'app (réglage « Démarrer le récepteur
  avec l'app ») qui demande `start`.
- **Réseau** : il s'annonce sur le Wi-Fi de la voiture, `wlan_bridge` (le point d'accès de la tête),
  sinon la première interface `wlan*`, `uap*`, `ap*`, `wl*`, `p2p*` active ; `--iface` force un
  nom. Il redémarre si l'adresse change. Ports : TCP 7000 et 7100, UDP 6000, 6001, 7011 (et 5353
  pour mDNS) ; si l'un est pris (la CarPlay sans fil de la tête parle aussi AirPlay), le premier jeu
  libre parmi TCP 47000+10k / 47100+10k, UDP 46000+10k, 46001+10k, 47011+10k, et le statut nomme
  le programme qui tient le port (`busy`). Il ajoute une règle `nft` (commentaire `mybmw-airplay`) en tête de
  `ip filter input` pour ces ports sur cette interface (le pare-feu de la tête bloque le reste),
  la vérifie toutes les 30 s et la retire à l'arrêt.
- **AirPlay** : la bibliothèque d'UxPlay, montée comme le fait `uxplay.cpp` : recopie d'écran
  seulement, H.264 (H.265 non annoncé), pas de HLS, pas de code PIN, appairage « legacy »,
  1920×1080 à 30 images/s annoncés. Le son AirPlay est accepté puis jeté (pas de son).
- **Décodage** : le décodeur Media SDK de waze-on-cluster (`/dev/dri/renderD128`, VPP, copie GPU),
  à la taille du flux de l'iPhone ; chaque image est écrite en I420 dans le fichier vidéo du
  renderer (BT.709, plage limitée). Un iPhone n'envoie une image que quand son écran change : tant
  que la recopie dure, la dernière image reste affichée.
- **HUD** : seulement si le fichier `hud` de l'app dit `on` et date de moins de 1,5 s (l'app ne le
  dit qu'à l'arrêt en P, `drive_gate.js`). L'image est réduite (rapport conservé, bandes noires) à la
  taille de la cible `hud` de cluster-render et envoyée au plus 12 fois par seconde. Sans
  battement : le client cluster-render est fermé, le calque disparaît.
- **Auto-test** (`selftest`) : un clip H.264 de 4 s (1280×720, mire « My Bmw AirPlay - auto-test »)
  intégré au binaire passe par le même décodeur, le même fichier vidéo et le même HUD, sans iPhone
  ni réseau. C'est le premier test à faire sur la voiture.

## Construire et tester (PC, Docker)

```sh
make image    # deps/fetch.sh (OpenSSL 3.0.15, libplist 2.6.0, sha256 vérifiés) + image Ubuntu 18.04
make target   # build/target/airplayd puis prebuilt/airplayd ; tools/check_target.sh vérifie
              # les bibliothèques chargées (glibc ≤ 2.27, libmfxhw64, libva, rien d'autre)
make test     # test/unit_test (atlas, fichier vidéo, statut, décodeur contre le faux Media SDK)
              # + test/e2e.py (mDNS, GET /info, auto-test, HUD, arrêt) avec --no-decode
```

`test/e2e.py` avec `APD_CR_SERVICE=<idrive-apps>/native/cluster-render/build/host/host_service`
vérifie aussi le HUD contre le vrai service cluster-render (fausses sorties d'affichage).

Clip d'auto-test (`test/data/selftest.h264`, intégré par `src/selftest_clip.S`) :

```sh
ffmpeg -f lavfi -i testsrc2=size=1280x720:rate=30 -t 4 \
  -vf "drawbox=x=0:y=300:w=1280:h=120:color=black@0.6:t=fill,drawtext=text='My Bmw AirPlay - auto-test':fontcolor=white:fontsize=64:x=(w-tw)/2:y=330" \
  -c:v libx264 -profile:v high -pix_fmt yuv420p -bf 0 -g 30 -b:v 1500k -x264-params repeat-headers=1:scenecut=0 \
  -bsf:v h264_metadata=video_full_range_flag=0:colour_primaries=1:transfer_characteristics=1:matrix_coefficients=1 \
  -f h264 test/data/selftest.h264
```

## Vérifié hors voiture / à vérifier sur la voiture

Vérifié sur PC : compilation pour la tête (dépendances = celles de waze-on-cluster sur la même
voiture), annonce mDNS `_airplay._tcp` et `_raop._tcp`, réponse AirPlay `GET /info`, chaîne
image → fichier vidéo du renderer, HUD via le vrai service cluster-render, arrêt et redémarrage,
décodeur contre le faux Media SDK.

**Non vérifié (voiture et iPhone seulement)** : le décodage sur le vrai GPU, le nom de l'interface
Wi-Fi et le pare-feu de la tête, l'iPhone qui voit le récepteur, l'échange FairPlay avec un vrai
iPhone, la cadence réelle, le HUD allumé en P. Les journaux : `journalctl -u mybmw-airplayd`.

Licences : `LICENSE` (GPL-3.0) et `THIRD_PARTY_NOTICES.md`.
