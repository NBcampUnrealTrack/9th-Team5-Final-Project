#include "Core/UI/ViewModels/ASRunResultViewModel.h"

#include "Core/Framework/ASGameMode.h"
#include "Core/Rewards/ASRunResultComponent.h"
#include "Core/Rewards/ASRunRewardComponent.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Kismet/GameplayStatics.h"

void UASRunResultViewModel::Initialize(APlayerController* InPlayer, const FText& InDefaultSubtitle, float InWipeIntroSeconds, float InWipeFadeSeconds)
{
	Player = InPlayer;
	DefaultSubtitle = InDefaultSubtitle;
	WipeIntroSeconds = InWipeIntroSeconds;
	WipeFadeSeconds = FMath::Clamp(InWipeFadeSeconds, 0.0f, WipeIntroSeconds);
	const AGameStateBase* GameState = InPlayer ? InPlayer->GetWorld()->GetGameState() : nullptr;
	ResultSource = InPlayer && InPlayer->PlayerState ? InPlayer->PlayerState->FindComponentByClass<UASRunResultComponent>() : nullptr;
	RewardSource = GameState ? GameState->FindComponentByClass<UASRunRewardComponent>() : nullptr;
	if (ResultSource.IsValid()) ResultSource->OnResultChanged.AddUniqueDynamic(this, &ThisClass::Refresh);
	if (RewardSource.IsValid()) RewardSource->OnReturnReadinessChanged.AddUniqueDynamic(this, &ThisClass::Refresh);

	Refresh();
}

void UASRunResultViewModel::Shutdown()
{
	if (WipeIntroTicker.IsValid()) FTSTicker::RemoveTicker(WipeIntroTicker);
	WipeIntroTicker.Reset();
	if (ResultSource.IsValid()) ResultSource->OnResultChanged.RemoveDynamic(this, &ThisClass::Refresh);
	if (RewardSource.IsValid()) RewardSource->OnReturnReadinessChanged.RemoveDynamic(this, &ThisClass::Refresh);
}

bool UASRunResultViewModel::TickWipeIntro(float DeltaSeconds)
{
	WipeElapsed += DeltaSeconds;
	if (WipeElapsed >= WipeIntroSeconds)
	{
		WipeIntroTicker.Reset();
		Presentation.bShowingWipeIntro = false;
		Refresh();
		return false;
	}
	if (WipeFadeSeconds > 0.0f)
	{
		UE_MVVM_SET_PROPERTY_VALUE(WipeIntroOpacity, FMath::Clamp(WipeElapsed / WipeFadeSeconds, 0.0f, 1.0f));
	}
	return true;
}

FText UASRunResultViewModel::GetFailureMessage(EASRunFailureReason Reason)
{
	switch (Reason)
	{
	case EASRunFailureReason::BossTimeout:
		return NSLOCTEXT("RunResult", "BossTimeout", "보스 처치에 실패하였습니다.");
	case EASRunFailureReason::PartyWipe:
		return NSLOCTEXT("RunResult", "PartyWipe", "모든 유저가 사망하였습니다.");
	case EASRunFailureReason::DeathLimit:
		return NSLOCTEXT("RunResult", "DeathLimit", "허용 사망 횟수를 초과하였습니다.");
	default:
		return FText::GetEmpty();
	}
}

