# ADR-005 — Droits administrateur par processus séparé

- **Statut** : Remplacé par [ADR-013](ADR-013-une-autorisation-administrateur-par-lot-sous-conditions.md) (28/11/2026). Le processus administrateur séparé reste en vigueur ; seule la conséquence « plusieurs demandes de droits par lot » est caduque : une seule demande est faite par lot.
- **Contexte** : la fenêtre de contrôle de compte de Windows accorde tous les droits d'un coup, sans détail.
- **Décision** : Kondo tourne sans droits ; chaque opération privilégiée est déléguée à un petit processus administrateur qui fait une seule tâche, précédée d'une explication de Kondo.
- **Conséquences** : plusieurs demandes de droits par lot, assumées pour garder le contrôle.
