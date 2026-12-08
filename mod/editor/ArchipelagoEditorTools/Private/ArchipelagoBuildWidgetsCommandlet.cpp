#include "ArchipelagoBuildWidgetsCommandlet.h"

#include "AssetRegistryModule.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/ButtonSlot.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/EditableTextBox.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/Font.h"
#include "HAL/FileManager.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "WidgetBlueprint.h"
#include "Blueprint/UserWidget.h"
#include "WidgetBlueprintGeneratedClass.h"

DEFINE_LOG_CATEGORY_STATIC(LogArchipelagoWidgets, Log, All);

namespace {

const TCHAR* kPackagePath = TEXT("/Game/Mods/AstroneerArchipelago/WBP_ArchipelagoConnect");
const TCHAR* kAssetName = TEXT("WBP_ArchipelagoConnect");

// Palette
const FLinearColor kPanelBg(0.012f, 0.016f, 0.03f, 0.92f);
const FLinearColor kFieldBg(0.06f, 0.07f, 0.10f, 1.0f);
const FLinearColor kFieldBgHover(0.09f, 0.10f, 0.14f, 1.0f);
const FLinearColor kFieldBgFocus(0.11f, 0.13f, 0.19f, 1.0f);
const FLinearColor kText(0.92f, 0.94f, 0.97f, 1.0f);
const FLinearColor kMuted(0.55f, 0.60f, 0.68f, 1.0f);
const FLinearColor kAccent(0.07f, 0.42f, 0.58f, 1.0f);
const FLinearColor kAccentHover(0.10f, 0.55f, 0.75f, 1.0f);
const FLinearColor kAccentPressed(0.04f, 0.28f, 0.40f, 1.0f);
const FLinearColor kNeutral(0.16f, 0.18f, 0.23f, 1.0f);
const FLinearColor kNeutralHover(0.22f, 0.25f, 0.31f, 1.0f);
const FLinearColor kWarn(0.70f, 0.38f, 0.06f, 1.0f);
const FLinearColor kWarnHover(0.85f, 0.48f, 0.10f, 1.0f);
const FLinearColor kWarnPressed(0.50f, 0.26f, 0.04f, 1.0f);
const FLinearColor kWarnPanel(0.20f, 0.11f, 0.02f, 0.95f);

// A brush with no resource renders as a solid tinted quad. The shipped game has no
// Engine/Content/Slate folder, so the default Slate core brushes must never be relied on.
FSlateBrush Solid(const FLinearColor& Color) {
    FSlateBrush Brush;
    Brush.DrawAs = ESlateBrushDrawType::Image;
    Brush.TintColor = FSlateColor(Color);
    Brush.ImageSize = FVector2D(32.f, 32.f);
    return Brush;
}

FSlateFontInfo Font(int32 Size, const TCHAR* Typeface = TEXT("Regular")) {
    UObject* Roboto = LoadObject<UObject>(nullptr, *UWidget::GetDefaultFontName());
    return FSlateFontInfo(Roboto, Size, FName(Typeface));
}

FButtonStyle ButtonStyle(const FLinearColor& Normal, const FLinearColor& Hovered, const FLinearColor& Pressed) {
    FButtonStyle Style;
    Style.SetNormal(Solid(Normal));
    Style.SetHovered(Solid(Hovered));
    Style.SetPressed(Solid(Pressed));
    Style.SetDisabled(Solid(FLinearColor(0.10f, 0.11f, 0.13f, 1.0f)));
    Style.SetNormalPadding(FMargin(0.f));
    Style.SetPressedPadding(FMargin(0.f));
    return Style;
}

struct FBuilder {
    UWidgetTree* Tree = nullptr;

    template <typename T>
    T* Make(const TCHAR* Name, bool bVariable = false) {
        T* W = Tree->ConstructWidget<T>(T::StaticClass(), FName(Name));
        W->bIsVariable = bVariable;
        return W;
    }

