# ADR-027 — Installeur Windows avec Inno Setup

- **Statut** : Accepté (01/12/2026).
- **Contexte** : la version installable de Windows (F9.3) place Kondo dans Program Files, crée un raccourci dans le menu Démarrer et doit se désinstaller sans reste.
- **Décision** : l'installeur est construit avec Inno Setup, à partir d'un script versionné dans `packaging/win`, et produit par GitHub Actions.
- **Alternatives écartées** : NSIS (plus de choses à écrire soi-même, désinstallation comprise) ; MSI avec WiX (nettement plus complexe, déploiement en entreprise hors besoin).
- **Conséquences** : le désinstalleur d'Inno Setup doit aussi supprimer `%LOCALAPPDATA%\Kondo` (ADR-024) ; Kondo devra se reconnaître lui-même dans sa propre liste.
