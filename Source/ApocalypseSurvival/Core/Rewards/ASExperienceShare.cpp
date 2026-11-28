#include "Core/Rewards/ASExperienceShare.h"

#include "Characters/Player/ASPlayerCharacter.h"
#include "Characters/Player/Components/ASProgressionComponent.h"
#include "Core/Framework/ASPlayerState.h"
#include "Core/Rewards/ASExperienceShareSettings.h"
#include "Engine/World.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"

namespace
{
	bool IsLivingPlayerController(const AController* Controller)
	{
		const APawn* Pawn = IsValid(Controller) ? Controller->GetPawn() : nullptr;
		const AASPlayerCharacter* PlayerCharacter = Cast<AASPlayerCharacter>(Pawn);
		return Controller && Controller->IsPlayerController() && PlayerCharacter && !PlayerCharacter->IsDead();
	}

	void AwardToControllers(UWorld* World, int32 BaseExperience, const TArray<AController*>& Recipients)
	{
		if (!World || World->GetNetMode() == NM_Client || BaseExperience <= 0 || Recipients.IsEmpty())
		{
			return;
		}

		const UASExperienceShareSettings* Settings = GetDefault<UASExperienceShareSettings>();
		const int32 Amount = FASExperienceShare::ComputeSharedAmount(
			BaseExperience, Recipients.Num(), Settings->SharePercentByRecipientCount);
		if (Amount <= 0)
		{
			return;
		}

		for (AController* Controller : Recipients)
		{
			AASPlayerState* PlayerState = Controller ? Controller->GetPlayerState<AASPlayerState>() : nullptr;
			if (UASProgressionComponent* Progression = PlayerState ? PlayerState->GetProgressionComponent() : nullptr)
			{
				Progression->AddExperience(Amount);
			}
		}
	}
}

int32 FASExperienceShare::ComputeSharedAmount(int32 BaseExperience, int32 RecipientCount,
	const TArray<int32>& SharePercentByCount)
{
	if (BaseExperience <= 0 || RecipientCount <= 0)
	{
		return 0;
	}

	const int32 Index = FMath::Min(RecipientCount - 1, SharePercentByCount.Num() - 1);
	const int32 Percent = Index < 0 ? 100 : FMath::Clamp(SharePercentByCount[Index], 0, 100);
	return static_cast<int32>((static_cast<int64>(BaseExperience) * Percent + 99) / 100);
}

TArray<int32> FASExperienceShare::SelectNearRecipients(const TArray<FASExperienceShareCandidate>& Candidates,
	const FVector& DeathLocation, const FVector& KillerLocation, float KillLocationRadius, float KillerRadius)
{
	TArray<int32> Recipients;
	for (int32 Index = 0; Index < Candidates.Num(); ++Index)
	{
		const FASExperienceShareCandidate& Candidate = Candidates[Index];
		const bool bNearDeath = FVector::DistSquared(Candidate.Location, DeathLocation) <= FMath::Square(KillLocationRadius);
		const bool bNearKiller = FVector::DistSquared(Candidate.Location, KillerLocation) <= FMath::Square(KillerRadius);
		if (Candidate.bIsKiller || (Candidate.bAlive && (bNearDeath || bNearKiller)))
		{
			Recipients.Add(Index);
		}
	}
	return Recipients;
}

void FASExperienceShare::AwardExperienceNear(UWorld* World, int32 BaseExperience,
	const FVector& DeathLocation, AController* Killer)
{
	if (!World || World->GetNetMode() == NM_Client || BaseExperience <= 0
		|| !IsValid(Killer) || !Killer->IsPlayerController())
	{
		return;
	}

	const UASExperienceShareSettings* Settings = GetDefault<UASExperienceShareSettings>();
	const APawn* KillerPawn = Killer->GetPawn();
	const FVector KillerLocation = KillerPawn ? KillerPawn->GetActorLocation() : DeathLocation;

	TArray<AController*> Controllers;
	TArray<FASExperienceShareCandidate> Candidates;
	auto AddCandidate = [&](AController* Controller, bool bIsKiller)
	{
		const APawn* Pawn = Controller->GetPawn();
		FASExperienceShareCandidate& Candidate = Candidates.AddDefaulted_GetRef();
		Candidate.Location = Pawn ? Pawn->GetActorLocation() : DeathLocation;
		Candidate.bAlive = IsLivingPlayerController(Controller);
		Candidate.bIsKiller = bIsKiller;
		Controllers.Add(Controller);
	};
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		if (APlayerController* PlayerController = It->Get())
		{
			AddCandidate(PlayerController, PlayerController == Killer);
		}
	}
	if (!Controllers.Contains(Killer))
	{
		AddCandidate(Killer, true);
	}

	TArray<AController*> Recipients;
	for (const int32 Index : SelectNearRecipients(Candidates, DeathLocation, KillerLocation,
		Settings->KillLocationShareRadius, Settings->KillerShareRadius))
	{
		Recipients.Add(Controllers[Index]);
	}
	AwardToControllers(World, BaseExperience, Recipients);
}

void FASExperienceShare::AwardExperienceToContributors(UWorld* World, int32 BaseExperience,
	const TArray<TWeakObjectPtr<AController>>& Contributors)
{
	if (!World || World->GetNetMode() == NM_Client || BaseExperience <= 0)
	{
		return;
	}

	TSet<TWeakObjectPtr<AController>> UniqueRecipients;
	for (const TWeakObjectPtr<AController>& Contributor : Contributors)
	{
		AController* Controller = Contributor.Get();
		if (IsLivingPlayerController(Controller))
		{
			UniqueRecipients.Add(Controller);
		}
	}

	TArray<AController*> Recipients;
	Recipients.Reserve(UniqueRecipients.Num());
	for (const TWeakObjectPtr<AController>& Recipient : UniqueRecipients)
	{
		if (AController* Controller = Recipient.Get())
		{
			Recipients.Add(Controller);
		}
	}
	AwardToControllers(World, BaseExperience, Recipients);
}
