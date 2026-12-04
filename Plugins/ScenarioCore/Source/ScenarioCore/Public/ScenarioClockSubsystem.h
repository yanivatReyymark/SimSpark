#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "ScenarioTypes.h"
#include "ScenarioClockSubsystem.generated.h"

class UScenarioEntityComponent;

/**
 * Scenario simulation clock.
 *
 * Advances simulation time in FIXED steps, decoupled from the render frame rate:
 * each frame the real delta (x TimeScale) is accumulated and consumed in FixedStep
 * chunks, and every registered entity is stepped once per chunk. This keeps entity
 * motion deterministic and frame-rate independent - a prerequisite for SITL/HIL runs
 * and for later synchronisation with the other simulators.
 *
 * Exists only in Game / PIE worlds.
 */
UCLASS()
class SCENARIOCORE_API UScenarioClockSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	/** Start, or resume after Pause. */
	UFUNCTION(BlueprintCallable, Category = "Scenario|Clock")
	void Play();

	UFUNCTION(BlueprintCallable, Category = "Scenario|Clock")
	void Pause();

	/** Stop and reset: sim time back to 0 and every entity back to its initial pose. */
	UFUNCTION(BlueprintCallable, Category = "Scenario|Clock")
	void Stop();

	UFUNCTION(BlueprintPure, Category = "Scenario|Clock")
	EScenarioRunState GetRunState() const { return RunState; }

	UFUNCTION(BlueprintPure, Category = "Scenario|Clock")
	double GetSimTime() const { return SimTime; }

	UFUNCTION(BlueprintPure, Category = "Scenario|Clock")
	float GetTimeScale() const { return TimeScale; }

	/** Clamped to [0.125, 16]. */
	UFUNCTION(BlueprintCallable, Category = "Scenario|Clock")
	void SetTimeScale(float NewTimeScale);

	UFUNCTION(BlueprintPure, Category = "Scenario|Clock")
	double GetFixedStep() const { return FixedStep; }

	void RegisterEntity(UScenarioEntityComponent* Entity);
	void UnregisterEntity(UScenarioEntityComponent* Entity);

	/** Valid registered entities, in registration order. */
	TArray<UScenarioEntityComponent*> GetEntities() const;

	// ---- entities added / removed during Play and not saved yet (cleared by scenario save / load)
	void NoteEntityAdded(const FString& Id);
	void NoteEntityRemoved(const FString& Id);
	void ClearUnsavedEntityChanges();
	bool IsEntityUnsaved(const FString& Id) const { return UnsavedAdded.Contains(Id); }
	const TArray<FString>& GetUnsavedRemoved() const { return UnsavedRemoved; }
	/** Changes whenever the lists above change (so the scenario is sent again). */
	int32 GetEntityChangeGeneration() const { return EntityChangeGeneration; }

private:
	EScenarioRunState RunState = EScenarioRunState::Stopped;
	double SimTime = 0.0;
	double Accumulator = 0.0;
	double FixedStep = 1.0 / 60.0;
	float TimeScale = 1.f;

	/** Upper bound on catch-up steps per frame; any larger backlog is dropped. */
	static constexpr int32 MaxStepsPerFrame = 32;

	TArray<TWeakObjectPtr<UScenarioEntityComponent>> Entities;
	TSet<FString> UnsavedAdded;
	TArray<FString> UnsavedRemoved;
	int32 EntityChangeGeneration = 0;
};
