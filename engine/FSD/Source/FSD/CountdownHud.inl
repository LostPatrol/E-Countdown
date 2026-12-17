// Attach the local label to the active HUD's measured progress bar and exact fill tint.

// Convert seconds to invariant tenths so the decimal point and suffix never vary by locale.
UEdGraphPin* FormatSeconds(UEdGraph* Graph, UEdGraphPin* Seconds)
{
    auto* Round = Call(Graph, KMath::StaticClass(), TEXT("Round"));
    Wire(Math(Graph, TEXT("Multiply_FloatFloat"), Seconds, nullptr, TEXT("10.0")), Round, TEXT("A"));
    auto* Whole = Math(Graph, TEXT("Divide_IntInt"), Out(Round), nullptr, TEXT("10"));
    auto* Tenth = Math(Graph, TEXT("Percent_IntInt"), Out(Round), nullptr, TEXT("10"));
    const auto IntString = [&](UEdGraphPin* Value) {
        auto* Convert = Call(Graph, KString::StaticClass(), TEXT("Conv_IntToString"));
        Wire(Value, Convert, TEXT("InInt"));
        return Out(Convert);
    };
    const auto Append = [&](UEdGraphPin* A, UEdGraphPin* B, const TCHAR* Literal) {
        auto* Join = Call(Graph, KString::StaticClass(), TEXT("Concat_StrStr"));
        Wire(A, Join, TEXT("A"));
        if (B) Wire(B, Join, TEXT("B"));
        else Pin(Join, TEXT("B"))->DefaultValue = Literal;
        return Out(Join);
    };
    auto* WholeAndPoint = Append(IntString(Whole), nullptr, TEXT("."));
    auto* WithTenth = Append(WholeAndPoint, IntString(Tenth), nullptr);
    auto* Convert = Call(Graph, UKismetTextLibrary::StaticClass(), TEXT("Conv_StringToText"));
    Wire(Append(WithTenth, nullptr, TEXT("s")), Convert, TEXT("InString"));
    return Out(Convert);
}

// Convert a bar-local point into the coordinate system of its stock HUD canvas.
UEdGraphPin* BarPointOnCanvas(UEdGraph* Graph, UEdGraphPin* BarGeometry, UEdGraphPin* CanvasGeometry, UEdGraphPin* Point)
{
    auto* Absolute = Call(Graph, USlateBlueprintLibrary::StaticClass(), TEXT("LocalToAbsolute"));
    Wire(BarGeometry, Absolute, TEXT("Geometry"));
    Wire(Point, Absolute, TEXT("LocalCoordinate"));
    auto* Local = Call(Graph, USlateBlueprintLibrary::StaticClass(), TEXT("AbsoluteToLocal"));
    Wire(CanvasGeometry, Local, TEXT("Geometry"));
    Wire(Out(Absolute), Local, TEXT("AbsoluteCoordinate"));
    return Out(Local);
}

// Set the label visibility without exposing it to input hit tests.
UEdGraphPin* Visibility(UEdGraph* Graph, UEdGraphPin* Exec, UEdGraphPin* Widget, const TCHAR* State)
{
    auto* Set = Call(Graph, UWidget::StaticClass(), TEXT("SetVisibility"), Exec, Widget);
    Pin(Set, TEXT("InVisibility"))->DefaultValue = State;
    return Then(Set);
}

// Read UMG visibility while accepting both hit-test-invisible display states.
UEdGraphPin* WidgetShown(UEdGraph* Graph, UEdGraphPin* Widget)
{
    auto* Mode = Out(Call(Graph, UWidget::StaticClass(), TEXT("GetVisibility"), nullptr, Widget));
    const auto IsNot = [&](ESlateVisibility State) {
        const FString Value = LexToString(static_cast<uint8>(State));
        return Math(Graph, TEXT("NotEqual_ByteByte"), Mode, nullptr, *Value);
    };
    return Math(Graph, TEXT("BooleanAND"), IsNot(ESlateVisibility::Hidden), IsNot(ESlateVisibility::Collapsed));
}

