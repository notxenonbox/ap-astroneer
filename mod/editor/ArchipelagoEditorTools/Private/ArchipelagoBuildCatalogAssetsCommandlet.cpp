#include "ArchipelagoBuildCatalogAssetsCommandlet.h"

#include "AssetRegistryModule.h"
#include "Dom/JsonObject.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Factories/TextureFactory.h"
#include "HAL/FileManager.h"
#include "ItemCatalogData.h"
#include "ItemType.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Materials/MaterialInterface.h"
#include "MeshDescription.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "StaticMeshAttributes.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "Engine/Blueprint.h"
#include "Engine/BlueprintGeneratedClass.h"

DEFINE_LOG_CATEGORY_STATIC(LogArchipelagoCatalog, Log, All);

namespace {

const TCHAR* kRoot = TEXT("/Game/Mods/AstroneerArchipelago");
const TCHAR* kLogoTexture = TEXT("T_ArchipelagoLogo");
const TCHAR* kLogoMesh = TEXT("SM_ArchipelagoLogo");
// Every vanilla and modded catalog hologram uses this material.
const TCHAR* kCatalogMaterial = TEXT("/Game/Materials/items/printer/printer_blueprint2.printer_blueprint2");

// Ring of six spheres, sized like vanilla/modded catalog holograms (half-extents of 150-300 cm,
// centred on the origin). The ring is tilted so it reads as the logo from any horizontal direction.
constexpr float kRingRadius = 165.f;
constexpr float kSphereRadius = 72.f;
constexpr int32 kSphereRings = 14;     // latitude bands
constexpr int32 kSphereSegments = 20;  // longitude segments

FString PackageNameFor(const FString& Asset) { return FString::Printf(TEXT("%s/%s"), kRoot, *Asset); }

// Deletes any previous file so each asset is regenerated from this source.
UPackage* FreshPackage(const FString& PackageName) {
    const FString Filename =
        FPackageName::LongPackageNameToFilename(PackageName, FPackageName::GetAssetPackageExtension());
    if (IFileManager::Get().FileExists(*Filename)) {
        IFileManager::Get().Delete(*Filename, false, true);
    }
    UPackage* Package = CreatePackage(*PackageName);
    Package->FullyLoad();
    return Package;
}

bool Save(UPackage* Package, UObject* Asset) {
    const FString Filename =
        FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
    FAssetRegistryModule::AssetCreated(Asset);
    Package->MarkPackageDirty();
    if (!UPackage::SavePackage(Package, Asset, RF_Public | RF_Standalone, *Filename)) {
        UE_LOG(LogArchipelagoCatalog, Error, TEXT("Failed to save %s"), *Filename);
        return false;
    }
    UE_LOG(LogArchipelagoCatalog, Display, TEXT("Saved %s"), *Filename);
    return true;
}

UTexture2D* BuildLogoTexture(const FString& PngPath) {
    TArray<uint8> Bytes;
    if (!FFileHelper::LoadFileToArray(Bytes, *PngPath)) {
        UE_LOG(LogArchipelagoCatalog, Error, TEXT("Cannot read logo PNG %s"), *PngPath);
        return nullptr;
    }
    UPackage* Package = FreshPackage(PackageNameFor(kLogoTexture));
    UTextureFactory* Factory = NewObject<UTextureFactory>();
    Factory->AddToRoot();
    Factory->SuppressImportOverwriteDialog();
    const uint8* Data = Bytes.GetData();
    UTexture2D* Texture = Cast<UTexture2D>(Factory->FactoryCreateBinary(
        UTexture2D::StaticClass(), Package, FName(kLogoTexture), RF_Public | RF_Standalone, nullptr, TEXT("png"),
        Data, Data + Bytes.Num(), GWarn));
    Factory->RemoveFromRoot();
    if (Texture == nullptr) {
        UE_LOG(LogArchipelagoCatalog, Error, TEXT("Logo PNG import failed"));
        return nullptr;
    }
    // Same settings as the vanilla ui_icon_* textures: UI group, no mips, uncompressed.
    Texture->LODGroup = TEXTUREGROUP_UI;
    Texture->MipGenSettings = TMGS_NoMipmaps;
    Texture->CompressionSettings = TC_EditorIcon;
    Texture->SRGB = true;
    Texture->PostEditChange();
    return Save(Package, Texture) ? Texture : nullptr;
}

UStaticMesh* BuildLogoMesh() {
    UMaterialInterface* Material = LoadObject<UMaterialInterface>(nullptr, kCatalogMaterial);
    if (Material == nullptr) {
        UE_LOG(LogArchipelagoCatalog, Error, TEXT("Catalog material %s not found"), kCatalogMaterial);
        return nullptr;
    }

    UPackage* Package = FreshPackage(PackageNameFor(kLogoMesh));
    UStaticMesh* Mesh = NewObject<UStaticMesh>(Package, FName(kLogoMesh), RF_Public | RF_Standalone);
    const FName Slot(TEXT("Logo"));
    Mesh->GetStaticMaterials().Add(FStaticMaterial(Material, Slot, Slot));

    FStaticMeshSourceModel& Source = Mesh->AddSourceModel();
    Source.BuildSettings.bRecomputeNormals = false;
    Source.BuildSettings.bRecomputeTangents = true;
    Source.BuildSettings.bGenerateLightmapUVs = false;
    Source.BuildSettings.bUseMikkTSpace = true;

    FMeshDescription* Desc = Mesh->CreateMeshDescription(0);
    FStaticMeshAttributes Attributes(*Desc);
    TVertexAttributesRef<FVector> Positions = Attributes.GetVertexPositions();
    TVertexInstanceAttributesRef<FVector> Normals = Attributes.GetVertexInstanceNormals();
    TVertexInstanceAttributesRef<FVector2D> UVs = Attributes.GetVertexInstanceUVs();
    TPolygonGroupAttributesRef<FName> SlotNames = Attributes.GetPolygonGroupMaterialSlotNames();
    const FPolygonGroupID Group = Desc->CreatePolygonGroup();
    SlotNames[Group] = Slot;

    for (int32 S = 0; S < 6; ++S) {
        const float Angle = FMath::DegreesToRadians(60.f * S + 30.f);
        // Ring plane with normal (1, 1, 1.4): spanned by RingU = (1,-1,0)/sqrt2 and RingV = RingNormal x RingU.
        const FVector RingNormal = FVector(1.f, 1.f, 1.4f).GetSafeNormal();
        const FVector RingU = FVector(1.f, -1.f, 0.f).GetSafeNormal();
        const FVector RingV = FVector::CrossProduct(RingNormal, RingU);
        const FVector Center = kRingRadius * (FMath::Cos(Angle) * RingU + FMath::Sin(Angle) * RingV);

        // Grid of (rings + 1) x (segments + 1) vertex instances; the seam column is duplicated for UVs.
        TArray<FVertexInstanceID> Grid;
        for (int32 R = 0; R <= kSphereRings; ++R) {
            const float Theta = PI * R / kSphereRings;  // 0 = top pole
            for (int32 G = 0; G <= kSphereSegments; ++G) {
                const float Phi = 2.f * PI * G / kSphereSegments;
                const FVector N(FMath::Sin(Theta) * FMath::Cos(Phi), FMath::Sin(Theta) * FMath::Sin(Phi),
                                FMath::Cos(Theta));
                const FVertexID V = Desc->CreateVertex();
                Positions[V] = Center + N * kSphereRadius;
                const FVertexInstanceID I = Desc->CreateVertexInstance(V);
                Normals[I] = N;
                UVs.Set(I, 0, FVector2D(float(G) / kSphereSegments, float(R) / kSphereRings));
                Grid.Add(I);
            }
        }
        auto At = [&](int32 R, int32 G) { return Grid[R * (kSphereSegments + 1) + G]; };
        auto Tri = [&](FVertexInstanceID A, FVertexInstanceID B, FVertexInstanceID C) {
            const FVector PA = Positions[Desc->GetVertexInstanceVertex(A)];
            const FVector PB = Positions[Desc->GetVertexInstanceVertex(B)];
            const FVector PC = Positions[Desc->GetVertexInstanceVertex(C)];
            if ((PB - PA).SizeSquared() < 1e-6f || (PC - PA).SizeSquared() < 1e-6f || (PC - PB).SizeSquared() < 1e-6f) {
                return;  // degenerate (pole)
            }
            // UE front faces satisfy (B-A)x(C-A) pointing against the outward normal.
            const FVector Outward = ((PA + PB + PC) / 3.f - Center).GetSafeNormal();
            if (FVector::DotProduct(FVector::CrossProduct(PB - PA, PC - PA), Outward) > 0.f) {
                Swap(B, C);
            }
            Desc->CreateTriangle(Group, TArray<FVertexInstanceID>{A, B, C});
        };
        for (int32 R = 0; R < kSphereRings; ++R) {
            for (int32 G = 0; G < kSphereSegments; ++G) {
                Tri(At(R, G), At(R + 1, G), At(R + 1, G + 1));
                Tri(At(R, G), At(R + 1, G + 1), At(R, G + 1));
            }
        }
    }

    Mesh->CommitMeshDescription(0);
    // A hologram needs neither navigation nor collision data, and their cooked formats differ between
    // LinuxNoEditor and the Windows game (NavCollision "Serial size mismatch" is a fatal load error).
    Mesh->MarkAsNotHavingNavigationData();
    Mesh->Build(false);
    Mesh->MarkAsNotHavingNavigationData();
    Mesh->SetBodySetup(nullptr);
    Mesh->PostEditChange();
    Mesh->SetBodySetup(nullptr);
    UE_LOG(LogArchipelagoCatalog, Display, TEXT("Logo mesh: %d triangles, bounds %s"), Desc->Triangles().Num(),
           *Mesh->GetBounds().BoxExtent.ToString());
    return Save(Package, Mesh) ? Mesh : nullptr;
}

TArray<int64> CatalogLocationIds(const FString& ManifestPath) {
    TArray<int64> Ids;
    FString Text;
    if (!FFileHelper::LoadFileToString(Text, *ManifestPath)) {
        UE_LOG(LogArchipelagoCatalog, Error, TEXT("Cannot read manifest %s"), *ManifestPath);
        return Ids;
    }
    TSharedPtr<FJsonObject> Root;
    if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root.IsValid()) {
        UE_LOG(LogArchipelagoCatalog, Error, TEXT("Manifest is not valid JSON"));
        return Ids;
    }
    for (const TSharedPtr<FJsonValue>& Value : Root->GetArrayField(TEXT("locations"))) {
        const TSharedPtr<FJsonObject>& Loc = Value->AsObject();
        if (Loc.IsValid() && Loc->GetStringField(TEXT("category")) == TEXT("catalog")) {
            Ids.Add(static_cast<int64>(Loc->GetNumberField(TEXT("id"))));
        }
    }
    return Ids;
}

