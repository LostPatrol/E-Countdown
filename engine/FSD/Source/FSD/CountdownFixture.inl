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

// Verify startup confidence, live speed changes, and reconciliation of the visible timer.
bool VerifyCountdown(UClass* Controller, UPawnStat* UsageSpeed)
{
    auto* Actor = Controller->GetDefaultObject();
    auto* Single = NewObject<USingleUsableComponent>();
    auto* Pawn = GetMutableDefault<APlayerCharacter>();
    auto* Stats = NewObject<UPawnStatsComponent>();
    Stats->FixtureUsageStat = UsageSpeed;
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
    bPassed &= Matches(TEXT("nominal survives first slow sample"), Estimate(Single, 0.181f, 10.15f, Nominal()), 12.285f);
    bPassed &= Matches(TEXT("nominal survives disagreeing samples"), Estimate(Single, 0.19f, 10.30f, Nominal()), 12.15f);
    bPassed &= Matches(TEXT("first calibration does not raise the readout"), Estimate(Single, 0.20f, 10.45f, Nominal()), 12.15f);
    bPassed &= Matches(TEXT("stable samples still calibrate the nominal rate"),
        FixtureField<FFloatProperty>(Controller, TEXT("Calibration"))->GetPropertyValue_InContainer(Actor), 0.9675f);
    Single->userCount = 2;
    bPassed &= Matches(TEXT("join resets calibration at same progress"), Estimate(Single, 0.20f, 10.46f, Nominal()), 8.0f);
    Stats->FixtureSpeed = 1.25f;
    bPassed &= Matches(TEXT("perk at same progress"), Estimate(Single, 0.20f, 10.47f, Nominal()), 6.4f);
    Single->userCount = 1;
    bPassed &= Matches(TEXT("leave at same progress"), Estimate(Single, 0.20f, 10.48f, Nominal()), 9.6f);
    bPassed &= Matches(TEXT("completed"), Estimate(Single, 1.0f, 10.49f, Nominal()), 0.0f);

    Stats->FixtureUsageSpeed = 1.1f;
    Single->useDuration = 4.0f;
    Stats->FixtureSpeed = 1.5f;
    bPassed &= Matches(TEXT("usage speed with resupplier"), 1.0f / Nominal(), 4.0f / 1.65f);
    Single->UseSpeedStat = nullptr;
    bPassed &= Matches(TEXT("usage speed alone"), 1.0f / Nominal(), 4.0f / 1.1f);
    Single->userCount = 2;
    bPassed &= Matches(TEXT("usage speed with helper"), 1.0f / Nominal(), 4.0f / 1.65f);
    Stats->FixtureUsageSpeed = 1.0f;
    Single->userCount = 1;
    bPassed &= Matches(TEXT("unmodified interaction"), 1.0f / Nominal(), 4.0f);

    // An action with no explicit duration still follows its observed progress.
    auto* Generic = NewObject<UContinuousUsableComponent>();
    bPassed &= Matches(TEXT("waiting for first pulse"), Estimate(Generic, 0.20f, 20.0f, 0.0f), -1.0f);
    bPassed &= Matches(TEXT("one sample stays hidden"), Estimate(Generic, 0.21f, 20.5f, 0.0f), -1.0f);
    bPassed &= Matches(TEXT("disagreeing samples stay hidden"), Estimate(Generic, 0.31f, 21.0f, 0.0f), -1.0f);
    bPassed &= Matches(TEXT("consistent samples show a countdown"), Estimate(Generic, 0.41f, 21.5f, 0.0f), 2.95f);
    bPassed &= Matches(TEXT("between pulses"), Estimate(Generic, 0.41f, 21.75f, 0.0f), 2.70f);
    bPassed &= Matches(TEXT("observed acceleration catches up without a sharp drop"), Estimate(Generic, 0.61f, 22.0f, 0.0f), 1.95f);
    bPassed &= Matches(TEXT("stale progress"), Estimate(Generic, 0.61f, 23.1f, 0.0f), -1.0f);

    // A late, advancing sample and a later rollback both correct the actual baseline.
    constexpr float FixedRate = 0.2f;
    Estimate(Single, 0.20f, 30.0f, FixedRate);
    Estimate(Single, 0.23f, 30.15f, FixedRate);
    Estimate(Single, 0.26f, 30.30f, FixedRate);
    bPassed &= Matches(TEXT("short extrapolation"), Estimate(Single, 0.26f, 30.45f, FixedRate), 3.55f);
    bPassed &= Matches(TEXT("a late update cannot undo the displayed tenth"), Estimate(Single, 0.27f, 30.50f, FixedRate), 3.55f);
    bPassed &= Matches(TEXT("small rollback keeps the readout in the same session"), Estimate(Single, 0.265f, 30.51f, FixedRate), 3.55f);
    bPassed &= Matches(TEXT("returning to zero starts a new hold"), Estimate(Single, 0.0f, 30.52f, FixedRate), 5.0f);

    Estimate(Generic, 0.10f, 40.0f, 0.0f);
    Estimate(Generic, 0.20f, 41.0f, 0.0f);
    bPassed &= Matches(TEXT("slow pulses still produce a countdown"), Estimate(Generic, 0.30f, 42.0f, 0.0f), 7.0f);
    bPassed &= Matches(TEXT("long update interval has a bounded extrapolation"), Estimate(Generic, 0.30f, 42.80f, 0.0f), 6.5f);

    const auto Display = [&](float Seconds, float Time, bool bNewSample, bool bRestart = false) {
        auto* Function = Actor->FindFunction(TEXT("StabilizeEstimate"));
        FStructOnScope Args(Function);
        FixtureParam<FFloatProperty, float>(Function, Args, TEXT("Seconds")) = Seconds;
        FixtureParam<FFloatProperty, float>(Function, Args, TEXT("Now")) = Time;
        FixtureField<FBoolProperty>(Function, TEXT("NewSample"))->SetPropertyValue_InContainer(Args.GetStructMemory(), bNewSample);
        FixtureField<FBoolProperty>(Function, TEXT("Restart"))->SetPropertyValue_InContainer(Args.GetStructMemory(), bRestart);
        Actor->ProcessEvent(Function, Args.GetStructMemory());
        return FixtureParam<FFloatProperty, float>(Function, Args, TEXT("Display"));
    };
    Display(2.33f, 50.00f, false, true);
    bPassed &= Matches(TEXT("a one-tenth rebound stays below the rounding boundary"), Display(2.39f, 50.10f, true), 2.33f);
    bPassed &= Matches(TEXT("first large upward correction waits"), Display(3.00f, 50.22f, true), 2.33f);
    bPassed &= Matches(TEXT("a repeated HUD poll is not a new sample"), Display(3.00f, 50.25f, false), 2.33f);
    bPassed &= Matches(TEXT("second independent sample permits a substantial correction"), Display(2.85f, 50.36f, true), 2.85f);
    bPassed &= Matches(TEXT("completion bypasses display smoothing"), Display(0.0f, 50.37f, false), 0.0f);
    Pawn->PawnStatsComponent = nullptr;
    return bPassed;
}