// Compute the bottom-center anchor and scale without relying on a separate viewport layer.
void MakeBarLayout(UBlueprint* Blueprint)
{
    auto* Entry = Function(Blueprint, TEXT("MeasureBarOnCanvas"));
    auto* Graph = Entry->GetGraph();
    auto GeometryType = Type(K2::PC_Struct);
    GeometryType.PinSubCategoryObject = TBaseStructure<FGeometry>::Get();
    auto* BarGeometry = Entry->CreateUserDefinedPin(TEXT("BarGeometry"), GeometryType, EGPD_Output);
    auto* CanvasGeometry = Entry->CreateUserDefinedPin(TEXT("CanvasGeometry"), GeometryType, EGPD_Output);
    auto* Size = Call(Graph, USlateBlueprintLibrary::StaticClass(), TEXT("GetLocalSize"));
    Wire(BarGeometry, Size, TEXT("Geometry"));
    auto* Dimensions = Split(Graph, Out(Size));
    auto* HalfWidth = Math(Graph, TEXT("Multiply_FloatFloat"), Pin(Dimensions, TEXT("X")), nullptr, TEXT("0.5"));
    auto* TopPoint = Call(Graph, KMath::StaticClass(), TEXT("MakeVector2D"));
    Wire(HalfWidth, TopPoint, TEXT("X"));
    auto* Top = Split(Graph, BarPointOnCanvas(Graph, BarGeometry, CanvasGeometry, Out(TopPoint)));
    auto* Bottom = Split(Graph, BarPointOnCanvas(Graph, BarGeometry, CanvasGeometry,
        Vector(Graph, HalfWidth, Pin(Dimensions, TEXT("Y")))));
    auto* Height = Math(Graph, TEXT("Subtract_FloatFloat"), Pin(Bottom, TEXT("Y")), Pin(Top, TEXT("Y")));
    auto* Below = Math(Graph, TEXT("Add_FloatFloat"), Pin(Bottom, TEXT("Y")), nullptr, GapBelowBar);
    auto PositionType = Type(K2::PC_Struct);
    PositionType.PinSubCategoryObject = TBaseStructure<FVector2D>::Get();
    auto* Result = Node<UK2Node_FunctionResult>(Graph);
    Result->AllocateDefaultPins();
    auto* Position = Result->CreateUserDefinedPin(TEXT("Position"), PositionType, EGPD_Input);
    auto* Scale = Result->CreateUserDefinedPin(TEXT("Scale"), Type(K2::PC_Float), EGPD_Input);
    Wire(Then(Entry), Result, TEXT("execute"));
    Wire(Vector(Graph, Pin(Bottom, TEXT("X")), Below), Position);
    Wire(Math(Graph, TEXT("Divide_FloatFloat"), Height, nullptr, ReferenceBarHeight), Scale);
}

