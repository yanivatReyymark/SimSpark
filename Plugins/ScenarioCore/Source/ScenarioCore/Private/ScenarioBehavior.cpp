#include "ScenarioBehavior.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "ScenarioClockSubsystem.h"
#include "ScenarioEntityComponent.h"
#include "ScenarioGhostActor.h"
#include "ScenarioMobility.h"

DEFINE_LOG_CATEGORY_STATIC(LogScenarioBehavior, Log, All);

namespace
{
	double BehNum(const TSharedPtr<FJsonObject>& P, const TCHAR* Field, double Default)
	{
		double V = Default;
		if (P.IsValid())
			P->TryGetNumberField(Field, V);
		return V;
	}

	bool BehFlag(const TSharedPtr<FJsonObject>& P, const TCHAR* Field, bool Default)
	{
		bool V = Default;
		if (P.IsValid())
			P->TryGetBoolField(Field, V);
		return V;
	}

	FVector2D BehFlat(const FVector& V) { return FVector2D(V.X, V.Y); }

	// -----------------------------------------------------------------------
	// moveTo: go to a point and stop there

	class FMoveToActivity : public FScenarioActivity
	{
	public:
		double Lat = 0.0, Lon = 0.0;
		double SpeedMps = 0.0, SpeedFactor = 1.0, ArriveM = 2.0;
		FVector Goal = FVector::ZeroVector;
		double LeftM = -1.0;
		bool bValid = false;

		virtual FString Kind() const override { return TEXT("moveTo"); }
		virtual FString Describe() const override
		{
			return LeftM >= 0.0 ? FString::Printf(TEXT("moveTo - %.0f m to go"), LeftM) : FString(TEXT("moveTo"));
		}
		virtual void Begin(FScenarioActivityContext& Ctx) override
		{
			bValid = Ctx.Entity->GeoToGroundWorld(Lat, Lon, Goal);
		}
		virtual bool Step(FScenarioActivityContext& Ctx) override
		{
			if (!bValid)
				return false;
			const float Speed = static_cast<float>(SpeedMps > 0.0 ? SpeedMps : Ctx.Entity->SpeedMps * SpeedFactor);
			Ctx.Entity->SetBehaviorGoal(Goal, Speed, static_cast<float>(ArriveM));
			LeftM = FVector::Dist2D(Ctx.Entity->GetOwner()->GetActorLocation(), Goal) / 100.0;
			return !Ctx.Entity->HasReachedBehaviorGoal();
		}
	};

	// -----------------------------------------------------------------------
	// hold: stand still, for a while or until cancelled

	class FHoldActivity : public FScenarioActivity
	{
	public:
		double Seconds = 0.0;
		double Started = -1.0;

		virtual FString Kind() const override { return TEXT("hold"); }
		virtual FString Describe() const override
		{
			return Seconds > 0.0 ? FString::Printf(TEXT("hold %.0f s"), Seconds) : FString(TEXT("hold"));
		}
		virtual void Begin(FScenarioActivityContext& Ctx) override { Started = Ctx.SimTime; }
		virtual bool Step(FScenarioActivityContext& Ctx) override
		{
			Ctx.Entity->SetBehaviorHold();
			return Seconds <= 0.0 || Ctx.SimTime - Started < Seconds;
		}
	};

	// -----------------------------------------------------------------------
	// escort: keep a set distance behind another entity (local or from another simulator), with a
	// speed that closes the gap smoothly instead of fixed speed bands

	class FEscortActivity : public FScenarioActivity
	{
	public:
		FString TargetId;
		double GapM = 15.0, ToleranceM = 3.0, MaxSpeedFactor = 1.6, CatchUpSeconds = 4.0;
		FVector LastTargetPos = FVector::ZeroVector;
		double LastTargetTime = -1.0;
		FVector2D TargetDir = FVector2D(1.0, 0.0);
		double TargetSpeedMps = 0.0;
		double LostSince = -1.0;
		double GapNowM = -1.0;

		virtual FString Kind() const override { return TEXT("escort"); }
		virtual FString Describe() const override
		{
			if (LostSince >= 0.0)
				return FString::Printf(TEXT("escort %s - lost"), *TargetId);
			return GapNowM >= 0.0 ? FString::Printf(TEXT("escort %s - %.0f m"), *TargetId, GapNowM) : FString::Printf(TEXT("escort %s"), *TargetId);
		}

