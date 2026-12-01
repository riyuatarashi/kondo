# ADR-020 — Polices, icônes et fenêtre

- **Statut** : Accepté (28/11/2026).
- **Contexte** : l'interface GTK 4 (ADR-016, ADR-019) doit suivre les maquettes : une police de type Inter, une police à chasse fixe pour le ticket de caisse, des icônes au trait, aucune barre de titre visible et un format de 1280 × 800.
- **Décision** :
  - **Polices** : Inter pour l'interface et JetBrains Mono pour le ticket. Toutes deux sont sous licence OFL et embarquées dans Kondo, sans être installées dans Windows.
  - **Icônes** : le jeu Lucide (licence ISC), en SVG. Seules les icônes utilisées sont embarquées, et elles sont recolorées par le CSS.
  - **Barre de titre** : intégrée au contenu (GtkHeaderBar). Sur macOS, les boutons de fenêtre sont les boutons natifs du système (`gtk_header_bar_set_use_native_controls`, GTK 4.18 ou plus récent), avec le style Liquid Glass de macOS 26 ; décision du 01/12/2026. La barre du haut des maquettes (Kondo, recherche, engrenage) sert de barre de titre, avec les boutons réduire, agrandir et fermer : à droite sous Windows, à gauche sous macOS à la manière des apps Mac (décision du 01/12/2026).
  - **Taille de la fenêtre** : taille minimale 1280 × 800, celle de la maquette, avec toutes les colonnes visibles ; taille mémorisée d'une session à l'autre. Décision du 01/12/2026, qui remplace le minimum de 960 × 640 et le masquage des colonnes secondaires sous 1280 px.
- **Alternatives écartées** : polices de Windows (Segoe UI Variable, Cascadia Mono), plus proches de Windows mais moins fidèles aux maquettes ; icônes Adwaita (style GNOME) ou Fluent (style Windows) ; barre de titre native de Windows ; taille minimale de 960 × 640 avec masquage des colonnes secondaires (première version, remplacée le 01/12/2026) ; interface entièrement adaptative (maquettes supplémentaires).
- **Conséquences** :
  - Sur un écran de portable à 150 % ou sur un écran vertical de 1080 px, la fenêtre peut dépasser l'écran.
  - Les licences OFL et ISC doivent être citées dans les paramètres (À propos) et livrées avec Kondo.
  - Polices : Inter en fichiers statiques (Regular, Medium, SemiBold), car CoreText ne transmet pas à Pango les graisses d'une police variable. Sur macOS, elles sont enregistrées auprès de CoreText avant que GTK ne lise la liste des polices. Le chargement sous Windows reste à vérifier à l'écran.
  - Sous Windows, avec une barre intégrée, les boutons de fenêtre sont dessinés par GTK : la grille d'aimantation de Windows 11 au survol du bouton agrandir n'apparaît pas. Le glisser vers les bords de l'écran et Win + flèches doivent continuer de fonctionner, ce qui est à vérifier.
