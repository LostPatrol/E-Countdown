// Exercise the generated Blueprint bytecode without starting the game.

// Resolve a field from an editor-generated fixture or K2 function signature.
template <class Property>
Property* FixtureField(UStruct* Owner, const TCHAR* Name)
{
    auto* Field = FindFProperty<Property>(Owner, Name);
    check(Field);
    return Field;
}

// Set or read a typed K2 call parameter by its reflected name.
template <class Property, class Value>
Value& FixtureParam(UFunction* Function, FStructOnScope& Args, const TCHAR* Name)
{
    return *FixtureField<Property>(Function, Name)->template ContainerPtrToValuePtr<Value>(Args.GetStructMemory());
}

// Verify perk and participant changes, pulse interpolation, and fresh-session resets.
bool VerifyCountdown(UClass* Controller)
{
    auto* Actor = Controller->GetDefaultObject();
    auto* Single = NewObject<USingleUsableComponent>();
    auto* Pawn = GetMutableDefault<APlayerCharacter>();
    auto* Stats = NewObject<UPawnStatsComponent>();
    Pawn->PawnStatsComponent = Stats;
    Single->UseSpeedStat = NewObject<UPawnStat>();
    Single->useDuration = 15.0f;
    Single->CoopUse = true;
    Single->CoopUseMultiplier = 0.5f;
    Single->userCount = 1;

    const auto Nominal = [&]() {
        auto* Function = Actor->FindFunction(TEXT("GetNominalRate"));
        FStructOnScope Args(Function);
        FixtureParam<FObjectProperty, UObject*>(Function, Args, TEXT("Usable")) = Single;
        FixtureParam<FObjectProperty, UObject*>(Function, Args, TEXT("Pawn")) = Pawn;
        Actor->ProcessEvent(Function, Args.GetStructMemory());
        return FixtureParam<FFloatProperty, float>(Function, Args, TEXT("Rate"));
    };
    const auto Estimate = [&](UObject* Source, float Progress, float Now, float Rate) {
        auto* Function = Actor->FindFunction(TEXT("UpdateEstimate"));
        FStructOnScope Args(Function);
        FixtureParam<FObjectProperty, UObject*>(Function, Args, TEXT("Source")) = Source;
        FixtureParam<FFloatProperty, float>(Function, Args, TEXT("Progress")) = Progress;
        FixtureParam<FFloatProperty, float>(Function, Args, TEXT("Now")) = Now;
        FixtureParam<FFloatProperty, float>(Function, Args, TEXT("Nominal")) = Rate;
        Actor->ProcessEvent(Function, Args.GetStructMemory());
        return FixtureParam<FFloatProperty, float>(Function, Args, TEXT("Seconds"));
    };
    const auto Matches = [](const TCHAR* Row, float Actual, float Expected) {
        const bool bPass = FMath::IsNearlyEqual(Actual, Expected, 0.012f);
        UE_LOG(LogTemp, Display, TEXT("E_COUNTDOWN_FIXTURE %s actual=%.4f expected=%.4f %s"),
            Row, Actual, Expected, bPass ? TEXT("PASS") : TEXT("FAIL"));
        return bPass;
    };

    bool bPassed = Matches(TEXT("starting estimate"), Estimate(Single, 0.18f, 10.0f, Nominal()), 12.3f);
    bPassed &= Matches(TEXT("advancing"), Estimate(Single, 0.20f, 10.3f, Nominal()), 12.0f);
    Single->userCount = 2;
    bPassed &= Matches(TEXT("join at same progress"), Estimate(Single, 0.20f, 10.31f, Nominal()), 8.0f);
    Stats->FixtureSpeed = 1.25f;
    bPassed &= Matches(TEXT("perk at same progress"), Estimate(Single, 0.20f, 10.32f, Nominal()), 6.4f);
    Single->userCount = 1;
    bPassed &= Matches(TEXT("leave at same progress"), Estimate(Single, 0.20f, 10.33f, Nominal()), 9.6f);
    bPassed &= Matches(TEXT("completed"), Estimate(Single, 1.0f, 10.34f, Nominal()), 0.0f);

    // An action with no explicit duration still follows its observed progress.
    auto* Generic = NewObject<UContinuousUsableComponent>();
    bPassed &= Matches(TEXT("waiting for first pulse"), Estimate(Generic, 0.20f, 20.0f, 0.0f), -1.0f);
    bPassed &= Matches(TEXT("sampled pulse"), Estimate(Generic, 0.30f, 20.5f, 0.0f), 3.5f);
    bPassed &= Matches(TEXT("between pulses"), Estimate(Generic, 0.30f, 20.75f, 0.0f), 3.25f);
    bPassed &= Matches(TEXT("stale progress"), Estimate(Generic, 0.30f, 21.6f, 0.0f), -1.0f);
    Pawn->PawnStatsComponent = nullptr;
    return bPassed;
}

