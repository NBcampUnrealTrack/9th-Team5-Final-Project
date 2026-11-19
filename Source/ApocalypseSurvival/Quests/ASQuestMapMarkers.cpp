#include "Quests/ASQuestComponent.h"

#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Engine/World.h"
#include "Items/ASItemInstance.h"
#include "Items/Inventory/ASInventoryComponent.h"
#include "Items/Loot/ASLootChest.h"
#include "Quests/Data/ASQuestDefinition.h"
#include "Quests/World/ASQuestArea.h"
#include "Quests/World/ASQuestMonsterSpawner.h"
#include "Quests/World/ASQuestTargetRegistry.h"

void UASQuestComponent::RefreshQuestMapMarkers()
{
	if (!HasQuestAuthority() || !GetWorld()) return;
	TArray<FVector> Locations;
	auto* Targets = GetWorld()->GetSubsystem<UASQuestTargetRegistry>();
	if (Targets) Targets->EnsureInitialized();
	if (bPersistenceReady && Targets)
	{
		for (const FASQuestProgress& Quest : Quests)
		{
			if (!IsValid(Quest.Definition) || Quest.Status != EASQuestStatus::InProgress) continue;
			if (!Quest.HasValidObjectives() || Quest.AreObjectivesComplete()) continue;
			for (const int32 Index : Quest.GetEligibleObjectiveIndices())
			{
				const FASQuestObjectiveDefinition& Objective = Quest.Definition->Objectives[Index];
				switch (Objective.ObjectiveType)
				{
				case EASQuestObjectiveType::ZoneEntered:
					for (const auto& Target : Targets->GetAreas())
						if (const auto* It = Target.Get(); It && !It->IsActorBeingDestroyed() && It->TargetTag.IsValid()
							&& (!Objective.GetTargetTag().IsValid() || It->TargetTag.MatchesTag(Objective.GetTargetTag())))
							Locations.AddUnique(It->GetActorLocation());
					break;
				case EASQuestObjectiveType::ItemCollected:
					if (GetCollectibleQuestItemCount(Objective.GetItemDefinition()) <= 0) break;
					for (const auto& Target : Targets->GetChests())
					{
						const auto* It = Target.Get();
						if (!It || It->IsActorBeingDestroyed() || !It->GetLootInventory()) continue;
						for (const UASItemInstance* Item : It->GetLootInventory()->GetItems())
							if (Item && Item->GetItemDefinition() == Objective.GetItemDefinition())
								Locations.AddUnique(It->GetActorLocation());
					}
					break;
				case EASQuestObjectiveType::EnemyKilled:
					for (const auto& Target : Targets->GetSpawners())
					{
						const auto* It = Target.Get();
						// A player's other chapter can still advance against a matching host-spawned monster.
						if (!It || It->IsActorBeingDestroyed() || It->GetAliveMonsterCount() <= 0) continue;
						const UClass* Class = It->MonsterClass.Get();
						const AASMonsterCharacter* Defaults = Class ? Class->GetDefaultObject<AASMonsterCharacter>() : nullptr;
						if (Defaults && (!Objective.GetTargetMonsterDefinition()
							|| Defaults->GetMonsterDefinition() == Objective.GetTargetMonsterDefinition()))
							Locations.AddUnique(It->GetActorLocation());
					}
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
