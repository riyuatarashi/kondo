# ADR-024 — Emplacement des données locales

- **Statut** : Accepté (01/12/2026). Précise [ADR-011](ADR-011-format-base-locale-et-journaux.md).
- **Contexte** : ADR-011 range la base SQLite, les journaux et le fichier d'étapes « dans le dossier de Kondo ». C'est impossible pour la version installée de Windows (Program Files n'est pas modifiable sans droits) et pour l'application macOS (un bundle signé ne doit pas être modifié).
- **Décision** :
  - Version portable de Windows : tout reste dans le dossier de Kondo (F9.2).
  - Version installée de Windows : `%LOCALAPPDATA%\Kondo`.
  - macOS : `~/Library/Application Support/Kondo`.
  - La désinstallation de Kondo supprime ce dossier.
- **Alternatives écartées** : base commune dans ProgramData (droits d'écriture à gérer, journaux de plusieurs comptes mélangés).
- **Conséquences** : chaque compte utilisateur a sa propre base et ses propres journaux. Le processus administrateur écrit dans le dossier de l'utilisateur qui a lancé le lot.
