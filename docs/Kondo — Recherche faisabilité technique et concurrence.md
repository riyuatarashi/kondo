# Kondo — Recherche : faisabilité technique et concurrence

Recherche du 25 novembre 2026, à partir des sites des éditeurs, de la documentation Microsoft, des dépôts open source et des forums (MalwareTips, AskWoody, Eleven Forum, Steam, EA, Docker, JetBrains). Toutes les recommandations sont des propositions à valider par le product owner.

## 1. Verdict en bref

- **Le plan est faisable.** Chaque brique du MVP repose sur des API Windows documentées ou des formats connus. Rien d'impossible, mais plusieurs pièges techniques à anticiper.
- **Quatre points obligent à revoir le plan :**
  1. Le critère de réussite « désinstaller Avast seul, du premier coup » est très risqué : les antivirus se protègent volontairement contre les désinstalleurs tiers.
  2. Supprimer des fichiers avec les droits administrateur dans des dossiers modifiables par l'utilisateur est une faille de sécurité classique (liens et jonctions NTFS). Il faut une exigence de sécurité dédiée.
  3. L'hypothèse « Steam et JetBrains sauvegardent dans le cloud » est en partie fausse : le défaut « supprimer » pour ces éditeurs peut faire perdre des données.
  4. La signature à bas coût de Microsoft n'est pas ouverte aux particuliers en Europe, et l'option gratuite open source exige une licence approuvée OSI, ce qui touche le choix de licence.
- **Concurrence :** le concurrent le plus proche est Bulk Crap Uninstaller (BCU), gratuit, open source et portable. Il fait déjà une grande partie de ce qui est prévu. Kondo doit se différencier par l'expérience, la sécurité et la transparence plutôt que par la seule profondeur du scan.

## 2. Paysage concurrentiel

| Outil | Modèle | Ce qu'il fait de notable |
| --- | --- | --- |
| Revo Uninstaller | Gratuit + Pro payant | Lance le désinstalleur officiel puis scanne les restes en trois modes (sûr, modéré, avancé). Crée un point de restauration. Version Pro : surveillance des installations (« programmes tracés »), base de journaux préparés par l'éditeur pour des logiciels connus, sauvegarde du registre, mode « chasseur » (viser une fenêtre), extensions de navigateur. |
| Bulk Crap Uninstaller (BCU) | Gratuit, open source (Apache 2.0) | Désinstallation par lots et silencieuse, portable, aucune collecte de données. Détecte registre, Microsoft Store, Steam, Chocolatey, Scoop, Oculus, fonctionnalités Windows et applications orphelines dans Program Files. Restes classés par niveau de confiance, sauvegarde du registre, emplacements système interdits. |
| IObit Uninstaller | Freemium, Pro autour de 15 à 20 $ par an | Base de plus de 4 000 « programmes récalcitrants », extensions de navigateur, logiciels groupés (bundleware), applications préinstallées. Résultats inégaux dans les tests de forum. |
| HiBit, Geek, Wise, Uninstalr | Gratuits (certains avec version payante) | HiBit arrive en tête d'un comparatif communautaire des versions gratuites, avec surveillance d'installation. Geek est très léger mais rate des restes. Uninstalr a son propre moteur, gère une quinzaine de types d'applications et avertit qu'un antivirus ne doit pas être retiré par un outil tiers. |
| Microsoft PC Manager | Gratuit, Microsoft | Fonction « Deep Uninstall » qui lance le désinstalleur puis retire restes et clés de registre, avec une approche volontairement prudente. |

### Comment BCU détecte les restes (code ouvert)

- Plusieurs scanners spécialisés : registre, système de fichiers (Program Files, AppData, ProgramData, temp), démarrage (clés Run, dossier Démarrage, tâches planifiées, services), raccourcis cassés, fichiers Prefetch, rapports d'erreur Windows, COM, règles de pare-feu.
- Score de confiance sur quatre niveaux (mauvais, douteux, bon, très bon) calculé à partir de : correspondance floue du nom (algorithme Sift4), profondeur du chemin, nom de l'éditeur, présence dans un dossier connu.
- Malus quand un autre logiciel installé porte un nom proche, pour éviter les faux positifs.
- Dossiers système et emplacements spéciaux de Windows interdits, et refus d'agir sur ses propres fichiers.

