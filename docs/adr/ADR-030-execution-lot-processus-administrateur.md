# ADR-030 — Exécution d'un lot et protocole du processus administrateur

- **Statut** : Accepté (01/12/2026). Précise [ADR-029](ADR-029-socle-architecture.md), [ADR-013](ADR-013-une-autorisation-administrateur-par-lot-sous-conditions.md) et [ADR-026](ADR-026-droits-administrateur-macos-smappservice.md).
- **Contexte** : la tranche 3 supprime réellement, avec les droits administrateur pour une partie des opérations. Il faut un format commun aux deux OS, sûr face à un processus utilisateur compromis, et une trace de chaque action.
- **Décision** :
  - Le cœur construit un **plan** : une liste ordonnée d'opérations (lancer un désinstalleur, fermer une app, supprimer un chemin, une clé de registre, un service, une tâche, un LaunchAgent, l'icône du Dock, oublier un reçu de paquet). La simulation (F6) affiche ce plan tel quel.
  - Les opérations sans droits sont exécutées par l'application ; celles qui demandent les droits sont envoyées au processus administrateur en une seule fois (une demande par lot).
  - Le plan passe par un canal privé : tube nommé réservé au compte de l'utilisateur sous Windows (processus `kondo-helper` élevé par le contrôle de compte), connexion XPC au service SMAppService sous macOS, après Touch ID ou mot de passe. Format : une opération par ligne, champs séparés par des tabulations.
  - Le processus administrateur **revérifie chaque opération** avant de l'exécuter, avec les mêmes garde-fous que l'analyse (emplacements protégés, dossiers généraux, dossiers d'autres logiciels), et refuse toute opération qui n'en relève pas. Il ne suit jamais un lien et vérifie le chemin réel.
  - Avant chaque opération, son intention est écrite dans la table `step` ; après, son résultat. Chaque élément supprimé est inscrit dans le journal (`log_entry`), et les sauvegardes (clés de registre en .reg, préférences et définitions de services macOS) sont rangées dans le dossier du lot, sous le dossier de données.
- **Alternatives écartées** : plan transmis par fichier (modifiable entre la confirmation et l'exécution) ; processus administrateur qui fait confiance au plan reçu ; une demande de droits par opération.
- **Conséquences** : le format du plan est le contrat entre les deux processus ; tout ajout d'opération passe par la revérification. La reprise après redémarrage (F4.8, maquette 11) s'appuiera sur la table `step`.
