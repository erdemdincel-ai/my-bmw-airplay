# My Bmw AirPlay

Application pour le **mgu-store** d'une BMW iDrive 7 (MGU) : l'écran central devient un
**récepteur AirPlay** (recopie de l'écran d'un iPhone, vidéos comprises, sans le son).

> Projet personnel non officiel, sans lien avec BMW AG. L'image de l'iPhone ne s'affiche
> qu'à l'arrêt (réglage « Parked only », activé par défaut). Option : aussi sur l'affichage tête
> haute, désactivée par défaut, uniquement à l'arrêt complet en P (voir `docs/FAISABILITE.md`).

## Contenu du dépôt

| Chemin | Rôle |
|---|---|
| `mgu-repo.json` | La source pour le Store (disposition « repo tree ») : le Store lit ce fichier et construit chaque app de `apps/` sur la voiture. |
| `apps/mybmw_airplay/` | L'application : `app.json` (tuile, écrans, réglages), `main.js`, `status.js` (lien avec le récepteur), `drive_gate.js` (arrêt/P), `hud_video.js`, `center_test.js`, `icon.png`. |
| `kit/` | Le kit d'apps d'idrive7-apps (MIT) : construction et moteur d'affichage. Aucun SDK BMW. |
| `tests/` | `node tests/test_drive_gate.js` (condition d'arrêt du HUD), `test_hud_video.js` (calque vidéo du HUD), `test_french.js` (textes français et lettres des polices). |
| `native/airplayd/` | Le récepteur AirPlay, outil natif root (étape C) : sources, construction Docker, tests, binaire `prebuilt/airplayd`. Voir son `README.md`. |
| `docs/FAISABILITE.md` | Points durs (FairPlay, réseau, décodage) et plan des étapes. |

L'app déclare `"requires"` : `idrive7-renderd` (le renderer GPU, qui affiche la vidéo),
`cluster-render` (le HUD) et `mybmw-airplayd` (le récepteur, outil de ce dépôt). Le Store
installe ce qui manque.

## Langue

L'interface est en français : le Store construit l'app avec `--language fr` (`mgu-repo.json`).
Les textes sont écrits en anglais dans le code et traduits par `kit/runtime/locales/fr.tsv`
(et `fr.json`, régénéré à partir du `.tsv`). Les menus et réglages utilisent les polices de la voiture
(tous les accents). Les textes dessinés sur l'écran utilisent les polices du kit, qui ont é, É, « »
mais pas è, à, ê, ç, ô : leurs traductions s'en passent, et `tests/test_french.js` le vérifie.

## État

Essais dans la voiture (6 décembre 2026) : la mire HUD s'affiche ; le récepteur démarre (ports de
repli, la CarPlay tient le 7000) et attend sur `wlan_bridge` ; l'iPhone connecté au Wi-Fi
« DIRECT-BMW … » a ensuite vu « My Bmw AirPlay » et l'image de l'iPhone s'est affichée dans le HUD.
Pas encore d'image sur l'écran central (ni la mire). Pas de son AirPlay.

- **Étape A, squelette** : tuile, menu, écran d'attente AirPlay, en français. Aperçu PC.
- **Étape B, pont vidéo** : « Mire de test sur l'écran central » (l'app écrit une vidéo I420 que
  le renderer dessine) et « Mire de test sur le HUD » (cluster-render). Vérifié avec le vrai
  renderer `mgu-render` en rejeu et avec le service cluster-render sur PC.
