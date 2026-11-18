#include "Core/UI/ViewModels/ASTeamStatusViewModel.h"

#include "AbilitySystemComponent.h"
#include "Core/Framework/ASGameState.h"
#include "Core/Framework/ASPlayerState.h"
#include "GAS/ASAbilityTags.h"
#include "GAS/Attributes/ASHealthAttributeSet.h"

void UASTeamMemberViewModel::Refresh(AASPlayerState* InPlayerState)
{
	PlayerState = InPlayerState;
	const UAbilitySystemComponent* ASC = InPlayerState ? InPlayerState->GetAbilitySystemComponent() : nullptr;
	const bool bDead = ASC && ASC->HasMatchingGameplayTag(ASGameplayTags::State_Dead);
	const bool bDowned = ASC && ASC->HasMatchingGameplayTag(ASGameplayTags::State_Downed);
	const bool bReviving = bDowned && InPlayerState && InPlayerState->IsTeamBeingRevived();
	const float MaxHealth = ASC ? FMath::Max(0.0f, ASC->GetNumericAttribute(UASHealthAttributeSet::GetMaxHealthAttribute())) : 0.0f;
	const float Health = ASC ? FMath::Clamp(ASC->GetNumericAttribute(UASHealthAttributeSet::GetHealthAttribute()), 0.0f, MaxHealth) : 0.0f;
	const FText NewName = InPlayerState ? FText::FromString(InPlayerState->GetPlayerName()) : FText::GetEmpty();
	const FText NewHealth = FText::Format(NSLOCTEXT("TeamHUD", "Health", "{0} / {1}"),
		FText::AsNumber(FMath::RoundToInt(Health)), FText::AsNumber(FMath::RoundToInt(MaxHealth)));
	FText NewStatus = NSLOCTEXT("TeamHUD", "Alive", "생존");
	FLinearColor NewColor(0.4f, 0.9f, 0.55f);
	if (bDead)
	{
		NewStatus = NSLOCTEXT("TeamHUD", "Dead", "사망");
		NewColor = FLinearColor(1.0f, 0.35f, 0.35f);
	}
	else if (bDowned)
	{
		NewStatus = bReviving ? NSLOCTEXT("TeamHUD", "Reviving", "부활 중") : NSLOCTEXT("TeamHUD", "Downed", "다운");
		NewColor = FLinearColor(1.0f, 0.7f, 0.2f);
	}
	else if (!ASC || MaxHealth <= 0.0f)
	{
		NewStatus = NSLOCTEXT("TeamHUD", "Waiting", "준비 중");
		NewColor = FLinearColor(0.7f, 0.7f, 0.7f);
	}
	if (!PlayerNameText.EqualTo(NewName)) UE_MVVM_SET_PROPERTY_VALUE(PlayerNameText, NewName);
	if (!HealthText.EqualTo(NewHealth)) UE_MVVM_SET_PROPERTY_VALUE(HealthText, NewHealth);
	if (!StatusText.EqualTo(NewStatus)) UE_MVVM_SET_PROPERTY_VALUE(StatusText, NewStatus);
	UE_MVVM_SET_PROPERTY_VALUE(HealthPercent, MaxHealth > 0.0f ? Health / MaxHealth : 0.0f);
	UE_MVVM_SET_PROPERTY_VALUE(StatusColor, NewColor);
}

void UASTeamStatusViewModel::Refresh(const AASGameState* State, const AASPlayerState* LocalPlayerState)
{
	TArray<TObjectPtr<UASTeamMemberViewModel>> NewMembers;
	if (State && LocalPlayerState)
	{
		for (APlayerState* BaseState : State->PlayerArray)
		{
			AASPlayerState* MemberState = Cast<AASPlayerState>(BaseState);
			if (!IsValid(MemberState) || MemberState == LocalPlayerState || MemberState->IsInactive() || MemberState->IsOnlyASpectator()) continue;
			const auto* Existing = Members.FindByPredicate([MemberState](const UASTeamMemberViewModel* Member)
			{
				return Member && Member->GetPlayerState() == MemberState;
			});
			UASTeamMemberViewModel* Member = Existing ? Existing->Get() : NewObject<UASTeamMemberViewModel>(this);
			Member->Refresh(MemberState);
			NewMembers.Add(Member);
		}
	}
	if (Members != NewMembers) UE_MVVM_SET_PROPERTY_VALUE(Members, NewMembers);
}