// Paint the existing label in the original bar's canvas using its geometry and live theme color.
void MakePaint(UBlueprint* Blueprint, UClass* LabelClass)
{
    auto* Entry = Function(Blueprint, TEXT("PaintSeconds"));
    auto* Bar = Input(Entry, TEXT("Bar"), K2::PC_Object, UProgressBar::StaticClass());
    auto* Hud = Input(Entry, TEXT("Hud"), K2::PC_Object, UUserWidget::StaticClass());
    auto* Canvas = Input(Entry, TEXT("Canvas"), K2::PC_Object, UCanvasPanel::StaticClass());
    auto* Seconds = Input(Entry, TEXT("Seconds"), K2::PC_Float);
    auto* Graph = Entry->GetGraph();
    auto* Label = Read(Graph, nullptr, TEXT("Label"));
    auto* Layout = Call(Graph, Blueprint->SkeletonGeneratedClass, TEXT("MeasureBarOnCanvas"), Then(Entry));
    Wire(Out(Call(Graph, UWidget::StaticClass(), TEXT("GetPaintSpaceGeometry"), nullptr, Bar)), Layout, TEXT("BarGeometry"));
    Wire(Out(Call(Graph, UWidget::StaticClass(), TEXT("GetPaintSpaceGeometry"), nullptr, Canvas)), Layout, TEXT("CanvasGeometry"));
    auto* Scale = Pin(Layout, TEXT("Scale"));
    auto* HasHeight = Math(Graph, TEXT("Greater_FloatFloat"), Scale, nullptr, TEXT("0.0"));
    auto* CanvasSlot = Call(Graph, UWidgetLayoutLibrary::StaticClass(), TEXT("SlotAsCanvasSlot"));
    Wire(Label, CanvasSlot, TEXT("Widget"));
    auto* ValidTime = Math(Graph, TEXT("GreaterEqual_FloatFloat"), Seconds, nullptr, TEXT("0.0"));
    auto* Show = Branch(Graph, Then(Layout), Math(Graph, TEXT("BooleanAND"), Valid(Graph, Out(CanvasSlot)),
        Math(Graph, TEXT("BooleanAND"), HasHeight, ValidTime)));
    Visibility(Graph, Pin(Show, TEXT("else")), Label, TEXT("Collapsed"));

    auto* Position = Call(Graph, UCanvasPanelSlot::StaticClass(), TEXT("SetPosition"), Then(Show), Out(CanvasSlot));
    Wire(Pin(Layout, TEXT("Position")), Position, TEXT("InPosition"));
    auto* SizeLabel = Call(Graph, UWidget::StaticClass(), TEXT("SetRenderScale"), Then(Position), Label);
    Wire(Vector(Graph, Scale, Scale), SizeLabel, TEXT("Scale"));
    auto* Tint = Call(Graph, UUserWidget::StaticClass(), TEXT("SetColorAndOpacity"), Then(SizeLabel), Label);
    Wire(Read(Graph, UProgressBar::StaticClass(), TEXT("FillColorAndOpacity"), Bar), Tint, TEXT("InColorAndOpacity"));
    auto* Opacity = Call(Graph, UWidget::StaticClass(), TEXT("SetRenderOpacity"), Then(Tint), Label);
    auto* BarOpacity = Out(Call(Graph, UWidget::StaticClass(), TEXT("GetRenderOpacity"), nullptr, Bar));
    auto* HudOpacity = Out(Call(Graph, UWidget::StaticClass(), TEXT("GetRenderOpacity"), nullptr, Hud));
    Wire(Math(Graph, TEXT("Multiply_FloatFloat"), BarOpacity, HudOpacity), Opacity, TEXT("InOpacity"));

    auto* Caption = Read(Graph, LabelClass, TEXT("SecondsText"), Label);
    auto* WriteText = Call(Graph, UTextBlock::StaticClass(), TEXT("SetText"), Then(Opacity), Caption);
    Wire(FormatSeconds(Graph, Seconds), WriteText, TEXT("InText"));
    Visibility(Graph, Then(WriteText), Label, TEXT("HitTestInvisible"));
}

// Resolve the three prompts from the HUD actor actually used by the current local player.
void MakeReadHud(UBlueprint* Blueprint, TArrayView<const HoldBarBinding> Bars, TArrayView<const StockHudBinding> Huds)
{
    auto* Entry = Function(Blueprint, TEXT("ReadHudWidgets"));
    auto* PlayerHud = Input(Entry, TEXT("PlayerHud"), K2::PC_Object, AHUD::StaticClass());
    auto* Graph = Entry->GetGraph();
    const auto Return = [&](UEdGraphPin* Exec, UClass* RootClass = nullptr, UEdGraphPin* Root = nullptr)
    {
        auto* Result = Node<UK2Node_FunctionResult>(Graph);
        Result->AllocateDefaultPins();
        Wire(Exec, Result, TEXT("execute"));
        for (const auto& Bar : Bars)
        {
            auto* Output = Result->CreateUserDefinedPin(Bar.Layout->RootField,
                Type(K2::PC_Object, Bar.WidgetClass), EGPD_Input);
            if (Root) Wire(Read(Graph, RootClass, Bar.Layout->RootField, Root), Output);
        }
    };

    auto* Next = Then(Entry);
    for (const auto& Hud : Huds)
    {
        auto* Typed = CastTo(Graph, PlayerHud, Hud.ActorClass);
        auto* HasHud = Branch(Graph, Next, Valid(Graph, Typed));
        auto* Root = CastTo(Graph, Read(Graph, Hud.ActorClass, Hud.Layout->RootField, Typed), Hud.RootClass);
        auto* HasRoot = Branch(Graph, Then(HasHud), Valid(Graph, Root));
        Return(Then(HasRoot), Hud.RootClass, Root);
        Return(Pin(HasRoot, TEXT("else")));
        Next = Pin(HasHud, TEXT("else"));
    }
    Return(Next);
}