		bool FindTarget(FScenarioActivityContext& Ctx, FVector& OutPos, double& OutYawDeg) const
		{
			if (UScenarioClockSubsystem* Clock = Ctx.World->GetSubsystem<UScenarioClockSubsystem>())
				for (UScenarioEntityComponent* Other : Clock->GetEntities())
					if (Other && Other != Ctx.Entity && Other->GetResolvedEntityId() == TargetId && Other->GetOwner())
					{
						OutPos = Other->GetOwner()->GetActorLocation();
						OutYawDeg = Other->GetTravelYawDeg();
						return true;
					}
			for (TActorIterator<AScenarioGhostActor> It(Ctx.World); It; ++It)
				if (It->GetEntityId() == TargetId)
				{
					OutPos = It->GetActorLocation();
					OutYawDeg = It->GetActorRotation().Yaw;
					return true;
				}
			return false;
		}

		virtual bool Step(FScenarioActivityContext& Ctx) override
		{
			FVector TargetPos;
			double TargetYaw = 0.0;
			if (!FindTarget(Ctx, TargetPos, TargetYaw))
			{
				if (LostSince < 0.0)
					LostSince = Ctx.SimTime;
				Ctx.Entity->SetBehaviorHold();
				return Ctx.SimTime - LostSince < 5.0; // gone for 5 s: give up
			}
			LostSince = -1.0;

			// the target's direction of travel: from its movement while it moves, else its heading
			if (LastTargetTime >= 0.0 && Ctx.SimTime > LastTargetTime)
			{
				const FVector2D Moved = BehFlat(TargetPos - LastTargetPos);
				const double Dt = Ctx.SimTime - LastTargetTime;
				const double Speed = Moved.Size() / 100.0 / Dt;
				TargetSpeedMps = FMath::Lerp(TargetSpeedMps, Speed, FMath::Clamp(Dt * 3.0, 0.0, 1.0));
				if (Speed > 0.5)
					TargetDir = Moved.GetSafeNormal();
				else if (TargetSpeedMps < 0.2)
					TargetDir = FVector2D(FMath::Cos(FMath::DegreesToRadians(TargetYaw)), FMath::Sin(FMath::DegreesToRadians(TargetYaw)));
			}
			LastTargetPos = TargetPos;
			LastTargetTime = Ctx.SimTime;

			const FVector Self = Ctx.Entity->GetOwner()->GetActorLocation();
			GapNowM = FVector::Dist2D(Self, TargetPos) / 100.0;
			const FVector2D Slot2D = BehFlat(TargetPos) - TargetDir * GapM * 100.0;
			FVector Slot(Slot2D.X, Slot2D.Y, TargetPos.Z);
			FVector Ground;
			if (Ctx.Entity->GroundUnder(Slot, Ground))
				Slot = Ground;

			const double OffM = FVector::Dist2D(Self, Slot) / 100.0;
			// in its place, or ahead of it (closer to the target than the gap): wait
			if (OffM <= ToleranceM || GapNowM < GapM - ToleranceM)
			{
				Ctx.Entity->SetBehaviorHold();
				return true;
			}
			const double Cap = Ctx.Entity->SpeedMps * MaxSpeedFactor;
			const double Speed = FMath::Clamp(TargetSpeedMps + (OffM - ToleranceM) / FMath::Max(0.5, CatchUpSeconds), 0.5, FMath::Max(1.0, Cap));
			Ctx.Entity->SetBehaviorGoal(Slot, static_cast<float>(Speed), static_cast<float>(ToleranceM));
			return true;
		}
	};

	// -----------------------------------------------------------------------
	// shuttle: back and forth along the entity's own route, waiting at each end

	class FShuttleActivity : public FScenarioActivity
	{
	public:
		double DwellSeconds = 5.0;
		int32 Index = 0;
		int32 Dir = 1;
		double WaitUntil = -1.0;
		bool bValid = true;

