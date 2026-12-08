#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "ArchipelagoBuildWidgetsCommandlet.generated.h"

/**
 * Generates /Game/Mods/AstroneerArchipelago/WBP_ArchipelagoConnect headlessly.
 *
 *   UE4Editor-Cmd Astro.uproject -run=ArchipelagoBuildWidgets -unattended -nullrhi
 *
 * The widget is pure layout (no Blueprint graph): the UE4SS DLL finds the named child widgets
 * through reflection, polls the buttons and reads/writes the text fields.
 */
UCLASS()
class UArchipelagoBuildWidgetsCommandlet : public UCommandlet {
    GENERATED_BODY()
public:
    UArchipelagoBuildWidgetsCommandlet();
    virtual int32 Main(const FString& Params) override;
};