// Return whether a stock progress bar and its local container chain can be drawn.
void MakeBarVisibility(UBlueprint* Blueprint)
{
    auto* Entry = Function(Blueprint, TEXT("IsBarShown"));
    auto* Bar = Input(Entry, TEXT("Bar"), K2::PC_Object, UProgressBar::StaticClass());
    auto* Hud = Input(Entry, TEXT("Hud"), K2::PC_Object, UUserWidget::StaticClass());
    auto* Graph = Entry->GetGraph();
    const auto Return = [&](UEdGraphPin* Exec, const TCHAR* Value) {
        auto* Result = Node<UK2Node_FunctionResult>(Graph);
        Result->AllocateDefaultPins();
        auto* Output = Result->CreateUserDefinedPin(TEXT("Shown"), Type(K2::PC_Boolean), EGPD_Input);
        Output->DefaultValue = Value;
        Wire(Exec, Result, TEXT("execute"));
    };
    auto* HasBar = Branch(Graph, Then(Entry), Valid(Graph, Bar));
    Return(Pin(HasBar, TEXT("else")), TEXT("false"));
    auto* Size = Call(Graph, USlateBlueprintLibrary::StaticClass(), TEXT("GetLocalSize"));
    Wire(Out(Call(Graph, UWidget::StaticClass(), TEXT("GetPaintSpaceGeometry"), nullptr, Bar)), Size, TEXT("Geometry"));
    auto* Dimensions = Split(Graph, Out(Size));
    auto* HasWidth = Math(Graph, TEXT("Greater_FloatFloat"), Pin(Dimensions, TEXT("X")), nullptr, TEXT("0.0"));
    auto* HasHeight = Math(Graph, TEXT("Greater_FloatFloat"), Pin(Dimensions, TEXT("Y")), nullptr, TEXT("0.0"));
    // A visible UObject can still be an unpainted or inactive widget. Skip it before choosing a route.
    auto* HudVisible = Math(Graph, TEXT("BooleanAND"), WidgetShown(Graph, Hud), Math(Graph, TEXT("BooleanAND"), HasWidth, HasHeight));
    auto* Next = Branch(Graph, Then(HasBar), HudVisible);
    Return(Pin(Next, TEXT("else")), TEXT("false"));

    // The stock bar sits under at most three layout panels inside its own widget.
    constexpr int32 PanelDepth = 3;
    auto* Widget = Bar;
    for (int32 Depth = 0; Depth <= PanelDepth; ++Depth)
    {
        Next = Branch(Graph, Then(Next), WidgetShown(Graph, Widget));
        Return(Pin(Next, TEXT("else")), TEXT("false"));
        if (Depth == PanelDepth) break;
        Widget = Out(Call(Graph, UWidget::StaticClass(), TEXT("GetParent"), nullptr, Widget));
        Next = Branch(Graph, Then(Next), Valid(Graph, Widget));
        Return(Pin(Next, TEXT("else")), TEXT("true"));
    }
    Return(Then(Next), TEXT("true"));
}

