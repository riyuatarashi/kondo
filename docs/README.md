# Kondo — Plan produit

Point d'entrée du plan produit. Product owner : Timothée. Chaque feature a son dossier, chaque PBI son fichier, chaque ADR son fichier.

## 1. Vision produit

Kondo est un logiciel de désinstallation propre et d'optimisation de stockage. Son nom est un clin d'œil à Marie Kondo : on passe tout en revue, on garde ce qui « apporte de la joie », on jette le reste.

La première version se concentre sur Windows 11 et sur un seul usage : désinstaller des logiciels en profondeur, en supprimant aussi tout ce que la désinstallation classique laisse derrière elle (fichiers, registre, services, tâches planifiées, tâches WSL, raccourcis). D'autres systèmes d'exploitation et d'autres fonctions d'optimisation (scan des gros fichiers, caches) viendront ensuite.

## 2. Persona

L'utilisateur cible est un développeur ou un joueur avec des notions techniques. Il sait ce qu'est un cache, il a peut-être un Android Studio ou plusieurs versions d'un IDE JetBrains qui traînent, et il veut faire de la place sur son disque sans casser son système. Il veut comprendre ce que fait l'outil et garder le contrôle.

## 3. Principes directeurs

- **KISS plutôt que DRY** : on garde les choses simples. Si une solution éprouvée existe, on la réutilise au lieu de réinventer la roue.
- **Personnalisation mesurée** : une option n'est ajoutée que si elle est simple à réaliser et apporte un vrai intérêt.
- **Contrôle total de l'utilisateur** : droits administrateur demandés uniquement au besoin, à chaque fois, jamais conservés, toujours avec une explication claire de leur usage. Sur macOS, le service administrateur reste installé mais n'agit que pendant un lot confirmé (ADR-026, 01/12/2026).
- **Aucune télémétrie** : Kondo n'envoie aucune donnée. Aucun accès réseau sans autorisation explicite de l'utilisateur ; les seuls usages prévus sont la vérification de version et le téléchargement d'outils officiels de désinstallation.
- **Tout ou rien** : pas de démo ni de fonctions verrouillées. Le logiciel est soit utilisable en entier, soit pas du tout (a priori gratuit).
- **Sécurité avant tout** : on ne supprime jamais ce qui peut casser le système ou un autre logiciel.
- **Look moderne** : interface sobre, actuelle, avec des composants natifs ou au rendu natif ; la beauté passe après la fonction.

## 4. Périmètre

- **Plateforme** : Windows 11 et macOS 15 ou plus récent sur Apple Silicon, dès le MVP (ADR-023, 01/12/2026). Windows 10 plus tard si besoin, puis d'autres OS.
- **Distribution** : une version installable et une version portable, menées en parallèle.
- **Langue** : français uniquement au départ, avec toutes les chaînes externalisées dans des fichiers de langue pour permettre des traductions communautaires.
- **Pas de ligne de commande** dans le MVP : le logiciel est pensé pour l'interface graphique.
- **Accessibilité** : navigation au clavier basique (Tab, Entrée, Espace, flèches) dans le MVP ; pas de support lecteur d'écran spécifique pour l'instant.

## 5. Critères de réussite du MVP

- Kondo liste l'intégralité des logiciels installés sans erreur : les runtimes et composants système sont masqués par défaut, les applications préinstallées de Windows sont visibles avec un avertissement.
- Kondo désinstalle proprement, du premier coup, chaque logiciel d'une liste de référence de logiciels réputés récalcitrants (type antivirus Avast). Pour les logiciels protégés, la seule intervention demandée à l'utilisateur est celle qu'exige l'outil officiel de l'éditeur : au plus une confirmation, et au plus deux redémarrages gérés automatiquement par Kondo. Après le dernier redémarrage, la revérification ne trouve plus aucun reste (fichier, clé de registre, service, tâche planifiée, raccourci). Cette liste, avec l'emplacement exact de leurs restes, sera établie par le product owner.

## 6. Conventions du projet

- **Découpage** : features, puis PBI. Pas d'épics.
- **Format des PBI** : « En tant que…, je veux…, afin de… », suivi de critères d'acceptation précis et testables.
- **Definition of Done** : implicite, un PBI est terminé quand tous ses critères d'acceptation sont validés.
- **Priorisation** : méthode MoSCoW (Must, Should, Could, Won't). Les fonctions hors MVP sont classées Won't pour l'instant.
- **Versions** : SemVer. Le numéro est déterminé par ce qui a réellement été livré, pas par le plan produit.
- **Changelog** : CHANGELOG.md au format Keep a Changelog, mis à jour obligatoirement à chaque tag. Aucun tag sans changelog à jour.
- **Décisions techniques** : chaque décision fait l'objet d'un ADR (contexte, décision, alternatives, conséquences). Les points non tranchés ont un ADR au statut « Proposé ».
- **Développement** (28/11/2026) : développement sur le Mac du product owner, vérification sur un PC Windows 11 dédié, chaque tranche fonctionnant sur les deux systèmes ; construction par tranches verticales, écran par écran. Tranche 1 : la liste principale complète (programmes Win32 détectés dans le registre, recherche, tri, cases à cocher, barre de sélection), sans l'écran de revue (détail dans [tranche-1.md](tranche-1.md)).

## 7. Features du MVP

| Feature | PBI | Must | Should | Could |
|---|---|---|---|---|
| [F1 — Inventaire des logiciels installés](features/F1-inventaire-logiciels-installes/README.md) | 8 | 7 | 1 | 0 |
| [F2 — Recherche et sélection (panier-corbeille)](features/F2-recherche-et-selection-panier-corbeille/README.md) | 4 | 3 | 1 | 0 |
| [F3 — Analyse des restes](features/F3-analyse-restes/README.md) | 5 | 4 | 1 | 0 |
| [F4 — Exécution de la désinstallation](features/F4-execution-desinstallation/README.md) | 11 | 10 | 1 | 0 |
| [F5 — Droits administrateur](features/F5-droits-administrateur/README.md) | 5 | 4 | 0 | 1 |
| [F6 — Mode « désinstaller à blanc »](features/F6-mode-desinstaller-a-blanc/README.md) | 2 | 0 | 2 | 0 |
| [F7 — Récapitulatif et journal](features/F7-recapitulatif-et-journal/README.md) | 4 | 2 | 2 | 0 |
| [F8 — Interface, paramètres et langue](features/F8-interface-parametres-et-langue/README.md) | 5 | 5 | 0 | 0 |
| [F9 — Mises à jour et distribution](features/F9-mises-a-jour-et-distribution/README.md) | 4 | 3 | 1 | 0 |

## 8. Hors MVP

Voir [hors-mvp.md](hors-mvp.md).

## 9. ADR

Voir [adr/README.md](adr/README.md).

## Autres documents

- [Architecture technique](architecture.md)
- [Tranche 1](tranche-1.md)
- [Tranche 2](tranche-2.md)
- [Tranche 3](tranche-3.md)
- [Tranche 4](tranche-4.md)
- [Recherche faisabilité technique et concurrence](<Kondo — Recherche faisabilité technique et concurrence.md>)
