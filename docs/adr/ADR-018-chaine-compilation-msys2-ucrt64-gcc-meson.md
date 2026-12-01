# ADR-018 — Chaîne de compilation : MSYS2 UCRT64, GCC et Meson

- **Statut** : Accepté (28/11/2026).
- **Contexte** : Kondo est écrit en C avec GTK 4 (ADR-016) et compilé sur un PC Windows 11 dédié. Il faut installer GTK, SQLite et leurs dépendances, compiler les ressources (fichiers .ui, CSS, icônes) et les traductions, puis rassembler les DLL à livrer.
- **Décision** : l'environnement MSYS2, dans sa variante UCRT64, fournit GCC, GTK 4 et SQLite via son gestionnaire de paquets (pacman). La construction est décrite avec Meson, le système de construction de GTK.
- **Complément macOS** (01/12/2026, ADR-023) : sur Mac, Kondo est compilé avec le Clang des outils Xcode ; GTK 4, SQLite et Meson viennent de Homebrew. Les bibliothèques sont recopiées dans `Kondo.app` à la livraison. MacPorts est écarté (moins répandu).
- **Alternatives écartées** : MSVC avec GTK recompilé par gvsbuild (installation longue et fragile) ; MSYS2 avec Clang (possible plus tard pour ses outils d'analyse) ; CMake (plus verbeux pour les ressources et les traductions GTK).
- **Conséquences** : environnement reproductible en quelques commandes ; les DLL de GTK sont copiées depuis MSYS2 vers le dossier de livraison. L'intégration continue sur GitHub Actions pourra utiliser la même chaîne.