// Pick one visible stock bar. The dedicated hold HUD wins if two widgets report the same action.
void MakePickBar(UBlueprint* Blueprint, TArrayView<const HoldBarBinding> Bindings)
{
    auto* Entry = Function(Blueprint, TEXT("PickHoldBar"));
    auto* AllowContext = Input(Entry, TEXT("AllowContext"), K2::PC_Boolean);
    TArray<UEdGraphPin*> Prompts;
    for (const auto& Binding : Bindings)
        Prompts.Add(Input(Entry, Binding.Layout->RootField, K2::PC_Object, Binding.WidgetClass));
    auto* Graph = Entry->GetGraph();
    const auto Return = [&](UEdGraphPin* Exec, UEdGraphPin* Bar = nullptr, UEdGraphPin* Hud = nullptr, UEdGraphPin* Canvas = nullptr) {
        auto* Result = Node<UK2Node_FunctionResult>(Graph);
        Result->AllocateDefaultPins();
        auto* SelectedBar = Result->CreateUserDefinedPin(TEXT("Bar"), Type(K2::PC_Object, UProgressBar::StaticClass()), EGPD_Input);
        auto* SelectedHud = Result->CreateUserDefinedPin(TEXT("Hud"), Type(K2::PC_Object, UUserWidget::StaticClass()), EGPD_Input);
        auto* SelectedCanvas = Result->CreateUserDefinedPin(TEXT("Canvas"), Type(K2::PC_Object, UCanvasPanel::StaticClass()), EGPD_Input);
        Wire(Exec, Result, TEXT("execute"));
        if (Bar) Wire(Bar, SelectedBar);
        if (Hud) Wire(Hud, SelectedHud);
        if (Canvas) Wire(Canvas, SelectedCanvas);
    };

    // Sequence inputs let each ineligible or collapsed route fall through naturally.
    auto* Sequence = Node<UK2Node_ExecutionSequence>(Graph);
    Sequence->AllocateDefaultPins();
    Wire(Then(Entry), Sequence, TEXT("execute"));
    for (int32 Index = 2; Index < Bindings.Num() + 1; ++Index) Sequence->AddInputPin();

    for (int32 Index = 0; Index < Bindings.Num(); ++Index)
    {
        const auto& Binding = Bindings[Index];
        auto* Hud = Prompts[Index];
        auto* Allowed = Valid(Graph, Hud);
        if (Index != 0) Allowed = Math(Graph, TEXT("BooleanAND"), Allowed, AllowContext);
        auto* Available = Branch(Graph, Sequence->GetThenPinGivenIndex(Index), Allowed);
        auto* Bar = Read(Graph, Binding.WidgetClass, Binding.Layout->ProgressField, Hud);
        auto* VisibilityCheck = Call(Graph, Blueprint->SkeletonGeneratedClass, TEXT("IsBarShown"), Then(Available));
        Wire(Bar, VisibilityCheck, TEXT("Bar"));
        Wire(Hud, VisibilityCheck, TEXT("Hud"));
        auto* Shown = Branch(Graph, Then(VisibilityCheck), Pin(VisibilityCheck, TEXT("Shown")));
        auto* Canvas = CastTo(Graph, Out(Call(Graph, UWidget::StaticClass(), TEXT("GetParent"), nullptr, Hud)), UCanvasPanel::StaticClass());
        auto* HasCanvas = Branch(Graph, Then(Shown), Valid(Graph, Canvas));
        Return(Then(HasCanvas), Bar, Hud, Canvas);
    }
    Return(Sequence->GetThenPinGivenIndex(Bindings.Num()));
}

// Let the bar drive visibility even while the guest's active usable is not available.
void MakeInteractionContext(UBlueprint* Blueprint)
{
    auto* Entry = Function(Blueprint, TEXT("GetInteractionContext"));
    auto* Pawn = Input(Entry, TEXT("Pawn"), K2::PC_Object, APlayerCharacter::StaticClass());
    auto* Graph = Entry->GetGraph();
    const auto Return = [&](UEdGraphPin* Exec, bool bCanUse, UEdGraphPin* Active = nullptr) {
        auto* Result = Node<UK2Node_FunctionResult>(Graph);
        Result->AllocateDefaultPins();
        auto* Source = Result->CreateUserDefinedPin(TEXT("Active"), Type(K2::PC_Object, UUsableComponentBase::StaticClass()), EGPD_Input);
        auto* AllowContext = Result->CreateUserDefinedPin(TEXT("AllowContext"), Type(K2::PC_Boolean), EGPD_Input);
        AllowContext->DefaultValue = bCanUse ? TEXT("true") : TEXT("false");
        Wire(Exec, Result, TEXT("execute"));
        if (Active) Wire(Active, Source);
    };

    auto* Down = Branch(Graph, Then(Entry), Out(Call(Graph, APlayerCharacter::StaticClass(), TEXT("IsDown"), nullptr, Pawn)));
    Return(Then(Down), false);
    auto* Use = Out(Call(Graph, APlayerCharacter::StaticClass(), TEXT("GetUseComponent"), nullptr, Pawn));
    auto* HasUse = Branch(Graph, Pin(Down, TEXT("else")), Valid(Graph, Use));
    Return(Pin(HasUse, TEXT("else")), true);
    auto* Active = Out(Call(Graph, UCharacterUseComponent::StaticClass(), TEXT("GetActiveUsable"), nullptr, Use));
    Return(Then(HasUse), true, Active);
}

