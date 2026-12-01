# Hors MVP (Won't pour l'instant)

- **Scan complet du disque** : repérer les fichiers lourds, les trier, conseiller ce qu'on peut supprimer en priorité (caches, vieux fichiers inutilisés), en protégeant les fichiers système.
- **Nettoyage ciblé des outils de développement** : anciennes versions d'IDE JetBrains, caches d'Android Studio et outils similaires.
- **Analyse des dépendances** : savoir précisément quel logiciel utilise quel runtime ou DLL, pour conseiller une suppression sûre même à un utilisateur non averti.
- **Indice de confiance anti-malware** : signaler un exécutable qui ne semble pas provenir de son éditeur.
- **Autres systèmes** : Windows 10, Mac Intel, macOS antérieurs à la version 15, puis d'autres OS.
- **Autres langues** que le français, apportées par la communauté.
- **Ligne de commande** pour scripter les désinstallations.
- **Support lecteur d'écran** au-delà de ce que fournissent les composants.
- **Test automatique après suppression** du registre, pour vérifier que le système fonctionne toujours.
- **Coupure réseau du désinstalleur officiel**, pour limiter sa télémétrie.
- **Thème forcé** clair ou sombre, indépendamment de Windows.
- **Point de restauration Windows avant chaque lot** (décision du 28/11/2026) : limité à un point par 24 h et dépendant de la protection système ; en attendant, le menu de secours signale la restauration à un instant donné de Windows 11 quand elle est active.
- **Scan des restes orphelins** : au lancement, parcourir Program Files, ProgramData, AppData, le registre, les services, les tâches et le reste à la recherche de traces de logiciels déjà désinstallés à la main, avec le même classement par niveau de confiance.
- **Surveillance d'installation** (priorité 1 après le MVP) : installer un logiciel via Kondo, qui enregistre tout ce que l'installeur écrit (fichiers, clés, services, tâches, DLL enregistrées) pour tout retirer à coup sûr plus tard.
- **Base communautaire de profils** (priorité 2 après le MVP) : fichiers de définitions par logiciel (emplacements des restes, outil officiel requis…), alimentés par la communauté sur le modèle des fichiers de langue.
- **Disques virtuels WSL et Docker** : repérer les fichiers .vhdx restés après désinstallation ou devenus trop gros, qui ne rétrécissent jamais seuls.
- **Nettoyage de C:\\Windows\\Installer** : repérer les fichiers MSI et MSP orphelins en les comparant à l'inventaire de Windows Installer, sans jamais rien supprimer à l'aveugle.

Priorité après le MVP : la surveillance d'installation, puis la base communautaire de profils.
