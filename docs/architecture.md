# Architecture technique

- **Statut** : Accepté (01/12/2026), voir ADR-029. Les points encore ouverts sont listés en fin de document.
- **Cadre** : tout en C (ADR-016), GTK 4 et CSS (ADR-019, ADR-020), SQLite (ADR-011), Windows 11 et macOS 15 Apple Silicon (ADR-023).

## 1. Vue d'ensemble

Kondo est fait de trois pièces :

| Pièce | Rôle | Droits |
|---|---|---|
| `libkondo` | Le cœur : inventaire, analyse des restes, plan de suppression, exécution, journal, base locale. Bibliothèque C statique, sans GTK ni GLib. | Ceux du programme qui l'appelle |
| `kondo` | L'application GTK : écrans, saisie, threads de travail. Elle appelle `libkondo` directement. | Utilisateur, jamais administrateur |
| `kondo-helper` | Le processus administrateur : reçoit un plan validé, revérifie chaque opération, l'exécute, rend compte, puis se ferme. Il est lié à `libkondo`, sans GTK. | Administrateur ou root, le temps d'un lot |

```
 ┌──────────── kondo (GTK, utilisateur) ────────────┐
 │  écrans .ui + CSS  ──►  contrôleurs C (GTask)    │
 │                              │                   │
 │                         libkondo                 │
 │     commun  ─────────  couche système win | mac  │
 └──────────────────────────────┬───────────────────┘
                                │ plan validé (canal privé)
                                ▼
                 kondo-helper (admin, un lot, puis fin)
                         libkondo + revérification
```

## 2. Organisation du dépôt

```
kondo/
├── meson.build, meson_options.txt
├── CHANGELOG.md, LICENSE, README.md
├── core/                     libkondo
│   ├── include/kondo/        API publique (un en-tête par module)
│   ├── src/common/           logique commune aux deux OS
│   ├── src/win/              couche système Windows
│   └── src/mac/              couche système macOS
├── app/                      kondo (GTK)
│   ├── src/                  un contrôleur C par écran
│   ├── ui/                   fichiers .ui (un par écran ou composant)
│   ├── style/                kondo.css
│   └── data/                 polices, icônes Lucide, gresource.xml
├── helper/                   kondo-helper
├── platform/
│   ├── win/store.ps1         micro-couche PowerShell du Microsoft Store (ADR-016)
│   └── mac/                  Info.plist, droits (entitlements), icône
├── po/                       traductions gettext (ADR-022)
├── tests/                    tests µnit (ADR-021)
├── third_party/              munit.c / munit.h
├── packaging/                scripts de livraison win et mac
├── .github/workflows/        CI Windows et macOS
└── docs/
```

## 3. Le cœur `libkondo`

### Modules

| Module | Contenu | Features |
|---|---|---|
| `inventory` | Liste des logiciels, regroupement, informations | F1 |
| `sizes` | Mesure réelle des tailles, cache avec empreintes | F1.5 |
| `search` | Recherche et tri | F2.1, F2.2 |
| `leftovers` | Recherche des restes et classement Sûr / Probable / Incertain | F3 |
| `safety` | Listes de protection du système, exclusions, contrôle des chemins, refus de suivre les liens | F3.3, F3.4, F5.5 |
| `plan` | Construction du plan de suppression d'un lot (liste ordonnée d'opérations), simulation | F4, F6 |
| `exec` | Exécution du plan : désinstalleur officiel, attente des processus, suppressions, fichier d'étapes | F4 |
| `trust` | Vérification des signatures et des signataires | F4.11, F5.4 |
| `journal` | Journal technique, ticket, sauvegardes, restauration | F7 |
| `db` | Accès SQLite, schéma et migrations | ADR-011 |
| `settings` | Paramètres persistants | F8.5 |

### Couche système

Chaque module commun appelle une interface système unique, `kd_sys_*`, dont l'implémentation est choisie à la compilation (`src/win` ou `src/mac`), sans aiguillage à l'exécution.

