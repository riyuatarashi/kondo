# ADR-028 — Sauvegardes avant suppression sur macOS

- **Statut** : Accepté (01/12/2026).
- **Contexte** : sous Windows, les clés de registre supprimées sont sauvegardées et réapplicables depuis le menu de secours (F7.2, F7.3). macOS n'a pas de registre ; ses équivalents sont les fichiers de préférences et les définitions de services.
- **Décision** : sur macOS, Kondo sauvegarde avant suppression les fichiers de préférences (`.plist` de `~/Library/Preferences` et `/Library/Preferences`) et les définitions de LaunchAgents et LaunchDaemons. Ils sont conservés avec le journal du lot et restaurables depuis le menu de secours, comme les clés de registre sous Windows. Les autres fichiers ne sont pas sauvegardés.
- **Alternatives écartées** : déplacer les restes dans la Corbeille de macOS (place non libérée, contraire à « tout va disparaître ») ; aucun secours sur Mac.
- **Conséquences** : le menu de secours (maquette 09) liste des clés de registre sous Windows et des fichiers de préférences et services sous macOS. Restaurer un LaunchDaemon demande les droits administrateur.
