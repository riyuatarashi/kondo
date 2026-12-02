# ADR-026 — Droits administrateur sur macOS par un service SMAppService

- **Statut** : Accepté (01/12/2026). Complète [ADR-005](ADR-005-droits-administrateur-par-processus-separe.md) et [ADR-013](ADR-013-une-autorisation-administrateur-par-lot-sous-conditions.md) pour macOS.
- **Contexte** : sur macOS, les droits root s'obtiennent soit par un lancement ponctuel via une API ancienne, soit par un service privilégié enregistré avec SMAppService, la méthode recommandée par Apple. Un tel service reste installé entre les lots, ce qui contredit le principe « droits jamais conservés ». SMAppService n'existe qu'en Objective-C et Swift.
- **Décision** :
  - Sur macOS, `kondo-helper` est un service privilégié enregistré avec SMAppService. L'utilisateur l'approuve une fois dans les Réglages ; il reste installé entre les lots.
  - Il n'agit que sur un plan confirmé dans Kondo, et revérifie chaque opération comme sous Windows.
  - Il n'accepte de connexion XPC que d'une application signée par la même équipe Developer ID que lui (exigence de signature du client).
  - À chaque lot, après la modale de confirmation, l'utilisateur s'authentifie auprès de macOS (Touch ID ou mot de passe) ; le service refuse tout plan sans cette authentification. Comme sous Windows, il y a une seule demande par lot.
  - L'appel à SMAppService est isolé dans une micro-couche Objective-C (décision du 01/12/2026 : elle porte aussi la fermeture propre d'une app ouverte via NSRunningApplication, F4.6) (un fichier `.m` dans `core/src/mac`) qui expose quelques fonctions C. Le reste du dialogue passe par l'API XPC en C.
- **Principe ajusté sur macOS** : les droits administrateur ne sont utilisés que pendant un lot confirmé par l'utilisateur, au lieu d'être « jamais conservés ».
- **Alternatives écartées** : lancement ponctuel en root à chaque lot (API ancienne) ; service désenregistré après chaque lot (réapprobation probable à chaque lot) ; appels en C pur via `objc_msgSend` (verbeux et fragile).
- **Conséquences** :
  - La signature Developer ID est indispensable (ADR-009).
  - La désinstallation de Kondo doit désenregistrer et supprimer le service.
  - Une maquette d'approbation du service au premier lot est à prévoir.
  - Le service est une cible de choix : son code doit rester minimal et ses entrées strictement validées.
