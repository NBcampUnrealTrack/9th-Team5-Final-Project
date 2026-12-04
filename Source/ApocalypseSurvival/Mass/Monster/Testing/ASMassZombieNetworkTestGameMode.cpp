#include "Mass/Monster/Testing/ASMassZombieNetworkTestGameMode.h"

#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystemComponent.h"
#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GAS/ASAbilityTags.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/WorldSettings.h"
#include "GameMapsSettings.h"
#include "Mass/Monster/Testing/ASMassMonsterFunctionalTestActor.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ASMassZombieNetworkTestGameMode)

void AASMassZombieNetworkTestGameMode::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
#if WITH_DEV_AUTOMATION_TESTS
	FString TestPackage;
	const FString WorldPackage = GetWorld()->GetOutermost()->GetName();
	bAcceptTestClients = FParse::Value(FCommandLine::Get(), TEXT("ZombieNetMap="), TestPackage)
		&& WorldPackage == TestPackage && WorldPackage.Contains(TEXT("/Tests/"));
	if (bAcceptTestClients)
	{
		UClass* AuthoredClass = GetWorldSettings()->DefaultGameMode.Get();
		if (!AuthoredClass || AuthoredClass == GetClass())
		{
			AuthoredClass = LoadClass<AGameModeBase>(nullptr, *UGameMapsSettings::GetGlobalDefaultGameMode());
		}
		if (const auto* Authored = AuthoredClass ? AuthoredClass->GetDefaultObject<AGameModeBase>() : nullptr)
		{
			PlayerStateClass = Authored->PlayerStateClass;
			PlayerControllerClass = Authored->PlayerControllerClass;
			DefaultPawnClass = Authored->DefaultPawnClass;
			HUDClass = Authored->HUDClass;
		}
	}
#endif
	Super::InitGame(MapName, Options, ErrorMessage);
}

void AASMassZombieNetworkTestGameMode::StartPlay()
{
	if (bAcceptTestClients)
	{
		for (TActorIterator<AASMonsterCharacter> It(GetWorld()); It; ++It)
		{
			It->Destroy();
		}
		for (TActorIterator<AASMassMonsterFunctionalTestActor> It(GetWorld()); It; ++It)
		{
			It->Destroy();
		}
	}
	Super::StartPlay();
}

void AASMassZombieNetworkTestGameMode::RestartPlayer(AController* NewPlayer)
{
	Super::RestartPlayer(NewPlayer);
	if (bAcceptTestClients && NewPlayer && NewPlayer->GetPawn())
	{
		if (auto* Ability = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(NewPlayer->GetPawn()))
		{
			if (!Ability->HasMatchingGameplayTag(ASGameplayTags::State_Invulnerable))
			{
				Ability->AddLooseGameplayTag(ASGameplayTags::State_Invulnerable, 1,
					EGameplayTagReplicationState::TagAndCountToAll);
			}
		}
	}
}

void AASMassZombieNetworkTestGameMode::PreLogin(const FString& Options, const FString& Address,
	const FUniqueNetIdRepl& UniqueId, FString& ErrorMessage)
{
	if (bAcceptTestClients)
	{
		AGameMode::PreLogin(Options, Address, UniqueId, ErrorMessage);
		return;
	}
	Super::PreLogin(Options, Address, UniqueId, ErrorMessage);
}
