# ADR-021 — Tests avec µnit et intégration continue dès la première tranche

- **Statut** : Accepté (28/11/2026).
- **Contexte** : le cœur en C doit rester indépendant de l'interface (ADR-016) et être testé automatiquement, notamment pour la suppression sans suivre les liens (F5.5). Le développement se fait sur un seul PC Windows, ce qui expose aux oublis qui ne compilent que sur cette machine.
- **Décision** : les tests unitaires du cœur utilisent µnit (un seul fichier C, licence MIT) et sont lancés par `meson test`. Dès la première tranche, GitHub Actions compile Kondo et lance les tests sous Windows à chaque commit, avec la même chaîne MSYS2 UCRT64 (ADR-018).
- **Alternatives écartées** : GLib GTest (lie le cœur à GLib) ; cmocka (simulations pratiques mais mise en place plus lourde) ; intégration continue repoussée à la première release.
- **Conséquences** : le cœur ne dépend d'aucune bibliothèque de GTK, ni pour son code ni pour ses tests. Le dépôt étant public (ADR-017), les minutes de GitHub Actions sont gratuites.
