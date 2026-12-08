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

// Convert a progress bar's local point to DPI-adjusted viewport coordinates.
UEdGraphPin* ToViewport(UEdGraph* Graph, UEdGraphPin* Geometry, UEdGraphPin* LocalPoint)
{
    auto* Point = Call(Graph, USlateBlueprintLibrary::StaticClass(), TEXT("LocalToViewport"));
    Wire(Geometry, Point, TEXT("Geometry"));
    if (LocalPoint) Wire(LocalPoint, Point, TEXT("LocalCoordinate"));
    return Pin(Point, TEXT("ViewportPosition"));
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

// Paint the label using the original bar's geometry, opacity and live theme color.
void MakePaint(UBlueprint* Blueprint, UClass* LabelClass)
{
    auto* Entry = Function(Blueprint, TEXT("PaintSeconds"));
    auto* Bar = Input(Entry, TEXT("Bar"), K2::PC_Object, UProgressBar::StaticClass());
    auto* Hud = Input(Entry, TEXT("Hud"), K2::PC_Object, UUserWidget::StaticClass());
    auto* Seconds = Input(Entry, TEXT("Seconds"), K2::PC_Float);
    auto* Graph = Entry->GetGraph();
    auto* Label = Read(Graph, nullptr, TEXT("Label"));
    auto* Geometry = Out(Call(Graph, UWidget::StaticClass(), TEXT("GetCachedGeometry"), nullptr, Bar));
    auto* Size = Call(Graph, USlateBlueprintLibrary::StaticClass(), TEXT("GetLocalSize"));
    Wire(Geometry, Size, TEXT("Geometry"));
    auto* Dimensions = Split(Graph, Out(Size));
    auto* HalfWidth = Math(Graph, TEXT("Multiply_FloatFloat"), Pin(Dimensions, TEXT("X")), nullptr, TEXT("0.5"));
    auto* BottomCenter = Split(Graph, ToViewport(Graph, Geometry, Vector(Graph, HalfWidth, Pin(Dimensions, TEXT("Y")))));
    auto* Top = Split(Graph, ToViewport(Graph, Geometry, nullptr));
    auto* Height = Math(Graph, TEXT("Subtract_FloatFloat"), Pin(BottomCenter, TEXT("Y")), Pin(Top, TEXT("Y")));
    auto* HasHeight = Math(Graph, TEXT("Greater_FloatFloat"), Height, nullptr, TEXT("0.0"));
    auto* ValidTime = Math(Graph, TEXT("GreaterEqual_FloatFloat"), Seconds, nullptr, TEXT("0.0"));
    auto* Show = Branch(Graph, Then(Entry), Math(Graph, TEXT("BooleanAND"), HasHeight, ValidTime));
    Visibility(Graph, Pin(Show, TEXT("else")), Label, TEXT("Collapsed"));

    auto* NewY = Math(Graph, TEXT("Add_FloatFloat"), Pin(BottomCenter, TEXT("Y")), nullptr, GapBelowBar);
    auto* Position = Call(Graph, UUserWidget::StaticClass(), TEXT("SetPositionInViewport"), Then(Show), Label);
    Wire(Vector(Graph, Pin(BottomCenter, TEXT("X")), NewY), Position, TEXT("Position"));
    Pin(Position, TEXT("bRemoveDPIScale"))->DefaultValue = TEXT("false");

    auto* Scale = Math(Graph, TEXT("Divide_FloatFloat"), Height, nullptr, ReferenceBarHeight);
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

// Cache each local stock widget independently so late-created prompts can replace older instances.
void MakeFindHud(UBlueprint* Blueprint, TArrayView<const HoldBarBinding> Bindings)
{
    auto* Entry = Function(Blueprint, TEXT("FindHud"));
    auto* Graph = Entry->GetGraph();
    auto* GetPlayer = Call(Graph, UGameplayStatics::StaticClass(), TEXT("GetPlayerController"));
    auto* Player = Out(GetPlayer);
    auto* HasPlayer = Branch(Graph, Then(Entry), Valid(Graph, Player));
    auto* Next = Then(HasPlayer);
    for (const auto& Binding : Bindings)
    {
        const auto* Field = Binding.Layout->CacheField;
        auto* Find = Call(Graph, UWidgetBlueprintLibrary::StaticClass(), TEXT("GetAllWidgetsOfClass"), Store(Graph, Next, Field));
        Pin(Find, TEXT("WidgetClass"))->DefaultObject = Binding.WidgetClass;
        Pin(Find, TEXT("TopLevelOnly"))->DefaultValue = TEXT("false");
        auto* Loop = ForEach(Graph, Then(Find), Pin(Find, TEXT("FoundWidgets")));
        auto* Hud = CastTo(Graph, Pin(Loop, TEXT("Array Element")), Binding.WidgetClass);
        auto* Owner = Out(Call(Graph, UUserWidget::StaticClass(), TEXT("GetOwningPlayer"), nullptr, Hud));
        auto* Local = Branch(Graph, Pin(Loop, TEXT("LoopBody")), Math(Graph, TEXT("EqualEqual_ObjectObject"), Owner, Player));
        auto* Visible = WidgetShown(Graph, Hud);
        auto* Pick = Math(Graph, TEXT("BooleanOR"), Visible, Math(Graph, TEXT("Not_PreBool"),
            Valid(Graph, Read(Graph, nullptr, Field))));
        Store(Graph, Then(Branch(Graph, Then(Local), Pick)), Field, Hud);
        Next = Pin(Loop, TEXT("Completed"));
    }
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
    auto* HudVisible = WidgetShown(Graph, Hud);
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
    auto* Described = Input(Entry, TEXT("AllowDescribed"), K2::PC_Boolean);
    auto* Simple = Input(Entry, TEXT("AllowSimple"), K2::PC_Boolean);
    auto* Graph = Entry->GetGraph();
    const auto Return = [&](UEdGraphPin* Exec, UEdGraphPin* Bar = nullptr, UEdGraphPin* Hud = nullptr) {
        auto* Result = Node<UK2Node_FunctionResult>(Graph);
        Result->AllocateDefaultPins();
        auto* SelectedBar = Result->CreateUserDefinedPin(TEXT("Bar"), Type(K2::PC_Object, UProgressBar::StaticClass()), EGPD_Input);
        auto* SelectedHud = Result->CreateUserDefinedPin(TEXT("Hud"), Type(K2::PC_Object, UUserWidget::StaticClass()), EGPD_Input);
        Wire(Exec, Result, TEXT("execute"));
        if (Bar) Wire(Bar, SelectedBar);
        if (Hud) Wire(Hud, SelectedHud);
    };

    // Sequence inputs let each ineligible or collapsed route fall through naturally.
    auto* Sequence = Node<UK2Node_ExecutionSequence>(Graph);
    Sequence->AllocateDefaultPins();
    Wire(Then(Entry), Sequence, TEXT("execute"));
    for (int32 Index = 2; Index < Bindings.Num() + 1; ++Index) Sequence->AddInputPin();

    for (int32 Index = 0; Index < Bindings.Num(); ++Index)
    {
        const auto& Binding = Bindings[Index];
        auto* Hud = Read(Graph, nullptr, Binding.Layout->CacheField);
        auto* Allowed = Valid(Graph, Hud);
        if (Index != 0)
            Allowed = Math(Graph, TEXT("BooleanAND"), Allowed, Index == 1 ? Described : Simple);
        auto* Available = Branch(Graph, Sequence->GetThenPinGivenIndex(Index), Allowed);
        auto* Bar = Read(Graph, Binding.WidgetClass, Binding.Layout->ProgressField, Hud);
        auto* VisibilityCheck = Call(Graph, Blueprint->SkeletonGeneratedClass, TEXT("IsBarShown"), Then(Available));
        Wire(Bar, VisibilityCheck, TEXT("Bar"));
        Wire(Hud, VisibilityCheck, TEXT("Hud"));
        auto* Shown = Branch(Graph, Then(VisibilityCheck), Pin(VisibilityCheck, TEXT("Shown")));
        Return(Then(Shown), Bar, Hud);
    }
    Return(Sequence->GetThenPinGivenIndex(Bindings.Num()));
}

// Read local interaction state and exclude the progress shown when another player revives this pawn.
void MakeInteractionContext(UBlueprint* Blueprint)
{
    auto* Entry = Function(Blueprint, TEXT("GetInteractionContext"));
    auto* Pawn = Input(Entry, TEXT("Pawn"), K2::PC_Object, APlayerCharacter::StaticClass());
    auto* Graph = Entry->GetGraph();
    const auto Return = [&](UEdGraphPin* Exec, bool bCanUse, UEdGraphPin* Active = nullptr, UEdGraphPin* Described = nullptr) {
        auto* Result = Node<UK2Node_FunctionResult>(Graph);
        Result->AllocateDefaultPins();
        auto* Source = Result->CreateUserDefinedPin(TEXT("Active"), Type(K2::PC_Object, UUsableComponentBase::StaticClass()), EGPD_Input);
        auto* AllowDescribed = Result->CreateUserDefinedPin(TEXT("AllowDescribed"), Type(K2::PC_Boolean), EGPD_Input);
        auto* AllowSimple = Result->CreateUserDefinedPin(TEXT("AllowSimple"), Type(K2::PC_Boolean), EGPD_Input);
        AllowSimple->DefaultValue = bCanUse ? TEXT("true") : TEXT("false");
        Wire(Exec, Result, TEXT("execute"));
        if (Active) Wire(Active, Source);
        if (Described) Wire(Described, AllowDescribed);
    };

    auto* Down = Branch(Graph, Then(Entry), Out(Call(Graph, APlayerCharacter::StaticClass(), TEXT("IsDown"), nullptr, Pawn)));
    Return(Then(Down), false);
    auto* Find = Call(Graph, AActor::StaticClass(), TEXT("GetComponentByClass"), nullptr, Pawn);
    Pin(Find, TEXT("ComponentClass"))->DefaultObject = UCharacterUseComponent::StaticClass();
    auto* Use = CastTo(Graph, Out(Find), UCharacterUseComponent::StaticClass());
    auto* HasUse = Branch(Graph, Pin(Down, TEXT("else")), Valid(Graph, Use));
    Return(Pin(HasUse, TEXT("else")), true);
    auto* Active = Out(Call(Graph, UCharacterUseComponent::StaticClass(), TEXT("GetActiveUsable"), nullptr, Use));
    auto* Depositing = Out(Call(Graph, UCharacterUseComponent::StaticClass(), TEXT("GetIsDepositing"), nullptr, Use));
    Return(Then(HasUse), true, Active, Math(Graph, TEXT("BooleanOR"), Valid(Graph, Active), Depositing));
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

// Construct and size the overlay once, outside the original widget tree.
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
    auto* Hidden = Visibility(Graph, Saved, Label, TEXT("Collapsed"));
    auto* Align = Call(Graph, UUserWidget::StaticClass(), TEXT("SetAlignmentInViewport"), Hidden, Label);
    Pin(Align, TEXT("Alignment"))->DefaultValue = CenterTop;
    auto* Pivot = Call(Graph, UWidget::StaticClass(), TEXT("SetRenderTransformPivot"), Then(Align), Label);
    Pin(Pivot, TEXT("Pivot"))->DefaultValue = CenterTop;
    auto* Extent = Call(Graph, UUserWidget::StaticClass(), TEXT("SetDesiredSizeInViewport"), Then(Pivot), Label);
    Pin(Extent, TEXT("Size"))->DefaultValue = LabelExtent;
    auto* Add = Call(Graph, UUserWidget::StaticClass(), TEXT("AddToViewport"), Then(Extent), Label);
    Pin(Add, TEXT("ZOrder"))->DefaultValue = TEXT("5");
}

// Sample the selected local HUD bar using the existing rate and progress calculation.
void MakeRefresh(UBlueprint* Blueprint)
{
    auto* Entry = Function(Blueprint, TEXT("RefreshCountdown"));
    auto* Graph = Entry->GetGraph();
    UClass* Members = Blueprint->SkeletonGeneratedClass;
    auto* Label = Read(Graph, nullptr, TEXT("Label"));
    const auto Clear = [&](UEdGraphPin* Exec) { Call(Graph, Members, TEXT("ClearCountdown"), Exec); };
    auto* Player = Out(Call(Graph, UGameplayStatics::StaticClass(), TEXT("GetPlayerController")));
    auto* HasPlayer = Branch(Graph, Then(Entry), Valid(Graph, Player));
    Clear(Pin(HasPlayer, TEXT("else")));
    auto* Pawn = CastTo(Graph, Out(Call(Graph, AController::StaticClass(), TEXT("K2_GetPawn"), nullptr, Player)), APlayerCharacter::StaticClass());
    auto* HasPawn = Branch(Graph, Then(HasPlayer), Valid(Graph, Pawn));
    Clear(Pin(HasPawn, TEXT("else")));

    auto* Context = Call(Graph, Members, TEXT("GetInteractionContext"), Then(HasPawn));
    Wire(Pawn, Context, TEXT("Pawn"));
    auto* Selection = Call(Graph, Members, TEXT("PickHoldBar"), Then(Context));
    Wire(Pin(Context, TEXT("AllowDescribed")), Selection, TEXT("AllowDescribed"));
    Wire(Pin(Context, TEXT("AllowSimple")), Selection, TEXT("AllowSimple"));
    auto* Bar = Pin(Selection, TEXT("Bar"));
    auto* Hud = Pin(Selection, TEXT("Hud"));
    auto* HasBar = Branch(Graph, Then(Selection), Valid(Graph, Bar));
    Clear(Pin(HasBar, TEXT("else")));

    auto* HasLabel = Branch(Graph, Then(HasBar), Valid(Graph, Label));
    auto* Create = Call(Graph, Members, TEXT("CreateLabel"), Pin(HasLabel, TEXT("else")));
    Wire(Player, Create, TEXT("Player"));

    auto* Active = Pin(Context, TEXT("Active"));
    auto* HasTarget = Branch(Graph, Then(HasLabel), Valid(Graph, Active));

    const auto Update = [&](UEdGraphPin* Exec, UEdGraphPin* Target, UEdGraphPin* Rate, UEdGraphPin* Progress) {
        auto* Estimate = Call(Graph, Members, TEXT("UpdateEstimate"), Exec);
        Wire(Target, Estimate, TEXT("Source"));
        Wire(Progress, Estimate, TEXT("Progress"));
        Wire(Out(Call(Graph, UGameplayStatics::StaticClass(), TEXT("GetTimeSeconds"))), Estimate, TEXT("Now"));
        if (Rate) Wire(Rate, Estimate, TEXT("Nominal"));
        auto* Paint = Call(Graph, Members, TEXT("PaintSeconds"), Then(Estimate));
        Wire(Bar, Paint, TEXT("Bar"));
        Wire(Hud, Paint, TEXT("Hud"));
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
    Update(Pin(HasTarget, TEXT("else")), Hud, nullptr, Percent);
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
UClass* MakeController(TArrayView<const HoldBarBinding> Bindings, UClass* LabelClass)
{
    auto* Blueprint = Make(CavePath, AActor::StaticClass());
    for (const auto& Binding : Bindings)
        Member(Blueprint, Binding.Layout->CacheField, K2::PC_Object, Binding.WidgetClass);
    Member(Blueprint, TEXT("Label"), K2::PC_Object, LabelClass);
    Member(Blueprint, TEXT("SampleSource"), K2::PC_Object, UObject::StaticClass());
    for (auto* Field : {TEXT("SampleClock"), TEXT("SampleProgress"), TEXT("SampleInterval"),
        TEXT("ObservedRate"), TEXT("LastNominal"), TEXT("Calibration")})
        Member(Blueprint, Field, K2::PC_Float);

    MakeReadEstimate(Blueprint);
    MakeNominalRate(Blueprint);
    MakeProgress(Blueprint);
    MakePaint(Blueprint, LabelClass);
    MakeFindHud(Blueprint, Bindings);
    MakeBarVisibility(Blueprint);
    MakeInteractionContext(Blueprint);
    MakeClear(Blueprint);
    MakeCreateLabel(Blueprint, LabelClass);
    Compile(Blueprint);
    MakePickBar(Blueprint, Bindings);
    MakeEstimate(Blueprint);
    Compile(Blueprint);
    MakeRefresh(Blueprint);

    auto* Events = FBlueprintEditorUtils::FindEventGraph(Blueprint);
    const auto Event = [&](const TCHAR* Name) {
        auto* NodeEvent = Node<UK2Node_Event>(Events);
        NodeEvent->EventReference.SetExternalMember(FName(Name), AActor::StaticClass());
        NodeEvent->bOverrideFunction = true;
        NodeEvent->AllocateDefaultPins();
        return Then(NodeEvent);
    };
    auto* Find = StartTimer(Events, Event(TEXT("ReceiveBeginPlay")), TEXT("FindHud"), HudSearchSeconds);
    StartTimer(Events, Find, TEXT("RefreshCountdown"), PollSeconds);
    auto* Label = Read(Events, nullptr, TEXT("Label"));
    auto* End = Branch(Events, Event(TEXT("ReceiveEndPlay")), Valid(Events, Label));
    Call(Events, UWidget::StaticClass(), TEXT("RemoveFromParent"), Then(End), Label);
    Compile(Blueprint, true);
    return Blueprint->GeneratedClass;
}
