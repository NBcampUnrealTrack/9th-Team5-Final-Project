#include "Core/UI/ViewModels/ASLoadingScreenViewModel.h"

#include "Core/Loading/ASLoadingFlowSubsystem.h"

#define LOCTEXT_NAMESPACE "ASLoadingScreen"

namespace
{
	FText GetStageText(EASLoadingMemberStage Stage)
	{
		switch (Stage)
		{
		case EASLoadingMemberStage::ReadingMap: return LOCTEXT("ReadingMap", "맵 데이터 불러오는 중");
		case EASLoadingMemberStage::PreparingAssets: return LOCTEXT("PreparingAssets", "게임 리소스 준비 중");
		case EASLoadingMemberStage::PreparingRendering: return LOCTEXT("PreparingRendering", "렌더링 준비 중");
		case EASLoadingMemberStage::Finishing: return LOCTEXT("Finishing", "이동 준비 마무리 중");
		case EASLoadingMemberStage::Boarding: return LOCTEXT("Boarding", "탑승 연출 진행 중");
		case EASLoadingMemberStage::Ready: return LOCTEXT("Ready", "이동 준비 완료");
		case EASLoadingMemberStage::Traveling: return LOCTEXT("Traveling", "맵으로 이동 중");
		case EASLoadingMemberStage::Arrived: return LOCTEXT("Arrived", "목적지 도착");
		default: return LOCTEXT("Entering", "로딩 맵 입장 중");
		}
	}
}

bool FASLoadingMemberPresentation::operator==(const FASLoadingMemberPresentation& Other) const
{
	return Name.EqualTo(Other.Name) && Progress == Other.Progress;
}

bool FASLoadingScreenPresentation::operator==(const FASLoadingScreenPresentation& Other) const
{
	return Title.EqualTo(Other.Title) && Detail.EqualTo(Other.Detail) && Members == Other.Members
		&& bFailed == Other.bFailed && bCanCancel == Other.bCanCancel;
}

void UASLoadingScreenViewModel::SetActions(const FSimpleDelegate& InCancel, const FSimpleDelegate& InReturnToMenu)
{
	OnCancel = InCancel;
	OnReturnToMenu = InReturnToMenu;
}

void UASLoadingScreenViewModel::Update(const FASLoadingStatus& Status, EASLoadingMemberStage LocalStage,
	TConstArrayView<FASLoadingMember> Party)
{
	FASLoadingScreenPresentation Next;
	Next.bFailed = Status.Phase == EASLoadingPhase::Failed;
	Next.bCanCancel = !Next.bFailed && OnCancel.IsBound();
	switch (Status.Phase)
	{
	case EASLoadingPhase::Failed:
		Next.Title = LOCTEXT("Failed", "로딩 실패");
		Next.Detail = Status.Message;
		break;
	case EASLoadingPhase::Traveling:
		Next.Title = GetStageText(EASLoadingMemberStage::Traveling);
		break;
	case EASLoadingPhase::WaitingForPlayers:
		if (Status.bInLoadingLevel)
			Next.Title = Party.ContainsByPredicate([](const FASLoadingMember& Member) { return Member.Stage != EASLoadingMemberStage::Ready; })
				? LOCTEXT("WaitingForParty", "파티원 준비 대기 중")
				: LOCTEXT("WaitingForTravel", "맵 이동 대기 중");
		else if (Party.ContainsByPredicate([](const FASLoadingMember& Member) { return Member.Stage != EASLoadingMemberStage::Arrived; }))
			Next.Title = LOCTEXT("WaitingForArrival", "파티원 도착 대기 중");
		else
			Next.Title = LOCTEXT("WaitingForMatch", "매치 시작 대기 중");
		break;
	case EASLoadingPhase::Preparing:
		if (!Status.bInLoadingLevel)
		{
			Next.Title = Status.Title;
			Next.Detail = Status.Message;
		}
		else
		{
			Next.Title = LocalStage == EASLoadingMemberStage::Entering
				? LOCTEXT("StartingPreparation", "게임 준비 시작 중")
				: GetStageText(LocalStage);
			if (LocalStage == EASLoadingMemberStage::PreparingAssets) Next.Detail = Status.Message;
			else if (LocalStage == EASLoadingMemberStage::PreparingRendering)
				Next.Detail = FText::Format(LOCTEXT("PendingPSOs", "남은 셰이더 파이프라인 {0}개"), FText::AsNumber(Status.PendingPSOs));
		}
		break;
	default:
		Next.Title = LOCTEXT("Connecting", "접속 중");
		break;
	}
	for (const FASLoadingMember& Member : Party)
	{
		const float Progress = Member.Stage >= EASLoadingMemberStage::Ready
			? 1.0f : FMath::Min(Member.Progress, FASLoadingMember::ArrivedProgress) / static_cast<float>(FASLoadingMember::ArrivedProgress);
		Next.Members.Add({
			Member.PlayerName.IsEmpty() ? LOCTEXT("Player", "플레이어") : FText::AsCultureInvariant(Member.PlayerName),
			Progress
		});
	}
	UE_MVVM_SET_PROPERTY_VALUE(Presentation, MoveTemp(Next));
}

void UASLoadingScreenViewModel::Cancel()
{
	if (Presentation.bCanCancel)
	{
		const FSimpleDelegate Action = OnCancel;
		Action.ExecuteIfBound();
	}
}

void UASLoadingScreenViewModel::ReturnToMenu()
{
	if (Presentation.bFailed)
	{
		const FSimpleDelegate Action = OnReturnToMenu;
		Action.ExecuteIfBound();
	}
}

#undef LOCTEXT_NAMESPACE
