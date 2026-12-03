#include "Modules/Data/ASModuleReaction.h"

bool FASModuleReaction::Validate(FString& OutError) const
{
	if (!IsEnabled()) return true;
	const auto IsLowResource = [](EASModuleCondition Value)
	{
		return Value == EASModuleCondition::LowHealth || Value == EASModuleCondition::LowMana || Value == EASModuleCondition::LowStamina;
	};
	if (Trigger == EASModuleTrigger::LowHealth || Trigger == EASModuleTrigger::LowMana || Trigger == EASModuleTrigger::LowStamina
		|| IsLowResource(Condition) || IsLowResource(SecondaryCondition))
	{
		OutError = TEXT("Module reactions cannot require a low resource threshold.");
		return false;
	}
	if (static_cast<uint8>(Trigger) > static_cast<uint8>(EASModuleTrigger::EnemyDamageTaken)
		|| static_cast<uint8>(Condition) > static_cast<uint8>(EASModuleCondition::OutOfEnemyCombat)
		|| static_cast<uint8>(SecondaryCondition) > static_cast<uint8>(EASModuleCondition::OutOfEnemyCombat)
		|| static_cast<uint8>(Action) > static_cast<uint8>(EASModuleAction::ReduceEnemyDamage)
		|| static_cast<uint8>(Stat) > static_cast<uint8>(EASModuleStat::DamageReduction)
		|| !FMath::IsFinite(Duration) || Duration <= 0.0f
		|| !FMath::IsFinite(Cooldown) || Cooldown < 0.0f
		|| MaxStacks < 1 || MaxStacks > 10 || !FMath::IsFinite(Warmup) || Warmup < 0.0f
		|| !FMath::IsFinite(MemoryWindow) || MemoryWindow < 0.0f || MemoryWindow > 10.0f
		|| (ConsumeOnHit && (Action != EASModuleAction::StatBonus || Trigger == EASModuleTrigger::WhileCondition))
		|| (Warmup > 0.0f && Trigger != EASModuleTrigger::WhileCondition)
		|| (ScaleWithAllies && (Trigger != EASModuleTrigger::WhileCondition || Action != EASModuleAction::StatBonus))
		|| (MaxStacks > 1 && (Trigger == EASModuleTrigger::WhileCondition || (Action != EASModuleAction::StatBonus && Action != EASModuleAction::Barrier)))
		|| (Action == EASModuleAction::StatBonus && Stat == EASModuleStat::None)
		|| (Action != EASModuleAction::StatBonus && Stat != EASModuleStat::None)
		|| (Action == EASModuleAction::NextBasicAttackDamage && Trigger != EASModuleTrigger::DodgeEnd)
		|| (Action == EASModuleAction::ReduceEnemyDamage && Trigger != EASModuleTrigger::EnemyDamageTaken)
		|| (Trigger == EASModuleTrigger::WhileCondition && Action >= EASModuleAction::RestoreHealth
			&& Action <= EASModuleAction::RestoreStamina)
		|| (Trigger == EASModuleTrigger::WhileCondition && Action >= EASModuleAction::RestoreAllyHealth && Action <= EASModuleAction::RefundStamina)
		|| (Trigger == EASModuleTrigger::WhileCondition && Action == EASModuleAction::StatBonus
			&& (Stat == EASModuleStat::MaxHealth || Stat == EASModuleStat::MaxMana || Stat == EASModuleStat::MaxStamina)))
	{
		OutError = TEXT("Invalid module reaction. Continuous effects support combat stats or regeneration; resource maxima require event buffs.");
		return false;
	}
	return true;
}

FName FASModuleReaction::GetIdentity() const
{
	if (Trigger == EASModuleTrigger::WhileCondition && Condition == EASModuleCondition::Always && Action == EASModuleAction::StatBonus
		&& SecondaryCondition == EASModuleCondition::Always && !ScaleWithAllies && Warmup == 0.0f)
		return FName(StaticEnum<EASModuleStat>()->GetNameStringByValue(static_cast<int64>(Stat)));
	return FName(FString::Printf(TEXT("Reaction.%s.%s.%s.%s.%s.Stack%d.Consume%d.Aura%d.Warm%d"),
		*StaticEnum<EASModuleTrigger>()->GetNameStringByValue(static_cast<int64>(Trigger)),
		*StaticEnum<EASModuleCondition>()->GetNameStringByValue(static_cast<int64>(Condition)),
		*StaticEnum<EASModuleAction>()->GetNameStringByValue(static_cast<int64>(Action)),
		*StaticEnum<EASModuleStat>()->GetNameStringByValue(static_cast<int64>(Stat)),
		*StaticEnum<EASModuleCondition>()->GetNameStringByValue(static_cast<int64>(SecondaryCondition)),
		MaxStacks > 1 ? 1 : 0, ConsumeOnHit ? 1 : 0, ScaleWithAllies ? 1 : 0, Warmup > 0.0f ? 1 : 0));
}
