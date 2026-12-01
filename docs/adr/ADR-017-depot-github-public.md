# ADR-017 — Dépôt GitHub public

- **Statut** : Accepté (28/11/2026).
- **Contexte** : la vérification de version (ADR-012) lit les releases GitHub du projet, et le signalement de problème (ADR-015) ouvre une issue préremplie sur le dépôt. Les deux exigent un dépôt accessible sans compte particulier.
- **Décision** : le code source de Kondo est hébergé dans un dépôt GitHub public, dès le début.
- **Alternatives écartées** : dépôt privé rendu public plus tard (releases et issues inaccessibles aux proches en attendant) ; autre forge comme Forgejo ou GitLab (ADR-012 et ADR-015 à revoir).
- **Conséquences** : le code est visible de tous dès le premier commit, ce qui impose de ne jamais y verser de secret. La licence (ADR-008) doit être tranchée avant ou dès la publication du dépôt.