    UTextBlock* Text(const TCHAR* Name, const FString& Value, int32 Size, const FLinearColor& Color,
                     bool bVariable = false, const TCHAR* Typeface = TEXT("Regular")) {
        UTextBlock* T = Make<UTextBlock>(Name, bVariable);
        T->SetText(FText::FromString(Value));
        T->SetFont(Font(Size, Typeface));
        T->SetColorAndOpacity(FSlateColor(Color));
        return T;
    }

    UEditableTextBox* Field(const TCHAR* Name, const FString& Hint, bool bPassword = false) {
        UEditableTextBox* F = Make<UEditableTextBox>(Name, true);
        FEditableTextBoxStyle Style = F->WidgetStyle;
        Style.SetBackgroundImageNormal(Solid(kFieldBg));
        Style.SetBackgroundImageHovered(Solid(kFieldBgHover));
        Style.SetBackgroundImageFocused(Solid(kFieldBgFocus));
        Style.SetBackgroundImageReadOnly(Solid(kFieldBg));
        Style.SetPadding(FMargin(10.f, 7.f));
        Style.SetFont(Font(16));
        Style.SetForegroundColor(FSlateColor(kText));
        Style.SetBackgroundColor(FSlateColor(FLinearColor::White));
        Style.SetReadOnlyForegroundColor(FSlateColor(kMuted));
        F->WidgetStyle = Style;
        F->HintText = FText::FromString(Hint);
        F->IsPassword = bPassword;
        F->SelectAllTextWhenFocused = true;
        F->ClearKeyboardFocusOnCommit = false;
        return F;
    }

