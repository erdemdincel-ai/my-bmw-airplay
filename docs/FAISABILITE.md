# Faisabilité et points durs

Ce qui a été vérifié dans les dépôts de référence, et ce qui reste à prouver sur la voiture.

## Ce qui est acquis

- **Publication** (mgu-store `docs/PUBLISHING.md`) : un dépôt « repo tree » avec `mgu-repo.json`
  suffit ; la voiture construit l'app avec le SDK de ses apps BMW (aucun SDK dans le dépôt).
  Identifiant préfixé (`mybmw_`), `"mguHmi": ["ID7"]`.
- **Outil natif** : un binaire root s'installe comme « tool ». Ici : une entrée `"tools"` de
  `mgu-repo.json` avec `"service"` ; la voiture écrit l'unité systemd et n'installe que le
  programme (`exec`), d'où le clip d'auto-test intégré au binaire. L'app le `requires`.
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
   point d'accès de l'iPhone, ce qui permet AirPlay). Indice trouvé dans waze-on-cluster : sa page de
   journaux est servie « à un téléphone sur le point d'accès de la voiture » par l'interface
   `wlan_bridge`, derrière le pare-feu `nft` de la tête (table `ip filter`, chaîne `input`).
   airplayd s'annonce donc sur `wlan_bridge` et ouvre ses ports dans ce pare-feu. Le menu de l'app
   affiche l'interface choisie, ou la liste des interfaces vues si aucune ne convient.
2. **FairPlay.** UxPlay gère la recopie d'écran grâce à « playfair », une réimplémentation de
   l'échange FairPlay d'AirPlay (pas de matériel Apple nécessaire). Cela couvre la recopie
   d'écran et la vidéo non protégée. Les contenus DRM (Netflix, Apple TV+, Disney+) ne passeront
   jamais : ils refusent les récepteurs non certifiés. YouTube passe par la recopie ou par HLS.
3. **Dépendances d'UxPlay.** UxPlay s'appuie sur GStreamer pour décoder et afficher, absent de
   la tête. On garde sa bibliothèque protocolaire (`lib/`) et on remplace la partie GStreamer par
   le décodeur Media SDK de waze-on-cluster et l'écriture dans `/dev/shm`. OpenSSL 3.0 et
   libplist 2.6 en statique, mDNS intégré d'UxPlay (`lib/mdnsd`, modifié pour répondre sur
   l'interface choisie). Fait (`native/airplayd`).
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
- L'image de l'iPhone sur le HUD : faite dans airplayd (réduction au format du HUD, ≤ 12 images/s,
  seulement sur le battement de l'app). Vérifiée sur PC contre le service cluster-render.

## Étapes

- **A — Squelette** : fait, aperçu PC.
- **B — Pont vidéo** : fait (mires écran central et HUD), vérifié avec le vrai renderer en rejeu.
- **C — Récepteur** : fait côté code (`native/airplayd` 0.1.0), compilé pour la tête et testé sur
  PC. Reste à vérifier dans la voiture, dans l'ordre : auto-test (décodage GPU), interface Wi-Fi
  et pare-feu, l'iPhone qui voit « My Bmw AirPlay », l'échange FairPlay, la cadence, le HUD.
