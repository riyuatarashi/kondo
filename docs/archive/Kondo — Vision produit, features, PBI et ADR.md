# Kondo — Vision produit, features, PBI et ADR

Document de référence produit. Product owner : Timothée. Il sert de source unique pour le développement avec Claude Code, qui le découpera ensuite en dossiers (une feature par dossier, un fichier Markdown par PBI, un fichier par ADR).

## 1. Vision produit

Kondo est un logiciel de désinstallation propre et d'optimisation de stockage. Son nom est un clin d'œil à Marie Kondo : on passe tout en revue, on garde ce qui « apporte de la joie », on jette le reste.

La première version se concentre sur Windows 11 et sur un seul usage : désinstaller des logiciels en profondeur, en supprimant aussi tout ce que la désinstallation classique laisse derrière elle (fichiers, registre, services, tâches planifiées, tâches WSL, raccourcis). D'autres systèmes d'exploitation et d'autres fonctions d'optimisation (scan des gros fichiers, caches) viendront ensuite.

## 2. Persona

L'utilisateur cible est un développeur ou un joueur avec des notions techniques. Il sait ce qu'est un cache, il a peut-être un Android Studio ou plusieurs versions d'un IDE JetBrains qui traînent, et il veut faire de la place sur son disque sans casser son système. Il veut comprendre ce que fait l'outil et garder le contrôle.

## 3. Principes directeurs

- **KISS plutôt que DRY** : on garde les choses simples. Si une solution éprouvée existe, on la réutilise au lieu de réinventer la roue.
- **Personnalisation mesurée** : une option n'est ajoutée que si elle est simple à réaliser et apporte un vrai intérêt.
- **Contrôle total de l'utilisateur** : droits administrateur demandés uniquement au besoin, à chaque fois, jamais conservés, toujours avec une explication claire de leur usage.
- **Aucune télémétrie** : Kondo n'envoie aucune donnée. Aucun accès réseau sans autorisation explicite de l'utilisateur ; les seuls usages prévus sont la vérification de version et le téléchargement d'outils officiels de désinstallation.
- **Tout ou rien** : pas de démo ni de fonctions verrouillées. Le logiciel est soit utilisable en entier, soit pas du tout (a priori gratuit).
- **Sécurité avant tout** : on ne supprime jamais ce qui peut casser le système ou un autre logiciel.
- **Look moderne** : interface sobre, actuelle, avec des composants natifs ou au rendu natif ; la beauté passe après la fonction.

## 4. Périmètre

- **Plateforme** : Windows 11 uniquement au départ. Windows 10 plus tard si besoin, puis macOS et d'autres OS.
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

## 7. Features du MVP

Chaque feature regroupe ses PBI. Chaque PBI porte sa priorité MoSCoW et ses critères d'acceptation.

### F1 — Inventaire des logiciels installés

Kondo détecte tous les logiciels présents sur le PC, les regroupe intelligemment et affiche des tailles fiables.

**PBI F1.1 — Détection complète (Must)** En tant qu'utilisateur, je veux voir tous les logiciels installés, quelle que soit leur origine, afin de pouvoir choisir lesquels supprimer.

- Les programmes classiques (Win32), les applications du Microsoft Store et les jeux des launchers (Steam, Epic Games, EA, et autres) sont listés.
- Aucun logiciel installé n'est absent de la liste, vérifié manuellement par le product owner sur sa machine.
- Aucun doublon n'apparaît.

**PBI F1.2 — Filtre par launcher (Must)** En tant que joueur, je veux filtrer mes jeux par launcher afin de gérer séparément le launcher et chacun des jeux.

- Steam, Epic Games et le Microsoft Store apparaissent chacun comme un filtre de provenance dans le panneau latéral, avec le nombre d'éléments ; la liste affiche alors le launcher et ses jeux, chacun sur sa ligne (le filtre de l'EA app relève du PBI F1.8, en Should). Décision du 28/11/2026 : des filtres plats remplacent l'arbre dépliable.
- Chaque jeu a sa propre taille ; la taille du launcher n'inclut pas celle de ses jeux.
- On peut sélectionner un jeu, plusieurs jeux, ou le launcher seul.

**PBI F1.3 — Suppression d'un launcher sans ses jeux (Must)** En tant que joueur, je veux supprimer un launcher sans perdre mes jeux afin de pouvoir le réinstaller et y réattacher mes jeux.

- Si les jeux sont hors du dossier du launcher, seul le launcher est supprimé.
- Si les jeux sont dans le dossier du launcher, Kondo propose trois choix : déplacer les jeux ailleurs, renommer le dossier pour les réattacher plus tard, ou tout supprimer.
- Aucun jeu n'est supprimé sans choix explicite de l'utilisateur.
- Avant de supprimer Steam, Kondo signale si le dossier userdata (copie locale des sauvegardes cloud et réglages des jeux) existe et indique sa taille.
- userdata suit la règle des données personnelles : gardé par défaut, il est déplacé avec les jeux ou conservé à part pour pouvoir être remis en place à la réinstallation de Steam.
- La même logique s'applique aux autres launchers qui stockent des données utilisateur dans leur propre dossier.

**PBI F1.4 — Informations par logiciel (Must)** En tant qu'utilisateur, je veux voir les informations clés de chaque logiciel afin de décider en connaissance de cause.

- Affichés : nom, icône extraite de l'exécutable, éditeur, taille, date d'installation.
- La date de dernière utilisation est affichée quand Windows la fournit, sinon le champ est masqué.
- Aucune information n'est récupérée sur Internet.

