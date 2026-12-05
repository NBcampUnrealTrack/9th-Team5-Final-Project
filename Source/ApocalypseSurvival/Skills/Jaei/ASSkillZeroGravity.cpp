#include "Skills/Jaei/ASSkillZeroGravity.h"

#include "GameplayEffect.h"
#include "Skills/ASSkillTags.h"
#include "Skills/Jaei/ASZeroGravityAreaActor.h"

UASSkillZeroGravity::UASSkillZeroGravity()
{
	AreaClass = AASZeroGravityAreaActor::StaticClass();

	//커서 위치에 고정 장판
	TargetingType = EASSkillTargetingType::Location;
	bAttachToOwner = false;

	Radius = 400.0f;
	Duration = 6.0f;
	TickInterval = 0.5f;
}

void UASSkillZeroGravity::AddTooltipArguments(FFormatNamedArguments& Args, const FASSkillStatsRow& Stats, const float TotalDamage) const
{
	Super::AddTooltipArguments(Args, Stats, TotalDamage);

	//종료 폭발 기본 피해 (안에 있던 적 수 보너스 전)
	Args.Add(TEXT("BurstDamage"), FormatTooltipNumber(TotalDamage * BurstDamageScale));
	Args.Add(TEXT("BurstBonusPerTarget"), FormatTooltipNumber(BurstBonusPerTarget * 100.0f));
	Args.Add(TEXT("BurstRadiusPerTarget"), FormatTooltipNumber(BurstRadiusPerTarget * 100.0f));
	Args.Add(TEXT("MaxBurstTargets"), FText::AsNumber(MaxBurstTargets));

	//기절 확률 (1레벨 기준 %, 스턴 GE가 없으면 0)
	Args.Add(TEXT("StunChance"), FormatTooltipNumber(StunEffect ? StunChance.GetValueAtLevel(1.0f) * 100.0f : 0.0f));
	Args.Add(TEXT("StunRollCount"), FText::AsNumber(StunRollCount));
}

void UASSkillZeroGravity::ConfigureArea(AASSkillAreaActor* Area)
{
	AASZeroGravityAreaActor* ZeroGravityArea = Cast<AASZeroGravityAreaActor>(Area);
	if (!ZeroGravityArea)
	{
		return;
	}

	//StunEffect가 비어 있으면 빈 Spec을 넘겨서 장판이 판정 자체를 안 함
	const FGameplayEffectSpecHandle StunSpec = StunEffect
		? MakeOutgoingGameplayEffectSpec(StunEffect, GetAbilityLevel())
		: FGameplayEffectSpecHandle();

	//폭발 피해 = 1회 피해 x BurstDamageScale (모인 수 보너스는 장판이 끝날 때 곱함)
	FGameplayEffectSpecHandle BurstSpec = MakeDamageSpec();
	if (BurstSpec.IsValid())
	{
		BurstSpec.Data->SetSetByCallerMagnitude(ASGameplayTags::Data_Damage, -CalculateDamage() * BurstDamageScale);
	}

	ZeroGravityArea->InitZeroGravity(
		StunSpec,
		StunChance.GetValueAtLevel(GetAbilityLevel()),
		StunRollCount,
		StunRollInterval,
		BurstSpec,
		BurstBonusPerTarget,
		BurstRadiusPerTarget,
		MaxBurstTargets,
		BurstImpactPreset);
}