    // Button with a centered label; returns the button, label via OutLabel.
    UButton* Button(const TCHAR* Name, const TCHAR* LabelName, const FString& Label, const FButtonStyle& Style,
                    UTextBlock** OutLabel = nullptr) {
        UButton* B = Make<UButton>(Name, true);
        B->WidgetStyle = Style;
        B->SetBackgroundColor(FLinearColor::White);
        UTextBlock* L = Text(LabelName, Label, 15, kText, true, TEXT("Bold"));
        L->SetJustification(ETextJustify::Center);
        if (UPanelSlot* S = B->AddChild(L)) {
            if (UButtonSlot* BS = Cast<UButtonSlot>(S)) {
                BS->SetPadding(FMargin(16.f, 8.f));
                BS->SetHorizontalAlignment(HAlign_Center);
                BS->SetVerticalAlignment(VAlign_Center);
            }
        }
        if (OutLabel != nullptr) {
            *OutLabel = L;
        }
        return B;
    }
};

UVerticalBoxSlot* AddV(UVerticalBox* Box, UWidget* Child, const FMargin& Padding = FMargin(0.f, 0.f, 0.f, 8.f)) {
    UVerticalBoxSlot* S = Box->AddChildToVerticalBox(Child);
    S->SetPadding(Padding);
    S->SetHorizontalAlignment(HAlign_Fill);
    return S;
}

UHorizontalBoxSlot* AddH(UHorizontalBox* Box, UWidget* Child, float Fill, const FMargin& Padding) {
    UHorizontalBoxSlot* S = Box->AddChildToHorizontalBox(Child);
    FSlateChildSize Size(Fill > 0.f ? ESlateSizeRule::Fill : ESlateSizeRule::Automatic);
    Size.Value = Fill > 0.f ? Fill : 1.f;
    S->SetSize(Size);
    S->SetPadding(Padding);
    S->SetVerticalAlignment(VAlign_Center);
    return S;
}

// Labeled input row: fixed-width label + fill field.
void AddFieldRow(FBuilder& B, UVerticalBox* Parent, const TCHAR* RowName, const TCHAR* LabelName,
                 const FString& Label, UEditableTextBox* Field) {
    UHorizontalBox* Row = B.Make<UHorizontalBox>(RowName);
    USizeBox* LabelBox = B.Make<USizeBox>(*FString::Printf(TEXT("%s_LabelBox"), RowName));
    LabelBox->SetWidthOverride(96.f);
    LabelBox->AddChild(B.Text(LabelName, Label, 14, kMuted));
    AddH(Row, LabelBox, 0.f, FMargin(0.f, 0.f, 8.f, 0.f));
    AddH(Row, Field, 1.f, FMargin(0.f));
    AddV(Parent, Row);
}

UWidgetBlueprint* BuildWidget(UPackage* Package) {
    UBlueprint* BP = FKismetEditorUtilities::CreateBlueprint(
        UUserWidget::StaticClass(), Package, FName(kAssetName), BPTYPE_Normal,
        UWidgetBlueprint::StaticClass(), UWidgetBlueprintGeneratedClass::StaticClass(),
        FName(TEXT("ArchipelagoBuildWidgets")));
    UWidgetBlueprint* WBP = Cast<UWidgetBlueprint>(BP);
    if (WBP == nullptr) {
        return nullptr;
    }

    FBuilder B;
    B.Tree = WBP->WidgetTree;

    UCanvasPanel* Root = B.Make<UCanvasPanel>(TEXT("Root"));
    B.Tree->RootWidget = Root;
    // The full-screen canvas must never swallow clicks meant for the game behind the panel.
    Root->SetVisibility(ESlateVisibility::SelfHitTestInvisible);

    // Panel: top-left, auto-sized, fixed width.
    UBorder* Panel = B.Make<UBorder>(TEXT("Panel"), true);
    Panel->SetBrush(Solid(kPanelBg));
    Panel->SetPadding(FMargin(20.f, 18.f));
    UCanvasPanelSlot* PanelSlot = Root->AddChildToCanvas(Panel);
    PanelSlot->SetAnchors(FAnchors(0.f, 0.f));
    PanelSlot->SetPosition(FVector2D(48.f, 48.f));
    PanelSlot->SetAutoSize(true);

    USizeBox* Width = B.Make<USizeBox>(TEXT("PanelWidth"));
    Width->SetWidthOverride(440.f);
    Panel->SetContent(Width);

    UVerticalBox* Col = B.Make<UVerticalBox>(TEXT("Column"));
    Width->SetContent(Col);

    // Header
    UHorizontalBox* Header = B.Make<UHorizontalBox>(TEXT("Header"));
    AddH(Header, B.Text(TEXT("Title"), TEXT("ARCHIPELAGO"), 22, kText, false, TEXT("Bold")), 1.f, FMargin(0.f));
    AddH(Header, B.Text(TEXT("ToggleHint"), TEXT("F10 to hide"), 12, kMuted, true), 0.f, FMargin(0.f));
    AddV(Col, Header, FMargin(0.f, 0.f, 0.f, 4.f));

    UTextBlock* Status = B.Text(TEXT("StatusText"), TEXT("Not connected"), 14, kMuted, true);
    Status->SetAutoWrapText(true);
    AddV(Col, Status, FMargin(0.f, 0.f, 0.f, 14.f));

    // Connection form (collapsible as a whole while a save is locked)
    UVerticalBox* Form = B.Make<UVerticalBox>(TEXT("FormBox"), true);
    AddFieldRow(B, Form, TEXT("ServerRow"), TEXT("ServerLabel"), TEXT("Server"),
                B.Field(TEXT("ServerInput"), TEXT("archipelago.gg:38281")));
    AddFieldRow(B, Form, TEXT("SlotRow"), TEXT("SlotLabel"), TEXT("Slot"),
                B.Field(TEXT("SlotInput"), TEXT("Slot name")));
    AddFieldRow(B, Form, TEXT("PasswordRow"), TEXT("PasswordLabel"), TEXT("Password"),
                B.Field(TEXT("PasswordInput"), TEXT("Optional"), /*bPassword=*/true));
    AddV(Col, Form, FMargin(0.f));

    // Actions
    UHorizontalBox* Actions = B.Make<UHorizontalBox>(TEXT("Actions"));
    AddH(Actions, B.Button(TEXT("ConnectButton"), TEXT("ConnectLabel"), TEXT("Connect"),
                           ButtonStyle(kAccent, kAccentHover, kAccentPressed)),
         1.f, FMargin(0.f, 0.f, 8.f, 0.f));
    AddH(Actions, B.Button(TEXT("HideButton"), TEXT("HideLabel"), TEXT("Hide"),
                           ButtonStyle(kNeutral, kNeutralHover, kAccentPressed)),
         0.f, FMargin(0.f));
    AddV(Col, Actions, FMargin(0.f, 6.f, 0.f, 0.f));

    // Save lock notice + bypass (collapsed unless the loaded save is refused)
    UBorder* Lock = B.Make<UBorder>(TEXT("LockPanel"), true);
    Lock->SetBrush(Solid(kWarnPanel));
    Lock->SetPadding(FMargin(14.f, 12.f));
    UVerticalBox* LockCol = B.Make<UVerticalBox>(TEXT("LockColumn"));
    Lock->SetContent(LockCol);
    AddV(LockCol, B.Text(TEXT("LockTitle"), TEXT("SAVE NOT LINKED"), 15, kWarnHover, true, TEXT("Bold")),
         FMargin(0.f, 0.f, 0.f, 4.f));
    UTextBlock* LockMsg = B.Text(TEXT("LockMessage"), TEXT(""), 14, kText, true);
    LockMsg->SetAutoWrapText(true);
    AddV(LockCol, LockMsg, FMargin(0.f, 0.f, 0.f, 10.f));
    AddV(LockCol, B.Button(TEXT("BypassButton"), TEXT("BypassLabel"), TEXT("Use this save anyway"),
                           ButtonStyle(kWarn, kWarnHover, kWarnPressed)),
         FMargin(0.f));
    Lock->SetVisibility(ESlateVisibility::Collapsed);
    AddV(Col, Lock, FMargin(0.f, 14.f, 0.f, 0.f));

    FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(WBP);
    FKismetEditorUtilities::CompileBlueprint(WBP);
    return WBP;
}

} // namespace