		virtual FString Kind() const override { return TEXT("shuttle"); }
		virtual FString Describe() const override
		{
			return WaitUntil >= 0.0 ? FString::Printf(TEXT("shuttle - waiting at point %d"), Index + 1) : FString::Printf(TEXT("shuttle - to point %d"), Index + 1);
		}
		virtual void Begin(FScenarioActivityContext& Ctx) override
		{
			bValid = Ctx.Entity->Route.Num() >= 2;
			if (!bValid)
				UE_LOG(LogScenarioBehavior, Warning, TEXT("%s: shuttle needs a route with 2 points or more"), *Ctx.Entity->GetResolvedEntityId());
			// start from the nearest point of the route
			double Best = TNumericLimits<double>::Max();
			for (int32 I = 0; I < Ctx.Entity->Route.Num(); ++I)
			{
				FVector P;
				if (Ctx.Entity->GetWaypointWorld(I, P))
				{
					const double D = FVector::Dist2D(P, Ctx.Entity->GetOwner()->GetActorLocation());
					if (D < Best)
					{
						Best = D;
						Index = I;
					}
				}
			}
			Dir = Index >= Ctx.Entity->Route.Num() - 1 ? -1 : 1;
		}
		virtual bool Step(FScenarioActivityContext& Ctx) override
		{
			const int32 Count = Ctx.Entity->Route.Num();
			if (!bValid || Count < 2)
				return false;
			Index = FMath::Clamp(Index, 0, Count - 1);
			if (WaitUntil >= 0.0)
			{
				Ctx.Entity->SetBehaviorHold();
				if (Ctx.SimTime < WaitUntil)
					return true;
				WaitUntil = -1.0;
			}
			FVector Goal;
			if (!Ctx.Entity->GetWaypointWorld(Index, Goal))
				return false;
			Ctx.Entity->SetBehaviorGoal(Goal, Ctx.Entity->SpeedMps, Ctx.Entity->ArrivalRadiusM);
			if (Ctx.Entity->HasReachedBehaviorGoal())
			{
				const bool bEnd = (Dir > 0 && Index == Count - 1) || (Dir < 0 && Index == 0);
				if (bEnd)
				{
					Dir = -Dir;
					WaitUntil = Ctx.SimTime + DwellSeconds;
				}
				Index += Dir;
			}
			return true;
		}
	};

	// -----------------------------------------------------------------------
	// roam: walk to random spots around where it started, pausing in between (routine for people)

	class FRoamActivity : public FScenarioActivity
	{
	public:
		double RadiusM = 35.0, MinLegM = 8.0, PauseMinS = 3.0, PauseMaxS = 12.0, SpeedMps = 1.3;
		bool bOnlyWithoutRoute = true;
		FVector Home = FVector::ZeroVector;
		FVector Goal = FVector::ZeroVector;
		bool bWalking = false;
		double PauseUntil = 0.0;
		double GiveUpAt = 0.0;
		bool bIdleForRoute = false;

		virtual FString Kind() const override { return TEXT("roam"); }
		virtual FString Describe() const override
		{
			if (bIdleForRoute)
				return TEXT("roam - off (has a route)");
			return bWalking ? FString(TEXT("roam - walking")) : FString(TEXT("roam - pausing"));
		}
		virtual void Begin(FScenarioActivityContext& Ctx) override
		{
			Home = Ctx.Entity->GetOwner()->GetActorLocation();
			PauseUntil = Ctx.SimTime + static_cast<double>(Ctx.Random->FRandRange(0.f, static_cast<float>(PauseMaxS))); // not all at once
		}
		bool PickGoal(FScenarioActivityContext& Ctx)
		{
			const FVector Self = Ctx.Entity->GetOwner()->GetActorLocation();
			for (int32 Try = 0; Try < 8; ++Try)
			{
				const double Angle = static_cast<double>(Ctx.Random->FRandRange(0.f, 2.f * PI));
				const double R = RadiusM * 100.0 * FMath::Sqrt(static_cast<double>(Ctx.Random->FRand()));
				FVector P = Home + FVector(FMath::Cos(Angle) * R, FMath::Sin(Angle) * R, 0.0);
				if (FVector::Dist2D(P, Self) < MinLegM * 100.0)
					continue;
				FVector Ground;
				if (Ctx.Entity->GroundUnder(P, Ground))
					P = Ground;
				Goal = P;
				const double Seconds = FVector::Dist2D(P, Self) / 100.0 / FMath::Max(0.3, SpeedMps);
				GiveUpAt = Ctx.SimTime + Seconds * 3.0 + 10.0; // blocked or no way there: pick another
				return true;
			}
			return false;
		}
		virtual bool Step(FScenarioActivityContext& Ctx) override
		{
			bIdleForRoute = bOnlyWithoutRoute && Ctx.Entity->Route.Num() > 0;
			if (bIdleForRoute)
			{
				Ctx.Entity->ClearBehaviorControl(); // the route drives it
				return true;
			}
			if (!bWalking)
			{
				Ctx.Entity->SetBehaviorHold();
				if (Ctx.SimTime >= PauseUntil && PickGoal(Ctx))
					bWalking = true;
				return true;
			}
			Ctx.Entity->SetBehaviorGoal(Goal, static_cast<float>(SpeedMps), 1.0f);
			if (Ctx.Entity->HasReachedBehaviorGoal() || Ctx.SimTime > GiveUpAt)
			{
				bWalking = false;
				PauseUntil = Ctx.SimTime + static_cast<double>(Ctx.Random->FRandRange(static_cast<float>(PauseMinS), static_cast<float>(FMath::Max(PauseMinS, PauseMaxS))));
			}
			return true;
		}
	};

