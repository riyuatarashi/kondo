# ADR-015 — Signalement de problème par issue GitHub préremplie

- **Statut** : Accepté (28/11/2026).
- **Contexte** : le product owner veut un signalement en un clic, avec le journal. L'API GitHub exige un compte connecté ; un jeton embarqué dans l'exécutable serait extrait et détourné, et un serveur relais serait à héberger. Le journal contient des chemins avec le nom d'utilisateur et la liste des logiciels, alors qu'une issue est publique.
- **Décision** : Kondo ouvre dans le navigateur l'URL de création d'issue du dépôt, avec titre et description préremplis (version, Windows, résumé du journal anonymisé). L'utilisateur relit, complète et envoie avec son propre compte GitHub.
- **Alternatives écartées** : serveur relais (hébergement, anti-spam, accès réseau de Kondo) ; connexion OAuth à GitHub dans Kondo (développement plus lourd, jeton à stocker).
- **Conséquences** : aucun accès réseau de Kondo, ADR-014 respecté. Il faut un compte GitHub pour signaler. La longueur d'une URL limite le résumé : le journal complet reste à joindre à la main si besoin.