UArchipelagoBuildWidgetsCommandlet::UArchipelagoBuildWidgetsCommandlet() {
    IsClient = false;
    IsEditor = true;
    IsServer = false;
    LogToConsole = true;
}

int32 UArchipelagoBuildWidgetsCommandlet::Main(const FString& Params) {
    const FString Filename = FPackageName::LongPackageNameToFilename(
        kPackagePath, FPackageName::GetAssetPackageExtension());

    // Always regenerate from scratch so the asset matches this source exactly.
    if (IFileManager::Get().FileExists(*Filename)) {
        if (!IFileManager::Get().Delete(*Filename, false, true)) {
            UE_LOG(LogArchipelagoWidgets, Error, TEXT("Could not delete existing %s"), *Filename);
            return 1;
        }
    }

    UPackage* Package = CreatePackage(kPackagePath);
    Package->FullyLoad();

    UWidgetBlueprint* WBP = BuildWidget(Package);
    if (WBP == nullptr) {
        UE_LOG(LogArchipelagoWidgets, Error, TEXT("Failed to create widget blueprint"));
        return 1;
    }
    if (WBP->Status == BS_Error) {
        UE_LOG(LogArchipelagoWidgets, Error, TEXT("Widget blueprint failed to compile"));
        return 1;
    }

    FAssetRegistryModule::AssetCreated(WBP);
    Package->MarkPackageDirty();
    const bool bSaved = UPackage::SavePackage(Package, WBP, RF_Public | RF_Standalone, *Filename);
    if (!bSaved) {
        UE_LOG(LogArchipelagoWidgets, Error, TEXT("Failed to save %s"), *Filename);
        return 1;
    }

    // Report the generated variables so the DLL side can be checked against them.
    if (UClass* Generated = WBP->GeneratedClass) {
        for (TFieldIterator<FObjectProperty> It(Generated, EFieldIteratorFlags::ExcludeSuper); It; ++It) {
            UE_LOG(LogArchipelagoWidgets, Display, TEXT("  variable %s : %s"),
                   *It->GetName(), *It->PropertyClass->GetName());
        }
    }
    UE_LOG(LogArchipelagoWidgets, Display, TEXT("Saved %s"), *Filename);
    return 0;
}
