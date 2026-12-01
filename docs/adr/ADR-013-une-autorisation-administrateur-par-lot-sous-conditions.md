# ADR-013 — Une autorisation administrateur par lot, sous conditions

- **Statut** : Accepté. Remplace [ADR-005](ADR-005-droits-administrateur-par-processus-separe.md) (28/11/2026).
- **Contexte** : demander les droits pour chaque désinstalleur est pénible. Mais une autorisation groupée supprime la fenêtre Windows propre à chaque désinstalleur, qui affiche son éditeur et sa signature ; un logiciel malveillant pourrait déclarer un faux désinstalleur.
- **Décision** : une seule demande de droits par lot, précédée de la modale d'explication. Garde-fous : vérification de signature et de signataire, aucun désinstalleur déclaré côté utilisateur lancé en administrateur, désinstalleurs suspects exclus du lot groupé et soumis à une demande séparée.
- **Alternatives écartées** : une demande par désinstalleur (pénible) ; un droit permanent via un service (contraire au principe de contrôle utilisateur, reste à trancher pour le mode automatisation).
