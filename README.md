# ScanSnap SV600 sous Linux

Le script `./scanner-sv600/sv600-probe` relève les interfaces du SV600 dans sysfs et indique si le processus a accès aux nœuds USB. Il ne communique pas directement avec le périphérique.

## Résultats sur le SV600 testé

| Fonction | Identifiant USB | Interface | Transferts |
| --- | --- | --- | --- |
| Scanner | `04c5:128e` | 0, classe constructeur | Bulk OUT `0x02`, Bulk IN `0x81` |
| Caméra | `04c5:13ba` | UVC, pilote `uvcvideo` | Flux jusqu’à 640 × 480 à 15 i/s |

Après autorisation USB du compte courant, le backend Fujitsu de SANE identifie le modèle et le micrologiciel `0B00`. Les commandes TEST UNIT READY et INQUIRY fonctionnent. Dans le transport observé, une commande de 31 octets commence par `0x43` et contient le CDB à l’octet 19. Le statut de 13 octets commence par `0x53`. Pour INQUIRY, les données précèdent le statut.

Le test en couleur à 300 dpi a franchi SET WINDOW et la commande de contrôle du scanner. La demande SCAN, envoyée avec un octet de paramètres, n’a reçu aucun statut dans les 30 secondes. Le fichier image est resté vide. Le pilote Fujitsu constitue donc une base pour le transport et l’identification. La séquence de lancement et la récupération de l’image restent à établir.

