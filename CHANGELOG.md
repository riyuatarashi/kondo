# Changelog

Toutes les modifications notables de Kondo sont consignées dans ce fichier.

Le format suit [Keep a Changelog](https://keepachangelog.com/fr/1.1.0/), et le projet respecte le [versionnage sémantique](https://semver.org/lang/fr/). Aucun tag n'est posé sans mise à jour de ce fichier.

## [Non publié]

### Ajouté

- Liste des logiciels installés sur Windows 11 (registre) et sur macOS (applications .app), sans doublon, avec éditeur, icône, date d'installation et dernière utilisation quand le système les fournit.
- Tailles estimées au lancement, puis mesurées en arrière-plan sans suivre les liens, et mémorisées dans une base SQLite locale.
- Recherche par nom ou éditeur, sans tenir compte des accents ni de la casse.
- Tri par nom, taille, éditeur, date d'installation ou dernière utilisation.
- Sélection conservée entre les recherches, avec une barre qui indique l'espace à libérer.
- Composants système masqués par défaut, affichables après confirmation.
- Taille de la fenêtre mémorisée, jamais sous 1280 × 800.
- Boutons de fenêtre natifs sur macOS.
- Écran des paramètres (Cmd , ou Ctrl , et roue dentée) : tri par défaut, profondeur du scan (Approfondi ou Rapide), composants système, délai maximal d'un désinstalleur, action de fin de lot, service administrateur sur macOS, données personnelles par défaut et exceptions par éditeur (Garder, Supprimer, Demander), dossiers et logiciels exclus, durée de vie des journaux.
- Dossiers exclus jamais proposés comme restes, logiciels exclus impossibles à mettre à la corbeille.
- Écran de revue de la corbeille : panneau qui glisse depuis la droite, restes de chaque logiciel analysés en arrière-plan dès qu'il est coché, classés Sûr, Probable ou Incertain, avec « Retirer », « Voir le détail » et Échap pour revenir.
- Analyse des restes sur Windows (fichiers, registre, services, tâches planifiées, raccourcis) et sur macOS (~/Library, /Library, LaunchAgents et LaunchDaemons, outils d'aide, reçus de paquets, Dock), en lecture seule.
- Garde-fous : jamais un emplacement système, un dossier général ou un élément partagé avec un autre logiciel installé ; données personnelles toujours listées et gardées par défaut, réglables pour tout le lot ou par logiciel.
- Tailles mesurées sur macOS selon la place réellement occupée sur le disque.
- Simulation de la désinstallation : ce que Kondo ferait pour chaque logiciel, vue technique de chaque opération, espace libéré, export du rapport.
- Désinstallation réelle : confirmation fusionnée avec les droits (une seule demande par lot), désinstalleur officiel sous Windows (MSI via Windows Installer, attente de tous ses processus), suppression sans jamais suivre un lien ni une jonction, sauvegarde avant suppression (clés de registre, préférences, services), progression avec « Actions en direct », « Arrêter après ce logiciel » et action de fin de lot, ticket de caisse.
- Processus administrateur revérifiant chaque opération : kondo-helper élevé par le contrôle de compte sous Windows, service SMAppService avec Touch ID sur macOS.
- Désinstalleurs vérifiés par leur signature : non signés soumis à une demande de droits séparée, signés par un autre éditeur soumis à une confirmation explicite.
- App ouverte pendant le lot : demande de fermeture, fermeture forcée ou report en fin de lot.
- Fichier d'étapes et journal technique dans la base locale, sauvegardes rangées par lot.
