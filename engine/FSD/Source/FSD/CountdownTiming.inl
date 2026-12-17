// Generate the live rate calculation and progress-based estimator in stock Blueprint nodes.

// Separate adjacent progress observations enough to avoid expanding one network correction into a rate spike.
constexpr TCHAR SampleWindow[] = TEXT("0.12");
// Treat a negative or unchanged observation as no new progress.
constexpr TCHAR ProgressEpsilon[] = TEXT("0.00001");
// Retain an estimate across a missed replication update or a continuous-use pulse.
constexpr TCHAR MinimumSampleLifetime[] = TEXT("0.65");
// Give recent observations more weight while smoothing quantized client updates.
constexpr TCHAR ObservationWeight[] = TEXT("0.65");
// Require adjacent startup rates to agree within a quarter of the faster rate.
constexpr TCHAR StableRateTolerance[] = TEXT("0.25");
// A delayed update must not create an equally long extrapolation window.
constexpr TCHAR MaximumExtrapolation[] = TEXT("0.5");
// Allow an upward correction only after two progress samples exceed this error.
constexpr TCHAR ConfirmedIncreaseSeconds[] = TEXT("0.3");
// Small downward corrections track near real time. Larger ones converge faster.
constexpr TCHAR DisplayCatchupGain[] = TEXT("5.0");
constexpr TCHAR MaximumDisplaySpeed[] = TEXT("3.0"); // Displayed seconds per game second.
// Detect a new hold or repair segment that starts between HUD refreshes.
constexpr TCHAR RestartProgress[] = TEXT("0.02");
constexpr TCHAR MinimumRestartBaseline[] = TEXT("0.1");

// Single uses multiply general usage speed, the optional action stat and group speed.
void MakeNominalRate(UBlueprint* Blueprint, UPawnStat* UsageSpeed)
{
    auto* Entry = Function(Blueprint, TEXT("GetNominalRate"));
    auto* Usable = Input(Entry, TEXT("Usable"), K2::PC_Object, UUsableComponentBase::StaticClass());
    auto* Pawn = Input(Entry, TEXT("Pawn"), K2::PC_Object, APlayerCharacter::StaticClass());
    auto* Graph = Entry->GetGraph();
    auto* Single = CastTo(Graph, Usable, USingleUsableComponent::StaticClass());
    auto* HasSingle = Branch(Graph, Then(Entry), Valid(Graph, Single));
    ReturnFloat(Graph, Pin(HasSingle, TEXT("else")), TEXT("Rate"));

    auto* Class = USingleUsableComponent::StaticClass();
    auto* Duration = Read(Graph, Class, TEXT("useDuration"), Single);
    auto* Timed = Branch(Graph, Then(HasSingle), Math(Graph, TEXT("Greater_FloatFloat"), Duration, nullptr, ProgressEpsilon));
    ReturnFloat(Graph, Pin(Timed, TEXT("else")), TEXT("Rate"));

    auto* Count = Read(Graph, Class, TEXT("userCount"), Single);
    auto* Additional = Math(Graph, TEXT("Max"), Math(Graph, TEXT("Subtract_IntInt"), Count, nullptr, TEXT("1")), nullptr, TEXT("0"));
    auto* Multiplier = Read(Graph, Class, TEXT("CoopUseMultiplier"), Single);
    auto* ExtraSpeed = Math(Graph, TEXT("Multiply_FloatFloat"), Additional, Multiplier);
    auto* GroupSpeed = Choose(Graph, Read(Graph, Class, TEXT("CoopUse"), Single),
        Math(Graph, TEXT("Add_FloatFloat"), ExtraSpeed, nullptr, TEXT("1.0")), nullptr, TEXT("1.0"));
    auto* Base = Math(Graph, TEXT("Divide_FloatFloat"), GroupSpeed, Duration);
    auto* Stat = Read(Graph, Class, TEXT("UseSpeedStat"), Single);
    auto* Stats = Read(Graph, APlayerCharacter::StaticClass(), TEXT("PawnStatsComponent"), Pawn);
    auto* HasStats = Branch(Graph, Then(Timed), Valid(Graph, Stats));
    ReturnFloat(Graph, Pin(HasStats, TEXT("else")), TEXT("Rate"), Base);

    const auto Speed = [&](UEdGraphPin* Specific) {
        auto* Getter = Call(Graph, UPawnStatsComponent::StaticClass(), TEXT("GetStatValue"), nullptr, Stats);
        if (Specific) Wire(Specific, Getter, TEXT("Stat"));
        else Pin(Getter, TEXT("Stat"))->DefaultObject = UsageSpeed;
        auto* Positive = Math(Graph, TEXT("Greater_FloatFloat"), Out(Getter), nullptr, ProgressEpsilon);
        return Choose(Graph, Positive, Out(Getter), nullptr, TEXT("1.0"));
    };
    auto* GeneralRate = Math(Graph, TEXT("Multiply_FloatFloat"), Base, Speed(nullptr));
    auto* HasStat = Branch(Graph, Then(HasStats), Valid(Graph, Stat));
    ReturnFloat(Graph, Pin(HasStat, TEXT("else")), TEXT("Rate"), GeneralRate);
    ReturnFloat(Graph, Then(HasStat), TEXT("Rate"), Math(Graph, TEXT("Multiply_FloatFloat"), GeneralRate, Speed(Stat)));
}