**PBI F1.5 — Tailles fiables en arrière-plan (Must)** En tant qu'utilisateur, je veux des tailles exactes sans attendre au lancement afin d'avoir une vue rapide puis précise.

- Au lancement, les tailles déclarées par Windows s'affichent en grisé avec un indicateur de chargement.
- Un scan en arrière-plan remplace chaque taille par la valeur réelle mesurée sur le disque.
- Les résultats sont stockés avec une empreinte (hash) dans une base locale, dans le dossier de Kondo ; au lancement suivant, seuls les logiciels dont l'empreinte a changé sont rescannés.

**PBI F1.6 — Composants système masqués (Must)** En tant qu'utilisateur, je veux que les pilotes et runtimes (Visual C++, .NET…) soient masqués par défaut afin de ne pas casser mes jeux ou logiciels par erreur.

- Ces composants n'apparaissent pas par défaut.
- Un réglage permet de les afficher, après une confirmation explicite que l'utilisateur comprend les risques.
- Un composant utilisé par plusieurs logiciels n'est jamais proposé à la suppression.

**PBI F1.7 — Applications préinstallées de Windows (Must)** En tant qu'utilisateur, je veux pouvoir supprimer les applications préinstallées (Xbox, Cortana…) afin de libérer de la place.

- Elles sont listées quand Windows permet leur suppression, sélectionnables comme les autres, avec un badge « App Windows préinstallée » et un avertissement sur une possible dégradation de l'expérience Windows. Elles ne sont jamais qualifiées de « protégées » : ce mot est réservé aux logiciels qui exigent l'outil officiel de leur éditeur (F4.11).
- Les composants critiques (comme Edge) ne sont jamais proposés.

**PBI F1.8 — Jeux de l'EA app (Should)** En tant que joueur, je veux retrouver mes jeux EA regroupés sous leur launcher afin de les gérer comme ceux de Steam ou d'Epic.

- Kondo lit la liste des jeux installés par l'EA app quand son format est lisible, et regroupe ces jeux sous une entrée EA app.
- Si la lecture échoue (format chiffré modifié par EA), les jeux EA apparaissent quand même comme programmes classiques s'ils ont une entrée dans le registre, sans être regroupés sous le launcher.
- Un changement de format côté EA ne fait jamais planter Kondo ni disparaître ces jeux de la liste.

### F2 — Recherche et sélection (panier-corbeille)

L'utilisateur trouve vite ses logiciels et les dépose dans une corbeille avant de valider.

**PBI F2.1 — Recherche tolérante (Must)** En tant qu'utilisateur, je veux trouver un logiciel même avec une faute de frappe afin de ne pas perdre de temps.

- La recherche porte sur le nom, l'éditeur et la date d'installation.
- Les fautes de frappe courantes renvoient quand même le bon résultat.
- Les logiciels liés ressortent aussi (exemple : chercher « Minecraft » fait aussi apparaître un outil compagnon de Minecraft).

**PBI F2.2 — Tri (Should)** En tant qu'utilisateur, je veux trier la liste afin de repérer les plus gros logiciels.

- Tri possible par nom, taille, éditeur, date d'installation et dernière utilisation. Le tri par défaut se choisit dans les paramètres et y est conservé.

**PBI F2.3 — Sélection persistante et bandeau (Must)** En tant qu'utilisateur, je veux que ma sélection soit conservée entre plusieurs recherches afin de construire mon lot tranquillement.

- Un logiciel sélectionné le reste même s'il n'est plus affiché par la recherche en cours.
- Dès qu'un logiciel est sélectionné, une barre de sélection apparaît en bas de la liste : nombre de logiciels sélectionnés, espace estimé libéré, bouton « Tout désélectionner » et bouton principal « Désinstaller N logiciels » qui ouvre l'écran de revue. Elle ne recouvre jamais aucun élément, même quand la liste est longue : un espace lui est réservé en fin de liste. Décision du 28/11/2026 : cette barre remplace l'icône de corbeille et l'animation « jeté dans la corbeille ».

**PBI F2.4 — Écran de revue « Il m'apporte de la joie » (Must)** En tant qu'utilisateur, je veux revoir ma corbeille avant de lancer la suppression afin d'éviter une erreur.

- Un clic sur « Désinstaller N logiciels » dans la barre de sélection fait glisser un panneau depuis la droite, qui s'étend jusqu'à occuper tout l'écran. Il liste tout le contenu de la corbeille avec la taille totale estimée et, pour chaque logiciel, les restes déjà analysés en arrière-plan.
- Chaque logiciel peut être retiré de la corbeille avec un bouton explicite « Retirer ». Le clin d'œil « Il m'apporte de la joie » viendra plus tard, en complément, sans nuire à la clarté.

### F3 — Analyse des restes

Kondo trouve tout ce qu'un logiciel laisse derrière lui et classe chaque élément selon la confiance qu'on a dans son lien avec ce logiciel.

**PBI F3.1 — Recherche approfondie des restes (Must)** En tant qu'utilisateur, je veux que Kondo trouve tous les restes d'un logiciel afin de nettoyer vraiment mon disque et mon système.

- Sont recherchés : fichiers et dossiers (Program Files, AppData, ProgramData…), clés de registre, services, tâches planifiées, tâches cron dans WSL, raccourcis du menu Démarrer et du bureau.
- Aucun raccourci cassé ne reste dans le menu Démarrer après la désinstallation.
- Aucun service ni tâche planifiée lié au logiciel ne continue de tourner.

