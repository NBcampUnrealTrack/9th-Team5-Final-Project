#include "Core/Combat/ASCombatEvents.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Components/CapsuleComponent.h"
#include "Core/Combat/ASDamageNumberTypes.h"
#include "Core/Framework/ASPlayerController.h"
#include "Core/Framework/ASPlayerState.h"
#include "Engine/World.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerState.h"
#include "MapSystem/Vision/ASVisibilityComponent.h"
#include "MapSystem/Vision/ASVisionSourceComponent.h"
#include "Mass/EntityHandle.h"
#include "Mass/Monster/Replication/ASMassMonsterReplicationSubsystem.h"
#include "UObject/UObjectArray.h"

namespace
{
	const AASPlayerState* ResolveDamageNumberAttacker(const AActor* Source)
	{
		for (int32 Depth = 0; IsValid(Source) && Depth < 4; ++Depth)
		{
			if (const AASPlayerState* PlayerState = Cast<AASPlayerState>(Source))
			{
				return PlayerState;
			}
			if (const APawn* Pawn = Cast<APawn>(Source))
			{
				return Pawn->GetPlayerState<AASPlayerState>();
			}
			if (const AController* Controller = Cast<AController>(Source))
			{
				return Controller->GetPlayerState<AASPlayerState>();
			}
			const APawn* InstigatorPawn = Source->GetInstigator();
			Source = InstigatorPawn ? static_cast<const AActor*>(InstigatorPawn) : Source->GetOwner();
		}
		return nullptr;
	}

	void QueueDamageNumbers(UWorld* World, const AActor* Instigator, FASDamageNumberEntry Entry,
		const bool bEnvironmentalDamageNumber, TFunctionRef<bool(const AASPlayerController&)> CanSeeTarget)
	{
		if (!World || World->GetNetMode() == NM_Client || !FMath::IsFinite(Entry.Damage) || Entry.Damage <= 0.0f)
		{
			return;
		}
		const AASPlayerState* Attacker = ResolveDamageNumberAttacker(Instigator);
		// 명시적으로 요청한 환경 피해만 공격자 없이 표시한다.
		const bool bShowEnvironmentalDamage = bEnvironmentalDamageNumber && !Instigator;
		if (!bShowEnvironmentalDamage && (!IsValid(Attacker) || Attacker->GetWorld() != World))
		{
			return;
		}

		Entry.bEnvironmental = bShowEnvironmentalDamage;
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			AASPlayerController* Viewer = Cast<AASPlayerController>(It->Get());
			if (!IsValid(Viewer))
			{
				continue;
			}
			Entry.bOwnDamage = Attacker && Viewer->GetPlayerState<AASPlayerState>() == Attacker;
			if (ShouldShowDamageNumber(Viewer->GetDamageNumberModeForDelivery(), Entry.bOwnDamage, Entry.bEnvironmental)
				&& CanSeeTarget(*Viewer))
			{
				Viewer->QueueDamageNumber(Entry);
			}
		}
	}

	FVector ResolveAmmoImpactPosition(const FASCombatImpactContext& Impact, const FVector& Center,
		const double Radius, const double HalfHeight)
	{
		if (!Impact.AmmoTraceOrigin.IsSet())
		{
			const bool bGroundEffect = Impact.Element == EASElement::Fire || Impact.Element == EASElement::Ice;
			return Center - FVector(0.0, 0.0, bGroundEffect ? HalfHeight : 0.0);
		}

		const FVector& Origin = Impact.AmmoTraceOrigin.GetValue();
		const FVector Forward = Impact.AmmoTraceDirection.IsNearlyZero()
			? FVector(Impact.HitDirection).GetSafeNormal2D() : Impact.AmmoTraceDirection;
		const FVector Right(-Forward.Y, Forward.X, 0.0);
		const double CrossTrack = FVector::DotProduct(Origin - Center, Right) + Impact.AmmoVisualOffset.X;
		const double Side = FMath::Clamp(CrossTrack, -Radius, Radius);
		const double Depth = FMath::Sqrt(FMath::Max(0.0, FMath::Square(Radius) - FMath::Square(Side)));
		FVector Position = Center + Right * Side - Forward * Depth;
		Position.Z = FMath::Clamp(Origin.Z + Impact.AmmoVisualOffset.Y,
			Center.Z - HalfHeight * 0.5, Center.Z + HalfHeight * 0.5);
		return Position;
	}

	void SendAmmoImpact(UWorld* World, const FASCombatImpactContext& Impact, const FVector& Position,
		TFunctionRef<bool(const AASPlayerController&)> CanSeeTarget)
	{
		if (!World || World->GetNetMode() == NM_Client || !Impact.RequestsAmmoVisual())
		{
			return;
		}

		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			if (AASPlayerController* Viewer = Cast<AASPlayerController>(It->Get()); IsValid(Viewer) && CanSeeTarget(*Viewer))
			{
				Viewer->ClientPlayAmmoImpact(Impact.Element, Position, Impact.AmmoSplashRadius);
			}
		}
	}
}

namespace ASCombatEvents
{
UE_DEFINE_GAMEPLAY_TAG(EnemyKilled, "GameplayEvent.EnemyKilled");
UE_DEFINE_GAMEPLAY_TAG(DamageDealt, "GameplayEvent.DamageDealt");
UE_DEFINE_GAMEPLAY_TAG(EnvironmentalDamageNumber, "DamageNumber.Environmental");

void ReportDamageDealt(AActor* Instigator, AActor* Target, float Damage)
{
	if (!IsValid(Instigator) || Instigator == Target || !Instigator->HasAuthority() || Damage <= 0.0f) return;
	UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Instigator);
	if (!ASC) return;
	FGameplayEventData Payload;
	Payload.EventTag = DamageDealt;
	Payload.Instigator = Instigator;
	Payload.Target = Target;
	Payload.EventMagnitude = Damage;
	ASC->HandleGameplayEvent(DamageDealt, &Payload);
}