	TArray<FScenarioActivityInfo>& Registry()
	{
		static TArray<FScenarioActivityInfo> Infos;
		return Infos;
	}

	void RegisterBuiltIns()
	{
		static bool bDone = false;
		if (bDone)
			return;
		bDone = true;

		UScenarioBehaviorSubsystem::RegisterActivity({ TEXT("moveTo"), TEXT("Move to"), TEXT("point"),
			[](const TSharedPtr<FJsonObject>& P, FString& Error) -> TSharedPtr<FScenarioActivity>
			{
				TSharedPtr<FMoveToActivity> A = MakeShared<FMoveToActivity>();
				if (!P.IsValid() || !P->TryGetNumberField(TEXT("lat"), A->Lat) || !P->TryGetNumberField(TEXT("lon"), A->Lon))
				{
					Error = TEXT("moveTo needs lat and lon");
					return nullptr;
				}
				A->SpeedMps = BehNum(P, TEXT("speedMps"), 0.0);
				A->SpeedFactor = BehNum(P, TEXT("speedFactor"), 1.0);
				A->ArriveM = BehNum(P, TEXT("arriveM"), 2.0);
				return A;
			} });
		UScenarioBehaviorSubsystem::RegisterActivity({ TEXT("hold"), TEXT("Hold"), TEXT("none"),
			[](const TSharedPtr<FJsonObject>& P, FString&) -> TSharedPtr<FScenarioActivity>
			{
				TSharedPtr<FHoldActivity> A = MakeShared<FHoldActivity>();
				A->Seconds = BehNum(P, TEXT("seconds"), 0.0);
				return A;
			} });
		UScenarioBehaviorSubsystem::RegisterActivity({ TEXT("escort"), TEXT("Escort"), TEXT("entity"),
			[](const TSharedPtr<FJsonObject>& P, FString& Error) -> TSharedPtr<FScenarioActivity>
			{
				TSharedPtr<FEscortActivity> A = MakeShared<FEscortActivity>();
				if (!P.IsValid() || !P->TryGetStringField(TEXT("targetId"), A->TargetId) || A->TargetId.IsEmpty())
				{
					Error = TEXT("escort needs targetId");
					return nullptr;
				}
				A->GapM = FMath::Max(2.0, BehNum(P, TEXT("gapM"), 15.0));
				A->ToleranceM = FMath::Max(0.5, BehNum(P, TEXT("toleranceM"), 3.0));
				A->MaxSpeedFactor = FMath::Max(1.0, BehNum(P, TEXT("maxSpeedFactor"), 1.6));
				A->CatchUpSeconds = BehNum(P, TEXT("catchUpSeconds"), 4.0);
				return A;
			} });
		UScenarioBehaviorSubsystem::RegisterActivity({ TEXT("shuttle"), TEXT("Shuttle on route"), TEXT("none"),
			[](const TSharedPtr<FJsonObject>& P, FString&) -> TSharedPtr<FScenarioActivity>
			{
				TSharedPtr<FShuttleActivity> A = MakeShared<FShuttleActivity>();
				A->DwellSeconds = FMath::Max(0.0, BehNum(P, TEXT("dwellSeconds"), 5.0));
				return A;
			} });
		UScenarioBehaviorSubsystem::RegisterActivity({ TEXT("roam"), TEXT("Roam around"), TEXT("none"),
			[](const TSharedPtr<FJsonObject>& P, FString&) -> TSharedPtr<FScenarioActivity>
			{
				TSharedPtr<FRoamActivity> A = MakeShared<FRoamActivity>();
				A->RadiusM = FMath::Max(3.0, BehNum(P, TEXT("radiusM"), 35.0));
				A->MinLegM = FMath::Clamp(BehNum(P, TEXT("minLegM"), 8.0), 1.0, A->RadiusM);
				A->PauseMinS = FMath::Max(0.0, BehNum(P, TEXT("pauseMinS"), 3.0));
				A->PauseMaxS = FMath::Max(A->PauseMinS, BehNum(P, TEXT("pauseMaxS"), 12.0));
				A->SpeedMps = FMath::Max(0.3, BehNum(P, TEXT("speedMps"), 1.3));
				A->bOnlyWithoutRoute = BehFlag(P, TEXT("onlyWithoutRoute"), true);
				return A;
			} });
	}
}

