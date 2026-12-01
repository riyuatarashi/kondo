# ADR-008 — Licence

- **Statut** : Accepté (01/12/2026).
- **Contexte** : le product owner veut que Kondo reste gratuit pour tous, que tout dérivé soit redistribué ouvert, et que le projet d'origine soit toujours cité. La licence NCSA envisagée est en réalité permissive et autorise la revente. Le dépôt est public dès le départ (ADR-017).
- **Décision** : Kondo est distribué sous licence GNU GPL version 3 uniquement (GPL-3.0-only), sans passage automatique aux versions futures de la GPL.
- **Alternatives écartées** : GPL-3.0-or-later (passage automatique aux versions futures) ; AGPL-3.0 (sans intérêt pour une application de bureau) ; clause « non commerciale » (non approuvée OSI, ce qui fermerait la porte à une signature gratuite via SignPath).
- **Conséquences** :
  - La GPL n'interdit pas la revente, mais oblige tout dérivé à rester ouvert sous la même licence et à conserver les mentions d'origine.
  - Compatible avec les dépendances : GTK (LGPL), SQLite (domaine public), µnit (MIT), Lucide (ISC), Inter et JetBrains Mono (OFL). Leurs licences sont livrées avec Kondo.
  - Chaque fichier source porte l'en-tête SPDX `GPL-3.0-only`.