// A plain UItemType Blueprint: no recipe, no pickup actor, AP icon and hologram. The DLL fills in the
// name, description, cost and catalog position per seed.
bool BuildCatalogProxy(int64 LocationId, UTexture2D* Icon, UStaticMesh* Hologram) {
    const FString Name = FString::Printf(TEXT("AP_Catalog_%lld"), LocationId);
    UPackage* Package = FreshPackage(PackageNameFor(TEXT("Catalog/") + Name));
    UBlueprint* BP = FKismetEditorUtilities::CreateBlueprint(UItemType::StaticClass(), Package, FName(*Name),
                                                             BPTYPE_Normal, UBlueprint::StaticClass(),
                                                             UBlueprintGeneratedClass::StaticClass());
    if (BP == nullptr) {
        UE_LOG(LogArchipelagoCatalog, Error, TEXT("Could not create %s"), *Name);
        return false;
    }
    FKismetEditorUtilities::CompileBlueprint(BP);
    if (BP->Status == BS_Error || BP->GeneratedClass == nullptr) {
        UE_LOG(LogArchipelagoCatalog, Error, TEXT("%s failed to compile"), *Name);
        return false;
    }

    UItemType* CDO = BP->GeneratedClass->GetDefaultObject<UItemType>();
    CDO->Name = FText::FromString(TEXT("Archipelago Item"));
    CDO->TooltipSubtitle = FText::FromString(TEXT("Archipelago Check"));
    CDO->Description = FText::FromString(TEXT("An item for someone in the multiworld."));
    CDO->WidgetIcon = Icon;
    CDO->bCanBeScrapped = false;

    UItemCatalogData* Catalog = NewObject<UItemCatalogData>(CDO, TEXT("ItemCatalogData"),
                                                            RF_Public | RF_ArchetypeObject | RF_Transactional);
    Catalog->bIsCreativeModeOnly = false;
    Catalog->bHiddenUntilUnlocked = false;
    Catalog->bHiddenUntilUnlockedCreativeMode = false;
    // No catalog position: the DLL swaps the stand-in into the real item's slot. With a Category or
    // BaseItemType the game would add it to the catalog a second time.
    Catalog->bIsBaseItem = false;
    Catalog->UnlockCost = 0;
    Catalog->CatalogMesh = Hologram;
    CDO->CatalogData = Catalog;
    CDO->MarkPackageDirty();
    return Save(Package, BP);
}

} // namespace

