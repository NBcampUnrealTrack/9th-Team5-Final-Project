#include "Quests/ASQuestComponent.h"

#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Core/Framework/ASGameMode.h"
#include "Core/Framework/ASGameState.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Items/ASItemInstance.h"
#include "Items/Inventory/ASInventoryComponent.h"
#include "Items/Loot/ASLootChest.h"
#include "Quests/Data/ASQuestDefinition.h"
#include "Quests/Data/ASQuestNpcDefinition.h"
#include "Quests/Dialogue/ASQuestNpc.h"
#include "Quests/World/ASQuestArea.h"
#include "Quests/World/ASQuestMonsterSpawner.h"

void UASQuestComponent::RefreshQuestMapMarkers()
{
	if (!HasQuestAuthority() || !GetWorld()) return;
	TArray<FVector> Locations;
	const AASGameState* State = GetWorld()->GetGameState<AASGameState>();
	const AASGameMode* Mode = GetWorld()->GetAuthGameMode<AASGameMode>();
	if (bPersistenceReady)
	{
		for (const FASQuestProgress& Quest : Quests)
		{
			if (!IsValid(Quest.Definition) || Quest.Status == EASQuestStatus::RewardClaimed) continue;
			if (Quest.Status == EASQuestStatus::ReadyToTurnIn)
			{
				for (TActorIterator<AASQuestNpc> It(GetWorld()); It; ++It)
					if (!It->IsActorBeingDestroyed() && !Quest.Definition->TurnInNpcId.IsNone()
						&& It->GetNpcId() == Quest.Definition->TurnInNpcId) Locations.AddUnique(It->GetActorLocation());
				continue;
			}
			if (!Quest.HasValidObjectives()) continue;
			if (Quest.AreObjectivesComplete())
			{
				// Until the scheduled final boss exists there is no fixed destination to display.
				if (Mode && State && !State->IsGameEnded() && Mode->IsFinalBossDay(State->GetCurrentDay()))
					for (TActorIterator<AASMonsterCharacter> It(GetWorld()); It; ++It)
						if (!It->IsActorBeingDestroyed() && !It->IsDead() && Mode->IsActiveBoss(*It))
							Locations.AddUnique(It->GetActorLocation());
				continue;
			}
			for (const int32 Index : Quest.GetEligibleObjectiveIndices())
			{
				const FASQuestObjectiveDefinition& Objective = Quest.Definition->Objectives[Index];
				switch (Objective.ObjectiveType)
				{
				case EASQuestObjectiveType::ZoneEntered:
					for (TActorIterator<AASQuestArea> It(GetWorld()); It; ++It)
						if (!It->IsActorBeingDestroyed() && It->TargetTag.IsValid()
							&& (!Objective.GetTargetTag().IsValid() || It->TargetTag.MatchesTag(Objective.GetTargetTag())))
							Locations.AddUnique(It->GetActorLocation());
					break;
				case EASQuestObjectiveType::ItemCollected:
					for (TActorIterator<AASLootChest> It(GetWorld()); It; ++It)
					{
						if (It->IsActorBeingDestroyed() || !It->GetLootInventory()) continue;
						for (const UASItemInstance* Item : It->GetLootInventory()->GetItems())
							if (Item && Item->GetItemDefinition() == Objective.GetItemDefinition()
								&& GetCollectibleQuestItemCount(Item->GetItemDefinition()) > 0)
								Locations.AddUnique(It->GetActorLocation());
					}
					break;
				case EASQuestObjectiveType::EnemyKilled:
					for (TActorIterator<AASQuestMonsterSpawner> It(GetWorld()); It; ++It)
					{
						// A player's other chapter can still advance against a matching host-spawned monster.
						if (It->IsActorBeingDestroyed() || It->GetAliveMonsterCount() <= 0) continue;
						const UClass* Class = It->MonsterClass.Get();
						const AASMonsterCharacter* Defaults = Class ? Class->GetDefaultObject<AASMonsterCharacter>() : nullptr;
						if (Defaults && (!Objective.GetTargetMonsterDefinition()
							|| Defaults->GetMonsterDefinition() == Objective.GetTargetMonsterDefinition()))
							Locations.AddUnique(It->GetActorLocation());
					}
					break;
				case EASQuestObjectiveType::Interacted:
					for (TActorIterator<AASQuestNpc> It(GetWorld()); It; ++It)
						if (!It->IsActorBeingDestroyed() && It->Definition && It->Definition->InteractionTargetTag.IsValid()
							&& (!Objective.GetTargetTag().IsValid() || It->Definition->InteractionTargetTag.MatchesTag(Objective.GetTargetTag())))
							Locations.AddUnique(It->GetActorLocation());
					break;
				default:
					break;
				}
			}
		}
	}
	// Deterministic order avoids resending an unchanged set when actor iteration order changes.
	Locations.Sort([](const FVector& A, const FVector& B)
	{
		if (A.X != B.X) return A.X < B.X;
		if (A.Y != B.Y) return A.Y < B.Y;
		return A.Z < B.Z;
	});
	if (Locations != QuestMapMarkerLocations)
	{
		QuestMapMarkerLocations = MoveTemp(Locations);
		GetOwner()->ForceNetUpdate();
	}
}
