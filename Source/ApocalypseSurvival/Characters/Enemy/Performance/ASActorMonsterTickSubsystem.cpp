#include "Characters/Enemy/Performance/ASActorMonsterTickSubsystem.h"

#include "AbilitySystemComponent.h"
#include "Characters/Enemy/AI/ASMonsterAIController.h"
#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Characters/Enemy/Components/ASMonsterCombatComponent.h"
#include "Characters/Enemy/Components/ASMonsterTargetingComponent.h"
#include "Characters/Enemy/Data/ASMonsterDefinition.h"
#include "Characters/Enemy/Data/ASMonsterTags.h"
#include "Characters/Enemy/Performance/ASActorMonsterPerfSettings.h"
#include "Characters/Player/ASPlayerCharacter.h"
#include "Components/StateTreeAIComponent.h"
#include "Components/WidgetComponent.h"
#include "Core/Framework/ASGameMode.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GAS/Attributes/ASHealthAttributeSet.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "SceneView.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ASActorMonsterTickSubsystem)

namespace
{
	struct FLocalView
	{
		FIntRect ViewRect;
		FMatrix ViewProjection;
	};

	bool IsInLocalView(const FVector& Location, TConstArrayView<FLocalView> Views)
	{
		// Without a resolved viewport, keep the widget's normal visibility policy.
		if (Views.IsEmpty())
		{
			return true;
		}

		for (const FLocalView& View : Views)
		{
			FVector2D ScreenPosition;
			if (FSceneView::ProjectWorldToScreen(Location, View.ViewRect, View.ViewProjection, ScreenPosition)
				&& ScreenPosition.X >= View.ViewRect.Min.X && ScreenPosition.X < View.ViewRect.Max.X
				&& ScreenPosition.Y >= View.ViewRect.Min.Y && ScreenPosition.Y < View.ViewRect.Max.Y)
			{
				return true;
			}
		}
		return false;
	}
}

