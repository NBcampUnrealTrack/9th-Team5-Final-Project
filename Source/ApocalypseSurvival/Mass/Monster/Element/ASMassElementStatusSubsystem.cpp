#include "Mass/Monster/Element/ASMassElementStatusSubsystem.h"

#include "Core/Combat/ASCombatImpactSettings.h"
#include "Engine/World.h"
#include "Mass/Monster/Data/ASMassMonsterFragments.h"
#include "Mass/Monster/Element/ASMassElementStatusFragment.h"
#include "Mass/Monster/Subsystems/ASMassMonsterSubsystem.h"
#include "MassEntityManager.h"
#include "MassEntitySubsystem.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ASMassElementStatusSubsystem)

void UASMassElementStatusSubsystem::RegisterBurningEntity(const FMassEntityHandle& Entity)
{
	BurningEntities.Add(Entity);
}

void UASMassElementStatusSubsystem::Tick(const float DeltaTime)
{
	Super::Tick(DeltaTime);

	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_Client || BurningEntities.IsEmpty())
	{
		return;
	}

	UMassEntitySubsystem* EntitySubsystem = World->GetSubsystem<UMassEntitySubsystem>();
	UASMassMonsterSubsystem* MonsterSubsystem = World->GetSubsystem<UASMassMonsterSubsystem>();
	const UASCombatImpactSettings* Settings = GetDefault<UASCombatImpactSettings>();
	if (!EntitySubsystem || !MonsterSubsystem || !Settings)
	{
		return;
	}

	FMassEntityManager& EntityManager = EntitySubsystem->GetMutableEntityManager();
	if (EntityManager.IsProcessing())
	{
		return;
	}

	// 이번 Tick에 피해를 줄 개체를 먼저 모은다. 피해 중 개체가 죽어도 목록 순회가 안전하다.
	const double CurrentTime = World->GetTimeSeconds();
	TArray<TPair<FMassEntityHandle, FASTargetHandle>> TickTargets;
	for (auto It = BurningEntities.CreateIterator(); It; ++It)
	{
		const FMassEntityHandle Entity = *It;
		FASMassElementStatusFragment* Status = EntityManager.IsEntityValid(Entity)
			? EntityManager.GetFragmentDataPtr<FASMassElementStatusFragment>(Entity)
			: nullptr;
		if (!Status)
		{
			It.RemoveCurrent();
			continue;
		}

		if (Status->NextBurnTickTimeSeconds <= CurrentTime
			&& Status->NextBurnTickTimeSeconds <= Status->BurnEndTimeSeconds)
		{
			Status->NextBurnTickTimeSeconds += 1.0;
			TickTargets.Emplace(Entity, Status->BurnInstigator);
		}
		if (Status->NextBurnTickTimeSeconds > Status->BurnEndTimeSeconds)
		{
			It.RemoveCurrent();
		}
	}

	// 화상 피해는 무속성: 다시 상태이상·약점 배율이 붙지 않는다. 표식 배율은 적용된다.
	for (const auto& [Entity, Instigator] : TickTargets)
	{
		if (MonsterSubsystem->ApplyDamageToTarget(Entity.AsNumber(), Settings->BurnDamagePerTick, nullptr) > 0
			&& Instigator.IsValid() && EntityManager.IsEntityValid(Entity))
		{
			// Preserve kill credit without applying benefits that require a direct hit.
			EntityManager.GetFragmentDataChecked<FASMassMonsterHealthFragment>(Entity).LastDamageInstigator = Instigator;
		}
	}
}

TStatId UASMassElementStatusSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UASMassElementStatusSubsystem, STATGROUP_Tickables);
}

bool UASMassElementStatusSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}
