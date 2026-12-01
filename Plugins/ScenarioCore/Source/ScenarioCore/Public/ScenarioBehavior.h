#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "ScenarioBehavior.generated.h"

class UScenarioEntityComponent;
class FJsonObject;

/**
 * Behaviours (plan 6.1).
 *
 * Each entity runs at most two activities:
 *  - a routine: what it does on its own (Behaviors.json "routines", by entity type), lowest precedence;
 *  - an order: given by the operator, or chained by another activity. It takes over from the routine
 *    until it ends or is cancelled; a new order replaces the current one only at equal or higher
 *    precedence, so the operator's orders win over chained ones.
 * Activities steer the entity through UScenarioEntityComponent (goal / hold); when none steers it,
 * the entity follows its route as before.
 *
 * Adding a behaviour = one FScenarioActivity class + one RegisterActivity call. The web gets the
 * list of kinds with the scenario and shows a button for each (plus what it needs: a point on the
 * map or another entity).
 */

enum class EScenarioPrecedence : uint8
{
	Routine = 0,
	Chained = 1,
	Operator = 2,
	Override = 3,
};

/** What an activity sees each step. */
struct FScenarioActivityContext
{
	UScenarioEntityComponent* Entity = nullptr;
	UWorld* World = nullptr;
	double SimTime = 0.0;
	double StepSeconds = 0.0;
	FRandomStream* Random = nullptr;
	/** Start another order for this entity when this one ends (chaining); set by the activity. */
	TFunction<void(const FString& Kind, const TSharedPtr<FJsonObject>& Params)> ChainOrder;
};

class SCENARIOCORE_API FScenarioActivity : public TSharedFromThis<FScenarioActivity>
{
public:
	virtual ~FScenarioActivity() = default;
	virtual FString Kind() const = 0;
	/** Short state for the UI ("escort Car_02 - 14 m"). */
	virtual FString Describe() const { return Kind(); }
	virtual void Begin(FScenarioActivityContext& Ctx) {}
	/** false = finished. */
	virtual bool Step(FScenarioActivityContext& Ctx) = 0;
	virtual void End(FScenarioActivityContext& Ctx) {}

	EScenarioPrecedence Precedence = EScenarioPrecedence::Operator;
};

/** Makes an activity from its parameters; OutError on bad input. */
using FScenarioActivityFactory = TFunction<TSharedPtr<FScenarioActivity>(const TSharedPtr<FJsonObject>& Params, FString& OutError)>;

struct FScenarioActivityInfo
{
	FString Kind;
	FString Label;
	/** What the operator gives with the order: "none", "point" (lat, lon) or "entity" (targetId). */
	FString Needs = TEXT("none");
	FScenarioActivityFactory Factory;
};

UCLASS()
class SCENARIOCORE_API UScenarioBehaviorSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	/** Adds (or replaces) a kind of activity. The built-in ones are registered when Play starts. */
	static void RegisterActivity(const FScenarioActivityInfo& Info);
	static const TArray<FScenarioActivityInfo>& Activities();

	virtual void OnWorldBeginPlay(UWorld& InWorld) override;

	/** One fixed step, called by the clock before the entities move. */
	void Step(double StepSeconds, double SimTime);
	/** The clock stopped: orders are dropped, routines start over. */
	void ResetAll();

	/** Gives an order; "" when started, else why not. */
	FString Order(UScenarioEntityComponent* Entity, const FString& Kind, const TSharedPtr<FJsonObject>& Params, EScenarioPrecedence Precedence = EScenarioPrecedence::Operator);
	void CancelOrder(UScenarioEntityComponent* Entity);
	void SetRoutineEnabled(UScenarioEntityComponent* Entity, bool bOn);
	bool IsRoutineEnabled(const UScenarioEntityComponent* Entity) const;

	/** {routine, routineOn, order, detail} for the state message. */
	TSharedPtr<FJsonObject> Describe(const UScenarioEntityComponent* Entity) const;
	/** Orders this entity may get (Behaviors.json "orders", by mobility). */
	TArray<FString> AllowedOrders(const UScenarioEntityComponent* Entity) const;

	static FString ConfigFile();

private:
	struct FEntityBehavior
	{
		TSharedPtr<FScenarioActivity> Routine;
		TSharedPtr<FScenarioActivity> Current; // the order running, if any
		bool bRoutineOn = true;
		bool bRoutineBegun = false;
		bool bCurrentBegun = false;
		FString LastEnded; // "moveTo done", for the UI
	};

	FEntityBehavior& For(UScenarioEntityComponent* Entity);
	TSharedPtr<FScenarioActivity> Make(const FString& Kind, const TSharedPtr<FJsonObject>& Params, FString& OutError) const;
	TSharedPtr<FScenarioActivity> MakeRoutine(const UScenarioEntityComponent* Entity) const;
	void LoadConfig();
	FScenarioActivityContext Context(UScenarioEntityComponent* Entity, double StepSeconds);

	TMap<TWeakObjectPtr<UScenarioEntityComponent>, FEntityBehavior> Behaviors;
	TSharedPtr<FJsonObject> Config;
	FRandomStream Random;
	double SimTimeNow = 0.0;
	TArray<TTuple<TWeakObjectPtr<UScenarioEntityComponent>, FString, TSharedPtr<FJsonObject>>> PendingChains;
};
