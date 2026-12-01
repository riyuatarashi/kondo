# ADR-016 — Tout en C, interface en GTK 4 stylée en CSS

- **Statut** : Accepté (28/11/2026). Remplace [ADR-001](ADR-001-coeur-en-c-interface-en-cplusplus-avec-qt.md), [ADR-002](ADR-002-qt-sous-lgpl-lie-dynamiquement.md) et [ADR-010](ADR-010-theme-sombre.md).
- **Contexte** : le product owner veut écrire Kondo en C pur, interface comprise, à condition d'obtenir un rendu fidèle aux maquettes. Les maquettes ont un style moderne de type web, éloigné des contrôles natifs de Windows : cartes arrondies, puces, contrôle segmenté, interrupteur, barre de sélection flottante avec ombre, fond assombri sous les modales, ticket en police à chasse fixe avec bord dentelé, panneau qui glisse depuis la droite. Le style « windows11 » de Qt retenu par ADR-010 ne correspond donc plus au rendu visé.
- **Décision** : tout Kondo est écrit en C. Le cœur (détection, analyse, suppression, journal) reste une bibliothèque en C pur, indépendante de l'interface. L'interface graphique utilise GTK 4, et son apparence est entièrement réglée par une feuille de style CSS propre à Kondo. GTK est sous LGPL : il est livré sous forme de DLL à côté de l'exécutable, pour que l'utilisateur puisse le remplacer.
- **Alternatives écartées** :
  - rendu sur mesure (Clay avec SDL3 ou raylib) : fidélité au pixel, mais saisie de texte, clavier, focus et défilement à écrire soi-même ;
  - Win32 natif : rendu éloigné des maquettes sans tout dessiner à la main, mode sombre non documenté ;
  - Qt Widgets avec feuille de style : rendu fidèle possible, mais interface en C++.
- **Conséquences** :
  - GTK fournit la navigation au clavier (F8.4), la saisie de texte, la gestion des écrans haute résolution et les transitions animées (panneau de revue).
  - Le dossier de livraison grossit d'environ 40 Mo de DLL GTK et de leurs dépendances, ce qui reste compatible avec la version portable et l'installeur.
  - L'aspect n'est pas natif Windows : il suit les maquettes, puis la phase de design.
  - Le suivi automatique du thème clair ou sombre de Windows par GTK 4 est à vérifier. Si GTK ne le gère pas nativement, F8.1 s'applique : thème clair d'abord, thème sombre ensuite.
  - Le passage à macOS est facilité : GTK y fonctionne aussi, et seule la couche système du cœur change.
  - Exception reprise d'ADR-001 : la suppression des applications du Microsoft Store passe par une API WinRT, difficile à appeler en C pur. Elle est confiée à une micro-couche PowerShell, isolée et appelée par le cœur.
