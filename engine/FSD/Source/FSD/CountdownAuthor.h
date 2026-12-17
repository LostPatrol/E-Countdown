// Declare the editor commandlet and the stock interfaces referenced by the cooked graphs.
#pragma once

#include "Commandlets/Commandlet.h"
#include "Blueprint/UserWidget.h"
#include "Components/ActorComponent.h"
#include "Engine/DataAsset.h"
#include "GameFramework/Character.h"
#include "CountdownAuthor.generated.h"

UCLASS()
class UCountdownAuthorCommandlet : public UCommandlet
{
    GENERATED_BODY()

public:
    // Generate, validate, or index the owned runtime assets.
    virtual int32 Main(const FString& Params) override;
};

UCLASS(Abstract, Blueprintable)
class UFSDMainHUDWidget : public UUserWidget
{
    GENERATED_BODY()
};

UCLASS(BlueprintType)
class UPawnStat : public UDataAsset
{
    GENERATED_BODY()
};

UCLASS(BlueprintType)
class UPawnStatsComponent : public UActorComponent
{
    GENERATED_BODY()

public:
    // Return the fixture's effective stat multiplier.
    UFUNCTION(BlueprintPure)
    float GetStatValue(UPawnStat* Stat) const
    {
        return Stat == FixtureUsageStat ? FixtureUsageSpeed : FixtureSpeed;
    }

    UPawnStat* FixtureUsageStat = nullptr;
    float FixtureUsageSpeed = 1.0f;

    // The fixture changes this value to model a live perk update.
    float FixtureSpeed = 1.0f;
};

UCLASS(BlueprintType)
class UUsableComponentBase : public UActorComponent
{
    GENERATED_BODY()
};

UCLASS(BlueprintType)
class UUsableComponent : public UUsableComponentBase
{
    GENERATED_BODY()
};

UCLASS(BlueprintType)
class USingleUsableComponent : public UUsableComponent
{
    GENERATED_BODY()

public:
    // Base seconds at one unit of use speed.
    UPROPERTY(BlueprintReadOnly)
    float useDuration = 0.0f;

    // Stock speed stat for the specific interaction, when configured.
    UPROPERTY(BlueprintReadOnly)
    UPawnStat* UseSpeedStat = nullptr;

    // Whether this interaction combines player work.
    UPROPERTY(BlueprintReadOnly)
    bool CoopUse = false;

    // Additional speed contribution used as the initial co-op estimate.
    UPROPERTY(BlueprintReadOnly)
    float CoopUseMultiplier = 1.0f;

    // The native component replicates its current participant count.
    UPROPERTY(BlueprintReadOnly)
    int32 userCount = 0;
};

UCLASS(BlueprintType)
class UContinuousUsableComponent : public UUsableComponent
{
    GENERATED_BODY()

public:
    // Native cadence of the continuous interaction's pulses.
    UPROPERTY(BlueprintReadOnly)
    float TimeBetweenTicks = 0.0f;
};

UCLASS(BlueprintType)
class UCharacterUseComponent : public UActorComponent
{
    GENERATED_BODY()

public:
    // Return the current local interaction component.
    UFUNCTION(BlueprintPure)
    UUsableComponentBase* GetActiveUsable() const { return FixtureUsable; }

    // Holds the active component used by the editor fixture.
    UPROPERTY()
    UUsableComponentBase* FixtureUsable = nullptr;
};

UCLASS(BlueprintType)
class APlayerCharacter : public ACharacter
{
    GENERATED_BODY()

public:
    // Local pawn stat component used by the stock interaction.
    UPROPERTY(BlueprintReadOnly)
    UPawnStatsComponent* PawnStatsComponent = nullptr;

    // Use the pawn's actual interaction component rather than a class search.
    UFUNCTION(BlueprintPure)
    UCharacterUseComponent* GetUseComponent() const { return FixtureUse; }

    // Represents the component associated with the local pawn.
    UPROPERTY()
    UCharacterUseComponent* FixtureUse = nullptr;

    // A downed pawn can see incoming revive progress on the context bar.
    UFUNCTION(BlueprintPure)
    bool IsDown() const { return bFixtureDown; }

    // Represents the local player's downed state in the editor.
    bool bFixtureDown = false;
};

UCLASS(BlueprintType)
class UHealthComponentBase : public UActorComponent
{
    GENERATED_BODY()
};

UCLASS(BlueprintType)
class UHealthComponent : public UHealthComponentBase
{
    GENERATED_BODY()

public:
    // Return the current repairable health segment and its normalized health.
    UFUNCTION(BlueprintPure)
    void GetCurrentHealthSegment(int32& Segment, float& segmentHealth, float& segmentHealthPercent)
    {
        Segment = 0;
        segmentHealth = FixtureHealth;
        segmentHealthPercent = FixtureHealth / 100.0f;
    }

    // Represents the health replicated to the local player.
    float FixtureHealth = 40.0f;
};

UCLASS(BlueprintType)
class UFriendlyHealthComponent : public UHealthComponent
{
    GENERATED_BODY()
};

UCLASS(BlueprintType)
class AEscortMule : public APawn
{
    GENERATED_BODY()
};