// ---------------------------------------------------------------------------

void UScenarioBehaviorSubsystem::RegisterActivity(const FScenarioActivityInfo& Info)
{
	TArray<FScenarioActivityInfo>& Infos = Registry();
	for (FScenarioActivityInfo& Existing : Infos)
		if (Existing.Kind == Info.Kind)
		{
			Existing = Info;
			return;
		}
	Infos.Add(Info);
}

const TArray<FScenarioActivityInfo>& UScenarioBehaviorSubsystem::Activities()
{
	RegisterBuiltIns();
	return Registry();
}

FString UScenarioBehaviorSubsystem::ConfigFile()
{
	return FPaths::Combine(FPaths::ProjectConfigDir(), TEXT("SimSpark"), TEXT("Behaviors.json"));
}

void UScenarioBehaviorSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	RegisterBuiltIns();
	LoadConfig();
	Random.Initialize(static_cast<int32>(BehNum(Config, TEXT("seed"), 1.0)));
	Behaviors.Reset();
}

void UScenarioBehaviorSubsystem::LoadConfig()
{
	FString Text;
	Config.Reset();
	if (!FFileHelper::LoadFileToString(Text, *ConfigFile()) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Config) || !Config.IsValid())
	{
		UE_LOG(LogScenarioBehavior, Warning, TEXT("cannot read %s - no routines, all orders allowed"), *ConfigFile());
		Config = MakeShared<FJsonObject>();
		return;
	}
	UE_LOG(LogScenarioBehavior, Log, TEXT("behaviours from %s (%d kinds)"), *ConfigFile(), Registry().Num());
}

TSharedPtr<FScenarioActivity> UScenarioBehaviorSubsystem::Make(const FString& Kind, const TSharedPtr<FJsonObject>& Params, FString& OutError) const
{
	const FScenarioActivityInfo* Info = Activities().FindByPredicate([&Kind](const FScenarioActivityInfo& I) { return I.Kind == Kind; });
	if (!Info)
	{
		OutError = FString::Printf(TEXT("unknown behaviour '%s'"), *Kind);
		return nullptr;
	}
	// parameters left out come from Behaviors.json "defaults"
	TSharedPtr<FJsonObject> Merged = MakeShared<FJsonObject>();
	const TSharedPtr<FJsonObject>* Defaults = nullptr;
	const TSharedPtr<FJsonObject>* KindDefaults = nullptr;
	if (Config.IsValid() && Config->TryGetObjectField(TEXT("defaults"), Defaults) && (*Defaults)->TryGetObjectField(Kind, KindDefaults))
		Merged->Values = (*KindDefaults)->Values;
	if (Params.IsValid())
		for (const auto& Pair : Params->Values)
			Merged->Values.Add(Pair.Key, Pair.Value);
	return Info->Factory(Merged, OutError);
}

TSharedPtr<FScenarioActivity> UScenarioBehaviorSubsystem::MakeRoutine(const UScenarioEntityComponent* Entity) const
{
	const TSharedPtr<FJsonObject>* Routines = nullptr;
	if (!Config.IsValid() || !Config->TryGetObjectField(TEXT("routines"), Routines))
		return nullptr;
	const TSharedPtr<FJsonObject>* Spec = nullptr;
	if (!(*Routines)->TryGetObjectField(Entity->EntityType, Spec) && !(*Routines)->TryGetObjectField(TEXT("*"), Spec))
		return nullptr;
	FString Kind;
	if (!(*Spec)->TryGetStringField(TEXT("kind"), Kind) || Kind.IsEmpty() || Kind == TEXT("none"))
		return nullptr;
	FString Error;
	TSharedPtr<FScenarioActivity> Routine = Make(Kind, *Spec, Error);
	if (!Routine.IsValid())
	{
		UE_LOG(LogScenarioBehavior, Warning, TEXT("%s: routine '%s': %s"), *Entity->GetResolvedEntityId(), *Kind, *Error);
		return nullptr;
	}
	Routine->Precedence = EScenarioPrecedence::Routine;
	return Routine;
}