bool UASActorMonsterTickSubsystem::DoesSupportWorldType(EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

bool UASActorMonsterTickSubsystem::IsEligible(const AASMonsterCharacter& Monster) const
{
	const UASMonsterDefinition* Definition = Monster.GetMonsterDefinition();
	const AASGameMode* GameMode = GetWorld()->GetAuthGameMode<AASGameMode>();
	return Monster.HasAuthority() && !Monster.IsDead() && Definition && Definition->RunRewardTier != EASMonsterRewardTier::Boss
		&& (!GameMode || !GameMode->IsActiveBoss(&Monster));
}

void UASActorMonsterTickSubsystem::RegisterMonster(AASMonsterCharacter& Monster)
{
	const TWeakObjectPtr<AASMonsterCharacter> Key(&Monster);
	if (!IsEligible(Monster) || Monsters.Contains(Key))
	{
		return;
	}

	FTrackedMonster& State = Monsters.Add(Key);
	State.OriginalMovementInterval = Monster.GetCharacterMovement()->GetComponentTickInterval();
	if (UASMonsterTargetingComponent* Targeting = Monster.GetTargetingComponent())
	{
		State.TargetChanged = Targeting->OnTargetChangedNative.AddWeakLambda(this, [this, Key](AActor*, AActor* Target)
		{
			if (IsValid(Target))
			{
				ResumeFullRate(Key, false);
			}
		});
	}
	if (UAbilitySystemComponent* AbilitySystem = Monster.GetAbilitySystemComponent())
	{
		State.AttackingChanged = AbilitySystem->RegisterGameplayTagEvent(ASGameplayTags::State_Monster_Attacking)
			.AddWeakLambda(this, [this, Key](const FGameplayTag, int32 Count)
			{
				if (Count > 0)
				{
					ResumeFullRate(Key, false);
				}
			});
		State.HealthChanged = AbilitySystem->GetGameplayAttributeValueChangeDelegate(UASHealthAttributeSet::GetHealthAttribute())
			.AddWeakLambda(this, [this, Key](const FOnAttributeChangeData& Data)
			{
				if (Data.NewValue < Data.OldValue && Data.NewValue > 0.0f)
				{
					ResumeFullRate(Key, true);
				}
			});
	}

	if (!DistanceTicker.IsValid())
	{
		DistanceTicker = FTSTicker::GetCoreTicker().AddTicker(
			FTickerDelegate::CreateUObject(this, &ThisClass::UpdateDistances),
			FMath::Max(GetDefault<UASActorMonsterPerfSettings>()->DistanceRefreshInterval, UE_KINDA_SMALL_NUMBER));
	}
}

void UASActorMonsterTickSubsystem::UnregisterMonster(AASMonsterCharacter& Monster)
{
	const TWeakObjectPtr<AASMonsterCharacter> Key(&Monster);
	if (FTrackedMonster* State = Monsters.Find(Key))
	{
		RemoveTracking(&Monster, *State, false);
		Monsters.Remove(Key);
	}
	if (Monsters.IsEmpty() && DistanceTicker.IsValid())
	{
		FTSTicker::RemoveTicker(DistanceTicker);
		DistanceTicker.Reset();
	}
}

void UASActorMonsterTickSubsystem::OnWorldEndPlay(UWorld& InWorld)
{
	StopTracking();
	Super::OnWorldEndPlay(InWorld);
}

void UASActorMonsterTickSubsystem::Deinitialize()
{
	StopTracking();
	Super::Deinitialize();
}

bool UASActorMonsterTickSubsystem::UpdateDistances(float)
{
	UWorld* World = GetWorld();
	if (!World || World->IsPaused())
	{
		return true;
	}

	TArray<FVector, TInlineAllocator<4>> PlayerLocations;
	TArray<FLocalView, TInlineAllocator<4>> Views;
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		const APlayerController* Controller = It->Get();
		if (!IsValid(Controller))
		{
			continue;
		}
		if (const APawn* Pawn = Controller->GetPawn(); IsValid(Pawn))
		{
			const AASPlayerCharacter* Character = Cast<AASPlayerCharacter>(Pawn);
			if (!Character || !Character->IsDead())
			{
				PlayerLocations.Add(Pawn->GetActorLocation());
			}
		}
		if (const ULocalPlayer* LocalPlayer = Controller->GetLocalPlayer(); LocalPlayer && LocalPlayer->ViewportClient)
		{
			FSceneViewProjectionData Projection;
			if (FViewport* Viewport = LocalPlayer->ViewportClient->Viewport; Viewport && LocalPlayer->GetProjectionData(Viewport, Projection))
			{
				Views.Add({Projection.GetConstrainedViewRect(), Projection.ComputeViewProjectionMatrix()});
			}
		}
	}

	const UASActorMonsterPerfSettings* Settings = GetDefault<UASActorMonsterPerfSettings>();
	const double NearDistance = FMath::Max(0.0, static_cast<double>(Settings->NearDistance));
	const double NearDistanceSquared = FMath::Square(NearDistance);
	const double MidDistanceSquared = FMath::Square(FMath::Max(NearDistance, static_cast<double>(Settings->MidDistance)));
	const double Now = World->GetTimeSeconds();
	for (auto It = Monsters.CreateIterator(); It; ++It)
	{
		AASMonsterCharacter* Monster = It.Key().Get();
		FTrackedMonster& State = It.Value();
		if (!Monster || !IsEligible(*Monster))
		{
			RemoveTracking(Monster, State, Monster && !Monster->IsDead());
			It.RemoveCurrent();
			continue;
		}

		const UASMonsterTargetingComponent* Targeting = Monster->GetTargetingComponent();
		const UAbilitySystemComponent* AbilitySystem = Monster->GetAbilitySystemComponent();
		const UASMonsterCombatComponent* Combat = Monster->GetCombatComponent();
		const bool bFullRate = (Targeting && Targeting->HasValidTarget())
			|| (AbilitySystem && AbilitySystem->HasMatchingGameplayTag(ASGameplayTags::State_Monster_Attacking))
			|| (Combat && Combat->IsPatternAttackActive())
			|| Now - State.LastHitTime < Settings->RecentHitFullRateTime;
		ETier Tier = ETier::Near;
		if (!bFullRate && !PlayerLocations.IsEmpty())
		{
			double ClosestDistanceSquared = TNumericLimits<double>::Max();
			for (const FVector& PlayerLocation : PlayerLocations)
			{
				ClosestDistanceSquared = FMath::Min(ClosestDistanceSquared, FVector::DistSquared2D(PlayerLocation, Monster->GetActorLocation()));
			}
			if (ClosestDistanceSquared > NearDistanceSquared)
			{
				Tier = ClosestDistanceSquared <= MidDistanceSquared ? ETier::Mid : ETier::Far;
			}
		}
		ApplyTier(*Monster, State, Tier);
		if (const UWidgetComponent* Widget = State.HealthBar.Get())
		{
			ApplyWidgetVisibility(State, Monster->IsHealthBarVisible() && !Monster->IsHidden() && !Widget->bHiddenInGame
				&& IsInLocalView(Widget->GetComponentLocation(), Views));
		}
	}

	if (Monsters.IsEmpty())
	{
		DistanceTicker.Reset();
		return false;
	}
	return true;
}