// Read the stock HUD's interaction fraction, with a repair-specific progress source.
void MakeProgress(UBlueprint* Blueprint)
{
    auto* Entry = Function(Blueprint, TEXT("ReadProgress"));
    auto* Usable = Input(Entry, TEXT("Usable"), K2::PC_Object, UUsableComponentBase::StaticClass());
    auto* Bar = Input(Entry, TEXT("Bar"), K2::PC_Object, UProgressBar::StaticClass());
    auto* Graph = Entry->GetGraph();
    auto* Displayed = Read(Graph, UProgressBar::StaticClass(), TEXT("Percent"), Bar);
    auto* Continuous = CastTo(Graph, Usable, UContinuousUsableComponent::StaticClass());
    auto* PulseAction = Branch(Graph, Then(Entry), Valid(Graph, Continuous));
    ReturnFloat(Graph, Pin(PulseAction, TEXT("else")), TEXT("Progress"), Displayed);

    auto* Owner = Out(Call(Graph, UActorComponent::StaticClass(), TEXT("GetOwner"), nullptr, Continuous));
    auto* Escort = CastTo(Graph, Owner, AEscortMule::StaticClass());
    auto* IsEscort = Branch(Graph, Then(PulseAction), Valid(Graph, Escort));
    ReturnFloat(Graph, Pin(IsEscort, TEXT("else")), TEXT("Progress"), Displayed);

    auto* FindHealth = Call(Graph, AActor::StaticClass(), TEXT("GetComponentByClass"), nullptr, Escort);
    Pin(FindHealth, TEXT("ComponentClass"))->DefaultObject = UFriendlyHealthComponent::StaticClass();
    auto* Health = CastTo(Graph, Out(FindHealth), UFriendlyHealthComponent::StaticClass());
    auto* HasHealth = Branch(Graph, Then(IsEscort), Valid(Graph, Health));
    ReturnFloat(Graph, Pin(HasHealth, TEXT("else")), TEXT("Progress"), Displayed);
    auto* Segment = Call(Graph, UHealthComponent::StaticClass(), TEXT("GetCurrentHealthSegment"), nullptr, Health);
    ReturnFloat(Graph, Then(HasHealth), TEXT("Progress"), Pin(Segment, TEXT("segmentHealthPercent")));
}