C'est très proche des trois niveaux sûr / probable / incertain prévus pour Kondo : l'approche est validée par un outil mature.

### Ce que la concurrence propose et que Kondo n'a pas (à décider)

- Surveillance des installations : enregistrer ce qu'un installeur écrit pour tout retirer plus tard. C'est la méthode la plus fiable.
- Base de profils de restes pour des logiciels connus (journaux préparés de Revo, base d'IObit).
- Extensions de navigateur.
- Point de restauration avant désinstallation.
- Chocolatey, Scoop, fonctionnalités Windows, mises à jour Windows.

### Ce qui peut distinguer Kondo

- Launchers regroupés, avec suppression du launcher sans les jeux et tailles exactes par jeu.
- Reprise exacte après coupure grâce au fichier d'étapes.
- Zéro réseau hors vérification de version.
- Explication claire de chaque demande de droits et règles de sécurité des désinstalleurs.
- Progression réaliste, ticket de caisse, données personnelles gérées par éditeur.
- Prise en compte de WSL et, plus tard, des gros consommateurs cachés (voir section 5).

### IObit Uninstaller en détail (concurrent de référence)

C'est l'outil que le product owner utilisait jusqu'ici : Kondo doit l'égaler, voire le dépasser.

- **Prix :** abonnement annuel, autour de 15 à 20 $ par PC et par an, avec des promotions permanentes et des offres multi-PC.
- **Gratuit :** désinstallation par lots, applications Windows, nettoyage des restes après désinstallation, extensions de navigateur.
- **Pro :** base de plus de 4 000 programmes récalcitrants, nettoyage automatique des restes (y compris ceux laissés par d'autres outils), surveillance d'installation, détection de logiciels malveillants et d'extensions publicitaires, mise à jour des logiciels.
- **Surveillance d'installation :** automatique ou manuelle ; enregistre fichiers, clés, éléments de démarrage, services, tâches planifiées et DLL enregistrées, pour tout annuler à la désinstallation.
- **Software Health :** neuf modules, dont les restes de programmes déjà désinstallés, les logiciels obsolètes, les fichiers d'installation inutiles, les permissions, les notifications intrusives et les programmes qui n'arrivent pas à se désinstaller.
- **Autres :** désinstallation forcée, mode « Easy Uninstall » par glisser, détection des logiciels groupés, déplacement d'applications installées vers un autre disque, broyeur de fichiers, blocage des notifications, point de restauration. Selon AlternativeTo, il détecte aussi les outils de désinstallation officiels des éditeurs.
- **Critiques récurrentes :** relances commerciales agressives dès l'installation, offres d'autres produits IObit proposées pendant l'installation, publicités même pour des clients payants, plaintes sur le renouvellement automatique. Des utilisateurs disent être passés à BCU pour ces raisons.
- **Évolution :** les notes de version récentes se limitent surtout à des améliorations d'algorithmes et à l'agrandissement des bases de données.

**Ce que Kondo doit égaler pour le remplacer :** restes de programmes déjà désinstallés, surveillance d'installation, profils de logiciels récalcitrants, extensions de navigateur, logiciels groupés.

**Là où Kondo peut le dépasser :** aucune publicité ni abonnement, transparence (mode à blanc, journal, explication des droits), fonctionnement hors ligne, gestion fine des launchers et des jeux, reprise après coupure, et une base de profils ouverte et communautaire au lieu d'une base fermée.

## 3. Ce que font les gens à la main (forums)

- **Liste de contrôle habituelle :** Program Files et Program Files (x86), AppData (Local, Roaming, LocalLow), ProgramData, %TEMP%, Documents, registre sous HKLM\\Software, HKLM\\Software\\WOW6432Node et HKCU\\Software, raccourcis, services, tâches planifiées.
- **Consensus :** les restes de registre sont le plus souvent inoffensifs. Les nettoyeurs de registre agressifs sont déconseillés car ils cassent des composants partagés ou des associations de fichiers.
- **Méfiance envers les désinstalleurs tiers :** plusieurs témoignages décrivent un système abîmé après un mode « avancé » (DLL système, pilotes de souris supprimés). Certains utilisateurs ne cochent que les entrées clairement liées au logiciel. Cela confirme l'approche prudente de Kondo.
- **Antivirus :** ils activent une autodéfense qui bloque les outils tiers. Les éditeurs fournissent leurs propres outils de suppression (avastclear, avgclear, ESET Uninstaller, Norton Remove and Reinstall, outil de McAfee). Avast Clear propose de redémarrer en mode sans échec. Kaspersky recommande ces outils officiels comme méthode la plus sûre.

## 4. Faisabilité brique par brique

| Brique | Faisable ? | Comment | Points d'attention |
| --- | --- | --- | --- |
| Inventaire des programmes | Oui | Clés de désinstallation du registre (HKLM 64 et 32 bits, HKCU), Windows Installer. | Masquer les composants système. |
| Microsoft Store / MSIX | Oui, avec réserve | API PackageManager. | API WinRT, pas utilisable simplement en C pur : il faudra une petite couche C++ ou PowerShell. Certains paquets sont marqués non supprimables. Les applications préinstallées (provisionnées) reviennent pour les nouveaux comptes si on ne retire pas aussi leur provisionnement. |
| Steam | Oui, facile | libraryfolders.vdf puis appmanifest de chaque jeu, qui contient la taille sur disque. Désinstallation par steam://uninstall/ID. | Le dossier Steam contient userdata (copie locale des sauvegardes cloud) et souvent steamapps. |
| Epic Games | Oui | Manifestes JSON (.item) dans ProgramData\\Epic\\EpicGamesLauncher\\Data\\Manifests. | Format non officiel, peut changer. |
| EA app | Difficile | La liste des jeux installés est un fichier chiffré (AES) dont la clé dépend du matériel ; une bibliothèque open source l'a décodé par rétro-ingénierie. | Fragile. Prévoir une détection de secours par registre et dossiers. |
| Lancer un désinstalleur et attendre | Oui, avec piège | Lancer, suivre le processus. | Les désinstalleurs NSIS et Inno Setup se recopient dans %TEMP% et rendent la main tout de suite. Il faut attendre les processus enfants (ou l'option NSIS qui l'exécute sur place), sinon Kondo croira avoir fini trop tôt. |
| Vérifier la signature | Oui | WinVerifyTrust, puis CryptQueryObject pour lire le signataire. Exemple en C fourni par Microsoft. | Beaucoup de désinstalleurs légitimes ne sont pas signés (Inno Setup ne signe le sien que si l'éditeur le configure). Pour un MSI, l'exécutable lancé est MsiExec, signé par Microsoft : il faut contrôler le paquet, pas l'exécutable. |
| Désinstalleur déclaré côté utilisateur | Confirmé | — | Faille documentée : une entrée HKCU modifiable sans droits peut faire exécuter un programme arbitraire en administrateur via les Paramètres. Notre règle ADR-013 est justifiée. |
| Suppression avec droits admin | Oui, avec exigence | Ouvrir les fichiers sans suivre les points d'analyse (FILE\_FLAG\_OPEN\_REPARSE\_POINT), vérifier le type avant d'agir, activer RedirectionGuard (Windows 11) sur le processus admin. | Faille classique : une jonction placée dans AppData ou ProgramData redirige la suppression vers un fichier système. Un CVE de 2026 touche précisément le désinstalleur de CCleaner, d'autres ont touché Defender, Avast et AVG. |
| Fichiers verrouillés | Oui | Restart Manager (RmGetList, RmShutdown) pour trouver et fermer les processus ; MoveFileEx avec suppression au redémarrage. | Un dossier marqué n'est supprimé au redémarrage que s'il est vide. Écriture dans une clé système, donc droits admin. |
| Relance après redémarrage | Oui | RunOnce. | La clé RunOnce de HKLM ne s'exécute que pour un administrateur. Kondo démarre sans droits, donc la clé HKCU suffit. Préfixe « \* » pour s'exécuter aussi en mode sans échec. |
| Point de restauration | Partiel | SRSetRestorePoint. | Limité à un point par 24 h et la protection système est souvent désactivée. Nouveauté 2026 : la restauration à un instant donné de Windows 11 crée un point toutes les 24 h, activée par défaut sur les PC non gérés, avec une restauration possible depuis l'environnement de récupération même si Windows ne démarre plus. |
| Taille réelle | Oui, avec définition | Parcours du disque. | Liens physiques (WinSxS), compression, fichiers creux, fichiers OneDrive non téléchargés : la « taille » varie selon l'outil. Il faut définir « espace réellement libéré ». |
| Dernière utilisation | Peu fiable | Prefetch, UserAssist (artefacts d'analyse). | Windows a abandonné cette information car son heuristique était mauvaise. Prefetch peut être désactivé. |
| DLL partagées | Partiel | Clé SharedDLLs, composants Windows Installer. | Compteur ancien et souvent faux. Bon signal d'alerte, pas une preuve. |
| WSL | Oui, avec effet de bord | wsl.exe -l -v pour lister. | Inspecter les crons d'une distribution oblige à la démarrer. Le vrai gain est ailleurs : les disques virtuels ext4.vhdx (Docker Desktop, distributions) restent après désinstallation et ne rétrécissent jamais seuls. |
| Interface Qt | Oui | Style « windows11 » de Qt depuis la 6.7, avec mode sombre. | Windows 11 seulement, contraste critiqué en mode clair ; le style Fusion est l'alternative recommandée par Qt. |

### Désinstallation automatisée des antivirus avec l'outil officiel

| Étape | Faisable ? | Détail |
| --- | --- | --- |
| Détecter qu'un antivirus a besoin de son outil | Oui | Liste maintenue par Kondo (Avast, AVG, ESET, Norton, McAfee…), sur le modèle des listes publiées par ESET et Kaspersky. |
| Obtenir l'outil | Oui, mais réseau | Les outils se téléchargent sur le site de l'éditeur. Les redistribuer avec Kondo poserait un problème de licence. |
| Vérifier la provenance | Oui | Signature Authenticode et signataire attendu, plus URL du domaine officiel. |
| Lancer sans intervention | Non, en général | Avast Clear n'accepte pas de paramètres silencieux et affiche toujours sa question sur le mode sans échec. La dernière version de l'outil McAfee ne s'exécute plus en silence non plus. L'outil ESET refuse de s'exécuter hors mode sans échec et demande une confirmation. |
| Mode sans échec automatisé | Oui, avec risque | bcdedit /set safeboot puis redémarrage ; Kondo se relance via RunOnce préfixé par « \* ». Il faut retirer le drapeau ensuite, sinon le PC redémarre en boucle en mode sans échec. Les rançongiciels utilisent cette même technique : un antivirus encore actif peut considérer Kondo comme suspect. |

**Flux réaliste :** Kondo prépare tout, demande une seule autorisation, redémarre en mode sans échec, se relance, ouvre l'outil officiel où l'utilisateur clique une fois, retire le mode sans échec, redémarre, nettoie les restes et affiche le ticket. Deux redémarrages et un clic, au lieu d'un parcours manuel de plusieurs étapes. Le retrait du mode sans échec doit être inscrit dans le fichier d'étapes avant son activation.

## 5. Angles morts trouvés

1. **Antivirus et logiciels à autodéfense.** Un outil tiers est bloqué par conception. Proposition : détecter ces logiciels, prévenir l'utilisateur et proposer l'outil officiel de l'éditeur, puis nettoyer les restes après ; reformuler le critère MVP sur « Avast ».
2. **Suppression par lien ou jonction.** Proposition : nouveau PBI de sécurité Must (ne jamais suivre de lien, vérifier chaque chemin, RedirectionGuard).
3. **Désinstalleurs qui rendent la main trop tôt.** Proposition : critère d'acceptation qui exige d'attendre tous les processus enfants.
4. **Règle de signature trop stricte.** Proposition : « non signé » déclenche une demande de droits séparée, sans le qualifier de suspect ; « signataire incohérent » reste en rouge ; pour un MSI, vérifier le produit.
5. **Cloud surestimé.** JetBrains Backup and Sync est livré avec l'IDE mais ne fonctionne qu'après connexion à un compte et activation. Steam Cloud dépend de chaque jeu, et le développeur choisit les fichiers synchronisés. Proposition : défaut « garder » partout, sauf si Kondo détecte que la synchronisation est réellement active.
6. **Supprimer Steam efface aussi userdata.** À signaler dans le choix de déplacer, renommer ou tout supprimer.
7. **Applications préinstallées qui reviennent.** Proposition : retirer aussi leur provisionnement, avec explication.
8. **Gros consommateurs hors logiciels :** disques WSL et Docker, fichiers orphelins de C:\\Windows\\Installer (à ne jamais supprimer à la main, il faut comparer à l'inventaire de Windows Installer), anciennes versions JetBrains (l'IDE nettoie lui-même les caches de plus de 180 jours, mais garde configuration et plugins). Proposition : futures features d'optimisation.
9. **Pas de surveillance d'installation.** C'est le point fort des meilleurs concurrents. Proposition : feature hors MVP.
10. **Base de profils de restes.** Idée adaptée à l'open source : des fichiers de définitions par logiciel, alimentés par la communauté, sur le modèle des fichiers de langue.
11. **Menu de secours.** Proposition : s'appuyer sur la restauration à un instant donné de Windows 11 quand elle est active, et le dire à l'utilisateur.
12. **EA app.** Détection fragile, à classer en Should plutôt que Must.
13. **Dernière utilisation.** Afficher seulement si le signal est fiable, sinon masquer.
14. **Licence et signature.** Artifact Signing de Microsoft (environ 10 $ par mois) n'est ouvert aux particuliers qu'aux États-Unis et au Canada ; dans l'UE, seulement aux organisations. SignPath Foundation est gratuit pour l'open source mais exige une licence approuvée OSI, une compilation automatisée depuis le dépôt public, et signe au nom de la fondation ; elle peut refuser les petits projets. Certum propose un certificat open source pour particulier à partir d'environ 49 € par an. Une clause « non commerciale » n'est pas OSI. Les certificats EV ne contournent plus SmartScreen.

## 6. Changements proposés au plan (à valider)

- Ajouter un PBI Must « Suppression sans suivre les liens » dans F5.
- Ajouter dans F4.1 l'attente des processus enfants du désinstalleur.
- Ajouter un PBI « Logiciels protégés » : détection des antivirus, renvoi vers l'outil officiel, nettoyage des restes ensuite.
- Reformuler le critère MVP Avast en conséquence.
- Assouplir F5.4 sur les désinstalleurs non signés, et traiter le cas MSI.
- Passer le défaut des données personnelles à « garder » sauf synchronisation détectée.
- Ajouter dans F1.3 l'avertissement sur userdata de Steam.
- Classer la détection EA en Should.
- Ajouter en Won't : surveillance d'installation, base communautaire de profils, disques WSL et Docker, nettoyage de C:\\Windows\\Installer.
- Mettre à jour ADR-001 (couche WinRT pour le Store), ADR-008 (licence et OSI), ADR-009 (options de signature réelles), ADR-010 (style windows11 de Qt).

## Sources

- [BCU, détection des restes](https://www.mintlify.com/Klocman/Bulk-Crap-Uninstaller/features/junk-cleanup) · [BCU, détection des applications](https://www.mintlify.com/Klocman/Bulk-Crap-Uninstaller/features/application-detection) · [BCU sur AlternativeTo](https://alternativeto.net/software/bulk-crap-uninstaller/about/)
- [Revo Uninstaller, présentation ghacks](https://www.ghacks.net/2008/01/09/revo-uninstaller-program-uninstaller/) · [Revo Pro expliqué, Softpedia](https://www.softpedia.com/blog/revo-uninstaller-pro-explained-usage-video-and-download-505171.shtml)
- [IObit Uninstaller](https://www.iobit.com/en/advanceduninstallerprob.php) · [Comparatif MalwareTips](https://malwaretips.com/threads/uninstaller-clean-up-comparison-free-edition.100666/) · [Comparatif TechSpot](https://www.techspot.com/article/3153-windows-uninstallers/) · [Uninstalr 3.1, Neowin](https://www.neowin.net/software/uninstalr-31/)
- [PC Manager Deep Uninstall](https://windowsloop.com/how-to-deep-uninstall-any-app-in-windows-11-using-pc-manager/)
- [Avast Clear](https://avast.com/uninstall-utility) · [Kaspersky, outils de suppression d'antivirus](https://support.kaspersky.com/3535)
- [Méfiance envers les désinstalleurs tiers, AskWoody](https://askwoody.com/forums/topic/use-third-party-uinstallers-as-last-option) · [Témoignage Revo, Comodo](https://forums.comodo.com/t/revo-uninstaller-important-and-dangerous-flaw/280986)
- [UninstallString HKCU et élévation](https://theevilbit.github.io/posts/uninstallstring_a_possible_lpe_via_social_engineering) · [CVE CCleaner, ZDI](https://zerodayinitiative.com/advisories/ZDI-26-565) · [Mitigations, ZDI](https://www.zerodayinitiative.com/blog/2024/7/29/breaking-barriers-and-assumptions-techniques-for-privilege-escalation-on-windows-part-1) · [RedirectionGuard, Microsoft](https://www.microsoft.com/en-us/msrc/blog/2025/06/redirectionguard-mitigating-unsafe-junction-traversal-in-windows)
- [Restart Manager](https://devblogs.microsoft.com/oldnewthing/20120215-00/?p=8283) · [MoveFileEx](https://learn.microsoft.com/windows/win32/api/winbase/nf-winbase-movefileexa) · [Run et RunOnce](https://learn.microsoft.com/windows/win32/setupapi/run-and-runonce-registry-keys) · [Signatures Authenticode en C](https://learn.microsoft.com/en-US/troubleshoot/windows/win32/get-information-authenticode-signed-executables)
- [NSIS, attente du désinstalleur](https://nsis.sourceforge.io/When_I_use_ExecWait_uninstaller.exe_it_doesn't_wait_for_the_uninstaller) · [Inno Setup, SignedUninstaller](https://jrsoftware.org/ishelp/topic_setup_signeduninstaller.htm)
- [Steam, parsing des manifestes](https://docs.rs/game-detector/0.2.1/src/game_detector/steam.rs.html) · [Epic, manifestes](https://docs.rs/crate/game-detector/0.2.1/source/src/epic_games.rs) · [EA Desktop, fichier chiffré](https://erri120.github.io/posts/2023-01-18)
- [Steam Cloud, aide Steam](https://help.steampowered.com/faqs/view/68D2-35AB-09A9-7678) · [JetBrains Backup and Sync](https://www.jetbrains.com/help/idea/sharing-your-ide-settings.html) · [JetBrains, nettoyage des anciens dossiers](https://jetbrains.com/guide/go/tips/cleanup-unused-ide-directories)
- [Applications provisionnées, Microsoft](https://learn.microsoft.com/en-us/troubleshoot/windows-client/deployment/sysprep-fails-remove-or-update-store-apps) · [PackageManager.RemovePackageAsync](https://learn.microsoft.com/en-us/uwp/api/windows.management.deployment.packagemanager.removepackageasync)
- [Restauration à un instant donné](https://support.microsoft.com/en-US/Windows/Experience/backup-recovery/point-time-restore-for-windows) · [SRSetRestorePoint](https://learn.microsoft.com/en-us/windows/win32/sr/calling-srsetrestorepoint)
- [Taille réelle de WinSxS](https://devblogs.microsoft.com/oldnewthing/20160322-00/?p=93183) · [Dernière utilisation abandonnée](https://devblogs.microsoft.com/oldnewthing/20190730-00/?p=102740) · [SharedDLLs](https://devblogs.microsoft.com/oldnewthing/20260330-00/?p=112175/)
- [Docker, restes après désinstallation](https://docs.docker.com/desktop/uninstall/) · [WSL, vhdx non libéré](https://github.com/microsoft/WSL/issues/9683) · [C:\\Windows\\Installer](https://woshub.com/cleanup-windows-installer/)
- [Qt et mode sombre](https://www.qt.io/blog/dark-mode-on-windows-11-with-qt-6.5) · [Style windows11](https://gitlab.com/OpenMW/openmw/-/issues/7985)
- [Options de signature, Microsoft](https://learn.microsoft.com/windows/apps/package-and-deploy/code-signing-options) · [Réputation SmartScreen](https://learn.microsoft.com/windows/apps/package-and-deploy/smartscreen-reputation) · [SignPath Foundation](https://signpath.org/terms) · [Certum et autres options](https://github.com/FrankRay78/NetPace/wiki/Distribution-and-signing)