void UASRunResultViewModel::Refresh()
{
	const FASRunResult Result = ResultSource.IsValid() ? ResultSource->GetResult() : FASRunResult();
	const bool bHasResult = Result.RunId.IsValid();
	const bool bPartyWipe = bHasResult && !Result.bVictory && Result.FailureReason == EASRunFailureReason::PartyWipe;
	if (bPartyWipe && WipeIntroSeconds > 0.0f && WipeIntroRunId != Result.RunId)
	{
		WipeIntroRunId = Result.RunId;
		WipeElapsed = 0.0f;
		Presentation.bShowingWipeIntro = true;
		WipeIntroOpacity = WipeFadeSeconds > 0.0f ? 0.0f : 1.0f;
		if (!WipeIntroTicker.IsValid())
		{
			WipeIntroTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &ThisClass::TickWipeIntro));
		}
	}
	Presentation.bHasResult = bHasResult;
	const bool bSaved = ResultSource.IsValid() && ResultSource->AreRewardsSaved();
	const FString SaveError = ResultSource.IsValid() ? ResultSource->GetSaveError() : FString();
	Presentation.Title = !bHasResult ? NSLOCTEXT("RunResult", "Awaiting", "결과 확인 중...")
		: Result.bVictory ? NSLOCTEXT("RunResult", "Victory", "귀환 성공") : NSLOCTEXT("RunResult", "Defeat", "원정 실패");
	const FText Failure = bHasResult && !Result.bVictory ? GetFailureMessage(Result.FailureReason) : FText::GetEmpty();
	Presentation.Subtitle = Failure.IsEmpty() ? DefaultSubtitle : Failure;
	Presentation.bHideDownedStatus = bPartyWipe && !Presentation.bShowingWipeIntro;
	const int32 Seconds = FMath::Max(0, FMath::FloorToInt(Result.PlayTimeSeconds));
	Presentation.PlayTime = FText::FromString(FString::Printf(TEXT("%02d:%02d:%02d"), Seconds / 3600, (Seconds / 60) % 60, Seconds % 60));
	Presentation.TeamScore = FText::AsNumber(Result.TeamScore);
	Presentation.Modules = Result.Modules;

	Presentation.RewardStatus = NSLOCTEXT("RunResult", "Saving", "개인 보상을 저장하는 중...");
	if (!bHasResult) Presentation.RewardStatus = NSLOCTEXT("RunResult", "AwaitingRewards", "서버의 결과를 기다리는 중...");
	else if (!SaveError.IsEmpty()) Presentation.RewardStatus = FText::FromString(SaveError);
	else if (bSaved) Presentation.RewardStatus = Result.Modules.IsEmpty()
		? NSLOCTEXT("RunResult", "NoModulesEarned", "이번 원정에서 획득한 모듈이 없습니다.")
		: FText::Format(NSLOCTEXT("RunResult", "Saved", "모듈 {0}개를 개인 보관함에 저장했습니다."), FText::AsNumber(Result.Modules.Num()));
	Presentation.bCanRetrySave = bHasResult && !bSaved && Result.RewardError.IsEmpty();

	const bool bHost = Player.IsValid() && Player->HasAuthority() && Player->IsLocalController();
	const bool bReady = RewardSource.IsValid() && RewardSource->CanReturnToLobby();
	Presentation.bCanReturn = bHost && bReady;
	Presentation.ReturnLabel = !bHost ? NSLOCTEXT("RunResult", "HostReturn", "방장의 개인 로비 복귀를 기다리는 중")
		: bReady ? NSLOCTEXT("RunResult", "Return", "개인 로비로 돌아가기") : NSLOCTEXT("RunResult", "WaitForSaves", "팀원의 보상 저장을 기다리는 중");
	UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(Presentation);
}

void UASRunResultViewModel::RetrySave()
{
	if (!Presentation.bShowingWipeIntro && Presentation.bCanRetrySave && ResultSource.IsValid())
	{
		ResultSource->RetrySaveRewards();
	}
}

void UASRunResultViewModel::ReturnToLobby()
{
	if (Presentation.bShowingWipeIntro || !Presentation.bCanReturn || !Player.IsValid()) return;
	AASGameMode* Mode = Player->GetWorld()->GetAuthGameMode<AASGameMode>();
	if (!Mode) return;
	UGameplayStatics::SetGamePaused(Player.Get(), false);
	if (Mode->ReturnToLobby())
	{
		Presentation.bCanReturn = false;
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(Presentation);
	}
}