// Hide the label and discard the rate baseline when the stock interaction ends.
void MakeClear(UBlueprint* Blueprint)
{
    auto* Entry = Function(Blueprint, TEXT("ClearCountdown"));
    auto* Graph = Entry->GetGraph();
    auto* Exec = Store(Graph, Then(Entry), TEXT("SampleSource"));
    auto* Label = Read(Graph, nullptr, TEXT("Label"));
    auto* HasLabel = Branch(Graph, Exec, Valid(Graph, Label));
    Visibility(Graph, Then(HasLabel), Label, TEXT("Collapsed"));
}

// Construct one local text widget for the active HUD.
void MakeCreateLabel(UBlueprint* Blueprint, UClass* LabelClass)
{
    auto* Entry = Function(Blueprint, TEXT("CreateLabel"));
    auto* Player = Input(Entry, TEXT("Player"), K2::PC_Object, APlayerController::StaticClass());
    auto* Graph = Entry->GetGraph();
    auto* Create = Call(Graph, UWidgetBlueprintLibrary::StaticClass(), TEXT("Create"), Then(Entry));
    Pin(Create, TEXT("WidgetType"))->DefaultObject = LabelClass;
    Wire(Player, Create, TEXT("OwningPlayer"));
    auto* Label = CastTo(Graph, Out(Create), LabelClass);
    auto* Ready = Branch(Graph, Then(Create), Valid(Graph, Label));
    auto* Saved = Store(Graph, Then(Ready), TEXT("Label"), Label);
    auto* Pivot = Call(Graph, UWidget::StaticClass(), TEXT("SetRenderTransformPivot"), Saved, Label);
    Pin(Pivot, TEXT("Pivot"))->DefaultValue = CenterTop;
    Visibility(Graph, Then(Pivot), Label, TEXT("Collapsed"));
}

// Attach or reattach the label as a sibling of the displayed stock prompt.
void MakeAttachLabel(UBlueprint* Blueprint)
{
    auto* Entry = Function(Blueprint, TEXT("AttachLabel"));
    auto* Label = Input(Entry, TEXT("Label"), K2::PC_Object, UUserWidget::StaticClass());
    auto* Canvas = Input(Entry, TEXT("Canvas"), K2::PC_Object, UCanvasPanel::StaticClass());
    auto* Graph = Entry->GetGraph();
    auto* Parent = Out(Call(Graph, UWidget::StaticClass(), TEXT("GetParent"), nullptr, Label));
    auto* NeedsAttach = Branch(Graph, Then(Entry), Math(Graph, TEXT("NotEqual_ObjectObject"), Parent, Canvas));
    auto* Detach = Call(Graph, UWidget::StaticClass(), TEXT("RemoveFromParent"), Then(NeedsAttach), Label);
    auto* Add = Call(Graph, UCanvasPanel::StaticClass(), TEXT("AddChildToCanvas"), Then(Detach), Canvas);
    Wire(Label, Add, TEXT("Content"));
    auto* Attached = Branch(Graph, Then(Add), Valid(Graph, Out(Add)));
    auto* Align = Call(Graph, UCanvasPanelSlot::StaticClass(), TEXT("SetAlignment"), Then(Attached), Out(Add));
    Pin(Align, TEXT("InAlignment"))->DefaultValue = CenterTop;
    auto* Auto = Call(Graph, UCanvasPanelSlot::StaticClass(), TEXT("SetAutoSize"), Then(Align), Out(Add));
    Pin(Auto, TEXT("InbAutoSize"))->DefaultValue = TEXT("true");
}

