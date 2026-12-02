# ADR-031 — Publication manuelle par scripts locaux

- **Statut** : Accepté (02/12/2026). Précise [ADR-009](ADR-009-signature-code-et-distribution.md), [ADR-012](ADR-012-serveur-verification-version.md) et [ADR-027](ADR-027-installeur-windows-inno-setup.md).
- **Contexte** : une version publiée comprend un installeur et une archive portable Windows, et un .dmg macOS signé et notarisé. Les bibliothèques GTK de Homebrew sont construites pour la version de macOS de la machine qui les compile, et ne tournent pas sur macOS 15 (ADR-023). La notarisation demande le certificat Developer ID et un accès au compte Apple du product owner.
- **Décision** :
  - Chaque version est produite à la main, par des scripts du dépôt lancés en local : `packaging/win/` sur le PC Windows (Inno Setup, archive portable), `packaging/mac/release.sh` sur le Mac (assemblage, signature, notarisation, agrafage, .dmg).
  - Les bibliothèques GTK livrées sur Mac sont construites en local avec MacPorts, cible de déploiement macOS 15.0, construction depuis les sources ; Homebrew reste l'outil du développement courant.
  - Aucun secret ne quitte les machines du product owner : la notarisation utilise un profil enregistré dans son trousseau (`xcrun notarytool store-credentials`).
  - Le product owner crée la release GitHub et y joint les fichiers ; le CHANGELOG doit contenir la version avant tout tag.
- **Alternatives écartées** : publication par la CI sur tag (secrets Apple dans le dépôt public) ; bibliothèques Homebrew avec un minimum relevé à la version de macOS de la CI (abandon de macOS 15).
- **Conséquences** : la CI reste limitée à la compilation et aux tests. Construire GTK avec MacPorts prend du temps la première fois. MacPorts s'installe à part (dans /opt/local), à côté de Homebrew.