// Construct the relevant part of one stock HUD without assigning an owner to its nested prompts.
struct CountdownHudFixture
{
    UObject* Actor = nullptr;
    UUserWidget* Root = nullptr;
    UCanvasPanel* Canvas = nullptr;
    TArray<UUserWidget*> Prompts;
    TArray<UProgressBar*> Bars;
};

// Build a minimal HUD hierarchy using the same reflected field names as the stock widgets.
CountdownHudFixture MakeHudFixture(const StockHudBinding& Binding, TArrayView<const HoldBarBinding> Bars)
{
    CountdownHudFixture Fixture;
    Fixture.Actor = Binding.ActorClass->GetDefaultObject();
    Fixture.Root = NewObject<UUserWidget>(GetTransientPackage(), Binding.RootClass);
    Fixture.Root->Initialize();
    Fixture.Canvas = Fixture.Root->WidgetTree->ConstructWidget<UCanvasPanel>();
    Fixture.Root->WidgetTree->RootWidget = Fixture.Canvas;
    FixtureField<FObjectProperty>(Binding.ActorClass, Binding.Layout->RootField)
        ->SetObjectPropertyValue_InContainer(Fixture.Actor, Fixture.Root);

    for (const auto& Bar : Bars)
    {
        auto* Prompt = NewObject<UUserWidget>(Fixture.Root->WidgetTree, Bar.WidgetClass);
        Prompt->Initialize();
        auto* Progress = Prompt->WidgetTree->ConstructWidget<UProgressBar>();
        Prompt->WidgetTree->RootWidget = Progress;
        Prompt->SetVisibility(ESlateVisibility::HitTestInvisible);
        FixtureField<FObjectProperty>(Bar.WidgetClass, Bar.Layout->ProgressField)
            ->SetObjectPropertyValue_InContainer(Prompt, Progress);
        FixtureField<FObjectProperty>(Binding.RootClass, Bar.Layout->RootField)
            ->SetObjectPropertyValue_InContainer(Fixture.Root, Prompt);
        auto* Slot = Fixture.Canvas->AddChildToCanvas(Prompt);
        Slot->SetSize(FVector2D(160.0f, 16.0f));
        Slot->SetPosition(FVector2D(60.0f, 40.0f));
        Fixture.Prompts.Add(Prompt);
        Fixture.Bars.Add(Progress);
    }
    return Fixture;
}