void ReportMonsterDamageNumber(const AActor* Instigator, const AASMonsterCharacter& Target, const float Damage,
	const bool bEnvironmentalDamageNumber)
{
	const int32 ObjectIndex = GUObjectArray.ObjectToIndex(&Target);
	const uint32 ObjectSerial = static_cast<uint32>(GUObjectArray.AllocateSerialNumber(ObjectIndex));
	FASDamageNumberEntry Entry;
	Entry.TargetId = (static_cast<uint64>(ObjectSerial) << 32) | static_cast<uint32>(ObjectIndex);
	Entry.WorldPosition = Target.GetActorLocation();
	Entry.Height = Target.GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	Entry.Damage = Damage;
	const UASVisibilityComponent* Visibility = Target.FindComponentByClass<UASVisibilityComponent>();
	QueueDamageNumbers(Target.GetWorld(), Instigator, Entry, bEnvironmentalDamageNumber, [Visibility](const AASPlayerController& Viewer)
	{
		const APawn* Pawn = Viewer.GetPawn();
		const UASVisionSourceComponent* Source = Pawn ? Pawn->FindComponentByClass<UASVisionSourceComponent>() : nullptr;
		return !Visibility || Visibility->IsVisibleToTeam(Source ? Source->GetTeamId() : 0);
	});
}

void ReportMonsterDamageNumber(UWorld* TargetWorld, const AActor* Instigator, const FMassEntityHandle& Target,
	const FVector& WorldPosition, const float Height, const float Damage, const bool bCombatRevealed,
	const bool bEnvironmentalDamageNumber)
{
	UWorld* World = IsValid(Instigator) ? Instigator->GetWorld() : TargetWorld;
	const UASMassMonsterReplicationSubsystem* Replication = World
		? World->GetSubsystem<UASMassMonsterReplicationSubsystem>()
		: nullptr;
	FASDamageNumberEntry Entry;
	Entry.TargetId = Target.AsNumber();
	Entry.WorldPosition = WorldPosition;
	Entry.Height = Height;
	Entry.Damage = Damage;
	Entry.bMassTarget = true;
	Entry.bMassCombatRevealed = bCombatRevealed;
	QueueDamageNumbers(World, Instigator, Entry, bEnvironmentalDamageNumber, [Replication, &Target](const AASPlayerController& Viewer)
	{
		return Viewer.IsLocalController() || (Replication && Replication->IsMonsterRelevantToPlayer(Target, Viewer));
	});
}

void ReportEnemyKilled(AController* Killer)
{
	if (!IsValid(Killer) || !Killer->HasAuthority() || !Killer->IsPlayerController()) return;
	UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Killer->PlayerState);
	if (!ASC) return;
	FGameplayEventData Payload;
	Payload.EventTag = EnemyKilled;
	Payload.Instigator = ASC->GetAvatarActor();
	Payload.EventMagnitude = 1.0f;
	// 유물 5·6·10번 GA 가 이 이벤트를 WaitGameplayEvent 로 받는다 (Actor·Mass 몬스터 공통).
	ASC->HandleGameplayEvent(EnemyKilled, &Payload);
}

void ReportAmmoImpact(const FASCombatImpactContext& Impact, const AActor& Target)
{
	if (!Impact.RequestsAmmoVisual()) return;
	const auto* Capsule = Target.FindComponentByClass<UCapsuleComponent>();
	const FVector Position = ResolveAmmoImpactPosition(Impact,
		Capsule ? Capsule->GetComponentLocation() : Target.GetActorLocation(),
		Capsule ? Capsule->GetScaledCapsuleRadius() : 0.0f,
		Capsule ? Capsule->GetScaledCapsuleHalfHeight() : 0.0f);
	const auto* Visibility = Target.FindComponentByClass<UASVisibilityComponent>();
	SendAmmoImpact(Target.GetWorld(), Impact, Position, [Visibility](const AASPlayerController& Viewer)
	{
		const APawn* Pawn = Viewer.GetPawn();
		const auto* Source = Pawn ? Pawn->FindComponentByClass<UASVisionSourceComponent>() : nullptr;
		return !Visibility || Visibility->IsVisibleToTeam(Source ? Source->GetTeamId() : 0);
	});
}

void ReportAmmoImpact(const FASCombatImpactContext& Impact, UWorld* World, const FMassEntityHandle& Target,
	const FVector& GroundPosition, const float BodyHeight)
{
	if (!World || !Impact.RequestsAmmoVisual()) return;
	const auto* Replication = World->GetSubsystem<UASMassMonsterReplicationSubsystem>();
	const float HalfHeight = BodyHeight * 0.5f;
	const FVector Position = ResolveAmmoImpactPosition(Impact, GroundPosition + FVector(0.0, 0.0, HalfHeight),
		HalfHeight, HalfHeight);
	SendAmmoImpact(World, Impact, Position, [Replication, &Target](const AASPlayerController& Viewer)
	{
		return Viewer.IsLocalController() || (Replication && Replication->IsMonsterRelevantToPlayer(Target, Viewer));
	});
}
}
