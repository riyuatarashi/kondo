# ADR-006 — Relance par la clé RunOnce

- **Statut** : Accepté.
- **Contexte** : Kondo doit se relancer après redémarrage, même en version portable.
- **Décision** : utiliser la clé de registre RunOnce, qui s'efface après usage. Seule exception à la règle « tout dans le dossier ».