Code de référence utilisé pour interpréter les échanges [backend Fujitsu de SANE](https://gitlab.com/sane-project/backends/-/blob/master/backend/fujitsu.c).

## Séquence expérimentale tirée du pilote constructeur

Le composant `SshResident` de ScanSnap Home 4.1.0 contient le contrôleur `SSDevCtlV200`. L’analyse porte sur sa tranche Mach-O x86-64, extraite de l’installateur officiel sans lancer le logiciel. Les adresses suivantes sont les adresses virtuelles de cette tranche.

| Adresse | Fonction | Observation |
| --- | --- | --- |
| `0x10015ed0e` | `DoStartScan` | Prépare les paramètres, programme une première zone et lance le thread de numérisation. |
| `0x10015546e` | `ScanningThread` | Applique le mode de surbalayage, programme la zone puis appelle `Scan`. |
| `0x10015c98e` | `ModeSelectOverScan` | Envoie la page `3c 06 00 00 00 c0 00 00` par MODE SELECT(6) avec un en-tête de quatre octets nuls. |
| `0x10015b878` | `SetWindow` | Envoie SET WINDOW avec huit octets d’en-tête suivis d’un descripteur de 64 octets. |
| `0x10015cb1e` | `Scan` | Envoie le CDB `1b 00 00 00 01 00`, suivi d’un octet nul, puis lit le statut. |

La sonde `scanner-protocol/scanner-protocol.c` teste les trois derniers échanges avec une zone d’essai à 300 dpi. Elle ne reproduit pas encore l’initialisation de la caméra, l’exploitation des paramètres EEPROM, ni la lecture et le traitement de l’image. Un statut de succès pour SCAN signifierait que l’appareil a accepté la commande. Une image exploitable reste le critère de validation du pilote.

```sh
make build/sv600-capture
./scanner-sv600/sv600-probe
build/sv600-capture /dev/bus/usb/BBB/DDD
```

Remplacez `BBB/DDD` par l’adresse de la fonction scanner `04c5:128e` relevée par `sv600-probe`. La sonde requiert l’accès en lecture et écriture au nœud USB.

Source de l’échantillon [ScanSnap Home Offline Installer 4.1.0](https://www.pfu.ricoh.com/imaging/ssacc/en/sshoffline.html). SHA-256 de la tranche x86-64 examinée :
`b0a15bd3fa8352e78885a525c225cf3a6172efa9dcd74dee9b9741c45fa7ddfc`.

Au premier essai de la sonde, le scanner n’a pas répondu à TEST UNIT READY. Le programme s’est arrêté après huit secondes, avant MODE SELECT et SCAN. Une réinitialisation USB logicielle a également attendu une réponse du périphérique.

Après la réinitialisation, seule la fonction caméra `04c5:13ba` est restée visible sur le bus. Il faut redémarrer physiquement le scanner pour répéter l’essai sur sa fonction `04c5:128e`.

### Essai après reconnexion

La fonction scanner est réapparue et TEST UNIT READY a réussi. La page de surbalayage et la zone d’essai ont été acceptées, puis SCAN a renvoyé CHECK CONDITION. REQUEST SENSE a donné la clé `05` et le code `26/00` (champ invalide dans la liste des paramètres), sans indiquer l’octet concerné. L’ajout de la page de mode asynchrone `3a 06 80 c0 00 00 00 00` et d’un premier SET WINDOW n’a pas changé ce résultat. Une zone de 22 400 × 14 000 unités a été rejetée dès SET WINDOW. Aucun des essais n’a produit d’image.

### Calcul de la zone brute

REA et Ghidra ont décompilé `CalcRawWindowInfo` à `0x10015f080`. Le pilote fixe la résolution brute à 300 × 300 dpi, le mode couleur à 5 et l’origine X et Y à zéro. Il ajoute des marges à la largeur, arrondit les petites largeurs à un multiple de quatre pixels et plafonne la largeur interne à 5 856 pixels. La sérialisation du descripteur limite ensuite la largeur transmise à 22 400 unités de 1/1 200 de pouce et la hauteur à 17 856. La hauteur dépend aussi du profil, de marges physiques et de coefficients propres au périphérique. Le descripteur d’essai précédent utilisait une zone choisie manuellement.

L’option `--parameters` de la sonde reproduit la lecture de diagnostic `GET DEV PARAM` trouvée dans `GetDeviceEEPROM` à `0x100160c82`. Elle écrit le bloc brut de 80 octets sur la sortie standard si le scanner l’a renvoyé avec succès. Cette option s’arrête avant le balayage.

### Lecture des paramètres sur le scanner

Le scanner a accepté `GET DEV PARAM` et renvoyé les 80 octets attendus, tous à zéro. Une zone de 22 400 × 17 408 unités a été acceptée par SET WINDOW et rejetée par SCAN avec `26/00`. L’ajout de la sélection de la source `f1 01` avec la zone initiale a donné le même diagnostic. Le mode asynchrone combiné à une zone de 22 400 × 11 300 unités a été rejeté dès SET WINDOW. Aucune image n’a été produite.

### Bouton Scan

Après le retour du voyant bleu, SANE a de nouveau identifié le scanner. La lecture d’état Ricoh `c2 00 00 00 00 00 00 00 20 00` renvoie 32 octets. Lors d’un appui physique, l’octet d’indice 4 est brièvement passé de `00` à `01`, puis est revenu à `00`. La tête est restée immobile. Le bouton fournit donc un événement que le futur pilote peut lire sur l’interface USB scanner.

## Acquisition couleur validée sur Ubuntu

L’activation du flux UVC n’a pas résolu l’erreur de démarrage. L’ajout de la table gamma linéaire de Ricoh a permis au scanner d’accepter SCAN. La table se charge avec SEND `2a 00 83 00 00 00 00 01 0a 00` et un bloc de 266 octets. La sonde attend ensuite la disponibilité avec `f1 10` et reçoit les pixels avec READ `28`. Pour la fenêtre testée de 22 400 × 17 408 unités, le scanner livre 5 572 × 4 352 pixels RGB entrelacés sur 8 bits. La deuxième capture a validé la longueur exacte du raster.

```sh
make build/sv600-capture
./scanner-sv600/sv600-probe
build/sv600-capture /dev/bus/usb/BBB/DDD > capture.ppm
```

La sonde utilise un seul profil couleur à 300 dpi. La correction optique et les autres profils restent à intégrer.

## Installation du paquet Ubuntu

Sur un ordinateur Ubuntu ou Debian compatible, copiez le paquet `sane-sv600_0.1.3_amd64.deb` et installez-le depuis le dossier qui le contient.

```sh
sudo apt install ./sane-sv600_0.1.3_amd64.deb
```

Débranchez puis rebranchez le câble USB du SV600 pour appliquer la règle udev. Celle-ci accorde l’accès USB à l’utilisateur de la session locale active. Pour activer le bouton dans cette session, lancez la commande suivante une fois.

```sh
systemctl --user enable --now sv600-button.service
```

Le bouton enregistre les images complètes au format PPM dans `~/Scans`. Les fichiers s’ouvrent dans GIMP ou avec un lecteur Netpbm. Si vous numérisez depuis une application SANE, sélectionnez le périphérique `sv600:usb`. Certaines installations peuvent aussi afficher le même appareil via le backend Fujitsu générique.

```sh
scanimage -L
scanimage -d sv600:usb --format=png > capture.png
journalctl --user -u sv600-button.service
```

Le paquet binaire fourni cible x86-64 avec glibc 2.34 ou supérieure, SANE et udev. Pour compiler le paquet sur une autre architecture Ubuntu ou Debian, installez les dépendances et lancez `make deb`. Le code dépend de l’interface USB de Linux et les dimensions de l’image correspondent au profil testé sur le SV600. La règle udev vise uniquement la fonction scanner du SV600.

```sh
sudo apt install build-essential dpkg-dev libsane-dev
make deb
```

## Tests de non-régression USB

```sh
make test
```

Les tests utilisent les en-têtes fournis par `libsane-dev` et ne requièrent ni scanner connecté ni privilèges particuliers. Les fichiers dans `scanner-sv600/_testing_tools/fixtures` proviennent des échanges enregistrés sur le SV600 sous Ubuntu le 28 novembre 2026. Ils comprennent les attributs sysfs des deux fonctions USB, le descripteur du scanner, la lecture des paramètres, trois lectures autour de l’appui physique sur Scan et une capture couleur complète.

Le rejeu vérifie les octets envoyés, l’ordre des transferts, les longueurs, les états du panneau, le rejet d’un transfert tronqué et la fin de flux SANE. Les données d’image sont remplacées par un motif déterministe de la même longueur. Le fichier PPM et le raster SANE sont vérifiés indépendamment.

Pour enregistrer d’autres échanges, utilisez les exécutables de test sans définir `SV600_REPLAY`. Redirigez la sortie d’erreur vers un fichier de trace. Le mot `pixels` marque les réponses volumineuses du scanner et préserve leur longueur. Remplacez `BBB/DDD` par l’adresse affichée par `./scanner-sv600/sv600-probe`.

```sh
make build/test-capture build/test-panel
build/test-capture /dev/bus/usb/BBB/DDD --parameters > /tmp/sv600-parameters.bin 2> parameters.usb
build/test-capture /dev/bus/usb/BBB/DDD > /dev/null 2> capture.usb
timeout 60s build/test-panel /dev/bus/usb/BBB/DDD 2> button.usb
```

Le scénario `stop.usb` capture un appui bref sur **Stop** au repos. Le bit `0x08` de l’octet d’indice 14 change brièvement, tandis que le bit de **Scan** reste à zéro. Le rejeu vérifie que cette séquence ne déclenche pas une acquisition. Lors d’un balayage, le pilote surveille ce même bit pour envoyer la commande d’annulation.

Pendant une acquisition, un appui bref sur **Stop** interrompt la lecture. Le backend renvoie `SANE_STATUS_CANCELLED` et le service du bouton efface le fichier temporaire de l’acquisition interrompue. Le logiciel attend la fin du transfert USB en cours avant de demander l’annulation.

La trace `cancel.usb` contient un appui physique pendant le transfert du raster, suivi de la commande `f1 04` et du statut de succès du scanner. Lors de cet essai, l’éclairage s’est éteint et la tête a continué à bouger. Une nouvelle numérisation complète a ensuite réussi sans redémarrage. Les tests rejouent la capture interrompue en ligne de commande et via SANE, ainsi que la capture complète.

`make test` rejoue aussi ces échanges dans le processus lancé par le service du bouton, avec un dossier de destination temporaire. **Scan** doit y créer un seul PPM complet, dont chaque octet est comparé au résultat du rejeu en ligne de commande. **Scan puis Stop** doit préserver ce fichier et laisser le dossier sans nouveau fichier ni fichier temporaire. Le test lance directement le même programme et le même mode que l’unité utilisateur systemd.

## Organisation des sources

Le projet a deux ensembles de sources. Les en-têtes, les implémentations et les tests C restent côte à côte dans chaque composant.

| Dossier | Responsabilité |
| --- | --- |
| `scanner-sv600/` | Accès USB, boutons, capture, SANE, recalage RVB et correction géométrique. La sortie est un PPM calibré. |
| `pages-livre/` | Détection des pages et de la reliure, redressement par splines, export des contours, découpage et finition des pages à partir d’un PPM. |

Les scénarios qui exercent plusieurs composants sont lancés à la racine par `integration__test.sh` et `book-dewarp-integration__test.sh`. Les outils de capture et de rejeu ainsi que les traces USB partagées sont dans `scanner-sv600/_testing_tools/`.

La mire brute est conservée dans `scanner-sv600/geometric-correction/fixtures/calibration/`, auprès de son test. Le découpage de livre et le recalage RVB utilisent des images synthétiques générées dans leurs tests C. La numérisation brute du livre a servi à la validation manuelle.

## Calibration géométrique et netteté

Le composant `geometric-correction/` calibre une capture brute de la mire à partir de ses pixels. Il recherche les lignes principales du quadrillage dans des zones attendues, puis calcule un maillage inverse à partir de leur position. Les lignes verticales sont échantillonnées à huit hauteurs pour suivre leur courbure. La correction redresse la zone couverte par neuf cellules sur six. Les zones hors de ce quadrillage sont recadrées.

```sh
make build/sv600-calibrate
gzip -dc scanner-sv600/geometric-correction/fixtures/calibration/mire-sv600-brute.ppm.gz > /tmp/mire-sv600.ppm
build/sv600-calibrate /tmp/mire-sv600.ppm > mire-sv600-redressee.ppm
make test-geometry
```

Pour appliquer le même maillage à une autre capture brute du même profil et du même plan, passez son PPM en deuxième argument. La calibration utilise les zones attendues de cette mire précise. Le décalage de la mire, la hauteur du document et un changement de profil peuvent demander une autre calibration.

Le programme mesure aussi, sur la mire brute, la largeur médiane de transition de 10 % à 90 % de luminance le long de lignes verticales comparables. Sur cette capture, cette largeur est de 5,02 px à gauche, 4,63 px au centre et 5,75 px à droite. Chaque médiane porte sur 58 à 61 profils. Une transition plus courte correspond à un bord plus net. La mesure décrit cette capture et dépend notamment de la mire et du grandissement local.

### Correction dans les applications SANE

À partir de la version 0.1.2, le backend `sv600:usb` renvoie par défaut le quadrillage redressé de 5 311 × 3 541 pixels. Dans Numériseur de documents (Simple Scan), choisir **Fujitsu ScanSnap SV600 (sv600)**. Le maillage est généré à la compilation à partir de la mire brute fournie et intégré au backend. L’image est recadrée à l’intérieur du quadrillage de calibration. Le backend reçoit le raster brut complet avant de livrer la première ligne redressée.

Pour une capture brute via SANE, désactiver `geometry-correction` et `rgb-alignment`.

```sh
scanimage -d sv600:usb --geometry-correction=no --rgb-alignment=no --format=png > capture-brute.png
```


## Séparer les pages d’un livre

L’outil de séparation cherche les pages claires sur un fond plus sombre, repère le creux formé par la reliure au bas du livre et produit un recadrage par page. Placez le livre avec la reliure à peu près verticale et visible jusqu’au bas des pages.

```sh
make -C pages-livre
pages-livre/build/sv600-split-book livre-calibre.ppm page-gauche.ppm page-droite.ppm
```

Pour obtenir deux pages rectangulaires, préparez d’abord la capture brute avec le profil du SV600. Cette étape réaligne les canaux RVB puis corrige le trapèze en prolongeant le maillage de calibration au-delà du recadrage SANE habituel.

```sh
make build/sv600-prepare-book build/sv600-split-book
scanimage -d sv600:usb --geometry-correction=no --rgb-alignment=no --format=pnm > livre-brut.ppm
build/sv600-prepare-book < livre-brut.ppm > livre-calibre.ppm
build/sv600-split-book --dewarp livre-calibre.ppm gauche-redressee.ppm droite-redressee.ppm
```

Le redressement fonctionne aussi sur un PPM déjà calibré. Il ajuste les splines du haut et du bas sur les deux côtés, interpole séparément de chaque côté de la reliure, puis rassemble les deux côtés pour redresser la double page sur un seul raster. Les bords latéraux sont ajustés comme des droites. Quand plusieurs feuilles dépassent, le programme recherche une ombre de bord continue sur toute la hauteur pour sélectionner la feuille du dessus. Les coins sont affinés à partir du contraste papier-fond. Pour une feuille superposée, le programme suit l’ombre du bord latéral depuis le milieu de la page pour raffiner les deux coins. Un pli sombre assez net affine le début de la reliure. Les courbes restent souples près du pli et tendent vers une droite près des coins. La coupe intervient ensuite à la position de la reliure dans ce raster. Les deux pages ont ainsi la même hauteur. Si les contours sont insuffisants, le programme livre le recadrage et le signale. Le modèle peut laisser une courbure résiduelle si les lignes imprimées s’écartent des courbes interpolées.

Le mode facultatif `--dewarp --arcs droite` ajuste un arc par bord sur la page droite en gardant ses points d’ancrage. Quand les observations couvrent une part suffisante du bord, le programme cherche d’abord un arc soutenu dans plusieurs secteurs puis élimine les groupes éloignés avant de recalculer l’arc. Les transitions nettes et continues ont plus de poids dans cet ajustement final. La courbure garde le même sens et l’arc rejoint une portion droite vers l’extérieur. Utilisez `gauche` ou `deux` pour sélectionner les autres côtés. Le modèle par splines reste le réglage par défaut.

Pour inspecter les contours utilisés, ajoutez `--contours contours.svg` avec `--dewarp`. Le SVG transparent utilise les coordonnées du PPM fourni et peut être superposé à celui-ci.
L’option `--points` ajoute au SVG les observations retenues, une sélection des candidats écartés et les ancrages du modèle. Les bords horizontaux montrent les échantillons du masque pour les splines et les candidats de contraste sur les côtés sélectionnés par `--arcs`. Les bords latéraux sont aussi annotés.

Ajoutez `--recadrage 118 cadre.ppm` pour exporter la double page calibrée recadrée autour des pages détectées. La marge est exprimée en pixels. 118 pixels représentent environ 1 cm à 300 dpi nominal. Le cadre est limité aux pixels disponibles et préserve leur résolution. Avec `--contours`, le SVG s’aligne sur le PPM recadré.

`make test-book-dewarp` vérifie le redressement de deux courbures opposées synthétiques et mesure le redressement d’une ligne du quadrillage sur chaque page sur la capture brute du cahier dans `pages-livre/book-page-dewarp/fixtures/`.

Le recalage RVB appartient au module scanner. Le découpage prend l’image fournie comme entrée et peut être compilé séparément avec `make -C pages-livre`. `make -C pages-livre test-pages` exécute les tests unitaires de ce module.

À partir de la version 0.1.3, **Simple Scan** reçoit le recalage RVB par défaut via `sv600:usb`. SANE mesure les décalages dans le raster acquis et aligne les canaux avant le redressement géométrique. L’option `rgb-alignment` permet de désactiver ce traitement indépendamment de `geometry-correction`. Avec la correction géométrique désactivée seule, le backend conserve le champ complet et réduit les franges.

### Finition des pages après découpage

Le programme `sv600-finish-page` accentue les détails de luminance, estime la
teinte et l’éclairage du papier par zones, puis renforce le blanc et le noir.
Il conserve un traitement RVB et atténue l’effet des niveaux sur les encres
saturées. Il est prévu pour les pages où le papier occupe une part importante
de l’image.

```sh
make -C pages-livre
pages-livre/build/sv600-finish-page papier gauche-redressee.ppm gauche-finale.ppm
pages-livre/build/sv600-finish-page papier droite-redressee.ppm droite-finale.ppm
```

Le réglage `papier` relève les tons clairs pour atténuer la transparence du
verso. Les réglages `doux`, `equilibre` et `fort` permettent de comparer
l’accentuation et le contraste.

### Rejouer un essai complet

Depuis la racine du dépôt, lancez une capture ou rejouez un PPM brut du SV600.

```sh
./essai-livre.sh --scanner
./essai-livre.sh --brut chemin/01_Brut.ppm
```

Le script compile les outils nécessaires et crée un dossier horodaté dans
`essais/`. Vous pouvez indiquer un nouveau dossier de destination en dernier
argument. Il enregistre les PPM, les contours SVG, les PNG de chaque étape
et un index. Le réglage reproduit l’essai sur le livre avec des splines à gauche,
des arcs robustes à droite et la finition `papier`. La commande `magick`
sert à produire les aperçus PNG. Le mode scanner détecte le SV600 avec `lsusb`
et utilise les droits USB de la session.

### Nettoyer les bords

L’étape 09 remplace les 59 pixels de chaque bord par du blanc pur, soit
environ 5 mm à 300 dpi nominal. Le centre et les dimensions sont conservés.
Changez la largeur avec `--bord-px` ou appliquez l’étape à un seul fichier PPM.

```sh
./essai-livre.sh --bord-px 40 --scanner
pages-livre/build/sv600-finish-page --bord 59 gauche-finale.ppm gauche-bords-blancs.ppm
```

### Nettoyer le fond par morphologie

L’étape 10 estime la luminosité du papier par fermeture morphologique, puis
éclaircit progressivement le fond clair. Un masque dilaté protège les pixels
foncés, les couleurs suffisamment distinctes et leurs contours. Le rayon par
défaut est de 8 pixels, soit une fenêtre de 17 × 17. Un rayon nul désactive
le filtre.

```sh
./essai-livre.sh --morpho-px 16 --brut chemin/01_Brut.ppm
pages-livre/build/sv600-finish-page --morpho 8 page-bords-blancs.ppm page-fond-nettoye.ppm
```

### Redresser les lignes de texte

Après le découpage, l’étape 07 repère les bas de caractères sombres et suit
les lignes qui restent cohérentes d’une bande verticale à l’autre. Les
grands traits et les zones encadrées détectées ne servent pas de repères.
La correction verticale est interpolée entre les lignes et s’atténue dans
les zones sans texte. Lorsque trop peu de lignes sont détectées, la page
est recopiée à l’identique.

```sh
make -C pages-livre
pages-livre/build/sv600-straighten-text page-decoupee.ppm page-texte.ppm lignes.svg
```

Le SVG facultatif montre les lignes de base retenues sur l’image d’entrée.
La finition de l’image intervient ensuite.

Pour utiliser uniquement le filet d’en-tête à cette étape, ajoutez `--entete`.
La correction décroît jusqu’à s’annuler au-dessus du milieu de la page. Elle
laisse la page intacte si aucun filet suffisamment continu n’est détecté.
Dans le SVG, le trait turquoise suit le filet détecté et le pointillé rouge
montre sa hauteur cible.

```sh
./essai-livre.sh --entete --brut chemin/01_Brut.ppm
pages-livre/build/sv600-straighten-text --entete page.ppm page-entete.ppm entete.svg
```

Avec `--lignes`, l’étape 07 ajuste une seule correction à partir des filets
et du texte. Dans le corps de la page, un trait continu doit être corroboré
par un autre trait proche. Une ligne de texte doit être corroborée par une
ligne voisine. Les filets d’en-tête et de pied de page peuvent servir seuls.
Chaque repère conserve sa propre hauteur, puis le déplacement est interpolé
ou atténué entre les repères. Dans le SVG, les traits sont corail et les
lignes de texte turquoise.

```sh
./essai-livre.sh --lignes --brut chemin/01_Brut.ppm
pages-livre/build/sv600-straighten-text --lignes page.ppm page-redressee.ppm reperes.svg
```
