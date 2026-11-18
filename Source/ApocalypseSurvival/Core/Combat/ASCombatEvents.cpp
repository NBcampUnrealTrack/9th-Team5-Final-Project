#include "Core/Combat/ASCombatEvents.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "GameFramework/Controller.h"
#include "GameFramework/PlayerState.h"
#include "Relics/ASRelicComponent.h"

namespace ASCombatEvents
{
UE_DEFINE_GAMEPLAY_TAG(EnemyKilled, "GameplayEvent.EnemyKilled");

void ReportEnemyKilled(AController* Killer)
{
	if (!IsValid(Killer) || !Killer->HasAuthority() || !Killer->IsPlayerController()) return;
	UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Killer->PlayerState);
	if (!ASC) return;
	FGameplayEventData Payload;
	Payload.EventTag = EnemyKilled;
	Payload.Instigator = ASC->GetAvatarActor();
	Payload.EventMagnitude = 1.0f;
	ASC->HandleGameplayEvent(EnemyKilled, &Payload);

	// [5·6·10번 유물] Actor 몬스터(AASMonsterCharacter)와 Mass 몬스터(DeathProcessor) 모두 여기를 지난다.
	if (UASRelicComponent* Relics = UASRelicComponent::FindRelicComponent(Killer))
	{
		Relics->OnRelicEvent_EnemyKilled();
	}
}
}
