# Tranche 2 — Écran de revue et analyse des restes

Décidée le 01/12/2026. Deuxième tranche verticale, sur Windows 11 et macOS (ADR-023) : le bouton « Désinstaller N logiciels » ouvre l'écran de revue de la corbeille (maquette 02), avec les restes réellement trouvés et classés. **Aucune suppression** : la tranche valide la détection avant le premier code qui supprime.

## Ce qui est couvert, PBI par PBI

| PBI | Couvert dans la tranche 2 | Reporté |
|---|---|---|
| [F2.3](features/F2-recherche-et-selection-panier-corbeille/F2.3-selection-persistante-et-bandeau.md) | Le bouton « Désinstaller N logiciels » de la barre de sélection devient actif et ouvre la revue | — |
| [F2.4](features/F2-recherche-et-selection-panier-corbeille/F2.4-ecran-revue-il-m-apporte-joie.md) | Panneau qui glisse depuis la droite et occupe tout l'écran ; contenu de la corbeille, taille totale estimée, restes analysés en arrière-plan dès qu'un logiciel est coché ; bouton « Retirer » ; bouton « ← Retour » | Clin d'œil « Il m'apporte de la joie » ; demande d'« Accès complet au disque » sur Mac (maquette Mac à reprendre ensuite) |
| [F3.1](features/F3-analyse-restes/F3.1-recherche-approfondie-restes.md) | Windows : fichiers et dossiers (Program Files, AppData, ProgramData, dossier personnel), clés de registre, services, tâches planifiées, raccourcis du menu Démarrer et du bureau. macOS : fichiers et dossiers de `~/Library` et `/Library`, dossiers cachés du dossier personnel, LaunchAgents, LaunchDaemons, PrivilegedHelperTools, reçus de paquets, icône du Dock | Tâches cron dans WSL (décision du 01/12/2026) ; éléments d'ouverture gérés par macOS (base illisible sans droits root) |
| [F3.2](features/F3-analyse-restes/F3.2-classement-par-niveau-confiance.md) | Classement Sûr / Probable / Incertain ; Sûrs non listés mais comptés, avec « Voir le détail » ; Probables cochés ; Incertains décochés, regroupés en haut | — |
| [F3.3](features/F3-analyse-restes/F3.3-protection-systeme.md) | Liste intégrée d'emplacements système jamais proposés ; un reste qui correspond aussi à un autre logiciel installé n'est jamais proposé | — |
| [F3.4](features/F3-analyse-restes/F3.4-exclusions-utilisateur.md) | — | Réglage des exclusions (avec l'écran des paramètres) |
| [F4.2](features/F4-execution-desinstallation/F4.2-donnees-utilisateur.md) | Interrupteur global « Selon l'éditeur / Tout garder / Tout supprimer » et sélecteur « Données perso. » par logiciel, affiché seulement si des données personnelles sont trouvées ; défaut « Garder » | Exceptions par éditeur (avec les paramètres) |
| [F6.1](features/F6-mode-desinstaller-a-blanc/F6.1-simulation.md) | Bouton « Simuler sans rien supprimer » affiché, inactif | La simulation elle-même |

Le bouton « Désinstaller N logiciels · X Go » de la revue est affiché mais inactif tant que la suppression n'existe pas.

## Fenêtre

Taille minimale 1280 × 800, celle des maquettes, avec toutes les colonnes visibles (ADR-020, décision du 01/12/2026).

## Constats sur un Mac réel (01/12/2026)

L'analyse a été essayée sur une quarantaine d'applications réelles. Les règles retenues sont volontairement prudentes :

- **Sûr** : le bundle ou le dossier d'installation, et les éléments qui portent exactement l'identifiant de l'app (préférences, caches, conteneurs). Exemple : pour CLion, le bundle et `com.jetbrains.CLion.plist`.
- **Probable** : un nom identique à celui de l'app, ou suivi d'une version (`JetBrains/CLion2026.3`, `Google/AndroidStudio2026.2.2`).
- **Incertain** : le nom de l'app parmi d'autres mots (« Docker Desktop », « claude-cli-nodejs »), le domaine de l'éditeur (`com.docker.socket`), le dossier d'un éditeur qui n'a qu'un logiciel installé, et tout dossier caché du dossier personnel (`~/.claude`, `~/.docker`), qui appartient souvent à un outil en ligne de commande.

Cas corrigés pendant l'essai : un nom trouvé au milieu d'un mot (« con**figma**p ») ; les éléments `group.com.apple.*` remontés pour Xcode ; un dossier d'éditeur qui masquait le dossier précis de l'app ; la taille d'un fichier creux (image disque de Docker) comptée au-delà de la place occupée.

Limites connues :

- Les données personnelles sont repérées par le nom des dossiers (« Saves », « My Games », « avd »…) et par les documents des apps sandboxées : un dossier de données au nom quelconque n'est pas reconnu comme personnel.
- Un dossier sans rapport de nom avec l'app n'est pas trouvé (par exemple `~/.android` pour Android Studio).
- Le conteneur d'une app sandboxée est classé Sûr même s'il est volumineux (116 Go pour Docker, qui contient ses images et volumes).
- La couche Windows n'a pas encore été essayée sur un vrai PC : seule la CI l'exécute.
