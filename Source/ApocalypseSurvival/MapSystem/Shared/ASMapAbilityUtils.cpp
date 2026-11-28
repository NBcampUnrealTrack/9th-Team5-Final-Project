#include "MapSystem/Shared/ASMapAbilityUtils.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerState.h"
#include "GAS/ASAbilityTags.h"
#include "MapSystem/Zone/Effects/ASRadiationAttributeSet.h"
#include "NativeGameplayTags.h"

namespace ASMapAbilityUtils
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(ZoneJammedTag, "State.Zone.Jammed");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(ZoneIrradiatedTag, "State.Zone.Irradiated");

	UAbilitySystemComponent* FindAbilitySystemComponent(const AActor* Actor)
	{
		if (UAbilitySystemComponent* AbilitySystem = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Actor))
		{
			return AbilitySystem;
		}

		// 소유자의 인터페이스 포인터 초기화 전에도 액터가 직접 소유한 ASC 컴포넌트를 찾는다.
		if (IsValid(Actor))
		{
			if (UAbilitySystemComponent* AbilitySystem = Actor->FindComponentByClass<UAbilitySystemComponent>())
			{
				return AbilitySystem;
			}
		}

		if (const APawn* Pawn = Cast<APawn>(Actor))
		{
			return UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Pawn->GetPlayerState());
		}

		return nullptr;
	}

	bool HasDeadTag(const AActor* Actor)
	{
		const UAbilitySystemComponent* AbilitySystem = FindAbilitySystemComponent(Actor);
		return AbilitySystem && AbilitySystem->HasMatchingGameplayTag(ASGameplayTags::State_Dead);
	}

	bool HasJammedTag(const AActor* Actor)
	{
		const UAbilitySystemComponent* AbilitySystem = FindAbilitySystemComponent(Actor);
		return AbilitySystem && AbilitySystem->HasMatchingGameplayTag(ZoneJammedTag);
	}

	bool HasIrradiatedTag(const AActor* Actor)
	{
		const UAbilitySystemComponent* AbilitySystem = FindAbilitySystemComponent(Actor);
		return AbilitySystem && AbilitySystem->HasMatchingGameplayTag(ZoneIrradiatedTag);
	}

	bool GetRadiation(const AActor* Actor, float& OutRadiation)
	{
		const UAbilitySystemComponent* AbilitySystem = FindAbilitySystemComponent(Actor);
		if (!AbilitySystem || !AbilitySystem->GetSet<UASRadiationAttributeSet>())
		{
			return false;
		}
		OutRadiation = AbilitySystem->GetNumericAttribute(UASRadiationAttributeSet::GetRadiationAttribute());
		return true;
	}

	void GetLivingPlayerPawns(const UWorld* World, TArray<const APawn*>& OutPawns)
	{
		OutPawns.Reset();
		const AGameStateBase* GameState = World ? World->GetGameState() : nullptr;
		if (!GameState)
		{
			return;
		}
		for (const APlayerState* PlayerState : GameState->PlayerArray)
		{
			const APawn* Pawn = IsValid(PlayerState) ? PlayerState->GetPawn() : nullptr;
			if (IsValid(Pawn) && FindAbilitySystemComponent(Pawn) && !HasDeadTag(Pawn))
			{
				OutPawns.Add(Pawn);
			}
		}
	}
}
