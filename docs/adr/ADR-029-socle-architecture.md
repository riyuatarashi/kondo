# ADR-029 — Socle de l'architecture

- **Statut** : Accepté (01/12/2026).
- **Contexte** : Kondo est écrit en C avec GTK 4 (ADR-016) et doit fonctionner sur Windows 11 et macOS 15 (ADR-023), avec des opérations administrateur limitées et revérifiées (ADR-005, ADR-013, ADR-026).
- **Décision** : le socle est décrit dans [architecture.md](../architecture.md), sections 1 à 7 :
  - trois pièces : le cœur `libkondo` (C, sans GTK ni GLib), l'application GTK `kondo` (droits de l'utilisateur), le processus administrateur `kondo-helper` (revérifie chaque opération avant de l'exécuter) ;
  - organisation du dépôt en `core/`, `app/`, `helper/`, `platform/`, `po/`, `tests/`, `packaging/` ;
  - une couche système par OS (`kd_sys_*`), choisie à la compilation ;
  - API du cœur en C11, chaînes en UTF-8, codes d'erreur, fonctions synchrones avec progression et annulation ; le cœur ne crée aucun thread, l'application utilise GTask ;
  - une base SQLite en mode WAL avec les tables `size_cache`, `batch`, `step`, `log_entry`, `backup`, `setting`, `publisher_rule`, `exclusion`.
- **Alternatives écartées** : interface et cœur dans un même programme élevé (contraire au principe de contrôle) ; aiguillage entre OS à l'exécution (inutile, une version par système).
- **Conséquences** : le cœur se teste seul (ADR-021). Toute évolution de ce socle passe par un nouvel ADR.