// Exercise visible-bar selection and verify the context widgets only count the local player's hold.
bool VerifyHoldBars(UClass* Controller, TArrayView<const HoldBarBinding> Bindings)
{
    auto* Instance = Controller->GetDefaultObject();
    TArray<UProgressBar*> Bars;
    TArray<USizeBox*> Panels;
    for (const auto& Binding : Bindings)
    {
        auto* Hud = NewObject<UUserWidget>(GetTransientPackage(), Binding.WidgetClass);
        Hud->SetVisibility(ESlateVisibility::HitTestInvisible);
        auto* Panel = NewObject<USizeBox>(Hud);
        auto* Bar = NewObject<UProgressBar>(Hud);
        Panel->AddChild(Bar);
        Panels.Add(Panel);
        Bars.Add(Bar);
        FixtureField<FObjectProperty>(Binding.WidgetClass, Binding.Layout->ProgressField)
            ->SetObjectPropertyValue_InContainer(Hud, Bar);
        FixtureField<FObjectProperty>(Controller, Binding.Layout->CacheField)
            ->SetObjectPropertyValue_InContainer(Instance, Hud);
    }

    const auto Pick = [&](bool bDescribed, bool bSimple) {
        auto* Function = Instance->FindFunction(TEXT("PickHoldBar"));
        FStructOnScope Args(Function);
        FixtureField<FBoolProperty>(Function, TEXT("AllowDescribed"))
            ->SetPropertyValue_InContainer(Args.GetStructMemory(), bDescribed);
        FixtureField<FBoolProperty>(Function, TEXT("AllowSimple"))
            ->SetPropertyValue_InContainer(Args.GetStructMemory(), bSimple);
        Instance->ProcessEvent(Function, Args.GetStructMemory());
        return FixtureParam<FObjectProperty, UObject*>(Function, Args, TEXT("Bar"));
    };
    const auto Check = [](const TCHAR* Name, bool bPass) {
        UE_LOG(LogTemp, Display, TEXT("E_COUNTDOWN_HUD_FIXTURE %s %s"), Name, bPass ? TEXT("PASS") : TEXT("FAIL"));
        return bPass;
    };

    bool bPassed = Check(TEXT("dedicated bar wins concurrent routes"), Pick(true, true) == Bars[0]);
    Bars[0]->SetVisibility(ESlateVisibility::Collapsed);
    bPassed &= Check(TEXT("context bar with description"), Pick(true, true) == Bars[1]);
    Panels[1]->SetVisibility(ESlateVisibility::Hidden);
    bPassed &= Check(TEXT("simplified context bar"), Pick(true, true) == Bars[2]);
    bPassed &= Check(TEXT("context bars ineligible"), Pick(false, false) == nullptr);
    Bars[2]->SetVisibility(ESlateVisibility::Hidden);
    bPassed &= Check(TEXT("hidden parent suppresses described bar"), Pick(true, true) == nullptr);

    // Exercise the actual K2 state gate independently of viewport placement.
    auto* Pawn = GetMutableDefault<APlayerCharacter>();
    auto* Use = NewObject<UCharacterUseComponent>(Pawn);
    Pawn->AddOwnedComponent(Use);
    const auto Context = [&](const TCHAR* Output) {
        auto* Function = Instance->FindFunction(TEXT("GetInteractionContext"));
        FStructOnScope Args(Function);
        FixtureParam<FObjectProperty, UObject*>(Function, Args, TEXT("Pawn")) = Pawn;
        Instance->ProcessEvent(Function, Args.GetStructMemory());
        return FixtureField<FBoolProperty>(Function, Output)->GetPropertyValue_InContainer(Args.GetStructMemory());
    };
    bPassed &= Check(TEXT("idle prompt has no described countdown"), !Context(TEXT("AllowDescribed")));
    Use->FixtureUsable = NewObject<USingleUsableComponent>(Pawn);
    bPassed &= Check(TEXT("local interaction enables described bar"), Context(TEXT("AllowDescribed")));
    Use->FixtureUsable = nullptr;
    Use->bFixtureDepositing = true;
    bPassed &= Check(TEXT("deposit without a usable enables the context bar"), Context(TEXT("AllowDescribed")));
    Pawn->bFixtureDown = true;
    bPassed &= Check(TEXT("incoming revive cannot enable a context countdown"),
        !Context(TEXT("AllowDescribed")) && !Context(TEXT("AllowSimple")));
    Pawn->bFixtureDown = false;
    Pawn->RemoveOwnedComponent(Use);
    return bPassed;
}
