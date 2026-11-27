#include "Core/UI/ViewModels/ASStatusEffectListViewModel.h"

#include "AbilitySystemComponent.h"
#include "GameplayEffect.h"
#include "GameplayTagsManager.h"

bool FASStatusEffectIconRow::operator==(const FASStatusEffectIconRow& Other) const
{
	return EffectTag == Other.EffectTag
		&& DisplayName.IdenticalTo(Other.DisplayName)
		&& Icon == Other.Icon
		&& Category == Other.Category
		&& SortOrder == Other.SortOrder;
}

void UASStatusEffectListViewModel::Bind(UAbilitySystemComponent* InAbilitySystem, const UDataTable* IconTable)
{
	DisconnectSource();

	if (!IsValid(IconTable) || IconTable->GetRowStruct() != FASStatusEffectIconRow::StaticStruct())
	{
		RefreshActiveEffects();
		return;
	}

	AbilitySystem = InAbilitySystem;
	TArray<FName> RowNames = IconTable->GetRowNames();
	RowNames.Sort(FNameLexicalLess());

	const UGameplayTagsManager& TagsManager = UGameplayTagsManager::Get();
	TSet<FGameplayTag> ObservedTags;
	for (const FName RowName : RowNames)
	{
		const FASStatusEffectIconRow* Row = IconTable->FindRow<FASStatusEffectIconRow>(RowName, TEXT("Status Effect Icons"), false);
		if (!Row || Row->Icon.IsNull() || !Row->EffectTag.IsValid())
		{
			continue;
		}

		const FGameplayTag Tag = TagsManager.RequestGameplayTag(Row->EffectTag.GetTagName(), false);
		if (!Tag.IsValid() || ObservedTags.Contains(Tag))
		{
			continue;
		}
		ObservedTags.Add(Tag);
		FObservedEffect& Effect = ObservedEffects.AddDefaulted_GetRef();
		Effect.Definition = *Row;
		Effect.Definition.EffectTag = Tag;

		if (UAbilitySystemComponent* ASC = AbilitySystem.Get())
		{
			// GAS sends this event when an existing effect's stack changes, even if its tag count stays the same.
			Effect.EventHandle = ASC->RegisterGameplayTagEvent(Tag, EGameplayTagEventType::AnyCountChange)
				.AddUObject(this, &ThisClass::HandleTagChanged);
		}
	}

	ObservedEffects.Sort([](const FObservedEffect& Left, const FObservedEffect& Right)
	{
		if (Left.Definition.SortOrder != Right.Definition.SortOrder)
		{
			return Left.Definition.SortOrder < Right.Definition.SortOrder;
		}
		return Left.Definition.EffectTag.GetTagName().LexicalLess(Right.Definition.EffectTag.GetTagName());
	});
	RefreshActiveEffects();
}

void UASStatusEffectListViewModel::SetReplicatedStacks(TConstArrayView<FASStatusEffectStack> Stacks)
{
	TMap<FGameplayTag, int32> StackCounts;
	StackCounts.Reserve(Stacks.Num());
	for (const FASStatusEffectStack& Stack : Stacks)
	{
		StackCounts.Add(Stack.EffectTag, Stack.StackCount);
	}
	ApplyStackCounts(StackCounts);
}

void UASStatusEffectListViewModel::Unbind()
{
	DisconnectSource();
	RefreshActiveEffects();
}

void UASStatusEffectListViewModel::BeginDestroy()
{
	DisconnectSource();
	Super::BeginDestroy();
}

void UASStatusEffectListViewModel::DisconnectSource()
{
	if (UAbilitySystemComponent* ASC = AbilitySystem.Get())
	{
		for (const FObservedEffect& Effect : ObservedEffects)
		{
			ASC->UnregisterGameplayTagEvent(Effect.EventHandle, Effect.Definition.EffectTag, EGameplayTagEventType::AnyCountChange);
		}
	}
	AbilitySystem.Reset();
	ObservedEffects.Reset();
}

void UASStatusEffectListViewModel::HandleTagChanged(FGameplayTag, int32)
{
	RefreshActiveEffects();
}

void UASStatusEffectListViewModel::RefreshActiveEffects()
{
	TMap<FGameplayTag, int32> StackCounts;
	if (const UAbilitySystemComponent* ASC = AbilitySystem.Get(); ASC && !ObservedEffects.IsEmpty())
	{
		const FGameplayTagContainer& OwnedTags = ASC->GetOwnedGameplayTags();
		for (const FObservedEffect& Effect : ObservedEffects)
		{
			const FGameplayTag Tag = Effect.Definition.EffectTag;
			if (OwnedTags.HasTagExact(Tag))
			{
				StackCounts.Add(Tag, 0);
			}
		}
		if (StackCounts.IsEmpty())
		{
			ApplyStackCounts(StackCounts);
			return;
		}

		for (const FActiveGameplayEffect& Effect : &ASC->GetActiveGameplayEffects())
		{
			if (Effect.bIsInhibited || Effect.IsPendingRemove || !Effect.Spec.Def)
			{
				continue;
			}
			FGameplayTagContainer GrantedTags;
			Effect.Spec.GetAllGrantedTags(GrantedTags);
			for (const FGameplayTag Tag : GrantedTags)
			{
				if (int32* StackCount = StackCounts.Find(Tag))
				{
					*StackCount += Effect.Spec.GetStackCount();
				}
			}
		}
		for (TPair<FGameplayTag, int32>& Stack : StackCounts)
		{
			// A registered tag can also come from an ability or a loose tag without a stack count.
			Stack.Value = FMath::Max(1, Stack.Value);
		}
	}
	ApplyStackCounts(StackCounts);
}

void UASStatusEffectListViewModel::ApplyStackCounts(const TMap<FGameplayTag, int32>& StackCounts)
{
	TArray<FASActiveStatusEffect> NewEffects;
	NewEffects.Reserve(FMath::Min(ObservedEffects.Num(), StackCounts.Num()));
	for (const FObservedEffect& Effect : ObservedEffects)
	{
		if (const int32 StackCount = StackCounts.FindRef(Effect.Definition.EffectTag); StackCount > 0)
		{
			FASActiveStatusEffect& ActiveEffect = NewEffects.AddDefaulted_GetRef();
			ActiveEffect.Definition = Effect.Definition;
			ActiveEffect.StackCount = StackCount;
		}
	}
	UE_MVVM_SET_PROPERTY_VALUE(ActiveEffects, NewEffects);
}