// Use the most recent valid rate with short interpolation between replicated progress samples.
void MakeReadEstimate(UBlueprint* Blueprint)
{
    auto* Entry = Function(Blueprint, TEXT("ReadEstimate"));
    auto* Progress = Input(Entry, TEXT("Progress"), K2::PC_Float);
    auto* Now = Input(Entry, TEXT("Now"), K2::PC_Float);
    auto* Nominal = Input(Entry, TEXT("Nominal"), K2::PC_Float);
    auto* Graph = Entry->GetGraph();
    auto* Known = Math(Graph, TEXT("Greater_FloatFloat"), Nominal, nullptr, ProgressEpsilon);
    auto* Observed = Read(Graph, nullptr, TEXT("ObservedRate"));
    auto* HasObservation = Math(Graph, TEXT("Greater_FloatFloat"), Observed, nullptr, ProgressEpsilon);
    auto* Rate = Choose(Graph, Known, Math(Graph, TEXT("Multiply_FloatFloat"), Nominal,
        Read(Graph, nullptr, TEXT("Calibration"))), Observed);
    auto* Age = Math(Graph, TEXT("Subtract_FloatFloat"), Now, Read(Graph, nullptr, TEXT("SampleClock")));
    auto* Interval = Read(Graph, nullptr, TEXT("SampleInterval"));
    auto* Freshness = Math(Graph, TEXT("FMax"), Math(Graph, TEXT("Multiply_FloatFloat"), Interval, nullptr, TEXT("2.0")),
        nullptr, MinimumSampleLifetime);
    auto* Fresh = Math(Graph, TEXT("LessEqual_FloatFloat"), Age, Freshness);
    auto* HasRate = Math(Graph, TEXT("Greater_FloatFloat"), Rate, nullptr, ProgressEpsilon);
    auto* CanShow = Branch(Graph, Then(Entry), Math(Graph, TEXT("BooleanAND"), HasRate,
        Math(Graph, TEXT("BooleanOR"), Known, Fresh)));
    ReturnFloat(Graph, Pin(CanShow, TEXT("else")), TEXT("Seconds"), nullptr, TEXT("-1.0"));

    auto* Horizon = Math(Graph, TEXT("FMin"), Interval, nullptr, MaximumExtrapolation);
    auto* Prediction = Math(Graph, TEXT("Add_FloatFloat"), Read(Graph, nullptr, TEXT("SampleProgress")),
        Math(Graph, TEXT("Multiply_FloatFloat"), Math(Graph, TEXT("FMin"), Age, Horizon), Rate));
    auto* EffectiveProgress = Choose(Graph, HasObservation, Math(Graph, TEXT("FMax"), Progress, Prediction), Progress);
    auto* OneMinus = Call(Graph, KMath::StaticClass(), TEXT("Subtract_FloatFloat"));
    Pin(OneMinus, TEXT("A"))->DefaultValue = TEXT("1.0");
    Wire(EffectiveProgress, OneMinus, TEXT("B"));
    auto* Seconds = Math(Graph, TEXT("Divide_FloatFloat"), Out(OneMinus), Rate);
    auto* Active = Math(Graph, TEXT("Less_FloatFloat"), Progress, nullptr, TEXT("1.0"));
    ReturnFloat(Graph, Then(CanShow), TEXT("Seconds"), Choose(Graph, Active,
        Math(Graph, TEXT("FMax"), Seconds, nullptr, TEXT("0.1"))));
}