void UASActorMonsterTickSubsystem::ResumeFullRate(const TWeakObjectPtr<AASMonsterCharacter>& Key, bool bHit)
{
	AASMonsterCharacter* Monster = Key.Get();
	FTrackedMonster* State = Monsters.Find(Key);
	if (Monster && State && IsEligible(*Monster))
	{
		if (bHit)
		{
			State->LastHitTime = GetWorld()->GetTimeSeconds();
		}
		ApplyTier(*Monster, *State, ETier::Near);
	}
}

void UASActorMonsterTickSubsystem::ApplyTier(AASMonsterCharacter& Monster, FTrackedMonster& State, ETier Tier)
{
	const UASActorMonsterPerfSettings* Settings = GetDefault<UASActorMonsterPerfSettings>();
	const float MidInterval = FMath::Max(0.0f, Settings->MidTickInterval);
	const float Interval = Tier == ETier::Near ? 0.0f : (Tier == ETier::Mid ? MidInterval : FMath::Max(MidInterval, Settings->FarTickInterval));
	const bool bTierChanged = State.Tier != Tier;
	State.Tier = Tier;
	if (bTierChanged)
	{
		Monster.GetCharacterMovement()->SetComponentTickIntervalAndCooldown(Interval);
	}

	AASMonsterAIController* Controller = Cast<AASMonsterAIController>(Monster.GetController());
	const bool bControllerChanged = State.Controller.Get() != Controller;
	if (bControllerChanged)
	{
		RestoreController(State);
		State.Controller = Controller;
		if (Controller)
		{
			State.OriginalControllerInterval = Controller->GetActorTickInterval();
			State.StateTree = Controller->GetStateTreeAIComponent();
			if (const UStateTreeAIComponent* Tree = State.StateTree.Get())
			{
				State.OriginalTreeInterval = Tree->GetComponentTickInterval();
			}
		}
	}
	if (Controller && (bTierChanged || bControllerChanged))
	{
		Controller->PrimaryActorTick.UpdateTickIntervalAndCoolDown(Interval);
		if (UStateTreeAIComponent* Tree = State.StateTree.Get())
		{
			Tree->SetComponentTickIntervalAndCooldown(Interval);
			if (Interval > 0.0f)
			{
				ManagedStateTreeIntervals.Add(Tree, Interval);
			}
			else
			{
				ManagedStateTreeIntervals.Remove(Tree);
			}
		}
		UpdateStateTreeTickHook();
	}

	UWidgetComponent* Widget = Monster.GetHealthBarComponent();
	const bool bWidgetChanged = State.HealthBar.Get() != Widget;
	if (bWidgetChanged)
	{
		State.HealthBar = Widget;
		State.bHealthBarSuppressed = false;
		State.OriginalWidgetInterval = Widget ? Widget->GetComponentTickInterval() : 0.0f;
	}
	if (Widget && (bTierChanged || bWidgetChanged))
	{
		Widget->SetComponentTickIntervalAndCooldown(Interval);
	}
}

