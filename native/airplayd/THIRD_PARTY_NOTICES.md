# Composants tiers d'airplayd

`airplayd` (ce dossier, `src/`) est sous **GPL-3.0-or-later** (`LICENSE`). Le binaire
`prebuilt/airplayd` contient :

| Composant | Où | Licence | Origine |
|---|---|---|---|
| UxPlay, bibliothèque `lib/` (AirPlay/RAOP, FairPlay « playfair », mDNS intégré, llhttp) | `third_party/uxplay/` | GPL-3.0 (llhttp : MIT ; playfair : voir son `LICENSE.md`) | github.com/FDH2/UxPlay, commit dans `third_party/uxplay/COMMIT` ; une modification, décrite dans `third_party/uxplay/PATCHES.md` |
| Décodeur H.264 Intel Media SDK et découpage NAL de waze-on-cluster | `third_party/woc/` | GPL-3.0-or-later | github.com/robertnisipeanu/idrive-apps, `native/waze-on-cluster`, commit dans `third_party/IDRIVE_APPS_COMMIT` |
| Client cluster-render, journal, atlas 4:2:0 | `third_party/cluster-render/` | MPL-2.0 (`third_party/cluster-render/LICENSES/MPL-2.0.txt`) | même dépôt, `native/cluster-render` |
| Faux Media SDK pour les tests (pas dans le binaire) | `test/fake_msdk.*` | GPL-3.0-or-later | même dépôt, `native/waze-on-cluster/test` |
| OpenSSL 3.0.15 (libcrypto, statique) | téléchargé par `deps/fetch.sh` | Apache-2.0 | openssl.org, sha256 vérifié |
| libplist 2.6.0 (statique) | téléchargé par `deps/fetch.sh` | LGPL-2.1-or-later | libimobiledevice.org, sha256 vérifié |

libplist est liée en statique : toutes les sources et la chaîne de construction (`docker/Dockerfile`,
`Makefile`) sont dans ce dépôt, ce qui permet de reconstruire le binaire avec une autre libplist.
L'en-tête de Media SDK (`third_party/woc/abi/include/mfx`) est sous la licence MIT d'Intel
(`third_party/woc/abi/include/mfx/LICENSE`).