// Log one targeted regression check using the generated Blueprint bytecode.
bool CheckHudFixture(const TCHAR* Name, bool bPass)
{
    UE_LOG(LogTemp, Display, TEXT("E_COUNTDOWN_HUD_FIXTURE %s %s"), Name, bPass ? TEXT("PASS") : TEXT("FAIL"));
    return bPass;
}

// Verify the new HUD lookup, guest fallback, attachment and coordinate transform without running DRG.
bool VerifyHudBinding(UClass* Controller, TArrayView<const HoldBarBinding> Bars,
    TArrayView<const StockHudBinding> Huds, UClass* LabelClass)
{
    auto* Instance = Controller->GetDefaultObject();
    TArray<CountdownHudFixture> Fixtures;
    bool bPassed = true;
    for (const auto& Hud : Huds)
    {
        const auto& Fixture = Fixtures.Add_GetRef(MakeHudFixture(Hud, Bars));
        auto* Read = Instance->FindFunction(TEXT("ReadHudWidgets"));
        FStructOnScope Args(Read);
        FixtureParam<FObjectProperty, UObject*>(Read, Args, TEXT("PlayerHud")) = Fixture.Actor;
        Instance->ProcessEvent(Read, Args.GetStructMemory());
        for (int32 Index = 0; Index < Bars.Num(); ++Index)
        {
            auto* Prompt = Fixture.Prompts[Index];
            bPassed &= CheckHudFixture(Bars[Index].Layout->RootField,
                Prompt->GetOwningPlayer() == nullptr &&
                FixtureParam<FObjectProperty, UObject*>(Read, Args, Bars[Index].Layout->RootField) == Prompt);
        }
    }

    auto* Pawn = GetMutableDefault<APlayerCharacter>();
    auto* Use = NewObject<UCharacterUseComponent>(Pawn);
    Pawn->FixtureUse = Use;
    const auto Context = [&](UUsableComponentBase* ExpectedActive, bool bExpectedAllow) {
        auto* Function = Instance->FindFunction(TEXT("GetInteractionContext"));
        FStructOnScope Args(Function);
        FixtureParam<FObjectProperty, UObject*>(Function, Args, TEXT("Pawn")) = Pawn;
        Instance->ProcessEvent(Function, Args.GetStructMemory());
        return FixtureParam<FObjectProperty, UObject*>(Function, Args, TEXT("Active")) == ExpectedActive &&
            FixtureField<FBoolProperty>(Function, TEXT("AllowContext"))->GetPropertyValue_InContainer(Args.GetStructMemory()) == bExpectedAllow;
    };
    bPassed &= CheckHudFixture(TEXT("guest context remains eligible before active usable arrives"), Context(nullptr, true));
    Use->FixtureUsable = NewObject<USingleUsableComponent>(Pawn);
    bPassed &= CheckHudFixture(TEXT("pawn getter supplies live rate source"), Context(Use->FixtureUsable, true));
    Pawn->bFixtureDown = true;
    bPassed &= CheckHudFixture(TEXT("incoming revive cannot enable a context countdown"), Context(nullptr, false));
    Pawn->bFixtureDown = false;
    Pawn->FixtureUse = nullptr;

    auto* Label = NewObject<UUserWidget>(GetTransientPackage(), LabelClass);
    const auto Attach = [&](UCanvasPanel* Canvas) {
        auto* Function = Instance->FindFunction(TEXT("AttachLabel"));
        FStructOnScope Args(Function);
        FixtureParam<FObjectProperty, UObject*>(Function, Args, TEXT("Label")) = Label;
        FixtureParam<FObjectProperty, UObject*>(Function, Args, TEXT("Canvas")) = Canvas;
        Instance->ProcessEvent(Function, Args.GetStructMemory());
        auto* Slot = Cast<UCanvasPanelSlot>(Label->Slot);
        return Label->GetParent() == Canvas && Slot && Slot->GetAutoSize() &&
            Slot->GetAlignment().Equals(FVector2D(0.5f, 0.0f));
    };
    bPassed &= CheckHudFixture(TEXT("attach the label to the native prompt canvas"), Attach(Fixtures[0].Canvas));
    Label->RemoveFromParent();
    bPassed &= CheckHudFixture(TEXT("reattach a still-valid detached label"), Attach(Fixtures[0].Canvas));
    bPassed &= CheckHudFixture(TEXT("move one label to a replaced HUD canvas"), Attach(Fixtures[1].Canvas) &&
        Fixtures[0].Canvas->GetChildrenCount() == Bars.Num() && Fixtures[1].Canvas->GetChildrenCount() == Bars.Num() + 1);

    // Exercise the real Blueprint conversion with both the canvas and the bar scaled and translated.
    auto* Measure = Instance->FindFunction(TEXT("MeasureBarOnCanvas"));
    FStructOnScope MeasureArgs(Measure);
    const auto Canvas = FGeometry::MakeRoot(FVector2D(512.0f, 384.0f),
        FSlateLayoutTransform(2.0f, FVector2D(200.0f, 80.0f)));
    const auto Bar = Canvas.MakeChild(FVector2D(144.0f, 16.0f),
        FSlateLayoutTransform(1.25f, FVector2D(50.0f, 30.0f)));
    FixtureParam<FStructProperty, FGeometry>(Measure, MeasureArgs, TEXT("BarGeometry")) = Bar;
    FixtureParam<FStructProperty, FGeometry>(Measure, MeasureArgs, TEXT("CanvasGeometry")) = Canvas;
    Instance->ProcessEvent(Measure, MeasureArgs.GetStructMemory());
    const auto Position = FixtureParam<FStructProperty, FVector2D>(Measure, MeasureArgs, TEXT("Position"));
    const auto Scale = FixtureParam<FFloatProperty, float>(Measure, MeasureArgs, TEXT("Scale"));
    bPassed &= CheckHudFixture(TEXT("bar bottom center and size in the native canvas"),
        Position.Equals(FVector2D(140.0f, 51.0f), 0.01f) && FMath::IsNearlyEqual(Scale, 1.25f));
    return bPassed;
}