UScenarioBehaviorSubsystem::FEntityBehavior& UScenarioBehaviorSubsystem::For(UScenarioEntityComponent* Entity)
{
	if (FEntityBehavior* Found = Behaviors.Find(Entity))
		return *Found;
	FEntityBehavior& New = Behaviors.Add(Entity);
	New.Routine = MakeRoutine(Entity);
	return New;
}

FScenarioActivityContext UScenarioBehaviorSubsystem::Context(UScenarioEntityComponent* Entity, double StepSeconds)
{
	FScenarioActivityContext Ctx;
	Ctx.Entity = Entity;
	Ctx.World = GetWorld();
	Ctx.SimTime = SimTimeNow;
	Ctx.StepSeconds = StepSeconds;
	Ctx.Random = &Random;
	TWeakObjectPtr<UScenarioEntityComponent> Weak(Entity);
	Ctx.ChainOrder = [this, Weak](const FString& Kind, const TSharedPtr<FJsonObject>& Params)
	{
		PendingChains.Emplace(Weak, Kind, Params);
	};
	return Ctx;
}

void UScenarioBehaviorSubsystem::Step(double StepSeconds, double SimTime)
{
	SimTimeNow = SimTime;
	UScenarioClockSubsystem* Clock = GetWorld() ? GetWorld()->GetSubsystem<UScenarioClockSubsystem>() : nullptr;
	if (!Clock)
		return;

	for (UScenarioEntityComponent* Entity : Clock->GetEntities())
	{
		if (!Entity || !Entity->GetOwner())
			continue;
		FEntityBehavior& B = For(Entity);
		FScenarioActivityContext Ctx = Context(Entity, StepSeconds);

		if (B.Current.IsValid())
		{
			if (!B.bCurrentBegun)
			{
				B.Current->Begin(Ctx);
				B.bCurrentBegun = true;
			}
			if (!B.Current->Step(Ctx))
			{
				B.Current->End(Ctx);
				B.LastEnded = B.Current->Kind() + TEXT(" done");
				B.Current.Reset();
				Entity->ClearBehaviorControl();
			}
			continue;
		}
		if (B.Routine.IsValid() && B.bRoutineOn)
		{
			if (!B.bRoutineBegun)
			{
				B.Routine->Begin(Ctx);
				B.bRoutineBegun = true;
			}
			if (!B.Routine->Step(Ctx))
			{
				B.Routine->End(Ctx);
				B.Routine.Reset();
				Entity->ClearBehaviorControl();
			}
			continue;
		}
		Entity->ClearBehaviorControl(); // nothing steers it: it follows its route
	}

	TArray<TTuple<TWeakObjectPtr<UScenarioEntityComponent>, FString, TSharedPtr<FJsonObject>>> Chains = MoveTemp(PendingChains);
	PendingChains.Reset();
	for (const auto& Chain : Chains)
		if (UScenarioEntityComponent* Entity = Chain.Get<0>().Get())
		{
			const FString Error = Order(Entity, Chain.Get<1>(), Chain.Get<2>(), EScenarioPrecedence::Chained);
			if (!Error.IsEmpty())
				UE_LOG(LogScenarioBehavior, Warning, TEXT("%s: chained %s: %s"), *Entity->GetResolvedEntityId(), *Chain.Get<1>(), *Error);
		}
}

void UScenarioBehaviorSubsystem::ResetAll()
{
	Behaviors.Reset(); // routines are made again on the next step, orders are gone
	PendingChains.Reset();
	SimTimeNow = 0.0;
}

