# ADR-002 — Qt sous LGPL, lié dynamiquement

- **Statut** : Remplacé par [ADR-016](ADR-016-tout-en-c-interface-gtk-4-css.md) (28/11/2026).
- **Contexte** : la version gratuite de Qt est sous LGPL, qui exige que l'utilisateur puisse remplacer Qt.
- **Décision** : Qt est livré sous forme de DLL à côté de l'exécutable.
- **Conséquences** : compatible avec la version portable et l'installeur ; dossier de livraison un peu plus lourd.