// Reconcile the display independently from the progress estimator and round only in the HUD.
void MakeDisplayEstimate(UBlueprint* Blueprint)
{
    auto* Entry = Function(Blueprint, TEXT("StabilizeEstimate"));
    auto* Seconds = Input(Entry, TEXT("Seconds"), K2::PC_Float);
    auto* Now = Input(Entry, TEXT("Now"), K2::PC_Float);
    auto* Restart = Input(Entry, TEXT("Restart"), K2::PC_Boolean);
    auto* NewSample = Input(Entry, TEXT("NewSample"), K2::PC_Boolean);
    auto* Graph = Entry->GetGraph();
    auto* Displayed = Read(Graph, nullptr, TEXT("DisplayedSeconds"));
    auto* Pending = Read(Graph, nullptr, TEXT("PendingIncrease"));
    auto* Gap = Math(Graph, TEXT("Subtract_FloatFloat"), Displayed, Seconds);
    auto* Increase = Math(Graph, TEXT("GreaterEqual_FloatFloat"),
        Math(Graph, TEXT("Subtract_FloatFloat"), Seconds, Displayed), nullptr, ConfirmedIncreaseSeconds);
    auto* NewIncrease = Math(Graph, TEXT("BooleanAND"), NewSample, Increase);
    auto* Confirmed = Math(Graph, TEXT("BooleanAND"), NewIncrease, Pending);
    auto* StartsOrEnds = Math(Graph, TEXT("BooleanOR"),
        Math(Graph, TEXT("LessEqual_FloatFloat"), Displayed, nullptr, TEXT("0.0")),
        Math(Graph, TEXT("LessEqual_FloatFloat"), Seconds, nullptr, TEXT("0.0")));
    auto* Snap = Branch(Graph, Then(Entry), Math(Graph, TEXT("BooleanOR"), StartsOrEnds,
        Math(Graph, TEXT("BooleanOR"), Restart, Confirmed)));

    const auto Save = [&](UEdGraphPin* Exec, UEdGraphPin* VisibleSeconds) {
        Exec = Store(Graph, Exec, TEXT("DisplayedSeconds"), VisibleSeconds);
        Exec = Store(Graph, Exec, TEXT("DisplayClock"), Now);
        ReturnFloat(Graph, Exec, TEXT("Display"), Displayed);
    };
    Save(Store(Graph, Then(Snap), TEXT("PendingIncrease"), nullptr, TEXT("false")), Seconds);

    // Each qualifying measurement counts once, regardless of how many times the HUD polls it.
    auto* KeepPending = Math(Graph, TEXT("BooleanAND"), Pending, Math(Graph, TEXT("Not_PreBool"), NewSample));
    auto* Next = Store(Graph, Pin(Snap, TEXT("else")), TEXT("PendingIncrease"),
        Math(Graph, TEXT("BooleanOR"), NewIncrease, KeepPending));
    auto* TimeStep = Math(Graph, TEXT("FMax"), Math(Graph, TEXT("Subtract_FloatFloat"), Now,
        Read(Graph, nullptr, TEXT("DisplayClock"))), nullptr, TEXT("0.0"));
    auto* Ahead = Math(Graph, TEXT("FMax"), Gap, nullptr, TEXT("0.0"));
    auto* Speed = Math(Graph, TEXT("FMin"), Math(Graph, TEXT("Add_FloatFloat"),
        Math(Graph, TEXT("Multiply_FloatFloat"), Ahead, nullptr, DisplayCatchupGain), nullptr, TEXT("1.0")),
        nullptr, MaximumDisplaySpeed);
    auto* Advance = Math(Graph, TEXT("FMin"), Ahead, Math(Graph, TEXT("Multiply_FloatFloat"), TimeStep, Speed));
    Save(Next, Math(Graph, TEXT("Subtract_FloatFloat"), Displayed, Advance));
}

