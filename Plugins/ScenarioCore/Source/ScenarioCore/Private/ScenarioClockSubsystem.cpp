#include "ScenarioClockSubsystem.h"
#include "ScenarioMobility.h"
#include "ScenarioBehavior.h"

#include "ScenarioEntityComponent.h"

#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"

bool UScenarioClockSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UScenarioClockSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	UScenarioMobility::Reload(); // Mobility.json, edited without a rebuild

	// Entity components added to placed actors by editor tooling are not always registered
	// in the play world; an unregistered component never receives BeginPlay. Register them
	// here, before the actors' BeginPlay dispatch, so every entity joins the clock.
	for (TActorIterator<AActor> It(&InWorld); It; ++It)
	{
		TInlineComponentArray<UScenarioEntityComponent*> EntityComponents(*It);
		for (UScenarioEntityComponent* Entity : EntityComponents)
		{
			if (Entity && !Entity->IsRegistered())
				Entity->RegisterComponent();
		}
	}
}

TStatId UScenarioClockSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UScenarioClockSubsystem, STATGROUP_Tickables);
}

void UScenarioClockSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	if (RunState != EScenarioRunState::Running)
		return;

	Accumulator += static_cast<double>(DeltaTime) * TimeScale;

	int32 Steps = 0;
	while (Accumulator >= FixedStep && Steps < MaxStepsPerFrame)
	{
		Accumulator -= FixedStep;
		SimTime += FixedStep;

		// behaviours (6.1) decide where each entity goes this step, then the entities move
		if (UScenarioBehaviorSubsystem* Behavior = GetWorld()->GetSubsystem<UScenarioBehaviorSubsystem>())
			Behavior->Step(FixedStep, SimTime);

		for (const TWeakObjectPtr<UScenarioEntityComponent>& Weak : Entities)
		{
			if (UScenarioEntityComponent* Entity = Weak.Get())
				Entity->SimStep(FixedStep, SimTime);
		}
		++Steps;
	}

	// frame took far too long (breakpoint, hitch): drop the backlog instead of spiralling
	if (Steps == MaxStepsPerFrame)
		Accumulator = 0.0;
}

void UScenarioClockSubsystem::Play()
{
	if (RunState == EScenarioRunState::Stopped)
		Accumulator = 0.0;
	RunState = EScenarioRunState::Running;
}

void UScenarioClockSubsystem::Pause()
{
	if (RunState == EScenarioRunState::Running)
		RunState = EScenarioRunState::Paused;
}

void UScenarioClockSubsystem::Stop()
{
	RunState = EScenarioRunState::Stopped;
	SimTime = 0.0;
	Accumulator = 0.0;
	if (UScenarioBehaviorSubsystem* Behavior = GetWorld() ? GetWorld()->GetSubsystem<UScenarioBehaviorSubsystem>() : nullptr)
		Behavior->ResetAll();

	for (const TWeakObjectPtr<UScenarioEntityComponent>& Weak : Entities)
	{
		if (UScenarioEntityComponent* Entity = Weak.Get())
			Entity->ResetEntity();
	}
}

void UScenarioClockSubsystem::SetTimeScale(float NewTimeScale)
{
	TimeScale = FMath::Clamp(NewTimeScale, 0.125f, 16.f);
}

void UScenarioClockSubsystem::RegisterEntity(UScenarioEntityComponent* Entity)
{
	if (Entity)
		Entities.AddUnique(Entity);
}

void UScenarioClockSubsystem::UnregisterEntity(UScenarioEntityComponent* Entity)
{
	Entities.Remove(Entity);
}

void UScenarioClockSubsystem::NoteEntityAdded(const FString& Id)
{
	UnsavedAdded.Add(Id);
	UnsavedRemoved.Remove(Id);
	++EntityChangeGeneration;
}

void UScenarioClockSubsystem::NoteEntityRemoved(const FString& Id)
{
	// added and removed before any save: as if it never was
	if (UnsavedAdded.Remove(Id) == 0)
		UnsavedRemoved.AddUnique(Id);
	++EntityChangeGeneration;
}

void UScenarioClockSubsystem::ClearUnsavedEntityChanges()
{
	UnsavedAdded.Reset();
	UnsavedRemoved.Reset();
	++EntityChangeGeneration;
}

TArray<UScenarioEntityComponent*> UScenarioClockSubsystem::GetEntities() const
{
	TArray<UScenarioEntityComponent*> Out;
	for (const TWeakObjectPtr<UScenarioEntityComponent>& Weak : Entities)
	{
		if (UScenarioEntityComponent* Entity = Weak.Get())
			Out.Add(Entity);
	}
	return Out;
}