// Start Slate for a commandlet that renders its widgets to an offscreen target.
void InitializeOffscreenSlate()
{
    if (FSlateApplication::IsInitialized()) return;
    auto& Module = FModuleManager::LoadModuleChecked<ISlateRHIRendererModule>(TEXT("SlateRHIRenderer"));
    FSlateApplication::InitializeAsStandaloneApplication(Module.CreateSlateRHIRenderer());
}

// Validate that a painted stock-style bar produces a visible, positioned countdown in the same canvas.
bool VerifyHudRendering(UClass* Controller, TArrayView<const HoldBarBinding> Bars, const StockHudBinding& Hud, UClass* LabelClass)
{
    InitializeOffscreenSlate();
    const auto Fixture = MakeHudFixture(Hud, Bars);
    auto* Instance = Controller->GetDefaultObject();
    const FVector2D TargetSize(320.0f, 160.0f);
    auto* Target = FWidgetRenderer::CreateTargetFor(TargetSize, TF_Bilinear, true);
    auto* Renderer = new FWidgetRenderer(true, true);
    const auto SlateRoot = Fixture.Root->TakeWidget();

    const auto Select = [&](bool bAllowContext) {
        auto* Function = Instance->FindFunction(TEXT("PickHoldBar"));
        FStructOnScope Args(Function);
        for (int32 Index = 0; Index < Bars.Num(); ++Index)
            FixtureParam<FObjectProperty, UObject*>(Function, Args, Bars[Index].Layout->RootField) = Fixture.Prompts[Index];
        FixtureField<FBoolProperty>(Function, TEXT("AllowContext"))->SetPropertyValue_InContainer(Args.GetStructMemory(), bAllowContext);
        Instance->ProcessEvent(Function, Args.GetStructMemory());
        return Cast<UProgressBar>(FixtureParam<FObjectProperty, UObject*>(Function, Args, TEXT("Bar")));
    };
    const auto Render = [&](int32 ActivePrompt) {
        for (int32 Index = 0; Index < Bars.Num(); ++Index)
            Fixture.Prompts[Index]->SetVisibility(Index == ActivePrompt ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
        Renderer->DrawWidget(Target, SlateRoot, TargetSize, 0.0f);
        FlushRenderingCommands();
        return Select(true);
    };

    // The normal guest prompt has a stock progress stream even before the active-usable pointer is present.
    auto* Bar = Render(1);
    bool bPassed = CheckHudFixture(TEXT("rendered described prompt selected without a nested owner"),
        Bar == Fixture.Bars[1] && Fixture.Prompts[1]->GetOwningPlayer() == nullptr);
    bPassed &= CheckHudFixture(TEXT("downed state ignores a visible contextual bar"), Select(false) == nullptr);
    if (!Bar)
    {
        BeginCleanup(Renderer);
        return false;
    }

    auto* Label = NewObject<UUserWidget>(GetTransientPackage(), LabelClass);
    Label->Initialize();
    FixtureField<FObjectProperty>(Controller, TEXT("Label"))->SetObjectPropertyValue_InContainer(Instance, Label);
    auto* Attach = Instance->FindFunction(TEXT("AttachLabel"));
    FStructOnScope AttachArgs(Attach);
    FixtureParam<FObjectProperty, UObject*>(Attach, AttachArgs, TEXT("Label")) = Label;
    FixtureParam<FObjectProperty, UObject*>(Attach, AttachArgs, TEXT("Canvas")) = Fixture.Canvas;
    Instance->ProcessEvent(Attach, AttachArgs.GetStructMemory());

    const auto Sample = [&](float Progress, float Now) {
        auto* Estimate = Instance->FindFunction(TEXT("UpdateEstimate"));
        FStructOnScope Args(Estimate);
        FixtureParam<FObjectProperty, UObject*>(Estimate, Args, TEXT("Source")) = Bar;
        FixtureParam<FFloatProperty, float>(Estimate, Args, TEXT("Progress")) = Progress;
        FixtureParam<FFloatProperty, float>(Estimate, Args, TEXT("Now")) = Now;
        Instance->ProcessEvent(Estimate, Args.GetStructMemory());
        return FixtureParam<FFloatProperty, float>(Estimate, Args, TEXT("Seconds"));
    };
    Sample(0.18f, 1.0f);
    bPassed &= CheckHudFixture(TEXT("one guest progress sample does not start a countdown"), Sample(0.28f, 3.0f) < 0.0f);
    const float Seconds = Sample(0.385f, 5.1f);
    auto* Paint = Instance->FindFunction(TEXT("PaintSeconds"));
    FStructOnScope PaintArgs(Paint);
    FixtureParam<FObjectProperty, UObject*>(Paint, PaintArgs, TEXT("Bar")) = Bar;
    FixtureParam<FObjectProperty, UObject*>(Paint, PaintArgs, TEXT("Hud")) = Fixture.Prompts[1];
    FixtureParam<FObjectProperty, UObject*>(Paint, PaintArgs, TEXT("Canvas")) = Fixture.Canvas;
    FixtureParam<FFloatProperty, float>(Paint, PaintArgs, TEXT("Seconds")) = Seconds;
    Instance->ProcessEvent(Paint, PaintArgs.GetStructMemory());
    auto* Text = Cast<UTextBlock>(Label->WidgetTree->RootWidget);
    const auto* Slot = Cast<UCanvasPanelSlot>(Label->Slot);
    bPassed &= CheckHudFixture(TEXT("guest progress paints one 12.3s label beneath the bar"),
        Text && Text->GetText().ToString() == TEXT("12.3s") && Label->GetVisibility() == ESlateVisibility::HitTestInvisible &&
        Slot && Slot->GetPosition().Equals(FVector2D(140.0f, 57.0f), 0.1f));
    bPassed &= CheckHudFixture(TEXT("compact route replaces the collapsed described prompt"), Render(2) == Fixture.Bars[2]);
    bPassed &= CheckHudFixture(TEXT("dedicated route remains selectable"), Render(0) == Fixture.Bars[0]);
    BeginCleanup(Renderer);
    return bPassed;
}