**PBI F3.2 — Classement par niveau de confiance (Must)** En tant qu'utilisateur, je veux que chaque reste soit classé selon le risque afin de ne valider que ce qui mérite mon attention.

- **Sûr** : dans le dossier d'installation ou référencé directement par le logiciel. Supprimé automatiquement, non listé à l'écran, mais inscrit au journal.
- **Probable** : nom ou chemin correspondant au logiciel ou à son éditeur, sans lien direct. Listé et coché par défaut, décochable.
- **Incertain** : simple ressemblance de nom ou fichier dans un dossier partagé. Listé, décoché par défaut, mis en évidence en haut, dans un arbre repliable permettant une sélection groupée.

**PBI F3.3 — Protection du système (Must)** En tant qu'utilisateur, je veux être certain que Kondo ne cassera jamais Windows afin de l'utiliser sereinement.

- Une liste intégrée de fichiers et clés système indispensables n'est jamais proposée à la suppression, même en mode avancé.
- Une dépendance partagée par plusieurs logiciels n'est jamais supprimée.

**PBI F3.4 — Exclusions utilisateur (Must)** En tant qu'utilisateur, je veux définir des dossiers et des logiciels intouchables afin d'éviter toute suppression par inadvertance.

- Les exclusions se gèrent dans les paramètres.
- Un logiciel exclu ne peut pas être ajouté à la corbeille ; un dossier exclu n'est jamais proposé comme reste.

**PBI F3.5 — Profondeur du scan (Should)** En tant qu'utilisateur, je veux régler la profondeur du scan afin d'arbitrer entre vitesse et exhaustivité.

- Le réglage est dans les paramètres ; la valeur par défaut est le scan le plus approfondi.

### F4 — Exécution de la désinstallation

Kondo enchaîne désinstalleur officiel puis nettoyage, un logiciel à la fois, sans jamais perdre le fil.

**PBI F4.1 — Stratégie de désinstallation (Must)** En tant qu'utilisateur, je veux que Kondo combine le désinstalleur officiel et son propre nettoyage afin d'obtenir le résultat le plus propre.