| Besoin | Windows 11 | macOS 15 |
|---|---|---|
| Lister les logiciels | Registre Uninstall (HKLM, HKCU, 32 et 64 bits), Store via PowerShell, launchers | Bundles `.app` de /Applications et ~/Applications, reçus pkg (`pkgutil`), Mac App Store |
| Éditeur | Champ Publisher + signataire Authenticode | Signataire Developer ID (nom de l'équipe) |
| Icône | Ressource de l'exécutable | Fichier `.icns` du bundle |
| Dernière utilisation | Quand Windows la fournit | Métadonnée Spotlight `kMDItemLastUsedDate` |
| Accès aux restes | Droits de l'utilisateur, puis du helper | « Accès complet au disque », demandé depuis l'écran de revue si des restes sont inaccessibles |
| Restes | Program Files, AppData, ProgramData, registre, services, tâches planifiées, raccourcis | ~/Library (Application Support, Caches, Preferences, Containers, Group Containers, Logs, Saved Application State), LaunchAgents, LaunchDaemons, Privileged Helper Tools |
| Désinstalleur officiel | UninstallString, MSI via Windows Installer | Rare : désinstalleur fourni par l'éditeur quand il existe ; sinon suppression du bundle |
| Signature | WinVerifyTrust | Security.framework (`SecStaticCode`) |
| Droits | Processus séparé élevé par le contrôle de compte (ADR-005, ADR-013) | Service SMAppService approuvé une fois, dialogue XPC (ADR-026) |
| Reprise après redémarrage | Clé RunOnce (ADR-006) | LaunchAgent temporaire, supprimé après usage |
| Suppression sûre | Ouverture sans suivre les points de reparse, RedirectionGuard | `open` avec `O_NOFOLLOW`, `unlinkat` relatif à un dossier ouvert |

### Conventions de l'API

- C11, préfixe `kd_`, types opaques (`kd_inventory *`), création et libération explicites.
- Toutes les chaînes sont en UTF-8 dans le cœur ; la conversion en UTF-16 se fait uniquement dans `src/win`.
- Chaque fonction renvoie un code `kd_status` ; le message détaillé se lit avec `kd_last_error()`.
- Les fonctions longues sont synchrones et acceptent un rappel de progression et un drapeau d'annulation. Le cœur ne crée aucun thread et ne dépend d'aucune boucle d'événements.

## 4. L'application `kondo`

- Un contrôleur C par écran (`app/src/screen_list.c`…), qui charge son fichier .ui et relie les signaux.
- Les appels longs au cœur (scan des tailles, analyse des restes, exécution) tournent dans un thread de travail via `GTask`. Les résultats reviennent au thread de l'interface, le seul à toucher les widgets.
- La liste principale utilise `GtkColumnView` avec un modèle `GListStore`, pour rester fluide avec des centaines de lignes.
- Les composants absents de GTK (puce, contrôle segmenté, barre de sélection flottante, ticket) sont des widgets composés, chacun avec son .ui et ses classes CSS.

## 5. Données

Une base SQLite unique (ADR-011), en mode WAL pour résister aux coupures. Tables envisagées :

| Table | Contenu |
|---|---|
| `size_cache` | Logiciel, empreinte, taille mesurée, date |
| `batch` | Lot : date, logiciels, état, action de fin |
| `step` | Fichier d'étapes : intention, état fait / à faire, ordre (ADR-003) |
| `log_entry` | Journal technique : élément, chemin, opération, résultat |
| `backup` | Sauvegardes avant suppression : clés de registre sous Windows, préférences et services sous macOS (ADR-028) |
| `setting` | Paramètres |
| `publisher_rule` | Exceptions par éditeur pour les données personnelles (F4.2) |
| `exclusion` | Dossiers et logiciels intouchables (F3.4) |

## 6. Droits administrateur

1. L'application construit le plan du lot (`plan`), l'affiche dans la modale de confirmation, puis le fige.
2. Elle lance `kondo-helper` avec les droits administrateur : une seule demande par lot (ADR-013).
3. Le plan passe par un canal privé à cette session (tube nommé limité au compte de l'utilisateur sous Windows, connexion XPC réservée à Kondo signé sous macOS), jamais par un fichier modifiable.
4. Le helper **revérifie chaque opération** avec `safety` et `trust` avant de l'exécuter : il ne fait pas confiance à l'application. Il refuse toute opération hors des emplacements annoncés.
5. Il renvoie sa progression ligne par ligne (volet « Actions en direct »), écrit le journal, puis se ferme.

## 7. Construction et livraison

| | Windows 11 | macOS 15 |
|---|---|---|
| Chaîne | MSYS2 UCRT64, GCC, Meson (ADR-018) | Clang d'Apple, GTK 4 et SQLite via Homebrew, Meson (ADR-018) |
| Livraison | Archive portable + installeur Inno Setup (ADR-027) | `Kondo.app` dans une image `.dmg`, signée Developer ID et notarisée (ADR-009) |
| Bibliothèques GTK | DLL copiées depuis MSYS2 (ADR-016) | dylib copiées dans le bundle, chemins réécrits |
| CI | GitHub Actions `windows-latest` + MSYS2 | GitHub Actions `macos-15` (Apple Silicon) |

## 8. Points ouverts

1. ~~Droits administrateur sur macOS~~ : tranché, voir ADR-026.
2. ~~Accès complet au disque sur macOS~~ : tranché le 01/12/2026. Kondo le demande au moment de l'analyse, depuis l'écran de revue, seulement si des restes sont inaccessibles. Une maquette est à ajouter.
3. ~~Emplacement des données~~ : tranché, voir ADR-024.
4. ~~Version portable sur macOS~~ : tranché, voir ADR-025.
5. ~~Outil d'installeur Windows~~ : tranché, voir ADR-027.
6. ~~Équivalent macOS des sauvegardes de registre~~ : tranché, voir ADR-028.
7. ~~Équivalents macOS de chaque PBI~~ : rédigés le 01/12/2026, section « macOS » de chaque PBI.