// Sample the selected local HUD bar using the existing rate and progress calculation.
void MakeRefresh(UBlueprint* Blueprint, TArrayView<const HoldBarBinding> Bars)
{
    auto* Entry = Function(Blueprint, TEXT("RefreshCountdown"));
    auto* Graph = Entry->GetGraph();
    UClass* Members = Blueprint->SkeletonGeneratedClass;
    auto* Label = Read(Graph, nullptr, TEXT("Label"));
    const auto Clear = [&](UEdGraphPin* Exec) { Call(Graph, Members, TEXT("ClearCountdown"), Exec); };
    auto* Player = Out(Call(Graph, UGameplayStatics::StaticClass(), TEXT("GetPlayerController")));
    auto* HasPlayer = Branch(Graph, Then(Entry), Valid(Graph, Player));
    Clear(Pin(HasPlayer, TEXT("else")));
    auto* LocalPlayer = Branch(Graph, Then(HasPlayer), Out(Call(Graph, AController::StaticClass(), TEXT("IsLocalController"), nullptr, Player)));
    Clear(Pin(LocalPlayer, TEXT("else")));
    auto* Pawn = CastTo(Graph, Out(Call(Graph, AController::StaticClass(), TEXT("K2_GetPawn"), nullptr, Player)), APlayerCharacter::StaticClass());
    auto* HasPawn = Branch(Graph, Then(LocalPlayer), Valid(Graph, Pawn));
    Clear(Pin(HasPawn, TEXT("else")));

    auto* Context = Call(Graph, Members, TEXT("GetInteractionContext"), Then(HasPawn));
    Wire(Pawn, Context, TEXT("Pawn"));
    auto* Current = Call(Graph, Members, TEXT("ReadHudWidgets"), Then(Context));
    Wire(Out(Call(Graph, APlayerController::StaticClass(), TEXT("GetHUD"), nullptr, Player)), Current, TEXT("PlayerHud"));
    auto* Selection = Call(Graph, Members, TEXT("PickHoldBar"), Then(Current));
    Wire(Pin(Context, TEXT("AllowContext")), Selection, TEXT("AllowContext"));
    for (const auto& Bar : Bars)
        Wire(Pin(Current, Bar.Layout->RootField), Selection, Bar.Layout->RootField);
    auto* Bar = Pin(Selection, TEXT("Bar"));
    auto* Hud = Pin(Selection, TEXT("Hud"));
    auto* Canvas = Pin(Selection, TEXT("Canvas"));
    auto* HasBar = Branch(Graph, Then(Selection), Valid(Graph, Bar));
    Clear(Pin(HasBar, TEXT("else")));

    auto* HasLabel = Branch(Graph, Then(HasBar), Valid(Graph, Label));
    auto* Create = Call(Graph, Members, TEXT("CreateLabel"), Pin(HasLabel, TEXT("else")));
    Wire(Player, Create, TEXT("Player"));

    auto* Attach = Call(Graph, Members, TEXT("AttachLabel"), Then(HasLabel));
    Wire(Label, Attach, TEXT("Label"));
    Wire(Canvas, Attach, TEXT("Canvas"));
    auto* Active = Pin(Context, TEXT("Active"));
    auto* HasTarget = Branch(Graph, Then(Attach), Valid(Graph, Active));

    const auto Update = [&](UEdGraphPin* Exec, UEdGraphPin* Target, UEdGraphPin* Rate, UEdGraphPin* Progress) {
        auto* Estimate = Call(Graph, Members, TEXT("UpdateEstimate"), Exec);
        Wire(Target, Estimate, TEXT("Source"));
        Wire(Progress, Estimate, TEXT("Progress"));
        Wire(Out(Call(Graph, UGameplayStatics::StaticClass(), TEXT("GetTimeSeconds"))), Estimate, TEXT("Now"));
        if (Rate) Wire(Rate, Estimate, TEXT("Nominal"));
        auto* Paint = Call(Graph, Members, TEXT("PaintSeconds"), Then(Estimate));
        Wire(Bar, Paint, TEXT("Bar"));
        Wire(Hud, Paint, TEXT("Hud"));
        Wire(Canvas, Paint, TEXT("Canvas"));
        Wire(Pin(Estimate, TEXT("Seconds")), Paint, TEXT("Seconds"));
    };

    auto* Nominal = Call(Graph, Members, TEXT("GetNominalRate"), Then(HasTarget));
    Wire(Active, Nominal, TEXT("Usable"));
    Wire(Pawn, Nominal, TEXT("Pawn"));
    auto* Progress = Call(Graph, Members, TEXT("ReadProgress"), Then(Nominal));
    Wire(Active, Progress, TEXT("Usable"));
    Wire(Bar, Progress, TEXT("Bar"));
    Update(Then(Progress), Active, Pin(Nominal, TEXT("Rate")), Pin(Progress, TEXT("Progress")));

    auto* Percent = Read(Graph, UProgressBar::StaticClass(), TEXT("Percent"), Bar);
    Update(Pin(HasTarget, TEXT("else")), Bar, nullptr, Percent);
}

