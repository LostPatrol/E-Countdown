// Generate the local interaction HUD and cook it using stock Blueprint interfaces.
#include "CountdownAuthor.h"

#include "AssetRegistry/AssetRegistryState.h"
#include "AssetRegistryModule.h"
#include "Blueprint/SlateBlueprintLibrary.h"
#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetBlueprintGeneratedClass.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "Blueprint/WidgetTree.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/ProgressBar.h"
#include "Components/TextBlock.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/DataAsset.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/HUD.h"
#include "GameFramework/PlayerController.h"
#include "ImageUtils.h"
#include "Interfaces/ISlateRHIRendererModule.h"
#include "K2Node_CallFunction.h"
#include "K2Node_DynamicCast.h"
#include "K2Node_Event.h"
#include "K2Node_ExecutionSequence.h"
#include "K2Node_FunctionEntry.h"
#include "K2Node_FunctionResult.h"
#include "K2Node_IfThenElse.h"
#include "K2Node_Self.h"
#include "K2Node_VariableGet.h"
#include "K2Node_VariableSet.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetMathLibrary.h"
#include "Kismet/KismetStringLibrary.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Kismet/KismetTextLibrary.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "KismetCompiler.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Modules/ModuleManager.h"
#include "Slate/WidgetRenderer.h"
#include "Brushes/SlateColorBrush.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/SBoxPanel.h"
#include "WidgetBlueprint.h"

IMPLEMENT_PRIMARY_GAME_MODULE(FDefaultGameModuleImpl, FSD, "FSD");

namespace
{
// The two local loader entry points share the same state and HUD implementation.
constexpr TCHAR CavePath[] = TEXT("/Game/ECountdown/InitCave");
constexpr TCHAR RigPath[] = TEXT("/Game/ECountdown/InitSpacerig");
constexpr TCHAR LabelPath[] = TEXT("/Game/ECountdown/WBP_Countdown");
// These stock widget classes each own a Blueprint-visible progress bar.
struct HoldBarLayout
{
    const TCHAR* PackagePath;
    const TCHAR* ProgressField;
    const TCHAR* RootField;
};

// Preserve the dedicated hold indicator and support both stock interaction prompts.
constexpr HoldBarLayout HoldBarLayouts[] = {
    {TEXT("/Game/UI/MainOnscreenHUD/HUD_ActionHoldProgress"), TEXT("HoldingProgress"), TEXT("HUD_ActionHoldProgress")},
    {TEXT("/Game/UI/OnScreenIndicators/OnScreenIndicator_UsableItem_WithDescription"), TEXT("Use_Progress"), TEXT("Usable")},
    {TEXT("/Game/UI/OnScreenIndicators/OnScreenIndicator_UsableItem_Simple"), TEXT("ProgressBar_1"), TEXT("BS_UsableItem_384")}
};

// Pair the stock field names with their editor-only reflected declaration.
struct HoldBarBinding
{
    const HoldBarLayout* Layout;
    UClass* WidgetClass;
};
// Each local poll reads the current HUD and advances the estimator several times per displayed tenth.
constexpr TCHAR PollSeconds[] = TEXT("0.0333333");
// Layout dimensions in the original HUD canvas units for an unscaled 16-unit bar.
constexpr int32 LabelFontSize = 16;
constexpr TCHAR ReferenceBarHeight[] = TEXT("16.0");
constexpr TCHAR GapBelowBar[] = TEXT("1.0");
constexpr TCHAR CenterTop[] = TEXT("(X=0.5,Y=0.0)");

// The two stock HUD actors own separate root widget classes and reflected root properties.
struct StockHudLayout
{
    const TCHAR* ActorPath;
    const TCHAR* RootPath;
    const TCHAR* RootField;
    bool bMission;
};

// Read the root from the local player controller's HUD, including the Space Rig override.
constexpr StockHudLayout StockHudLayouts[] = {
    {TEXT("/Game/UI/MainOnscreenHUD/BP_HUD"), TEXT("/Game/UI/MainOnscreenHUD/HUD_Main"), TEXT("HudWidget"), true},
    {TEXT("/Game/UI/HUD_SpaceRig/BP_HUD_SpaceRig"), TEXT("/Game/UI/HUD_SpaceRig/HUD_SpaceRig"), TEXT("HUD"), false}
};

// Reflected editor substitutes for one stock HUD and its widget hierarchy.
struct StockHudBinding
{
    const StockHudLayout* Layout;
    UClass* ActorClass;
    UClass* RootClass;
};

using K2 = UEdGraphSchema_K2;
using KMath = UKismetMathLibrary;
using KString = UKismetStringLibrary;

#include "CountdownGraph.inl"

void SaveAsset(UObject* Asset)
{
    auto* Package = Asset->GetOutermost();
    FAssetRegistryModule::AssetCreated(Asset);
    Package->MarkPackageDirty();
    check(UPackage::SavePackage(Package, Asset, RF_Public | RF_Standalone,
        *FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension())));
}