void UASActorMonsterTickSubsystem::ApplyWidgetVisibility(FTrackedMonster& State, bool bOnScreen)
{
	if (UWidgetComponent* Widget = State.HealthBar.Get())
	{
		if (!bOnScreen && Widget->IsComponentTickEnabled())
		{
			Widget->SetComponentTickEnabled(false);
			State.bHealthBarSuppressed = true;
		}
		else if (bOnScreen && State.bHealthBarSuppressed)
		{
			Widget->SetComponentTickEnabled(true);
			State.bHealthBarSuppressed = false;
		}
	}
}

void UASActorMonsterTickSubsystem::RestoreController(FTrackedMonster& State)
{
	ManagedStateTreeIntervals.Remove(State.StateTree);
	if (AASMonsterAIController* Controller = State.Controller.Get())
	{
		Controller->PrimaryActorTick.UpdateTickIntervalAndCoolDown(State.OriginalControllerInterval);
	}
	if (UStateTreeAIComponent* Tree = State.StateTree.Get())
	{
		Tree->SetComponentTickIntervalAndCooldown(State.OriginalTreeInterval);
	}
	UpdateStateTreeTickHook();
}

void UASActorMonsterTickSubsystem::RemoveTracking(AASMonsterCharacter* Monster, FTrackedMonster& State, bool bRestorePawn)
{
	RestoreController(State);
	if (!Monster)
	{
		return;
	}
	if (UASMonsterTargetingComponent* Targeting = Monster->GetTargetingComponent())
	{
		Targeting->OnTargetChangedNative.Remove(State.TargetChanged);
	}
	if (UAbilitySystemComponent* AbilitySystem = Monster->GetAbilitySystemComponent())
	{
		AbilitySystem->RegisterGameplayTagEvent(ASGameplayTags::State_Monster_Attacking).Remove(State.AttackingChanged);
		AbilitySystem->GetGameplayAttributeValueChangeDelegate(UASHealthAttributeSet::GetHealthAttribute()).Remove(State.HealthChanged);
	}
	if (bRestorePawn)
	{
		Monster->GetCharacterMovement()->SetComponentTickIntervalAndCooldown(State.OriginalMovementInterval);
		if (UWidgetComponent* Widget = State.HealthBar.Get())
		{
			Widget->SetComponentTickIntervalAndCooldown(State.OriginalWidgetInterval);
			if (State.bHealthBarSuppressed && Monster->IsHealthBarVisible() && !Monster->IsHidden() && !Widget->bHiddenInGame)
			{
				Widget->SetComponentTickEnabled(true);
			}
		}
	}
}

void UASActorMonsterTickSubsystem::StopTracking()
{
	if (DistanceTicker.IsValid())
	{
		FTSTicker::RemoveTicker(DistanceTicker);
		DistanceTicker.Reset();
	}
	for (auto& Entry : Monsters)
	{
		RemoveTracking(Entry.Key.Get(), Entry.Value, false);
	}
	Monsters.Reset();
	ManagedStateTreeIntervals.Reset();
	UpdateStateTreeTickHook();
}

void UASActorMonsterTickSubsystem::UpdateStateTreeTickHook()
{
	if (!ManagedStateTreeIntervals.IsEmpty() && !WorldTickEndHandle.IsValid())
	{
		WorldTickEndHandle = FWorldDelegates::OnWorldTickEnd.AddUObject(this, &ThisClass::RetainStateTreeCadence);
	}
	else if (ManagedStateTreeIntervals.IsEmpty() && WorldTickEndHandle.IsValid())
	{
		FWorldDelegates::OnWorldTickEnd.Remove(WorldTickEndHandle);
		WorldTickEndHandle.Reset();
	}
}

void UASActorMonsterTickSubsystem::RetainStateTreeCadence(UWorld* World, ELevelTick TickType, float)
{
	if (World != GetWorld() || TickType == LEVELTICK_PauseTick)
	{
		return;
	}
	for (const auto& Entry : ManagedStateTreeIntervals)
	{
		if (UStateTreeAIComponent* Tree = Entry.Key.Get(); Tree && Tree->IsComponentTickEnabled()
			&& Tree->GetComponentTickInterval() < Entry.Value)
		{
			// UE's StateTree scheduler can replace the interval after thinking. Only repair a faster schedule.
			Tree->PrimaryComponentTick.UpdateTickIntervalAndCoolDown(Entry.Value);
		}
	}
}
