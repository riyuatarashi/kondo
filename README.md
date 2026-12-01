# Kondo

Kondo désinstalle proprement tes logiciels, avec tout ce que la désinstallation classique laisse derrière elle. Clin d'œil à Marie Kondo : on passe tout en revue, on garde ce qui apporte de la joie, on jette le reste.

- Windows 11 et macOS 15 (Apple Silicon).
- Écrit en C, interface GTK 4.
- Aucune télémétrie, aucun accès réseau sans ton autorisation.

État : en développement, tranche 1 (liste des logiciels). Rien n'est encore supprimé.

## Compiler

macOS :

```bash
brew install meson ninja gtk4 sqlite
meson setup build
meson compile -C build
./build/app/kondo
```

Windows, dans le terminal MSYS2 UCRT64 :

```bash
pacman -S --needed mingw-w64-ucrt-x86_64-{gcc,meson,ninja,pkgconf,gtk4,sqlite3,gettext-tools}
meson setup build
meson compile -C build
./build/app/kondo.exe
```

Tests du cœur : `meson test -C build`.

## Documentation

Le plan produit, l'architecture et les décisions techniques (ADR) sont dans [docs/](docs/README.md).

## Licence

GPL-3.0-only (voir [LICENSE](LICENSE)). Composants tiers : polices Inter (OFL), icônes Lucide (ISC), µnit (MIT), GTK (LGPL), SQLite (domaine public).
