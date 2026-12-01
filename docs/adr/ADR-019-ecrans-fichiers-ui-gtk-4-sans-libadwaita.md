# ADR-019 — Écrans décrits en fichiers .ui, GTK 4 sans libadwaita

- **Statut** : Accepté (28/11/2026).
- **Contexte** : les écrans des maquettes doivent être reproduits fidèlement en GTK 4 (ADR-016), avec un style propre à Kondo.
- **Décision** : chaque écran est décrit dans un fichier XML GtkBuilder (.ui), embarqué dans l'exécutable sous forme de ressource et chargé par le code C, qui ne porte que la logique. Kondo utilise GTK 4 seul, sans libadwaita ; son apparence vient entièrement de sa propre feuille de style CSS.
- **Alternatives écartées** : Blueprint (outil supplémentaire écrit en Python pendant la construction) ; widgets créés entièrement en C (code plus long, structure moins visible) ; libadwaita (identité GNOME à neutraliser, DLL en plus).
- **Conséquences** : la structure d'un écran se relit comme sa maquette. Les composants absents de GTK (puce, contrôle segmenté, ticket de caisse, barre de sélection flottante) sont composés par Kondo à partir des widgets de base et du CSS.
