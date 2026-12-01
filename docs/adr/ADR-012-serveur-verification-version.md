# ADR-012 — Serveur de vérification de version

- **Statut** : Accepté.
- **Contexte** : la vérification quotidienne a besoin d'une URL publique et lisible.
- **Décision** : utiliser les releases GitHub du projet, via l'URL publique de la dernière version.
- **Alternatives écartées** : un fichier statique sur un serveur personnel (hébergement à maintenir).
- **Conséquences** : dépendance à GitHub, assumée puisque le téléchargement de Kondo s'y fera aussi.
