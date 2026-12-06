# My Bmw AirPlay

Application pour le **mgu-store** d'une BMW iDrive 7 (MGU) : l'écran central devient un
**récepteur AirPlay** (recopie de l'écran d'un iPhone, puis vidéo).

> Projet personnel non officiel, sans lien avec BMW AG. L'image de l'iPhone ne s'affiche
> qu'à l'arrêt (réglage « Parked only », activé par défaut). Option : aussi sur l'affichage tête
> haute, désactivée par défaut, uniquement à l'arrêt complet en P (voir `docs/FAISABILITE.md`).

## Contenu du dépôt

| Chemin | Rôle |
|---|---|
| `mgu-repo.json` | La source pour le Store (disposition « repo tree ») : le Store lit ce fichier et construit chaque app de `apps/` sur la voiture. |
| `apps/mybmw_airplay/` | L'application : `app.json` (tuile, écrans, réglages), `main.js`, `status.js`, `icon.png`. |
| `kit/` | Le kit d'apps d'idrive7-apps (MIT) : construction et moteur d'affichage. Aucun SDK BMW. |
| `tests/` | `node tests/test_drive_gate.js` : la condition d'arrêt du HUD. |
| `native/airplayd/` | Le futur outil natif root (récepteur AirPlay), étape C. Rien d'installable pour l'instant. |
| `docs/FAISABILITE.md` | Points durs (FairPlay, réseau, décodage) et plan des étapes. |

L'app déclare `"requires": {"idrive7-renderd": "2.1.15"}` : le renderer GPU fournit la surface
vidéo. Si un renderer est déjà installé (celui du Store ou d'idrive7-apps), la dépendance est
satisfaite.

## État

- **Étape A, squelette** : tuile, menu (Afficher l'écran AirPlay, Démarrer/Arrêter, statut,
  réglages) et écran d'attente AirPlay. Testé dans l'aperçu PC du kit, **pas encore sur la voiture**.
- Étape B, pont vidéo : à faire.
- Étape C, récepteur AirPlay : à faire, expérimental.

## Installer depuis le Store (test de la tuile)

1. Dans la voiture, ouvrir l'app **Store** › **Settings** › **Add source**.
2. Saisir `erdemdincel-ai/my-bmw-airplay` (le clavier du Store, ou la page téléphone du Store).
3. Choisir de suivre la branche **`main`** (le dépôt n'a pas de release : il est lu comme un « repo tree »).
4. L'app **My Bmw AirPlay** apparaît dans la liste de la source : **Installer**. La voiture la
   construit elle-même (une à deux minutes), avec le SDK de ses propres apps BMW.
5. La tuile apparaît dans le menu des apps. Sans le récepteur, l'écran indique
   « Receiver not installed » ; le réglage *Demo status* montre les écrans « Waiting » et « iPhone connected ».

Si le dépôt est privé, il faut un compte dans Store › Settings › **Accounts** (Sign in with GitHub, avec l'app GitHub mgu-store installée sur le dépôt, ou un jeton) ; public, rien à faire.
Le renderer `idrive7-renderd` vient de la source idrive7-apps, présente par défaut dans le Store.

## Développer sur PC

```sh
python3 kit/tools/build.py mybmw_airplay --preview-only          # sans SDK, non installable
node kit/tools/preview.js dist/mybmw_airplay preview BTN_SHOW wait=2 render --set demo=waiting
node tools/airplay_icon.js apps/mybmw_airplay/icon.png           # régénérer l'icône
```

## Licences

`kit/` : MIT (idrive7-apps, voir `kit/LICENSE.idrive7-apps`). Le récepteur de l'étape C sera
dérivé d'UxPlay (GPL-3.0) et publié sous GPL-3.0 dans `native/airplayd/`.
