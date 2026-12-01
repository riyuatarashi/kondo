# ADR-010 — Thème sombre

- **Statut** : Remplacé par [ADR-016](ADR-016-tout-en-c-interface-gtk-4-css.md) (28/11/2026).
- **Contexte** : le suivi du thème Windows dépend du support offert par Qt.
- **Décision** : adopter le style « windows11 » de Qt (disponible depuis Qt 6.7), qui suit automatiquement le thème clair ou sombre de Windows ; le style Fusion sert de solution de secours si le contraste du mode clair déplaît.