// Compile a generated graph and optionally save its package for cooking.
void Compile(UBlueprint* Blueprint, bool bSave = false)
{
    FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);
    FCompilerResultsLog Log;
    FKismetEditorUtilities::CompileBlueprint(Blueprint, EBlueprintCompileOptions::None, &Log);
    checkf(Log.NumErrors == 0 && Blueprint->Status != BS_Error, TEXT("Could not compile %s"), *Blueprint->GetPathName());
    if (!bSave) return;
    SaveAsset(Blueprint);
}

// Create either a viewport widget or a loader actor at its final package path.
UBlueprint* Make(const TCHAR* Path, UClass* Parent)
{
    const bool bWidget = Parent->IsChildOf<UUserWidget>();
    return FKismetEditorUtilities::CreateBlueprint(Parent, CreatePackage(Path),
        FName(*FPackageName::GetLongPackageAssetName(Path)), BPTYPE_Normal,
        bWidget ? UWidgetBlueprint::StaticClass() : UBlueprint::StaticClass(),
        bWidget ? UWidgetBlueprintGeneratedClass::StaticClass() : UBlueprintGeneratedClass::StaticClass(), TEXT("ECountdown"));
}

// Add an instance field used by the Blueprint graph.
void Member(UBlueprint* Blueprint, const TCHAR* Name, FName Category, UClass* Class = nullptr)
{
    check(FBlueprintEditorUtils::AddMemberVariable(Blueprint, FName(Name), Type(Category, Class)));
}

// Add a typed graph input to a generated function.
UEdGraphPin* Input(UK2Node_FunctionEntry* Entry, const TCHAR* Name, FName Category, UClass* Class = nullptr)
{
    return Entry->CreateUserDefinedPin(Name, Type(Category, Class), EGPD_Output);
}

// Add a stock member assignment to the execution path.
UEdGraphPin* Store(UEdGraph* Graph, UEdGraphPin* Exec, const TCHAR* Field,
    UEdGraphPin* Value = nullptr, const TCHAR* Literal = nullptr)
{
    auto* Set = Node<UK2Node_VariableSet>(Graph);
    Set->VariableReference.SetSelfMember(FName(Field));
    Set->AllocateDefaultPins();
    Wire(Exec, Set, TEXT("execute"));
    if (Value) Wire(Value, Set, Field);
    if (Literal) Pin(Set, Field)->DefaultValue = Literal;
    return Then(Set);
}

// Return one float or a sentinel from an impure function branch.
void ReturnFloat(UEdGraph* Graph, UEdGraphPin* Exec, const TCHAR* Name, UEdGraphPin* Value = nullptr,
    const TCHAR* Literal = TEXT("0.0"))
{
    auto* Result = Node<UK2Node_FunctionResult>(Graph);
    Result->AllocateDefaultPins();
    auto* Output = Result->CreateUserDefinedPin(Name, Type(K2::PC_Float), EGPD_Input);
    Wire(Exec, Result, TEXT("execute"));
    if (Value) Wire(Value, Output);
    else Output->DefaultValue = Literal;
}

// Select between scalar inputs without executing either returned value twice.
UEdGraphPin* Choose(UEdGraph* Graph, UEdGraphPin* Condition, UEdGraphPin* A,
    UEdGraphPin* B = nullptr, const TCHAR* Default = TEXT("0.0"))
{
    auto* Select = Call(Graph, KMath::StaticClass(), TEXT("SelectFloat"));
    Wire(Condition, Select, TEXT("bPickA"));
    Wire(A, Select, TEXT("A"));
    if (B) Wire(B, Select, TEXT("B"));
    else Pin(Select, TEXT("B"))->DefaultValue = Default;
    return Out(Select);
}

// Compose a local coordinate or uniform text scale.
UEdGraphPin* Vector(UEdGraph* Graph, UEdGraphPin* X, UEdGraphPin* Y)
{
    auto* MakeVector = Call(Graph, KMath::StaticClass(), TEXT("MakeVector2D"));
    Wire(X, MakeVector, TEXT("X"));
    Wire(Y, MakeVector, TEXT("Y"));
    return Out(MakeVector);
}

// Split a coordinate into its measured axes.
UK2Node_CallFunction* Split(UEdGraph* Graph, UEdGraphPin* Value)
{
    auto* Break = Call(Graph, KMath::StaticClass(), TEXT("BreakVector2D"));
    Wire(Value, Break, TEXT("InVec"));
    return Break;
}

// Define the editor substitute for each stock progress-bar import.
UClass* MakeStockBar(const HoldBarLayout& Layout)
{
    auto* BP = Make(Layout.PackagePath, UUserWidget::StaticClass());
    Member(BP, Layout.ProgressField, K2::PC_Object, UProgressBar::StaticClass());
    Compile(BP, true);
    return BP->GeneratedClass;
}

