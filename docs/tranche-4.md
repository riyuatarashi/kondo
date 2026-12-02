# Tranche 4 — Paramètres, secours, sources de logiciels et distribution

Décidée le 02/12/2026, sur Windows 11 et macOS (ADR-023). Elle commence par un correctif de sécurité de la tranche 3.

## 0. Correctif de sécurité (tranche 3)

Sous Windows, la suppression vérifiait le chemin réel du parent puis supprimait par chemins textuels : entre les deux, un dossier pouvait être remplacé par une jonction. La suppression se fait désormais uniquement par descripteurs : chaque élément est ouvert relativement à son parent déjà ouvert, sans suivre les points de reparse, et supprimé par son descripteur (F5.5).

## 1. Paramètres et secours

| PBI | Couvert | Décision |
|---|---|---|
| [F8.5](features/F8-interface-parametres-et-langue/F8.5-page-parametres.md) | Écran des paramètres (maquette 08), Cmd , / Ctrl , et roue dentée actifs | Toutes les sections ; Réseau et À propos arrivent avec le bloc Distribution |
| [F2.2](features/F2-recherche-et-selection-panier-corbeille/F2.2-tri.md) | Tri par défaut réglable | — |
| [F1.6](features/F1-inventaire-logiciels-installes/F1.6-composants-systeme-masques.md) | Affichage des composants système dans les paramètres | — |
| [F3.4](features/F3-analyse-restes/F3.4-exclusions-utilisateur.md) | Dossiers et logiciels exclus | — |
| [F3.5](features/F3-analyse-restes/F3.5-profondeur-scan.md) | Deux niveaux : Approfondi (défaut, tout F3.1) et Rapide (dossiers de données, caches et préférences seulement) | 02/12/2026 |
| [F4.1](features/F4-execution-desinstallation/F4.1-strategie-desinstallation.md) | Délai maximal d'un désinstalleur réglable (10 min par défaut) | — |
| [F4.2](features/F4-execution-desinstallation/F4.2-donnees-utilisateur.md) | Réglage par défaut et exceptions par éditeur (Garder, Supprimer, Demander) | — |
| [F4.10](features/F4-execution-desinstallation/F4.10-action-fin-lot.md) | Action de fin de lot par défaut | — |
| [F7.3](features/F7-recapitulatif-et-journal/F7.3-restauration-registre.md) | Menu de secours (maquette 09) : restaure tout ce qui a été sauvegardé (clés de registre, services, tâches ; préférences, LaunchAgents, LaunchDaemons, Dock), par le processus administrateur quand il le faut | 02/12/2026 |
| [F7.4](features/F7-recapitulatif-et-journal/F7.4-duree-vie-journaux.md) | Compression après 40 h, suppression après 150 h, comptées sur le temps d'allumage et d'éveil du système relevé à chaque lancement de Kondo | 02/12/2026 |

## 2. Autres sources de logiciels

| PBI | Couvert | Décision |
|---|---|---|
| [F1.1](features/F1-inventaire-logiciels-installes/F1.1-detection-complete.md), [F1.2](features/F1-inventaire-logiciels-installes/F1.2-filtre-par-launcher.md) | Windows : Microsoft Store (micro-couche PowerShell), Steam, Epic Games. macOS : Mac App Store, Homebrew (casks), Steam, Epic Games, paquets .pkg. Filtres de provenance du panneau latéral | — |
| [F1.3](features/F1-inventaire-logiciels-installes/F1.3-suppression-un-launcher-sans-ses-jeux.md) | Suppression d'un launcher sans ses jeux | — |
| [F1.8](features/F1-inventaire-logiciels-installes/F1.8-jeux-ea-app.md) | EA app au mieux : lecture quand le format est lisible, sinon jeux visibles comme programmes classiques | 02/12/2026 |
| [F4.1](features/F4-execution-desinstallation/F4.1-strategie-desinstallation.md) | Steam : `steam://uninstall/<id>` d'abord, puis nettoyage ; Epic : dossier du jeu et manifeste, launcher fermé ; Homebrew : `brew uninstall --cask`, puis nettoyage ; paquet .pkg : fichiers du reçu, Probables dans les dossiers propres au paquet, Incertains dans les dossiers partagés, puis oubli du reçu | 02/12/2026 |

## 3. Distribution

| PBI | Couvert | Décision |
|---|---|---|
| [F9.1](features/F9-mises-a-jour-et-distribution/F9.1-verification-version.md) | Vérification de version, désactivée par défaut, par les API HTTPS natives (ADR-032) | 02/12/2026 |
| [F9.2](features/F9-mises-a-jour-et-distribution/F9.2-version-portable.md), [F9.3](features/F9-mises-a-jour-et-distribution/F9.3-version-installable.md) | Windows : installeur Inno Setup et archive portable ; macOS : .dmg signé et notarisé, bibliothèques GTK construites pour macOS 15 | Publication manuelle par scripts locaux (ADR-031) |
| [F9.4](features/F9-mises-a-jour-et-distribution/F9.4-signaler-un-probleme.md) | « Signaler sur GitHub » dans À propos | — |

## État au 02/12/2026

Fait et vérifié sur le Mac du product owner, sans aucune suppression réelle :

- le correctif de sécurité de la suppression sous Windows (vérifié à la compilation croisée ; à essayer sous Windows) ;
- l'écran des paramètres, comparé aux maquettes 08 (Windows et Mac), toutes sections sauf Réseau et À propos ; le menu de secours n'est pas encore relié ;
- le délai maximal d'un désinstalleur, transmis au processus administrateur avec l'opération ;
- les dossiers exclus et le mode Rapide, appliqués aux restes trouvés (tests automatiques) ; l'analyse complète reste celle du processus administrateur, qui accepte un plan réduit ;
- le réglage par éditeur des données personnelles, suivi par « Par défaut » dans la revue ; « Demander » affiche « À choisir » et garde les données tant que rien n'est choisi.

Écarts avec la maquette 08, à valider :

- pas de ligne « Thème » : Kondo n'a qu'un thème clair tant que la phase de design n'a pas eu lieu (F8.5 : « thème, si disponible ») ;
- pas de taille à côté des dossiers exclus ;
- les exceptions sont par éditeur (F4.2), avec le nombre de logiciels concernés en gris.

Reste à faire : la proposition de mémoriser un choix contraire au défaut comme exception (F4.2), le menu de secours, la durée de vie des journaux, les autres sources de logiciels et la distribution.
