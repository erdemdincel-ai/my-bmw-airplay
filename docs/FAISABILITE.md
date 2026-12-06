# Faisabilité et points durs

Ce qui a été vérifié dans les dépôts de référence, et ce qui reste à prouver sur la voiture.

## Ce qui est acquis

- **Publication** (mgu-store `docs/PUBLISHING.md`) : un dépôt « repo tree » avec `mgu-repo.json`
  suffit ; la voiture construit l'app avec le SDK de ses apps BMW (aucun SDK dans le dépôt).
  Identifiant préfixé (`mybmw_`), `"mguHmi": ["ID7"]`.
- **Outil natif** : un binaire root s'installe uniquement comme « tool » (`component.json`,
  fichiers précompilés commités, unités systemd, hooks `activate`/`deactivate`). L'app JS ne peut
  pas l'installer elle-même.
- **Surface vidéo** (idrive7-apps `kit/renderd/PROTOCOL.md`, « Video ») : le renderer lit des images
  I420 qu'un autre processus écrit dans `/dev/shm/mgu-video-<nom>` (en-tête de 64 octets, 1 à 4
  emplacements, jusqu'à 2048×2048, 12 Mio par app). L'app nomme le fichier (`gpu.video(1, path)`)
  et le dessine (`videoOp`). Le récepteur n'a donc pas besoin de parler au compositeur : il écrit
  des images dans un fichier. C'est l'interface de l'étape B.
- **Décodage matériel** (idrive-apps `native/waze-on-cluster`) : H.264 décodé avec Intel Media SDK
  (`libmfxhw64`) sur `/dev/dri/renderD128`, compilé dans Docker (Ubuntu 18.04, gcc 7.5, glibc 2.27)
  contre des stubs des bibliothèques de la voiture. Le même schéma servira ici.

## Points durs (à lever dans l'ordre)

1. **Réseau (le plus risqué).** L'iPhone et la tête doivent être sur le même réseau IP pour
   Bonjour/mDNS et AirPlay. Pistes : le Wi-Fi que la tête ouvre pour CarPlay sans fil (l'iPhone y
   est déjà connecté pendant CarPlay, mais iOS peut refuser la recopie d'écran pendant une session
   CarPlay), ou le partage de connexion de l'iPhone via mgu-uplink (la tête est alors cliente du
   point d'accès de l'iPhone, ce qui permet AirPlay). À tester en premier sur la voiture : quelles
   interfaces existent (`ip addr`), l'iPhone voit-il un service `_airplay._tcp` annoncé dessus ?
2. **FairPlay.** UxPlay gère la recopie d'écran grâce à « playfair », une réimplémentation de
   l'échange FairPlay d'AirPlay (pas de matériel Apple nécessaire). Cela couvre la recopie
   d'écran et la vidéo non protégée. Les contenus DRM (Netflix, Apple TV+, Disney+) ne passeront
   jamais : ils refusent les récepteurs non certifiés. YouTube passe par la recopie ou par HLS.
3. **Dépendances d'UxPlay.** UxPlay s'appuie sur GStreamer pour décoder et afficher, absent de
   la tête. On garde sa bibliothèque protocolaire (`lib/`) et on remplace la partie GStreamer par
   notre décodeur Media SDK et l'écriture dans `/dev/shm`. Il faut aussi OpenSSL et libplist en
   statique, et un répondeur mDNS (celui de la tête s'il est accessible, sinon un mDNS intégré).
4. **Performances.** La recopie arrive en H.264 jusqu'à 1080p/60. Le décodage matériel tient la
   charge ; la conversion NV12 vers I420 et la copie dans `/dev/shm` coûtent du CPU sur l'Atom
   (à mesurer, SSE2 si besoin). Le son AirPlay (AAC/ALAC) est hors périmètre au début.
5. **Sécurité et conduite.** Image masquée en roulant (réglage « Parked only » par défaut).

## Affichage tête haute (HUD)

Faisable sur le papier, d'après idrive-apps `native/cluster-render` : ce renderer dessine sur le
combiné **et** sur le HUD, avec une cible `hud` (800×480, ou 480×240 sur le HUD de la Série F) qui
accepte des calques vidéo. Le récepteur natif y enverra la même image, réduite.

- **Sécurité** : réglage « Also on the head-up display », désactivé par défaut. L'app ne l'autorise
  qu'à l'arrêt complet (vitesse < 0,5 km/h tenue 3 s, levier en P, signal de vitesse vivant)
  (`drive_gate.js`, testé par `tests/test_drive_gate.js`) et le répète au récepteur toutes les 0,5 s ;
  le récepteur coupe le HUD dès que ce signal manque depuis 1,5 s. Au moindre mouvement, coupure en
  0,5 s au plus.
- **Limites attendues** : 5 à 15 images/s environ (le HUD partage la liaison vers le combiné, 2 à
  5,5 Mo/s, avec le combiné), image petite et peu lisible pour de la vidéo. Le HUD n'est peut-être
  pas allumé voiture à l'arrêt (contact mis sans être prêt à rouler) : à vérifier sur la voiture.
- **Mire de test (fait, 0.3.0)** : l'app envoie elle-même une vidéo de test au HUD
  (`hud_video.js`, client Node de cluster-render, cible `hud`, 15 images/s, taille lue dans le
  `hello` du service), par le même chemin que prendra l'image de l'iPhone. Cela permet de vérifier
  dès maintenant sur la voiture que le HUD affiche une vidéo à l'arrêt, et à quelle cadence.
- **À vérifier sur la voiture** : que le HUD s'allume à l'arrêt en P, la cadence réelle, et que la
  mire disparaît en passant en D.
- L'image de l'iPhone sur le HUD dépend de l'étape C (pas d'image sans récepteur).

## Étapes

- **A — Squelette** : fait côté code, à tester sur la voiture (tuile, menu, écran d'attente).
- **B — Pont vidéo** : un petit outil natif qui écrit une mire I420 dans `/dev/shm`, puis une
  vidéo H.264 de test décodée par VAAPI ; l'app l'affiche via `mgu_render_client.js`. La même mire
  sur la cible `hud` de cluster-render, à l'arrêt.
- **C — Récepteur** : d'abord un test réseau (point 1), puis le portage d'UxPlay.
