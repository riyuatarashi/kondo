# ADR-011 — Format de la base locale et des journaux

- **Statut** : Accepté.
- **Contexte** : il faut stocker les tailles et empreintes, le fichier d'étapes et les journaux avec sauvegarde du registre, dans le dossier de Kondo.
- **Décision** : toutes les données sont dans une base SQLite unique, y compris le fichier d'étapes et les journaux. Seules les sauvegardes de clés de registre sont aussi conservées en fichiers .reg Windows, réimportables d'un double-clic. Un bouton d'export génère des fichiers texte lisibles depuis la base, à la demande.
- **Alternatives écartées** : fichiers JSON ou texte comme stockage principal (robustesse aux coupures à gérer soi-même).
- **Conséquences** : SQLite, écrit en C et éprouvé, garantit la robustesse aux coupures de courant ; une seule source de vérité.
