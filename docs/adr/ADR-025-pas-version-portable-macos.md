# ADR-025 — Pas de version portable sur macOS

- **Statut** : Accepté (01/12/2026).
- **Contexte** : F9.2 prévoit une version portable qui tient dans un seul dossier. Sur macOS, une application est déjà un dossier autonome (bundle `.app`), mais ses données ne peuvent pas y être écrites (ADR-024).
- **Décision** : sur macOS, Kondo est livré dans une image `.dmg` ; on glisse `Kondo.app` dans Applications. F9.2 ne concerne que Windows.
- **Alternatives écartées** : lancement depuis l'image disque sans copie (faux portable, données quand même dans ~/Library).
- **Conséquences** : supprimer Kondo sur Mac revient à supprimer l'application et son dossier de données, ce que Kondo fait lui-même lors de sa désinstallation (F9.3).
