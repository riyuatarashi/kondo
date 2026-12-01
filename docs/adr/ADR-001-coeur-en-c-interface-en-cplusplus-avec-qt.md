# ADR-001 — Cœur en C, interface en C++ avec Qt

- **Statut** : Remplacé par [ADR-016](ADR-016-tout-en-c-interface-gtk-4-css.md) (28/11/2026).
- **Contexte** : le product owner veut apprendre le C et garder un code portable. Les composants natifs Win32 en C pur ont un aspect daté et gèrent mal le thème sombre ; l'interface moderne de Windows 11 vise surtout C++ et C#.
- **Décision** : le cœur (détection, analyse, suppression, journal) est une bibliothèque en C pur avec une interface simple. L'interface graphique est en C++ avec Qt, qui appelle le cœur directement. Le C++ est limité à l'interface.
- **Alternatives écartées** : tout en C avec Win32 (aspect daté) ; tout en C++ (syntaxe non souhaitée).
- **Conséquences** : Qt imite fidèlement les composants de l'OS sans réutiliser exactement les natifs. Le passage à macOS ne touche que la couche système du cœur. Exception : la suppression des applications du Microsoft Store passe par une API WinRT, difficile à appeler en C pur ; elle est confiée à une micro-couche PowerShell, isolée et appelée par le cœur, qui reste en C.