- **Étape C, récepteur** (`native/airplayd`, 0.1.4) : écrit, compilé pour la tête, testé sur PC
  (annonce mDNS, réponse AirPlay, image vers l'écran et le HUD, auto-test). **Expérimental** :
  le décodage GPU, le réseau de la voiture et l'échange FairPlay avec un vrai iPhone ne peuvent
  être vérifiés que dans la voiture.
- Pas de son AirPlay (la sortie audio de la tête n'est pas accessible simplement).

## Installer depuis le Store (test de la tuile)

1. Dans la voiture, ouvrir l'app **Store** › **Settings** › **Add source**.
2. Saisir `erdemdincel-ai/my-bmw-airplay` (le clavier du Store, ou la page téléphone du Store).
3. Choisir de suivre la branche **`main`** (le dépôt n'a pas de release : il est lu comme un « repo tree »).
4. L'app **My Bmw AirPlay** apparaît dans la liste de la source : **Installer**. La voiture la
   construit elle-même (une à deux minutes), avec le SDK de ses propres apps BMW.
5. La tuile apparaît dans le menu des apps. Le Store installe aussi `cluster-render` (source
   idrive-apps, présente par défaut), nécessaire au HUD.
6. Le Store installe aussi le **récepteur** (`Récepteur My Bmw AirPlay`, outil `mybmw-airplayd`).

## Tester dans la voiture (dans cet ordre)

Voiture prête à rouler, à l'arrêt, levier en P. Ouvrir **My Bmw AirPlay**. L'accueil n'a que
« Afficher l'écran AirPlay », l'état et « Réglages et tests », où sont les mires, l'auto-test, le
Diagnostic, la marche/arrêt du récepteur et tous les réglages (écrans de l'image, 2 au maximum
parmi écran central, HUD et compteur ; taille, hauteur, côté ; luminosité du HUD).

1. **Mire de l'écran central** : « Mire de test sur l'écran central » → barres de couleur animées.
   Vérifie le renderer (étape B).
2. **Auto-test du récepteur** : « Auto-test du récepteur (sans iPhone) » → la mire
   « My Bmw AirPlay - auto-test » doit défiler. Vérifie le récepteur, le décodage par le GPU de la
   voiture et l'affichage, sans iPhone ni réseau. Le menu indique l'état et les images/s.
3. **HUD** (facultatif) : réglages → « Écrans de l'image » avec le HUD, puis « Mire de test sur
   le HUD », puis l'auto-test : l'image doit aussi apparaître dans le HUD, et disparaître en
   passant en D.
4. **Compteur** (facultatif) : réglages → « Écrans de l'image » avec le compteur, puis l'auto-test : l'image
   doit apparaître au centre du compteur (zone de la carte, sous les cadrans), à l'arrêt en P.
5. **Cadrage** : réglages → taille, hauteur et côté de l'image, pour l'écran central, le HUD et
   le compteur (en %).
6. **Réseau** : arrêter l'auto-test. Le menu affiche la ligne **Wi-Fi** : interface et adresse où
   le récepteur s'annonce (`wlan_bridge` attendu), ou « aucun » avec la liste des interfaces vues.
   Connecter l'iPhone au **Wi-Fi de la voiture** (« DIRECT-BMW … » : celui de la CarPlay sans fil,
   présent même sans internet). Le récepteur s'annonce aussi sur le Wi-Fi dont la voiture est
   cliente (par exemple celui de la maison, `wlan0`), s'il y en a un.
7. **iPhone** : Centre de contrôle → **Recopie de l'écran** → « My Bmw AirPlay ». L'état passe à
   « iPhone connecté » puis « Affichage de l'iPhone ».

À chaque étape qui échoue, ouvrir **Diagnostic** (menu de l'app) et photographier tout l'écran
(faire défiler) : récepteur et détail de l'erreur, Wi-Fi et ports, ports occupés par d'autres
programmes, hotspot de la voiture (nom, mot de passe si lisible), appareils vus sur le Wi-Fi,
recherches AirPlay de l'iPhone reçues et répondues par interface,
renderer (dialecte, vidéo oui/non, dernière erreur), fichier de la mire vu par l'app et par le
récepteur, HUD, et les dernières lignes du journal du récepteur. Le diagnostic est aussi écrit
dans le journal de l'app (« Journal en QR » dans les réglages). Pendant les 20 premières secondes
d'image sur l'écran AirPlay, une ligne en bas dit ce que le renderer voit (fichier vidéo, erreur).

Le récepteur utilise les ports AirPlay standard (TCP 7000) s'ils sont libres, sinon un autre jeu
(TCP 47000…) : la CarPlay sans fil de la voiture parle elle aussi AirPlay et peut tenir le 7000.

Si le dépôt est privé, il faut un compte dans Store › Settings › **Accounts** (Sign in with GitHub, avec l'app GitHub mgu-store installée sur le dépôt, ou un jeton) ; public, rien à faire.
Le renderer `idrive7-renderd` vient de la source idrive7-apps, présente par défaut dans le Store.

## Développer sur PC

```sh
python3 kit/tools/build.py mybmw_airplay --language fr --preview-only   # sans SDK, non installable
node kit/tools/preview.js dist/mybmw_airplay preview BTN_SHOW wait=2 render --set demo=waiting
node tools/airplay_icon.js apps/mybmw_airplay/icon.png           # régénérer l'icône
```

## Licences

`kit/` : MIT (idrive7-apps, voir `kit/LICENSE.idrive7-apps`), avec l'ajout du français.
`apps/mybmw_airplay/cluster_render_client.js` : MPL-2.0 (idrive-apps, Robert Nisipeanu), copié tel quel.
`native/airplayd/` : GPL-3.0-or-later (dérivé d'UxPlay et de waze-on-cluster), voir
`native/airplayd/THIRD_PARTY_NOTICES.md`.
