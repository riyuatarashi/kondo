# Changelog

Toutes les modifications notables de Kondo sont consignées dans ce fichier.

Le format suit [Keep a Changelog](https://keepachangelog.com/fr/1.1.0/), et le projet respecte le [versionnage sémantique](https://semver.org/lang/fr/). Aucun tag n'est posé sans mise à jour de ce fichier.

## [Non publié]

### Ajouté

- Liste des logiciels installés sur Windows 11 (registre) et sur macOS (applications .app), sans doublon, avec éditeur, icône, date d'installation et dernière utilisation quand le système les fournit.
- Tailles estimées au lancement, puis mesurées en arrière-plan sans suivre les liens, et mémorisées dans une base SQLite locale.
- Recherche par nom ou éditeur, sans tenir compte des accents ni de la casse.
- Tri par nom, taille, éditeur, date d'installation ou dernière utilisation.
- Sélection conservée entre les recherches, avec une barre qui indique l'espace à libérer.
- Composants système masqués par défaut, affichables après confirmation.
- Taille de la fenêtre mémorisée ; colonnes secondaires masquées sous 1280 px de large.
- Boutons de fenêtre natifs sur macOS.
- Raccourci Cmd , (Ctrl , sous Windows) et roue dentée reliés aux paramètres, inactifs tant que l'écran des paramètres n'existe pas.