// Run the estimator after a session reset, a rate change, or the next progress sample.
void MakeEstimate(UBlueprint* Blueprint)
{
    auto* Entry = Function(Blueprint, TEXT("UpdateEstimate"));
    auto* Source = Input(Entry, TEXT("Source"), K2::PC_Object, UObject::StaticClass());
    auto* Progress = Input(Entry, TEXT("Progress"), K2::PC_Float);
    auto* Now = Input(Entry, TEXT("Now"), K2::PC_Float);
    auto* Nominal = Input(Entry, TEXT("Nominal"), K2::PC_Float);
    auto* Graph = Entry->GetGraph();
    auto* PreviousClock = Read(Graph, nullptr, TEXT("SampleClock"));
    auto* Delta = Math(Graph, TEXT("Subtract_FloatFloat"), Progress, Read(Graph, nullptr, TEXT("SampleProgress")));
    auto* Age = Math(Graph, TEXT("Subtract_FloatFloat"), Now, PreviousClock);
    auto* PreviousSource = Read(Graph, nullptr, TEXT("SampleSource"));
    auto* NewSource = Math(Graph, TEXT("NotEqual_ObjectObject"), Source, PreviousSource);

    // Commit the baseline only after rate calculations have consumed the previous sample.
    const auto Rebase = [&](UEdGraphPin* Exec) {
        Exec = Store(Graph, Exec, TEXT("SampleProgress"), Progress);
        Exec = Store(Graph, Exec, TEXT("LastNominal"), Nominal);
        return Store(Graph, Exec, TEXT("SampleClock"), Now);
    };
    const auto Finish = [&](UEdGraphPin* Exec, bool bRestart = false, bool bNewSample = false) {
        auto* Readout = Call(Graph, Blueprint->SkeletonGeneratedClass, TEXT("ReadEstimate"), Exec);
        Wire(Progress, Readout, TEXT("Progress"));
        Wire(Now, Readout, TEXT("Now"));
        Wire(Nominal, Readout, TEXT("Nominal"));
        auto* Display = Call(Graph, Blueprint->SkeletonGeneratedClass, TEXT("StabilizeEstimate"), Then(Readout));
        Wire(Pin(Readout, TEXT("Seconds")), Display, TEXT("Seconds"));
        Wire(Now, Display, TEXT("Now"));
        Pin(Display, TEXT("Restart"))->DefaultValue = bRestart ? TEXT("true") : TEXT("false");
        Pin(Display, TEXT("NewSample"))->DefaultValue = bNewSample ? TEXT("true") : TEXT("false");
        ReturnFloat(Graph, Then(Display), TEXT("Seconds"), Pin(Display, TEXT("Display")));
    };

    // Use a changed game rate immediately and discard samples taken at the previous speed.
    auto* SameRate = Call(Graph, KMath::StaticClass(), TEXT("NearlyEqual_FloatFloat"));
    Wire(Nominal, SameRate, TEXT("A"));
    Wire(Read(Graph, nullptr, TEXT("LastNominal")), SameRate, TEXT("B"));
    Pin(SameRate, TEXT("ErrorTolerance"))->DefaultValue = ProgressEpsilon;
    auto* Fell = Math(Graph, TEXT("Less_FloatFloat"), Delta, nullptr, TEXT("-0.00001"));
    auto* AtStart = Math(Graph, TEXT("LessEqual_FloatFloat"), Progress, nullptr, RestartProgress);
    auto* HadProgress = Math(Graph, TEXT("GreaterEqual_FloatFloat"), Read(Graph, nullptr, TEXT("SampleProgress")),
        nullptr, MinimumRestartBaseline);
    auto* StartedAgain = Math(Graph, TEXT("BooleanAND"), AtStart, HadProgress);
    auto* Restart = Branch(Graph, Then(Entry), Math(Graph, TEXT("BooleanOR"), NewSource,
        Math(Graph, TEXT("BooleanOR"), StartedAgain, Math(Graph, TEXT("Not_PreBool"), Out(SameRate)))));
    auto* Reset = Store(Graph, Then(Restart), TEXT("SampleSource"), Source);
    Reset = Store(Graph, Reset, TEXT("ObservedRate"), nullptr, TEXT("0.0"));
    Reset = Store(Graph, Reset, TEXT("LastSampleRate"), nullptr, TEXT("0.0"));
    Reset = Store(Graph, Reset, TEXT("Calibration"), nullptr, TEXT("1.0"));
    Reset = Store(Graph, Reset, TEXT("SampleInterval"), nullptr, SampleWindow);
    Finish(Rebase(Reset), true);

    // A small progress rollback corrects the sample baseline without restarting the readout.
    auto* Regressed = Branch(Graph, Pin(Restart, TEXT("else")), Fell);
    Finish(Rebase(Then(Regressed)));

    auto* Advancing = Math(Graph, TEXT("Greater_FloatFloat"), Delta, nullptr, ProgressEpsilon);
    auto* WindowReady = Math(Graph, TEXT("GreaterEqual_FloatFloat"), Age, nullptr, SampleWindow);
    auto* TakeSample = Branch(Graph, Pin(Regressed, TEXT("else")), Math(Graph, TEXT("BooleanAND"), Advancing, WindowReady));
    Finish(Pin(TakeSample, TEXT("else")));

    auto* NewRate = Math(Graph, TEXT("Divide_FloatFloat"), Delta, Age);
    auto* LastSample = Read(Graph, nullptr, TEXT("LastSampleRate"));
    auto* Agreement = Call(Graph, KMath::StaticClass(), TEXT("NearlyEqual_FloatFloat"));
    Wire(NewRate, Agreement, TEXT("A"));
    Wire(LastSample, Agreement, TEXT("B"));
    Wire(Math(Graph, TEXT("Multiply_FloatFloat"), Math(Graph, TEXT("FMax"), NewRate, LastSample),
        nullptr, StableRateTolerance), Agreement, TEXT("ErrorTolerance"));
    auto* Stable = Out(Agreement);
    auto* PairedRate = Math(Graph, TEXT("Multiply_FloatFloat"), Math(Graph, TEXT("Add_FloatFloat"), LastSample, NewRate),
        nullptr, TEXT("0.5"));

    // Start with a confirmed pair, then follow new measurements without another startup delay.
    auto* OldRate = Read(Graph, nullptr, TEXT("ObservedRate"));
    auto* Blend = Call(Graph, KMath::StaticClass(), TEXT("Lerp"));
    Wire(OldRate, Blend, TEXT("A"));
    Wire(NewRate, Blend, TEXT("B"));
    Pin(Blend, TEXT("Alpha"))->DefaultValue = ObservationWeight;
    auto* HasEstimate = Math(Graph, TEXT("Greater_FloatFloat"), OldRate, nullptr, ProgressEpsilon);
    auto* Ready = Math(Graph, TEXT("BooleanOR"), HasEstimate, Stable);
    auto* Smoothed = Choose(Graph, HasEstimate, Out(Blend), PairedRate);
    auto* Next = Store(Graph, Then(TakeSample), TEXT("ObservedRate"), Choose(Graph, Ready, Smoothed));
    Next = Store(Graph, Next, TEXT("SampleInterval"), Age);

    // Correct the input-speed model against real progress while keeping live speed changes responsive.
    auto* Known = Math(Graph, TEXT("Greater_FloatFloat"), Nominal, nullptr, ProgressEpsilon);
    auto* CanCalibrate = Branch(Graph, Next, Math(Graph, TEXT("BooleanAND"), Known, Stable));
    auto* MeasuredFactor = Math(Graph, TEXT("Divide_FloatFloat"), PairedRate, Nominal);
    auto* Calibrate = Call(Graph, KMath::StaticClass(), TEXT("Lerp"));
    Wire(Read(Graph, nullptr, TEXT("Calibration")), Calibrate, TEXT("A"));
    Wire(MeasuredFactor, Calibrate, TEXT("B"));
    Pin(Calibrate, TEXT("Alpha"))->DefaultValue = ObservationWeight;
    // Preserve the previous measurement until the estimate and calibration have consumed it.
    const auto FinishSample = [&](UEdGraphPin* Exec) {
        Finish(Rebase(Store(Graph, Exec, TEXT("LastSampleRate"), NewRate)), false, true);
    };
    FinishSample(Store(Graph, Then(CanCalibrate), TEXT("Calibration"), Out(Calibrate)));
    FinishSample(Pin(CanCalibrate, TEXT("else")));
}