TArray<FString> UScenarioBehaviorSubsystem::AllowedOrders(const UScenarioEntityComponent* Entity) const
{
	TArray<FString> Out;
	const TSharedPtr<FJsonObject>* Orders = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* List = nullptr;
	if (Entity && Config.IsValid() && Config->TryGetObjectField(TEXT("orders"), Orders) && (*Orders)->TryGetArrayField(Entity->GetResolvedMobility(), List))
	{
		for (const TSharedPtr<FJsonValue>& V : *List)
			if (V.IsValid() && V->Type == EJson::String)
				Out.Add(V->AsString());
		return Out;
	}
	for (const FScenarioActivityInfo& Info : Activities())
		Out.Add(Info.Kind);
	return Out;
}

FString UScenarioBehaviorSubsystem::Order(UScenarioEntityComponent* Entity, const FString& Kind, const TSharedPtr<FJsonObject>& Params, EScenarioPrecedence Precedence)
{
	if (!Entity)
		return TEXT("no entity");
	if (!AllowedOrders(Entity).Contains(Kind))
		return FString::Printf(TEXT("'%s' is not an order for a %s entity (Behaviors.json orders)"), *Kind, *Entity->GetResolvedMobility());
	FEntityBehavior& B = For(Entity);
	if (B.Current.IsValid() && static_cast<uint8>(Precedence) < static_cast<uint8>(B.Current->Precedence))
		return FString::Printf(TEXT("busy with %s (higher precedence)"), *B.Current->Kind());

	FString Error;
	TSharedPtr<FScenarioActivity> Activity = Make(Kind, Params, Error);
	if (!Activity.IsValid())
		return Error;
	Activity->Precedence = Precedence;

	if (B.Current.IsValid())
	{
		FScenarioActivityContext Ctx = Context(Entity, 0.0);
		B.Current->End(Ctx);
	}
	B.Current = Activity;
	B.bCurrentBegun = false;
	B.LastEnded.Reset();
	UE_LOG(LogScenarioBehavior, Log, TEXT("%s: order %s"), *Entity->GetResolvedEntityId(), *Kind);
	return FString();
}

void UScenarioBehaviorSubsystem::CancelOrder(UScenarioEntityComponent* Entity)
{
	if (!Entity)
		return;
	FEntityBehavior& B = For(Entity);
	if (B.Current.IsValid())
	{
		FScenarioActivityContext Ctx = Context(Entity, 0.0);
		B.Current->End(Ctx);
		B.LastEnded = B.Current->Kind() + TEXT(" cancelled");
		B.Current.Reset();
	}
	Entity->ClearBehaviorControl();
}

void UScenarioBehaviorSubsystem::SetRoutineEnabled(UScenarioEntityComponent* Entity, bool bOn)
{
	if (!Entity)
		return;
	FEntityBehavior& B = For(Entity);
	B.bRoutineOn = bOn;
	if (!bOn && !B.Current.IsValid())
		Entity->ClearBehaviorControl();
}

bool UScenarioBehaviorSubsystem::IsRoutineEnabled(const UScenarioEntityComponent* Entity) const
{
	const FEntityBehavior* B = Behaviors.Find(const_cast<UScenarioEntityComponent*>(Entity));
	return !B || B->bRoutineOn;
}

TSharedPtr<FJsonObject> UScenarioBehaviorSubsystem::Describe(const UScenarioEntityComponent* Entity) const
{
	TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
	const FEntityBehavior* B = Behaviors.Find(const_cast<UScenarioEntityComponent*>(Entity));
	TSharedPtr<FScenarioActivity> Routine = B ? B->Routine : MakeRoutine(Entity);
	Json->SetStringField(TEXT("routine"), Routine.IsValid() ? Routine->Kind() : FString(TEXT("none")));
	Json->SetBoolField(TEXT("routineOn"), !B || B->bRoutineOn);
	Json->SetStringField(TEXT("order"), B && B->Current.IsValid() ? B->Current->Kind() : FString());
	FString Detail;
	if (B && B->Current.IsValid())
		Detail = B->Current->Describe();
	else if (B && B->Routine.IsValid() && B->bRoutineOn)
		Detail = B->Routine->Describe();
	else if (B)
		Detail = B->LastEnded;
	Json->SetStringField(TEXT("detail"), Detail);
	TArray<TSharedPtr<FJsonValue>> Allowed;
	for (const FString& Kind : AllowedOrders(Entity))
		Allowed.Add(MakeShared<FJsonValueString>(Kind));
	Json->SetArrayField(TEXT("orders"), Allowed);
	return Json;
}
