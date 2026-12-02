# ADR-032 — Requêtes HTTPS par les API natives

- **Statut** : Accepté (02/12/2026). Précise [ADR-014](ADR-014-acces-reseau-uniquement-sur-autorisation.md).
- **Contexte** : la vérification de version (F9.1) fait une requête HTTPS vers les releases GitHub, uniquement si l'utilisateur l'a activée ou demandée. GLib ne fait pas de HTTP ; libsoup demanderait aussi de livrer son module TLS.
- **Décision** : la requête passe par WinHTTP sous Windows (en C) et par NSURLSession sur macOS (quelques lignes dans la micro-couche Objective-C d'ADR-026). Les certificats sont ceux du système.
- **Alternatives écartées** : libsoup et glib-networking (dépendances à livrer sur les deux systèmes).
- **Conséquences** : aucune dépendance supplémentaire ; deux implémentations courtes, une par système, derrière une fonction du cœur.
