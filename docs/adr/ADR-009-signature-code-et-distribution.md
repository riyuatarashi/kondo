# ADR-009 — Signature du code et distribution

- **Statut** : Accepté.
- **Contexte** : un exécutable non signé déclenche l'avertissement SmartScreen. Les certificats classiques sont coûteux pour un petit éditeur ; des offres gratuites existent pour l'open source.
- **Décision** (25/11/2026) : pas de signature pour Windows pour l'instant, la diffusion se faisant entre proches ; l'avertissement SmartScreen « éditeur inconnu » est accepté. La question sera rouverte pour Windows si Kondo est diffusé plus largement.
- **Décision** (01/12/2026) : la version macOS est signée avec un certificat Developer ID et notarisée par Apple dès le MVP (programme Apple Developer, 99 € par an). Sans cela, macOS bloque l'ouverture de Kondo et chaque proche devrait passer par les réglages de confidentialité.
