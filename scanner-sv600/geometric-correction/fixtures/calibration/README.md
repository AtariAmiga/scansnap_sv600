# Mire de calibration du ScanSnap SV600

Capture réalisée le 29 novembre 2026 sur le SV600 USB `04c5:128e`, avec le paquet `sane-sv600` 0.1.1. La mire repose à plat sous le scanner. Les dimensions physiques et la position exacte de la mire n’ont pas été mesurées.

Le fichier `mire-sv600-brute.ppm.gz` conserve la sortie PPM binaire P6 originale, compressée sans perte, à 5 572 × 4 352 pixels, RVB 8 bits, profil nominal 300 dpi. Le fichier `SHA256SUMS` concerne le PPM décompressé. Le PNG à la racine du projet contient exactement les mêmes pixels.

Les lignes du quadrillage convergent vers le bas de l’image et les bords latéraux sont partiellement hors champ. Pour repérer des points de calibration, utiliser les intersections visibles du quadrillage. Cette capture est une donnée de référence pour des tests futurs.

`geometric-correction__test.c` utilise cette capture pour vérifier les positions des lignes après redressement. Le Makefile la fournit aussi à l’outil de calibration pour calculer le profil intégré au backend SANE.
