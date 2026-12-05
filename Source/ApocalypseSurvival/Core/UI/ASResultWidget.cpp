#include "Core/UI/ASResultWidget.h"
#include "Core/UI/ASRunModuleRewardWidget.h"
#include "Core/Rewards/ASRunResultComponent.h"
#include "Core/Rewards/ASRunRewardComponent.h"
#include "Core/Settings/ASFrontendSettings.h"
#include "Core/Framework/ASGameMode.h"
#include "Components/Button.h"
#include "Components/TextBlock.h"
#include "Components/PanelWidget.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Kismet/GameplayStatics.h"

void UASResultWidget::NativeConstruct()
{
 Super::NativeConstruct();
 const auto* Player = GetOwningPlayer();
 ResultSource = Player && Player->PlayerState ? Player->PlayerState->FindComponentByClass<UASRunResultComponent>() : nullptr;
 RewardSource = GetWorld()->GetGameState() ? GetWorld()->GetGameState()->FindComponentByClass<UASRunRewardComponent>() : nullptr;
 if (ResultSource.IsValid()) ResultSource->OnResultChanged.AddUniqueDynamic(this, &ThisClass::RefreshResult);
 if (RewardSource.IsValid()) RewardSource->OnReturnReadinessChanged.AddUniqueDynamic(this, &ThisClass::RefreshResult);
 if (MainMenuButton)
 {
  MainMenuButton->OnClicked.Clear();
  MainMenuButton->OnClicked.AddUniqueDynamic(this, &ThisClass::ReturnToLobby);
 }
 if (RetrySaveButton) RetrySaveButton->OnClicked.AddUniqueDynamic(this, &ThisClass::RetrySave);
 RenderedModules.Reset();
 RefreshResult();
}

void UASResultWidget::NativeDestruct()
{
 if (ResultSource.IsValid()) ResultSource->OnResultChanged.RemoveDynamic(this, &ThisClass::RefreshResult);
 if (RewardSource.IsValid()) RewardSource->OnReturnReadinessChanged.RemoveDynamic(this, &ThisClass::RefreshResult);
 if (MainMenuButton) MainMenuButton->OnClicked.RemoveDynamic(this, &ThisClass::ReturnToLobby);
 if (RetrySaveButton) RetrySaveButton->OnClicked.RemoveDynamic(this, &ThisClass::RetrySave);
 Super::NativeDestruct();
}

void UASResultWidget::RefreshResult()
{
 const FASRunResult Result = ResultSource.IsValid() ? ResultSource->GetResult() : FASRunResult();
 const bool bHasResult = Result.RunId.IsValid();
 if (ResultTitleText) ResultTitleText->SetText(bHasResult ? (Result.bVictory ? NSLOCTEXT("RunResult", "Victory", "귀환 성공") : NSLOCTEXT("RunResult", "Defeat", "원정 실패")) : NSLOCTEXT("RunResult", "Awaiting", "결과 확인 중..."));
 const int32 Seconds = FMath::Max(0, FMath::FloorToInt(Result.PlayTimeSeconds));
 if (PlayTimeText) PlayTimeText->SetText(FText::FromString(FString::Printf(TEXT("%02d:%02d:%02d"), Seconds/3600, (Seconds/60)%60, Seconds%60)));
 if (TeamScoreText) TeamScoreText->SetText(FText::AsNumber(Result.TeamScore));
 const bool bSaved = ResultSource.IsValid() && ResultSource->AreRewardsSaved();
 const FString SaveError = ResultSource.IsValid() ? ResultSource->GetSaveError() : FString();
 if (RewardStatusText)
 {
  FText Status = NSLOCTEXT("RunResult", "Saving", "개인 보상을 저장하는 중...");
  if (!bHasResult) Status = NSLOCTEXT("RunResult", "AwaitingRewards", "서버의 결과를 기다리는 중...");
  else if (!SaveError.IsEmpty()) Status = FText::FromString(SaveError);
  else if (bSaved) Status = Result.Modules.IsEmpty()
   ? NSLOCTEXT("RunResult", "NoModulesEarned", "이번 원정에서 획득한 모듈이 없습니다.")
   : FText::Format(NSLOCTEXT("RunResult", "Saved", "모듈 {0}개를 개인 보관함에 저장했습니다."), FText::AsNumber(Result.Modules.Num()));
  RewardStatusText->SetText(Status);
 }
 if (RetrySaveButton) RetrySaveButton->SetVisibility(bHasResult && !bSaved && Result.RewardError.IsEmpty() ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
 TArray<FGuid> Ids;
 for (const auto& Module : Result.Modules) Ids.Add(Module.InstanceId);
 if (RewardListPanel && Ids != RenderedModules)
 {
  const auto Class = GetDefault<UASFrontendSettings>()->ResultModuleEntryClass.LoadSynchronous();
  if (Class)
  {
   RewardListPanel->ClearChildren();
   for (const auto& Module : Result.Modules)
    if (auto* Entry = CreateWidget<UASRunModuleRewardWidget>(GetOwningPlayer(), Class)) { Entry->SetReward(Module); RewardListPanel->AddChild(Entry); }
   RenderedModules = MoveTemp(Ids);
  }
 }
 const auto* Player = GetOwningPlayer();
 const bool bHost = Player && Player->HasAuthority() && Player->IsLocalController();
 const bool bReady = RewardSource.IsValid() && RewardSource->CanReturnToLobby();
 if (MainMenuButton)
 {
  MainMenuButton->SetIsEnabled(bHost && bReady);
  if (auto* Label = Cast<UTextBlock>(MainMenuButton->GetContent())) Label->SetText(!bHost
   ? NSLOCTEXT("RunResult", "HostReturn", "방장의 개인 로비 복귀를 기다리는 중")
   : bReady ? NSLOCTEXT("RunResult", "Return", "개인 로비로 돌아가기") : NSLOCTEXT("RunResult", "WaitForSaves", "팀원의 보상 저장을 기다리는 중"));
 }
}
void UASResultWidget::RetrySave() { if (ResultSource.IsValid()) ResultSource->RetrySaveRewards(); }
void UASResultWidget::ReturnToLobby()
{
 APlayerController* Player = GetOwningPlayer();
 AASGameMode* Mode = GetWorld() ? GetWorld()->GetAuthGameMode<AASGameMode>() : nullptr;
 if (!Mode || !Player || !Player->IsLocalController() || !Player->HasAuthority()) return;
 UGameplayStatics::SetGamePaused(this, false);
 if (Mode->ReturnToLobby() && MainMenuButton) MainMenuButton->SetIsEnabled(false);
}
