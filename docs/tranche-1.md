# Tranche 1 — Liste principale

Décidée le 28/11/2026, périmètre détaillé validé le 01/12/2026. Première tranche verticale, sur Windows 11 et macOS (ADR-023) : la liste principale de la maquette 01, branchée sur la vraie détection, sans l'écran de revue. Elle valide la chaîne complète : GTK 4 et CSS, polices et icônes embarquées, cœur en C, SQLite, threads, tests et intégration continue.

## Ce qui est couvert, PBI par PBI

| PBI | Couvert dans la tranche 1 | Reporté |
|---|---|---|
| [F1.1](features/F1-inventaire-logiciels-installes/F1.1-detection-complete.md) | Windows : programmes Win32 lus dans le registre (HKLM et HKCU, vues 32 et 64 bits). macOS : applications `.app` de /Applications et ~/Applications. Sans doublon | Microsoft Store, Mac App Store, reçus pkg, launchers de jeux |
| [F1.4](features/F1-inventaire-logiciels-installes/F1.4-informations-par-logiciel.md) | Nom, éditeur, taille, date d'installation, dernière utilisation si Windows la fournit ; icône extraite de l'exécutable en arrière-plan, avec l'initiale en attendant ou à défaut | — |
| [F1.5](features/F1-inventaire-logiciels-installes/F1.5-tailles-fiables-en-arriere-plan.md) | Complet : tailles déclarées en grisé avec la mention « estimation », scan réel en arrière-plan, résultats et empreintes dans SQLite | — |
| [F1.6](features/F1-inventaire-logiciels-installes/F1.6-composants-systeme-masques.md) | Interrupteur « Afficher les composants système » de la maquette | Règles détaillées de reconnaissance des composants, à préciser |
| [F2.1](features/F2-recherche-et-selection-panier-corbeille/F2.1-recherche-tolerante.md) | Recherche simple par sous-chaîne sur le nom et l'éditeur | Tolérance aux fautes, date d'installation, logiciels liés |
| [F2.2](features/F2-recherche-et-selection-panier-corbeille/F2.2-tri.md) | Tri par nom, taille, éditeur, date d'installation et dernière utilisation | Tri par défaut réglable (pas encore de paramètres) |
| [F2.3](features/F2-recherche-et-selection-panier-corbeille/F2.3-selection-persistante-et-bandeau.md) | Cases à cocher, sélection conservée entre recherches, barre de sélection (compteur, espace estimé, « Tout désélectionner ») ; bouton « Désinstaller N logiciels » visible mais désactivé, avec l'info-bulle « Bientôt disponible » | Ouverture de l'écran de revue (F2.4) |
| [F8.2](features/F8-interface-parametres-et-langue/F8.2-version-toujours-visible.md) | Version en bas à droite | Affichage dans les paramètres |
| [F8.3](features/F8-interface-parametres-et-langue/F8.3-chaines-traduisibles.md) | Tous les textes passent par gettext | — |
| [F8.4](features/F8-interface-parametres-et-langue/F8.4-navigation-au-clavier.md) | Tout l'écran au clavier, raccourci Ctrl K vers la recherche | Le reste du parcours |

Les filtres de provenance du panneau latéral (F1.2) n'affichent que « Tous les logiciels » et « Installés sur Windows » tant que les autres sources ne sont pas détectées.

## Socle technique mis en place

- Dépôt GitHub public (ADR-017), chaîne MSYS2 UCRT64, GCC et Meson (ADR-018).
- Écrans en fichiers .ui, feuille de style CSS de Kondo (ADR-016, ADR-019).
- Inter, JetBrains Mono et icônes Lucide embarquées ; barre de titre intégrée ; fenêtre de 1280 × 800, minimum 960 × 640 (ADR-020).
- Tests µnit et GitHub Actions sous Windows (ADR-021), traductions gettext (ADR-022).
