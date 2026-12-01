# ADR-023 — MVP sur Windows 11 et macOS 15

- **Statut** : Accepté (01/12/2026). Remplace [ADR-007](ADR-007-windows-11-uniquement-au-depart.md).
- **Contexte** : le product owner veut un MVP fonctionnel sur Windows 11 et sur macOS, et non plus sur Windows seul. Une grande partie du plan repose sur des mécanismes propres à Windows (registre, MSI, contrôle de compte, RunOnce, mode sans échec, Microsoft Store), qui n'ont pas toujours d'équivalent sur Mac.
- **Décision** :
  - Le MVP cible Windows 11 et macOS 15 ou plus récent, sur Apple Silicon uniquement.
  - Sur macOS, le parcours est complet (liste, revue, droits, progression, ticket, journal, secours), adapté aux mécanismes du Mac : applications de /Applications, restes dans ~/Library, LaunchAgents et LaunchDaemons, reçus d'installation pkg. Ce qui n'existe pas sur Mac (registre, mode sans échec, RunOnce) n'a pas d'équivalent forcé.
  - Chaque tranche n'est terminée que si elle fonctionne sur les deux systèmes ; l'intégration continue compile et teste les deux à chaque commit.
- **Alternatives écartées** : sous-ensemble macOS (inventaire et suppression seulement) ; parité stricte PBI par PBI ; macOS 13 ou 14 et Mac Intel (machines de test en plus) ; Windows d'abord puis portage (surprises macOS tardives).
- **Conséquences** :
  - Le cœur sépare une partie commune et une couche système par OS.
  - Chaque PBI doit préciser son comportement sur macOS : les équivalents restent à rédiger avec le product owner.
  - Développement sur le Mac du product owner, vérification sur le PC Windows dédié.
  - La version portable (F9.2) n'a pas d'équivalent naturel sur Mac, à trancher.
