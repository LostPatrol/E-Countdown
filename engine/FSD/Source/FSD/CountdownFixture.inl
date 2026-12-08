// Exercise the generated Blueprint bytecode without starting the game.

// Set or read a typed K2 call parameter by its reflected name.
template <class Property, class Value>
Value& FixtureParam(UFunction* Function, FStructOnScope& Args, const TCHAR* Name)
{
    auto* Field = FindFProperty<Property>(Function, Name);
    check(Field);
    return *Field->template ContainerPtrToValuePtr<Value>(Args.GetStructMemory());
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
