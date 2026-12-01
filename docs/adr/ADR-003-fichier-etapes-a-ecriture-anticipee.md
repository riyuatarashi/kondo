# ADR-003 — Fichier d'étapes à écriture anticipée

- **Statut** : Accepté.
- **Contexte** : une désinstallation peut être interrompue par un redémarrage, un plantage ou une coupure de courant.
- **Décision** : avant chaque action, son intention est écrite dans un fichier du dossier de Kondo ; après, son achèvement. Pas de traitement parallèle.
- **Conséquences** : reprise exacte possible ; l'absence de parallélisme simplifie le fichier et évite les conflits entre désinstallations.
