#include "MapSystem/Vision/ASVisionFunctionLibrary.h"

#include "GameFramework/Pawn.h"
#include "GameFramework/GameStateBase.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "MapSystem/Vision/ASVisibilityComponent.h"
#include "MapSystem/Vision/ASVisionSourceComponent.h"
#include "MapSystem/Zone/Core/ASMapFunctionLibrary.h"

double UASVisionFunctionLibrary::GetServerTimeSeconds(const UObject* WorldContextObject)
{
	const UWorld* World = WorldContextObject ? WorldContextObject->GetWorld() : nullptr;
	const AGameStateBase* GameState = World ? World->GetGameState() : nullptr;
	return GameState ? GameState->GetServerWorldTimeSeconds() : (World ? World->GetTimeSeconds() : 0.0);
}

int32 UASVisionFunctionLibrary::GetLocalTeamId(const UObject* WorldContextObject)
{
	const APawn* Pawn = UASMapFunctionLibrary::GetLocalPlayerPawn(WorldContextObject);
	const UASVisionSourceComponent* Source = Pawn ? Pawn->FindComponentByClass<UASVisionSourceComponent>() : nullptr;
	return Source ? Source->GetTeamId() : 0;
}

void UASVisionFunctionLibrary::NotifyAttackStarted(AActor* Attacker)
{
	if (!Attacker || !Attacker->HasAuthority())
	{
		return;
	}

	if (UASVisibilityComponent* Visibility = Attacker->FindComponentByClass<UASVisibilityComponent>())
	{
		Visibility->NotifyAttackStarted();
	}
}

bool UASVisionFunctionLibrary::IsActorVisibleToLocalTeam(const AActor* Actor)
{
	if (!Actor)
	{
		return false;
	}

	const UASVisibilityComponent* Visibility = Actor->FindComponentByClass<UASVisibilityComponent>();
	return !Visibility || Visibility->IsVisibleToLocalTeam();
}