- Si un désinstalleur officiel existe, il est lancé en premier.
- Kondo analyse ensuite les restes et supprime ce que le désinstalleur a laissé.
- Sans désinstalleur officiel, ou s'il échoue, Kondo supprime tout lui-même avec la recherche la plus profonde.
- Un désinstalleur n'est considéré comme terminé que lorsque tous les processus qu'il a lancés, directement ou indirectement, sont terminés.
- Quand le type de désinstalleur le permet, Kondo l'exécute sur place pour éviter qu'il se recopie dans un dossier temporaire (par exemple l'option prévue par NSIS).
- Kondo confirme la fin en vérifiant que l'entrée du logiciel a disparu de la liste des programmes installés et que la surveillance en temps réel des fichiers (voir F4.7) ne détecte plus de suppressions en cours.
- Au-delà d'un délai maximal (10 minutes par défaut, réglable dans les paramètres), le logiciel est marqué en erreur.

**PBI F4.2 — Données utilisateur (Must)** En tant qu'utilisateur, je veux choisir clairement si mes données (sauvegardes, configurations) partent avec le logiciel afin de ne rien perdre par surprise.

- Les caches, fichiers temporaires, logs et configurations par défaut sont toujours supprimés avec le logiciel, sans question. Seules les vraies données personnelles (sauvegardes locales, réglages, profils) sont concernées par les choix suivants.
- Dans l'écran de revue, un interrupteur global à trois positions s'applique au lot : « Selon l'éditeur » (par défaut, applique les réglages de chaque éditeur), « Tout garder », « Tout supprimer ».
- Pour chaque logiciel, un sélecteur « Données perso. » n'apparaît que si des données personnelles ont été trouvées.
- Par défaut, les données personnelles sont gardées, pour tous les éditeurs sans exception. Dans les paramètres, le réglage par défaut (« Garder ») est modifiable, et une liste d'exceptions permet de choisir, éditeur par éditeur, « Garder », « Supprimer » ou « Demander » (Kondo pose la question au moment de la revue) ; un bouton « Ajouter une exception » ajoute un éditeur, une croix le retire. Décision du 28/11/2026.
- Quand l'utilisateur choisit l'inverse du défaut pendant la revue, Kondo propose de mémoriser ce choix comme exception pour cet éditeur.
- Seuls les éditeurs détectés sur la machine peuvent être ajoutés en exception.

**PBI F4.3 — Confirmation finale (Must)** En tant qu'utilisateur, je veux une confirmation claire avant toute suppression afin de mesurer que l'action est définitive.

- La confirmation est fusionnée avec la modale d'explication des droits administrateur (F5.2) : une seule modale centrale, avec un encadré qui indique que tout va disparaître et qu'il n'y a pas de retour en arrière (seules les clés de registre sont sauvegardées), et un bouton « Tout supprimer et demander les droits à Windows ».
- Il n'y a pas de corbeille interne.

**PBI F4.4 — Validation un par un ou globale (Must)** En tant qu'utilisateur, je veux valider chaque élément ou tout d'un coup afin d'adapter le contrôle à mon niveau de confiance.

- La validation se fait dans l'écran de revue : le contenu de la corbeille et les cases cochées constituent la validation du lot.
- Aucune confirmation logiciel par logiciel n'est demandée pendant l'exécution : celui qui veut avancer un par un met un seul logiciel dans la corbeille.

**PBI F4.5 — Un logiciel à la fois (Must)** En tant qu'utilisateur, je veux que les logiciels soient traités l'un après l'autre afin d'éviter tout conflit entre désinstallations.

- Aucune désinstallation n'est lancée en parallèle.

**PBI F4.6 — Logiciel en cours d'exécution (Must)** En tant qu'utilisateur, je veux que Kondo gère un logiciel encore ouvert sans bloquer tout le lot.

- Kondo propose de fermer le logiciel ; après 2 à 3 tentatives, il propose une fermeture forcée.
- Si le logiciel tourne toujours, Kondo attend un délai, passe au logiciel suivant et y revient à la fin.
- Si le second délai échoue aussi, le logiciel est marqué en erreur dans le récapitulatif.

**PBI F4.7 — Progression réaliste (Must)** En tant qu'utilisateur, je veux une barre de progression fidèle afin de savoir où on en est vraiment.

- La progression est calculée sur la liste des éléments que Kondo prévoit de supprimer.
- Pendant le désinstalleur officiel, Kondo surveille le disque et fait avancer la barre à mesure que ces éléments disparaissent.
- La barre ne reste pas figée à 99 % pendant une attente (droits admin, fenêtre du désinstalleur) : l'état en cours est affiché en texte.
- L'écran de progression remplace la revue en plein écran : barre globale (pourcentage et Go libérés), puis chaque logiciel avec son état (en attente, en cours avec sa propre barre, terminé, en erreur, redémarrage requis) et une ligne de détail.
- Un volet repliable « Actions en direct », ouvert la première fois puis dans le dernier état choisi par l'utilisateur (ouvert ou fermé, mémorisé), affiche les opérations au fur et à mesure (fichiers et clés supprimés, services arrêtés, outils lancés avec leur signataire).
- Un bouton « Arrêter après ce logiciel » termine proprement le logiciel en cours puis arrête le lot ; aucun arrêt brutal n'est proposé.
- L'action de fin de lot (ne rien faire, fermer Kondo, veille, redémarrer, éteindre) est visible et modifiable sur cet écran pendant l'exécution.

**PBI F4.8 — Fichier d'étapes et reprise (Must)** En tant qu'utilisateur, je veux que Kondo reprenne exactement là où il s'était arrêté afin de ne rien perdre en cas de redémarrage ou de coupure.

- Avant chaque action, Kondo écrit son intention dans un fichier d'étapes ; après l'action, il note qu'elle est faite.
- Le fichier est stocké dans le dossier de Kondo, jamais en mémoire seule ni dans le dossier temporaire de Windows.
- Après un redémarrage, un plantage ou une coupure de courant, Kondo reprend à l'étape exacte.

**PBI F4.9 — Redémarrages regroupés (Must)** En tant qu'utilisateur, je veux ne redémarrer qu'une fois à la fin du lot afin de gagner du temps.

- Les demandes de redémarrage des désinstalleurs sont reportées à la fin du lot quand c'est possible.
- Kondo s'inscrit dans la clé RunOnce pour se relancer au démarrage suivant.
- Au redémarrage, Kondo revérifie que tout est propre puis affiche le récapitulatif.

**PBI F4.10 — Action de fin de lot (Should)** En tant qu'utilisateur, je veux choisir ce qui se passe une fois le lot terminé afin de laisser Kondo travailler sans moi.

- Choix disponibles : ne rien faire, fermer Kondo, mettre le PC en veille, redémarrer le PC, éteindre le PC.
- **PBI F4.11 — Logiciels protégés et outils officiels (Must)** En tant qu'utilisateur, je veux supprimer un antivirus ou un logiciel à autodéfense en un seul flux afin de ne pas devoir chercher, lancer et enchaîner moi-même l'outil de l'éditeur.
  - Kondo reconnaît les logiciels qui exigent un outil officiel de suppression (Avast, AVG, ESET, Norton, McAfee…), à partir d'une liste maintenue.
  - Une fenêtre explique pourquoi ce logiciel est particulier, affiche le lien de téléchargement officiel et propose deux choix : indiquer le chemin d'un outil déjà téléchargé, ou laisser Kondo le télécharger, ce qui demande une autorisation réseau explicite.
  - Dans les deux cas, Kondo vérifie l'outil avant de l'exécuter, et ne le lance pas si une seule vérification échoue : (1) signature valide de bout en bout, avec chaîne de certificats jusqu'à une autorité reconnue, certificat non révoqué et horodatage valide ; (2) nom exact du signataire identique à celui attendu pour cet outil dans la liste maintenue par Kondo ; (3) empreinte (hash) calculée juste après le téléchargement ou la sélection du fichier, puis recalculée juste avant le lancement : si elle diffère, l'outil n'est pas lancé ; entre ce dernier calcul et le lancement, le fichier reste ouvert par Kondo et verrouillé en écriture, pour qu'aucun autre processus ne puisse le modifier ou le remplacer ; (4) téléchargement uniquement en HTTPS depuis le domaine officiel de l'éditeur. L'empreinte et le signataire sont inscrits dans le journal technique.
  - Si l'outil exige le mode sans échec, Kondo inscrit d'abord le retour au démarrage normal dans le fichier d'étapes, active le mode sans échec, redémarre, se relance, ouvre l'outil, rétablit le démarrage normal, redémarre, nettoie les restes et affiche le ticket.
  - L'utilisateur est prévenu qu'un clic dans l'outil de l'éditeur et deux redémarrages peuvent être nécessaires.
  - Un logiciel protégé passe toujours en dernier dans le lot : les autres logiciels sont désinstallés d'abord, puis Kondo enchaîne la phase en mode sans échec. Décision du 28/11/2026.

### F5 — Droits administrateur

Kondo demande les droits au plus juste, explique pourquoi, et ne les garde jamais.

**PBI F5.1 — Droits à la demande (Must)** En tant qu'utilisateur, je veux que Kondo ne demande les droits administrateur qu'au moment où il en a besoin afin de garder le contrôle total de ma machine.

- Kondo se lance sans droits administrateur.
- Une seule demande de droits est faite au lancement de chaque lot, pour tout le lot ; aucun droit n'est conservé d'un lot à l'autre.
- Les opérations administrateur tournent dans un processus séparé qui exécute une seule tâche puis se ferme.

**PBI F5.2 — Explication avant chaque demande (Must)** En tant qu'utilisateur, je veux savoir précisément pourquoi un droit est demandé afin de décider en connaissance de cause.

- Avant la fenêtre de contrôle de compte de Windows, Kondo affiche sa propre explication détaillant tout ce que le lot va faire : quelles actions, sur quoi, pourquoi.
- L'explication est une modale sur fond assombri, avec un résumé par type d'action, chaque ligne dépliable pour le détail : désinstalleurs officiels lancés avec droits administrateur, fichiers supprimés, clés de registre supprimées (en précisant qu'elles sont sauvegardées et réapplicables), services supprimés complètement, tâches planifiées. Une ligne n'apparaît que si le lot contient ce type d'action.
- Boutons : « Annuler » sans fond, et « Tout supprimer et demander les droits à Windows » avec fond (modale fusionnée avec la confirmation, F4.3), qui déclenche la fenêtre de Windows.
- Le processus administrateur n'exécute que les actions annoncées.

**PBI F5.3 — Mode automatisation complète (Could)** En tant qu'utilisateur, je veux pouvoir laisser tourner un gros lot sans surveillance, par exemple la nuit, afin de retrouver mon PC propre le matin.

- L'option accorde les droits administrateur pour la durée du lot uniquement.
- Un avertissement fort explique l'ampleur des droits accordés et que Kondo n'est pas responsable des actions des désinstalleurs tiers.
- Les droits sont relâchés à la fin du lot.
- Suspendu le 28/11/2026 : retiré des maquettes et des paramètres tant que le mécanisme n'est pas tranché (ADR-013).

**PBI F5.4 — Sécurité des désinstalleurs (Must)** En tant qu'utilisateur, je veux que Kondo n'exécute jamais en administrateur un désinstalleur douteux afin de ne pas compromettre ma machine.

- La signature numérique de chaque désinstalleur est vérifiée, et le signataire doit correspondre à l'éditeur affiché.
- Un désinstalleur déclaré dans la partie du registre propre à l'utilisateur n'est jamais exécuté avec droits administrateur ; il est lancé sans droits.
- Trois niveaux : (1) signé, avec un signataire qui correspond à l'éditeur affiché : inclus dans l'autorisation groupée ; (2) non signé : affiché en orange avec la mention « éditeur non vérifié », exclu de l'autorisation groupée et lancé seulement après une demande de droits séparée, sans être qualifié de suspect ; (3) signé par un autre éditeur que celui affiché : affiché en rouge comme suspect et lancé seulement après une confirmation explicite. Pour un paquet MSI, Kondo vérifie le paquet enregistré par Windows Installer, et non l'exécutable MsiExec.
- Dans la modale, les mentions « avec droits administrateur » sont mises en valeur (orange, gras) et les mentions rassurantes comme « sauvegardées, réapplicables si besoin » en vert.

**PBI F5.5 — Suppression sans suivre les liens (Must)** En tant qu'utilisateur, je veux que Kondo ne puisse jamais être piégé pour supprimer autre chose que ce qui était prévu afin que ses droits administrateur ne deviennent pas une faille.

- Kondo ne suit jamais un lien symbolique ou une jonction pendant une suppression : s'il en rencontre un, il supprime le lien lui-même, jamais sa cible.
- Avant chaque suppression, Kondo vérifie que le chemin réel se trouve bien à l'emplacement prévu.
- Le processus administrateur active la protection RedirectionGuard de Windows 11.
- Un test automatique vérifie qu'une jonction piégée pointant vers un dossier système ne provoque aucune suppression hors de l'emplacement prévu.

### F6 — Mode « désinstaller à blanc »

L'utilisateur voit exactement ce que Kondo fera, sans rien supprimer.

**PBI F6.1 — Simulation (Should)** En tant qu'utilisateur prudent, je veux simuler une désinstallation afin de savoir précisément ce qui sera supprimé et la place gagnée.

- Les boutons « Simuler sans rien supprimer » et « Désinstaller N logiciels » se trouvent uniquement sur l'écran de revue de la corbeille ; la simulation n'est pas le mode par défaut.
- La simulation suppose une suppression entièrement manuelle par Kondo et affiche la taille exacte et la liste des éléments.
- Un message précise que le désinstalleur officiel, s'il existe, peut faire des actions supplémentaires non simulées.
- Aucun fichier, clé ou service n'est modifié.

**PBI F6.2 — Vue technique des opérations (Should)** En tant qu'utilisateur technique, je veux voir la liste exacte des opérations qui seront exécutées auprès de Windows afin de faire confiance à Kondo.

- La vue liste chaque opération telle qu'elle sera exécutée lors de la vraie désinstallation.

### F7 — Récapitulatif et journal

Après chaque lot, un ticket de caisse résume le gain, et un journal technique garde la trace de tout.

**PBI F7.1 — Ticket de caisse (Must)** En tant qu'utilisateur, je veux un récapitulatif clair à la fin afin de voir ce qui a été fait et la place gagnée.

- Le récapitulatif s'affiche dans une modale, sous la forme d'un ticket de caisse réaliste (bande étroite, police à chasse fixe, lignes en pointillés, bord dentelé) : date, heure et durée du lot, une ligne par logiciel avec son statut et les Go libérés, les erreurs éventuelles avec leur raison, le total libéré en gros et le numéro du journal. Trois actions : « Voir le journal technique », « Exporter » et « Terminé », qui ramène à la liste principale.
- Après redémarrage, il s'affiche une fois la revérification terminée.
- Il est archivé avec le journal technique.

**PBI F7.2 — Journal technique (Must)** En tant qu'utilisateur technique, je veux un journal détaillé afin de comprendre et réparer un éventuel problème.

- Le journal liste chaque élément supprimé (y compris ceux classés sûrs) avec son chemin exact, et l'éditeur du logiciel s'il est connu.
- Les clés de registre supprimées y sont sauvegardées dans un format qui permet de les réappliquer.
- La place gagnée n'y figure pas ; elle est dans le ticket.

**PBI F7.3 — Restauration du registre (Should)** En tant qu'utilisateur, je veux pouvoir restaurer des clés de registre supprimées afin de réparer un problème après une désinstallation.

- Un menu de secours permet de choisir un journal et de réappliquer ses clés de registre.
- Pour les suppressions de registre jugées risquées, Kondo propose une sauvegarde avant suppression.

**PBI F7.4 — Durée de vie des journaux (Should)** En tant qu'utilisateur, je veux que les journaux ne s'accumulent pas indéfiniment afin qu'ils ne prennent pas de place.

- Par défaut, un journal est compressé après 40 heures d'utilisation réelle du PC, en gardant la liste de ce qui a été supprimé.
- Par défaut, il est supprimé après 150 heures d'utilisation réelle.
- Les deux seuils sont modifiables dans les paramètres, et l'utilisateur peut vider les journaux manuellement.

### F8 — Interface, paramètres et langue

**PBI F8.1 — Thème (Must)** En tant qu'utilisateur, je veux une interface cohérente avec Windows afin de m'y retrouver immédiatement.

- Si la bibliothèque d'interface le gère nativement, Kondo suit le thème clair ou sombre de Windows.
- Sinon, le thème clair est livré en premier ; le thème sombre et le suivi de Windows viendront ensuite.
- L'interface a un aspect moderne, pas « Windows XP ».

**PBI F8.2 — Version toujours visible (Must)** En tant qu'utilisateur, je veux voir la version de Kondo en permanence afin de savoir tout de suite ce que j'utilise.

- Le numéro de version est affiché en gris clair en bas à droite de la fenêtre, sur toutes les vues, seul sur sa ligne sous tout le reste, pour qu'il ne paraisse pas cliquable.
- Il figure aussi dans les paramètres.

**PBI F8.3 — Chaînes traduisibles (Must)** En tant que contributeur, je veux que tous les textes soient dans des fichiers de langue afin de pouvoir ajouter une traduction facilement.

- Aucun texte visible n'est écrit en dur dans le code.
- Le français est la seule langue livrée ; le sélecteur de langue n'apparaît qu'à partir de deux langues disponibles.

**PBI F8.4 — Navigation au clavier (Must)** En tant qu'utilisateur sans souris, je veux utiliser Kondo au clavier afin de ne jamais être bloqué.

- Tab, Entrée, Espace et les flèches permettent de réaliser tout le parcours, de la sélection au récapitulatif.

**PBI F8.5 — Page des paramètres (Must)** En tant qu'utilisateur, je veux retrouver tous les réglages au même endroit afin d'adapter Kondo à mon usage.

- Regroupe : tri par défaut de la liste, profondeur du scan, délai maximal d'un désinstalleur, exclusions, affichage des composants système, durée de vie des journaux, action de fin de lot, mode automatisation complète, thème (si disponible), version.

### F9 — Mises à jour et distribution

**PBI F9.1 — Vérification de version (Should)** En tant qu'utilisateur, je veux savoir quand une nouvelle version existe afin de rester à jour.

- Désactivée par défaut : Kondo ne vérifie rien tant que l'utilisateur ne l'a pas demandé. Quand il le demande, Kondo fait une simple requête GET vers une URL publique et lisible, dédiée à la version ; deux modes seulement : un bouton « Vérifier maintenant », et une option qui active une vérification automatique une fois par jour.
- Aucune donnée n'est envoyée.
- Tout accès réseau de Kondo nécessite une autorisation explicite de l'utilisateur.

**PBI F9.2 — Version portable (Must)** En tant qu'utilisateur avancé, je veux une version portable afin de lancer Kondo depuis n'importe où, par exemple une clé USB.

- Tout tient dans un seul dossier : exécutable, bibliothèques, base locale, journaux et fichier d'étapes.
- Seule exception : la clé RunOnce temporaire pour la reprise après redémarrage, qui s'efface d'elle-même.
- Supprimer le dossier suffit à désinstaller Kondo.

**PBI F9.3 — Version installable (Must)** En tant qu'utilisateur, je veux installer Kondo classiquement afin de le retrouver dans le menu Démarrer.

- Un installeur place Kondo dans Program Files et crée un raccourci dans le menu Démarrer.
- Kondo se désinstalle proprement lui-même, sans reste.

**PBI F9.4 — Signaler un problème (Must)** En tant qu'utilisateur, je veux signaler un problème en un clic afin d'aider à corriger Kondo sans effort.

- Dans les paramètres (À propos), un bouton « Signaler sur GitHub » ouvre dans le navigateur la page de création d'issue du dépôt, avec un titre et une description préremplis : version de Kondo, version de Windows, résumé du dernier journal.
- Le nom d'utilisateur Windows est masqué dans tout ce qui est prérempli.
- L'utilisateur peut ajouter un texte libre, relit et envoie lui-même depuis son compte GitHub.
- Kondo n'effectue aucun accès réseau pour ce signalement.

## 8. Hors MVP (Won't pour l'instant)

- **Scan complet du disque** : repérer les fichiers lourds, les trier, conseiller ce qu'on peut supprimer en priorité (caches, vieux fichiers inutilisés), en protégeant les fichiers système.
- **Nettoyage ciblé des outils de développement** : anciennes versions d'IDE JetBrains, caches d'Android Studio et outils similaires.
- **Analyse des dépendances** : savoir précisément quel logiciel utilise quel runtime ou DLL, pour conseiller une suppression sûre même à un utilisateur non averti.
- **Indice de confiance anti-malware** : signaler un exécutable qui ne semble pas provenir de son éditeur.
- **Autres systèmes** : Windows 10, puis macOS et d'autres OS.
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

## 9. ADR — Décisions techniques

Chaque ADR suit le même format : statut, contexte, décision, alternatives écartées, conséquences. Statuts possibles : Proposé, Accepté, Remplacé.

### ADR-001 — Cœur en C, interface en C++ avec Qt

- **Statut** : Accepté.
- **Contexte** : le product owner veut apprendre le C et garder un code portable. Les composants natifs Win32 en C pur ont un aspect daté et gèrent mal le thème sombre ; l'interface moderne de Windows 11 vise surtout C++ et C#.
- **Décision** : le cœur (détection, analyse, suppression, journal) est une bibliothèque en C pur avec une interface simple. L'interface graphique est en C++ avec Qt, qui appelle le cœur directement. Le C++ est limité à l'interface.
- **Alternatives écartées** : tout en C avec Win32 (aspect daté) ; tout en C++ (syntaxe non souhaitée).
- **Conséquences** : Qt imite fidèlement les composants de l'OS sans réutiliser exactement les natifs. Le passage à macOS ne touche que la couche système du cœur. Exception : la suppression des applications du Microsoft Store passe par une API WinRT, difficile à appeler en C pur ; elle est confiée à une micro-couche PowerShell, isolée et appelée par le cœur, qui reste en C.

### ADR-002 — Qt sous LGPL, lié dynamiquement

- **Statut** : Accepté.
- **Contexte** : la version gratuite de Qt est sous LGPL, qui exige que l'utilisateur puisse remplacer Qt.
- **Décision** : Qt est livré sous forme de DLL à côté de l'exécutable.
- **Conséquences** : compatible avec la version portable et l'installeur ; dossier de livraison un peu plus lourd.

### ADR-003 — Fichier d'étapes à écriture anticipée

- **Statut** : Accepté.
- **Contexte** : une désinstallation peut être interrompue par un redémarrage, un plantage ou une coupure de courant.
- **Décision** : avant chaque action, son intention est écrite dans un fichier du dossier de Kondo ; après, son achèvement. Pas de traitement parallèle.
- **Conséquences** : reprise exacte possible ; l'absence de parallélisme simplifie le fichier et évite les conflits entre désinstallations.

### ADR-004 — Désinstalleur officiel d'abord

- **Statut** : Accepté.
- **Contexte** : le désinstalleur officiel gère mieux pilotes, services et licences, mais laisse des restes et peut faire de la télémétrie.
- **Décision** : lancer le désinstalleur officiel s'il existe, puis nettoyer les restes ; sinon, suppression manuelle complète.
- **Conséquences** : la progression du désinstalleur officiel n'est pas contrôlée, d'où la surveillance du disque. La télémétrie des désinstalleurs tiers reste possible.

### ADR-005 — Droits administrateur par processus séparé

- **Statut** : Accepté.
- **Contexte** : la fenêtre de contrôle de compte de Windows accorde tous les droits d'un coup, sans détail.
- **Décision** : Kondo tourne sans droits ; chaque opération privilégiée est déléguée à un petit processus administrateur qui fait une seule tâche, précédée d'une explication de Kondo.
- **Conséquences** : plusieurs demandes de droits par lot, assumées pour garder le contrôle.

### ADR-006 — Relance par la clé RunOnce

- **Statut** : Accepté.
- **Contexte** : Kondo doit se relancer après redémarrage, même en version portable.
- **Décision** : utiliser la clé de registre RunOnce, qui s'efface après usage. Seule exception à la règle « tout dans le dossier ».

### ADR-007 — Windows 11 uniquement au départ

- **Statut** : Accepté.
- **Décision** : cibler Windows 11 seul. Windows 10 sera envisagé plus tard ; en C avec l'API Windows, l'écart devrait être faible.

### ADR-008 — Licence

- **Statut** : Proposé, avec une préférence pour la GPL (non définitif).
- **Contexte** : le product owner veut que Kondo reste gratuit pour tous, non revendable, que tout dérivé soit redistribué gratuitement, et que le projet d'origine soit toujours cité. La licence NCSA envisagée est en réalité permissive et autorise la revente.
- **Options** : une licence copyleft (famille GPL), éventuellement avec une clause non commerciale ; ou une licence exigeant l'autorisation de l'auteur pour toute réutilisation.
- **Point d'attention** : la compatibilité avec la LGPL de Qt. Préférence actuelle : la GPL, approuvée OSI, gratuite pour tous et qui oblige les dérivés à rester ouverts. Une clause « non commerciale » ne serait pas approuvée OSI, ce qui fermerait la porte à une signature gratuite via SignPath si elle devenait utile un jour.

### ADR-009 — Signature du code et distribution

- **Statut** : Accepté.
- **Contexte** : un exécutable non signé déclenche l'avertissement SmartScreen. Les certificats classiques sont coûteux pour un petit éditeur ; des offres gratuites existent pour l'open source.
- **Options** : Décision du 25/11/2026 (statut Accepté) : pas de signature pour Windows pour l'instant, la diffusion se faisant entre proches ; l'avertissement SmartScreen « éditeur inconnu » est accepté. La version macOS sera signée proprement le moment venu ; la question sera rouverte si Kondo est diffusé plus largement.

### ADR-010 — Thème sombre

- **Statut** : Accepté.
- **Contexte** : le suivi du thème Windows dépend du support offert par Qt.
- **Options** : Décision : adopter le style « windows11 » de Qt (disponible depuis Qt 6.7), qui suit automatiquement le thème clair ou sombre de Windows ; le style Fusion sert de solution de secours si le contraste du mode clair déplaît.

### ADR-011 — Format de la base locale et des journaux

- **Statut** : Accepté.
- **Contexte** : il faut stocker les tailles et empreintes, le fichier d'étapes et les journaux avec sauvegarde du registre, dans le dossier de Kondo.
- **Décision** : toutes les données sont dans une base SQLite unique, y compris le fichier d'étapes et les journaux. Seules les sauvegardes de clés de registre sont aussi conservées en fichiers .reg Windows, réimportables d'un double-clic. Un bouton d'export génère des fichiers texte lisibles depuis la base, à la demande.
- **Alternatives écartées** : fichiers JSON ou texte comme stockage principal (robustesse aux coupures à gérer soi-même).
- **Conséquences** : SQLite, écrit en C et éprouvé, garantit la robustesse aux coupures de courant ; une seule source de vérité.

### ADR-012 — Serveur de vérification de version

- **Statut** : Accepté.
- **Contexte** : la vérification quotidienne a besoin d'une URL publique et lisible.
- **Décision** : utiliser les releases GitHub du projet, via l'URL publique de la dernière version.
- **Alternatives écartées** : un fichier statique sur un serveur personnel (hébergement à maintenir).
- **Conséquences** : dépendance à GitHub, assumée puisque le téléchargement de Kondo s'y fera aussi.

### ADR-013 — Une autorisation administrateur par lot, sous conditions

- **Statut** : Accepté.
- **Contexte** : demander les droits pour chaque désinstalleur est pénible. Mais une autorisation groupée supprime la fenêtre Windows propre à chaque désinstalleur, qui affiche son éditeur et sa signature ; un logiciel malveillant pourrait déclarer un faux désinstalleur.
- **Décision** : une seule demande de droits par lot, précédée de la modale d'explication. Garde-fous : vérification de signature et de signataire, aucun désinstalleur déclaré côté utilisateur lancé en administrateur, désinstalleurs suspects exclus du lot groupé et soumis à une demande séparée.
- **Alternatives écartées** : une demande par désinstalleur (pénible) ; un droit permanent via un service (contraire au principe de contrôle utilisateur, reste à trancher pour le mode automatisation).

### ADR-014 — Accès réseau uniquement sur autorisation

- **Statut** : Accepté.
- **Contexte** : Kondo doit rester hors ligne par principe, mais deux besoins réseau existent : la vérification de version et le téléchargement d'outils officiels de suppression (antivirus).
- **Décision** : aucun accès réseau par défaut. La vérification de version n'a lieu qu'à la demande de l'utilisateur. Le téléchargement d'un outil officiel n'a lieu qu'après autorisation explicite, depuis le lien officiel affiché ; l'utilisateur peut aussi fournir l'outil lui-même. Tout outil est vérifié (éditeur, signature, empreinte) avant exécution.
- **Alternatives écartées** : vérification automatique quotidienne par défaut ; redistribution des outils avec Kondo (licences des éditeurs).
- **Conséquences** : Kondo fonctionne entièrement hors ligne si l'utilisateur le souhaite ; la liste des outils et de leurs liens officiels doit être maintenue.

### ADR-015 — Signalement de problème par issue GitHub préremplie

- **Statut** : Accepté (28/11/2026).
- **Contexte** : le product owner veut un signalement en un clic, avec le journal. L'API GitHub exige un compte connecté ; un jeton embarqué dans l'exécutable serait extrait et détourné, et un serveur relais serait à héberger. Le journal contient des chemins avec le nom d'utilisateur et la liste des logiciels, alors qu'une issue est publique.
- **Décision** : Kondo ouvre dans le navigateur l'URL de création d'issue du dépôt, avec titre et description préremplis (version, Windows, résumé du journal anonymisé). L'utilisateur relit, complète et envoie avec son propre compte GitHub.
- **Alternatives écartées** : serveur relais (hébergement, anti-spam, accès réseau de Kondo) ; connexion OAuth à GitHub dans Kondo (développement plus lourd, jeton à stocker).
- **Conséquences** : aucun accès réseau de Kondo, ADR-014 respecté. Il faut un compte GitHub pour signaler. La longueur d'une URL limite le résumé : le journal complet reste à joindre à la main si besoin.
