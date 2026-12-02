# Tranche 3 — Simulation et suppression

Décidée le 01/12/2026. Troisième tranche verticale, sur Windows 11 et macOS (ADR-023) : la simulation, puis la vraie désinstallation, droits administrateur compris. C'est le premier code qui supprime.

## Ce qui est couvert, PBI par PBI

| PBI | Couvert dans la tranche 3 | Reporté |
|---|---|---|
| [F6.1](features/F6-mode-desinstaller-a-blanc/F6.1-simulation.md), [F6.2](features/F6-mode-desinstaller-a-blanc/F6.2-vue-technique-operations.md) | « Simuler sans rien supprimer » : résumé et vue technique de chaque opération (maquette 07) | — |
| [F4.1](features/F4-execution-desinstallation/F4.1-strategie-desinstallation.md) | Windows : désinstalleur officiel (UninstallString, MSI via Windows Installer, NSIS sur place), attente de tous ses processus (délai maximal 10 min), puis nettoyage des restes. macOS : suppression de l'app et de ses restes par Kondo (la liste des désinstalleurs d'éditeurs est vide pour l'instant) | Liste maintenue des désinstalleurs macOS |
| [F4.3](features/F4-execution-desinstallation/F4.3-confirmation-finale.md), [F5.2](features/F5-droits-administrateur/F5.2-explication-avant-chaque-demande.md) | Modale fusionnée confirmation et droits (maquette 03) | — |
| [F4.5](features/F4-execution-desinstallation/F4.5-un-logiciel-a-la-fois.md) | Un logiciel à la fois | — |
| [F4.6](features/F4-execution-desinstallation/F4.6-logiciel-en-cours-execution.md) | App ouverte : demande de fermeture (Windows : message de fermeture ; macOS : NSRunningApplication), fermeture forcée proposée après 3 tentatives, report en fin de lot | — |
| [F4.7](features/F4-execution-desinstallation/F4.7-progression-realiste.md) | Écran de progression (maquette 04), volet « Actions en direct », « Arrêter après ce logiciel » | — |
| [F4.8](features/F4-execution-desinstallation/F4.8-fichier-etapes-et-reprise.md) | Fichier d'étapes écrit avant et après chaque action (table SQLite) | Reprise après redémarrage (maquette 11) |
| [F4.10](features/F4-execution-desinstallation/F4.10-action-fin-lot.md) | Les cinq choix ; veille, redémarrage et arrêt par le processus administrateur | — |
| [F5.1](features/F5-droits-administrateur/F5.1-droits-a-la-demande.md) | Une seule demande de droits par lot ; Windows : processus élevé par le contrôle de compte ; macOS : service SMAppService et Touch ID (ADR-026) | — |
| [F5.4](features/F5-droits-administrateur/F5.4-securite-desinstalleurs.md) | Complet : signés et cohérents dans l'autorisation groupée, non signés avec une demande séparée, incohérents avec une confirmation explicite ; MSI vérifiés via Windows Installer ; jamais en administrateur un désinstalleur déclaré côté utilisateur | — |
| [F5.5](features/F5-droits-administrateur/F5.5-suppression-sans-suivre-liens.md) | Suppression sans suivre les liens, vérification du chemin réel, RedirectionGuard, test de la jonction piégée | — |
| [F7.1](features/F7-recapitulatif-et-journal/F7.1-ticket-de-caisse.md), [F7.2](features/F7-recapitulatif-et-journal/F7.2-journal-technique.md) | Ticket de caisse (maquette 05), journal technique, sauvegardes avant suppression (clés de registre en .reg, préférences et services macOS, ADR-028) | Menu de secours (F7.3) |

Hors tranche 3 (décision du 01/12/2026) : logiciels protégés (F4.11) et redémarrages avec reprise (F4.9, maquettes 10 et 11). Un logiciel protégé est signalé et laissé de côté ; un redémarrage demandé par un désinstalleur est noté dans le ticket.

## Règle des conteneurs macOS (décision du 01/12/2026)

Le conteneur d'une app sandboxée (`~/Library/Containers/<identifiant>`) reste « Sûr » jusqu'à 5 Go. Au-delà de 5 Go, il devient « Probable » (listé et coché) ; au-delà de 30 Go, « Incertain » (listé, décoché, à vérifier). Exemple : les 116 Go du conteneur de Docker, qui contient ses images et ses volumes.

## Tests

La simulation sert de vérification : elle liste exactement ce que la suppression ferait. Les vraies suppressions sont faites par le product owner sur des apps réelles qu'il choisit ; Claude ne lance aucune suppression réelle. Les tests automatiques couvrent les primitives (suppression sans suivre les liens, jonction piégée) dans des dossiers temporaires.

## Développement sur Mac

SMAppService exige un bundle signé : Meson assemble `build/Kondo.app` (application, processus administrateur, définition du service) et le signe avec l'identité Developer ID passée en option locale (`-Dmac_signing_identity=…`, `-Dmac_team_id=…`). Ni le nom ni l'identifiant d'équipe ne sont écrits dans le dépôt.

## État au 01/12/2026

Écrit et vérifié sur le Mac du product owner, sans aucune suppression réelle :

- la simulation, comparée à la maquette 07 ;
- la confirmation, comparée à la maquette 03, avec le plan réel de trois logiciels ;
- la progression et le ticket, comparés aux maquettes 04 et 05, avec des événements simulés ;
- les primitives de suppression, par les tests automatiques : un lien piégé vers l'extérieur n'est jamais suivi, un parent remplacé par un lien fait refuser la suppression.

À essayer par le product owner, sur des apps qu'il choisit :

- une vraie désinstallation sur Mac, depuis `Kondo.app` signé (voir le README) : approbation du service, Touch ID, suppression, ticket ;
- une vraie désinstallation sous Windows : contrôle de compte, désinstalleur officiel, suppression, ticket.

Limites connues :

- La progression d'une opération administrateur sur Mac n'est connue qu'à sa fin (une réponse XPC par opération).
- Sous Windows, un désinstalleur lancé avec une demande de droits séparée n'est suivi que par son propre processus : ses éventuels processus enfants lancés avant son rattachement au job ne sont pas attendus.
- L'option NSIS d'exécution sur place n'est pas encore utilisée.
- Les sauvegardes sont faites, mais leur restauration (menu de secours, F7.3) viendra dans une tranche suivante.