UArchipelagoBuildCatalogAssetsCommandlet::UArchipelagoBuildCatalogAssetsCommandlet() {
    IsClient = false;
    IsEditor = true;
    IsServer = false;
    LogToConsole = true;
}

int32 UArchipelagoBuildCatalogAssetsCommandlet::Main(const FString& Params) {
    FString ManifestPath, LogoPath;
    if (!FParse::Value(*Params, TEXT("Manifest="), ManifestPath) || !FParse::Value(*Params, TEXT("Logo="), LogoPath)) {
        UE_LOG(LogArchipelagoCatalog, Error, TEXT("Usage: -run=ArchipelagoBuildCatalogAssets -Manifest=<json> -Logo=<png>"));
        return 1;
    }

    UTexture2D* Icon = BuildLogoTexture(LogoPath);
    UStaticMesh* Hologram = BuildLogoMesh();
    if (Icon == nullptr || Hologram == nullptr) {
        return 1;
    }

    const TArray<int64> Ids = CatalogLocationIds(ManifestPath);
    if (Ids.Num() == 0) {
        UE_LOG(LogArchipelagoCatalog, Error, TEXT("No catalog locations in %s"), *ManifestPath);
        return 1;
    }
    // Drop proxies of locations that no longer exist.
    const FString CatalogDir = FPaths::ProjectContentDir() / TEXT("Mods/AstroneerArchipelago/Catalog");
    IFileManager::Get().DeleteDirectory(*CatalogDir, false, true);

    int32 Built = 0;
    for (const int64 Id : Ids) {
        Built += BuildCatalogProxy(Id, Icon, Hologram) ? 1 : 0;
    }
    UE_LOG(LogArchipelagoCatalog, Display, TEXT("Built %d/%d catalog proxies"), Built, Ids.Num());
    return Built == Ids.Num() ? 0 : 1;
}
