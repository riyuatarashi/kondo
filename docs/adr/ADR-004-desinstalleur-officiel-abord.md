# ADR-004 — Désinstalleur officiel d'abord

- **Statut** : Accepté.
- **Contexte** : le désinstalleur officiel gère mieux pilotes, services et licences, mais laisse des restes et peut faire de la télémétrie.
- **Décision** : lancer le désinstalleur officiel s'il existe, puis nettoyer les restes ; sinon, suppression manuelle complète.
- **Conséquences** : la progression du désinstalleur officiel n'est pas contrôlée, d'où la surveillance du disque. La télémétrie des désinstalleurs tiers reste possible.
