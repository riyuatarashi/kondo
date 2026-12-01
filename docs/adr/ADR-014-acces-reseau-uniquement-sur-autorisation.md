# ADR-014 — Accès réseau uniquement sur autorisation

- **Statut** : Accepté.
- **Contexte** : Kondo doit rester hors ligne par principe, mais deux besoins réseau existent : la vérification de version et le téléchargement d'outils officiels de suppression (antivirus).
- **Décision** : aucun accès réseau par défaut. La vérification de version n'a lieu qu'à la demande de l'utilisateur. Le téléchargement d'un outil officiel n'a lieu qu'après autorisation explicite, depuis le lien officiel affiché ; l'utilisateur peut aussi fournir l'outil lui-même. Tout outil est vérifié (éditeur, signature, empreinte) avant exécution.
- **Alternatives écartées** : vérification automatique quotidienne par défaut ; redistribution des outils avec Kondo (licences des éditeurs).
- **Conséquences** : Kondo fonctionne entièrement hors ligne si l'utilisateur le souhaite ; la liste des outils et de leurs liens officiels doit être maintenue.