// Declare the stock HUD actor's live root pointer and its three nested prompt fields.
StockHudBinding MakeStockHud(const StockHudLayout& Layout, TArrayView<const HoldBarBinding> Bars)
{
    auto* RootParent = Layout.bMission ? UFSDMainHUDWidget::StaticClass() : UUserWidget::StaticClass();
    auto* Root = Make(Layout.RootPath, RootParent);
    for (const auto& Bar : Bars)
        Member(Root, Bar.Layout->RootField, K2::PC_Object, Bar.WidgetClass);
    Compile(Root, true);

    UClass* RootClass = Root->GeneratedClass;
    auto* Hud = Make(Layout.ActorPath, AHUD::StaticClass());
    auto* RootFieldType = Layout.bMission ? RootParent : RootClass;
    Member(Hud, Layout.RootField, K2::PC_Object, RootFieldType);
    Compile(Hud, true);
    return {&Layout, Hud->GeneratedClass, RootClass};
}

// Build the label as a noninteractive UMG text block with centered justification.
UClass* MakeLabel()
{
    auto* BP = CastChecked<UWidgetBlueprint>(Make(LabelPath, UUserWidget::StaticClass()));
    auto* Caption = BP->WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("SecondsText"));
    Caption->bIsVariable = true;
    auto Font = Caption->Font;
    Font.Size = LabelFontSize;
    Font.OutlineSettings.OutlineSize = 1;
    Caption->SetFont(Font);
    Caption->SetColorAndOpacity(FSlateColor(FLinearColor::White));
    Caption->SetJustification(ETextJustify::Center);
    Caption->SetVisibility(ESlateVisibility::HitTestInvisible);
    BP->WidgetTree->RootWidget = Caption;
    Compile(BP, true);
    return BP->GeneratedClass;
}

#include "CountdownTiming.inl"
#include "CountdownHud.inl"
#include "CountdownFixture.inl"
#include "CountdownPreview.inl"

// Keep only the mod's own packages in the registry presented to the loader.
bool WriteRegistry(const FString& InputPath, const FString& OutputPath)
{
    TUniquePtr<FArchive> InputFile(IFileManager::Get().CreateFileReader(*InputPath));
    FAssetRegistryState State;
    if (!InputFile || !State.Load(*InputFile))
    {
        UE_LOG(LogTemp, Error, TEXT("Could not open cooked registry %s"), *InputPath);
        return false;
    }
    const TSet<FName> Packages{FName(CavePath), FName(RigPath), FName(LabelPath)};
    FAssetRegistrySerializationOptions Options;
    Options.bSerializeAssetRegistry = true;
    Options.bSerializePackageData = true;
    State.PruneAssetData(Packages, {}, Options);
    for (const auto& Package : Packages)
    {
        if (State.GetAssetsByPackageName(Package).Num() > 0) continue;
        UE_LOG(LogTemp, Error, TEXT("Cooked registry is missing %s"), *Package.ToString());
        return false;
    }
    TArray<FAssetData> Entries;
    State.GetAllAssets({}, Entries);
    if (Entries.ContainsByPredicate([&Packages](const FAssetData& Entry) { return !Packages.Contains(Entry.PackageName); }))
        return false;
    TUniquePtr<FArchive> OutputFile(IFileManager::Get().CreateFileWriter(*OutputPath));
    return OutputFile && State.Save(*OutputFile, Options);
}
}

// Generate and exercise the graphs with editor fixtures, or build their filtered registry.
int32 UCountdownAuthorCommandlet::Main(const FString& Params)
{
    FString InputPath, OutputPath;
    if (FParse::Value(*Params, TEXT("PreviewOutput="), OutputPath))
        return RenderPreview(OutputPath) ? 0 : 1;
    if (FParse::Value(*Params, TEXT("RegistryInput="), InputPath) && FParse::Value(*Params, TEXT("RegistryOutput="), OutputPath))
        return WriteRegistry(InputPath, OutputPath) ? 0 : 1;
    TArray<HoldBarBinding> Bars;
    for (const auto& Layout : HoldBarLayouts)
        Bars.Add({&Layout, MakeStockBar(Layout)});
    TArray<StockHudBinding> StockHuds;
    for (const auto& Layout : StockHudLayouts)
        StockHuds.Add(MakeStockHud(Layout, Bars));
    auto* Label = MakeLabel();
    // This editor stub gives the cooked graph a reference to the game's asset.
    auto* UsageSpeed = NewObject<UPawnStat>(CreatePackage(TEXT("/Game/GameElements/PawnStats/PST_UsageSpeed")),
        TEXT("PST_UsageSpeed"), RF_Public | RF_Standalone);
    SaveAsset(UsageSpeed);
    auto* Controller = MakeController(Bars, StockHuds, Label, UsageSpeed);
    Compile(Make(RigPath, Controller), true);
    if (!VerifyCountdown(Controller, UsageSpeed) || !VerifyHudBinding(Controller, Bars, StockHuds, Label)) return 1;
    if (FParse::Param(*Params, TEXT("VerifyHudRendering")) &&
        !VerifyHudRendering(Controller, Bars, StockHuds[0], Label)) return 1;
    UE_LOG(LogTemp, Display, TEXT("E_COUNTDOWN_GENERATED"));
    return 0;
}
