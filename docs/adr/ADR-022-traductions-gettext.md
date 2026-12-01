# ADR-022 — Traductions avec gettext

- **Statut** : Accepté (28/11/2026).
- **Contexte** : tous les textes visibles doivent être dans des fichiers de langue, pour permettre des traductions communautaires (F8.3). Les écrans sont décrits en fichiers .ui (ADR-019).
- **Décision** : les textes sont traduits avec gettext. Les chaînes du code C et des fichiers .ui sont extraites automatiquement par Meson vers des fichiers .po, un par langue. Le français est la langue source et la seule livrée au départ.
- **Alternatives écartées** : un format de fichier maison (lecteur à écrire, aucun outil pour les traducteurs).
- **Conséquences** : les traducteurs peuvent utiliser Poedit ou Weblate. Les fichiers .mo compilés sont livrés dans le dossier de Kondo, version portable comprise (F9.2).
