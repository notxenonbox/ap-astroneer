#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "ArchipelagoBuildCatalogAssetsCommandlet.generated.h"

/**
 * Generates the research-catalog assets of the mod headlessly:
 *
 *   UE4Editor-Cmd Astro.uproject -run=ArchipelagoBuildCatalogAssets -Manifest=<id_manifest.json> -Logo=<png>
 *
 *  - T_ArchipelagoLogo: the catalog/inventory icon, imported from the PNG (the grayscale logo of
 *    the Factorio integration; the game tints WidgetIcons with its own shader).
 *  - SM_ArchipelagoLogo: the catalog hologram, six spheres in a ring, generated procedurally and
 *    rendered with the vanilla catalog material.
 *  - Catalog/AP_Catalog_<location id>: one UItemType Blueprint per catalog location of the
 *    manifest. The DLL swaps these into the research catalog in place of the real blueprints, so
 *    the catalog shows Archipelago checks with the game's own unlock colouring while the real
 *    items are never modified. Only the price is copied from the real item at runtime; the stand-ins
 *    carry no catalog position, or the game would list them a second time.
 */
UCLASS()
class UArchipelagoBuildCatalogAssetsCommandlet : public UCommandlet {
    GENERATED_BODY()
public:
    UArchipelagoBuildCatalogAssetsCommandlet();
    virtual int32 Main(const FString& Params) override;
};