// Start a local timer on the loader instance, with no replicated actors or components.
UEdGraphPin* StartTimer(UEdGraph* Graph, UEdGraphPin* Exec, const TCHAR* FunctionName, const TCHAR* Interval)
{
    auto* Self = Node<UK2Node_Self>(Graph);
    Self->AllocateDefaultPins();
    auto* Timer = Call(Graph, UKismetSystemLibrary::StaticClass(), TEXT("K2_SetTimer"), Exec);
    Wire(Pin(Self, TEXT("self")), Timer, TEXT("Object"));
    Pin(Timer, TEXT("FunctionName"))->DefaultValue = FunctionName;
    Pin(Timer, TEXT("Time"))->DefaultValue = Interval;
    Pin(Timer, TEXT("bLooping"))->DefaultValue = TEXT("true");
    return Then(Timer);
}

// Generate the only stateful runtime class and bind it to the loader lifecycle.
UClass* MakeController(TArrayView<const HoldBarBinding> Bars, TArrayView<const StockHudBinding> Huds, UClass* LabelClass, UPawnStat* UsageSpeed)
{
    auto* Blueprint = Make(CavePath, AActor::StaticClass());
    Member(Blueprint, TEXT("Label"), K2::PC_Object, LabelClass);
    Member(Blueprint, TEXT("SampleSource"), K2::PC_Object, UObject::StaticClass());
    for (auto* Field : {TEXT("SampleClock"), TEXT("SampleProgress"), TEXT("SampleInterval"),
        TEXT("ObservedRate"), TEXT("LastSampleRate"), TEXT("LastNominal"), TEXT("Calibration"),
        TEXT("DisplayedSeconds"), TEXT("DisplayClock")})
        Member(Blueprint, Field, K2::PC_Float);
    Member(Blueprint, TEXT("PendingIncrease"), K2::PC_Boolean);

    MakeReadEstimate(Blueprint);
    MakeDisplayEstimate(Blueprint);
    MakeNominalRate(Blueprint, UsageSpeed);
    MakeProgress(Blueprint);
    MakeBarLayout(Blueprint);
    MakeReadHud(Blueprint, Bars, Huds);
    MakeBarVisibility(Blueprint);
    MakeInteractionContext(Blueprint);
    MakeClear(Blueprint);
    MakeCreateLabel(Blueprint, LabelClass);
    MakeAttachLabel(Blueprint);
    Compile(Blueprint);
    MakePaint(Blueprint, LabelClass);
    MakePickBar(Blueprint, Bars);
    MakeEstimate(Blueprint);
    Compile(Blueprint);
    MakeRefresh(Blueprint, Bars);

    auto* Events = FBlueprintEditorUtils::FindEventGraph(Blueprint);
    const auto Event = [&](const TCHAR* Name) {
        auto* NodeEvent = Node<UK2Node_Event>(Events);
        NodeEvent->EventReference.SetExternalMember(FName(Name), AActor::StaticClass());
        NodeEvent->bOverrideFunction = true;
        NodeEvent->AllocateDefaultPins();
        return Then(NodeEvent);
    };
    StartTimer(Events, Event(TEXT("ReceiveBeginPlay")), TEXT("RefreshCountdown"), PollSeconds);
    auto* Label = Read(Events, nullptr, TEXT("Label"));
    auto* End = Branch(Events, Event(TEXT("ReceiveEndPlay")), Valid(Events, Label));
    Call(Events, UWidget::StaticClass(), TEXT("RemoveFromParent"), Then(End), Label);
    Compile(Blueprint, true);
    return Blueprint->GeneratedClass;
}
