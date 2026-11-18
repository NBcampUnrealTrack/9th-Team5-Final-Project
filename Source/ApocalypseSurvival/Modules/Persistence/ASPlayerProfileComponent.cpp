#include "Modules/Persistence/ASPlayerProfileComponent.h"

#include "GameFramework/PlayerState.h"
#include "GameFramework/PlayerController.h"
#include "Modules/Data/ASModuleSettings.h"
#include "Modules/ASModuleComponent.h"
#include "Core/Framework/ASLobbyGameState.h"
#include "Core/Framework/ASLobbyPlayerController.h"
#include "Core/Framework/ASGameState.h"
#include "Engine/World.h"
#include "Modules/Persistence/ASModuleCollectionSubsystem.h"
#include "Net/UnrealNetwork.h"
#include "Quests/ASQuestComponent.h"
#include "TimerManager.h"

UASPlayerProfileComponent::UASPlayerProfileComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

void UASPlayerProfileComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION(UASPlayerProfileComponent, bProfileInitialized, COND_OwnerOnly);
}

UASQuestComponent* UASPlayerProfileComponent::GetQuests() const
{
	return GetOwner() ? GetOwner()->FindComponentByClass<UASQuestComponent>() : nullptr;
}

void UASPlayerProfileComponent::BeginPlay()
{
	Super::BeginPlay();
	if (GetOwner()->HasAuthority())
	{
		GetWorld()->GameStateSetEvent.AddUObject(this, &ThisClass::BindQuestSavePhase);
		BindQuestSavePhase(GetWorld()->GetGameState());
		if (UASQuestComponent* Quests = GetQuests())
		{
			Quests->OnQuestsChanged.AddDynamic(this, &ThisClass::HandleQuestsChanged);
		}
		// The owning controller/connection may not yet be available at PlayerState BeginPlay.
		GetWorld()->GetTimerManager().SetTimer(LoadRetryTimer, this, &ThisClass::TryLoadOwnerProfile, 0.5f, true);
		TryLoadOwnerProfile();
	}
}

void UASPlayerProfileComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	FlushQuestProgress();
	GetWorld()->GetTimerManager().ClearTimer(QuestSaveTimer);
	GetWorld()->GetTimerManager().ClearTimer(ModuleAckTimer);
	GetWorld()->GameStateSetEvent.RemoveAll(this);
	if (SavePhaseState.IsValid()) SavePhaseState->OnPhaseChanged.RemoveDynamic(this, &ThisClass::HandleQuestSavePhase);
	GetWorld()->GetTimerManager().ClearTimer(LoadRetryTimer);
	if (UASQuestComponent* Quests = GetQuests())
	{
		Quests->OnQuestsChanged.RemoveDynamic(this, &ThisClass::HandleQuestsChanged);
	}
	if (LocalCollection.IsValid())
	{
		LocalCollection->OnCollectionChanged.RemoveDynamic(this, &ThisClass::HandleLocalModulesChanged);
	}
	Super::EndPlay(EndPlayReason);
}

void UASPlayerProfileComponent::BindQuestSavePhase(AGameStateBase* State)
{
	if (SavePhaseState.IsValid()) SavePhaseState->OnPhaseChanged.RemoveDynamic(this, &ThisClass::HandleQuestSavePhase);
	SavePhaseState = Cast<AASGameState>(State);
	if (SavePhaseState.IsValid()) SavePhaseState->OnPhaseChanged.AddUniqueDynamic(this, &ThisClass::HandleQuestSavePhase);
}

void UASPlayerProfileComponent::HandleQuestSavePhase(EGamePhase Phase)
{
	FlushQuestProgress();
}

void UASPlayerProfileComponent::TryLoadOwnerProfile()
{
	if (bProfileInitialized || bInitializationFailed)
	{
		GetWorld()->GetTimerManager().ClearTimer(LoadRetryTimer);
		return;
	}
	const APlayerState* PlayerState = Cast<APlayerState>(GetOwner());
	const APlayerController* Controller = PlayerState ? PlayerState->GetPlayerController() : nullptr;
	if (Controller && (Controller->IsLocalController() || Controller->GetNetConnection()))
	{
		ClientLoadLocalProfile();
	}
}

void UASPlayerProfileComponent::ClientLoadLocalProfile_Implementation()
{
	if (bLocalProfileSubmitted) return;
	const APlayerState* PlayerState = Cast<APlayerState>(GetOwner());
	const APlayerController* Controller = PlayerState ? PlayerState->GetPlayerController() : nullptr;
	UASModuleCollectionSubsystem* Collection = UASModuleCollectionSubsystem::Get(Controller);
	if (!Collection) return; // A later server retry handles local-player setup still in progress.
	FString Error;
	if (!Collection->IsProfileLoaded() && !Collection->LoadProfile(Error))
	{
		ReportLocalProfileError(Error);
		ServerReportLoadFailure(Error);
		return;
	}
	LocalCollection = Collection;
	Collection->OnCollectionChanged.AddUniqueDynamic(this, &ThisClass::HandleLocalModulesChanged);
	bLocalProfileSubmitted = true;
	ServerRestoreLocalProfile(Collection->GetSavedQuestProgress(), Collection->GetUnlockedModuleIds());
	SubmitLocalLobbyModules();
}

bool UASPlayerProfileComponent::ResolveUnlockedModules(const TArray<FName>& Ids, TArray<FName>& OutIds, FString& OutError) const
{
	OutError.Reset();
	OutIds.Reset();
	if (Ids.Num() > 4096)
	{
		OutError = TEXT("The personal module unlock list exceeds 4096 entries.");
		return false;
	}
	const UASModuleSettings* Settings = GetDefault<UASModuleSettings>();
	for (FName Id : Ids)
	{
		FString LookupError;
		// Known retired IDs resolve to the canonical drop; unconfigured IDs remain only in the save.
		if (!Id.IsNone() && Settings->FindModule(Id, LookupError)) OutIds.AddUnique(Settings->ResolveModuleId(Id));
	}
	return true;
}

void UASPlayerProfileComponent::ServerRestoreLocalProfile_Implementation(
	const FASQuestSaveData& Quests, const TArray<FName>& UnlockedModules)
{
	if (bProfileInitialized || bInitializationFailed) return;
	FString Error;
	if (!InitializeProfile(Quests, UnlockedModules, Error)) FailInitialization(Error);
}

bool UASPlayerProfileComponent::InitializeProfile(const FASQuestSaveData& Quests,
	const TArray<FName>& UnlockedModules, FString& OutError)
{
	OutError.Reset();
	if (!GetOwner() || !GetOwner()->HasAuthority() || bProfileInitialized || bInitializationFailed)
	{
		OutError = TEXT("Only an uninitialized server PlayerState can import a personal profile.");
		return false;
	}
	TArray<FName> ResolvedUnlocked;
	UASQuestComponent* QuestComponent = GetQuests();
	if (!QuestComponent || !ResolveUnlockedModules(UnlockedModules, ResolvedUnlocked, OutError)
		|| !QuestComponent->RestoreSaveData(Quests, OutError))
	{
		if (OutError.IsEmpty()) OutError = TEXT("PlayerState has no quest component.");
		return false;
	}
	PersonalUnlockedModuleIds = MoveTemp(ResolvedUnlocked);
	bProfileInitialized = true;
	GetWorld()->GetTimerManager().ClearTimer(LoadRetryTimer);
	GetOwner()->ForceNetUpdate();
	OnProfileChanged.Broadcast();
	// Persist newly introduced starting quests and any objective-definition migrations as well.
	HandleQuestsChanged();
	return true;
}

void UASPlayerProfileComponent::ServerUpdateUnlockedModules_Implementation(const TArray<FName>& UnlockedModules)
{
	if (!bProfileInitialized) return;
	FString Error;
	TArray<FName> Resolved;
	if (ResolveUnlockedModules(UnlockedModules, Resolved, Error))
	{
		PersonalUnlockedModuleIds = MoveTemp(Resolved);
	}
}

TArray<FName> UASPlayerProfileComponent::GetPersonalDropModuleIds() const
{
	TArray<FName> Result;
	if (!GetOwner() || !GetOwner()->HasAuthority() || !bProfileInitialized) return Result;
	// The server validates this cache at profile import and whenever personal unlocks change.
	return PersonalUnlockedModuleIds;
}

void UASPlayerProfileComponent::HandleLocalModulesChanged()
{
	if (bLocalProfileSubmitted && LocalCollection.IsValid() && !bReconcilingLoadout)
	{
		ServerUpdateUnlockedModules(LocalCollection->GetUnlockedModuleIds());
		SubmitLocalLobbyModules();
	}
}

void UASPlayerProfileComponent::SubmitLocalLobbyModules()
{
	const AASLobbyGameState* Lobby = GetWorld() ? GetWorld()->GetGameState<AASLobbyGameState>() : nullptr;
	const APlayerState* State = Cast<APlayerState>(GetOwner());
	const APlayerController* Player = State ? State->GetPlayerController() : nullptr;
	// The lobby controller can arrive before the replicated lobby state on a joining client.
	if (LocalCollection.IsValid() && Player && Player->IsA<AASLobbyPlayerController>()
		&& (!Lobby || (Lobby->LobbyPhase == EASLobbyPhase::Waiting && !Lobby->bGameStarting)))
	{
		LatestModuleRequestId = LatestModuleRequestId == MAX_int32 ? 1 : LatestModuleRequestId + 1;
		ModuleSyncState = EASModuleLoadoutSyncState::Pending;
		ModuleSyncMessage = NSLOCTEXT("Modules", "ApplyingLoadout", "저장 완료 · 서버에 장착 적용 중...");
		GetWorld()->GetTimerManager().SetTimer(ModuleAckTimer, FTimerDelegate::CreateWeakLambda(this, [this]()
		{
			ModuleSyncState = EASModuleLoadoutSyncState::Failed;
			ModuleSyncMessage = NSLOCTEXT("Modules", "ApplyTimeout", "서버 장착 응답을 받지 못했습니다. 연결을 확인한 뒤 다시 장착해 주세요.");
			OnProfileChanged.Broadcast();
		}), 8.0f, false);
		OnProfileChanged.Broadcast();
		ServerSubmitLobbyLoadout(LatestModuleRequestId, LocalCollection->GetUnlockedModuleIds(), LocalCollection->GetEquippedModules());
	}
}

void UASPlayerProfileComponent::ServerUpdateLobbyModules_Implementation(const TArray<FASModuleInstanceData>& Equipped)
{
	// Keep the previous reflected entry point compatible; all requests share one validation path.
	ApplyLobbyLoadoutRequest(0, PersonalUnlockedModuleIds, Equipped);
}

void UASPlayerProfileComponent::ServerSubmitLobbyLoadout_Implementation(int32 RequestId,
	const TArray<FName>& Unlocked, const TArray<FASModuleInstanceData>& Equipped)
{
	ApplyLobbyLoadoutRequest(RequestId, Unlocked, Equipped);
}

void UASPlayerProfileComponent::ApplyLobbyLoadoutRequest(int32 RequestId,
	const TArray<FName>& Unlocked, const TArray<FASModuleInstanceData>& Equipped)
{
	UASModuleComponent* Modules = GetOwner()->FindComponentByClass<UASModuleComponent>();
	const AASLobbyGameState* Lobby = GetWorld() ? GetWorld()->GetGameState<AASLobbyGameState>() : nullptr;
	FString Error;
	const auto Respond = [&](bool bAccepted)
	{
		ClientLobbyLoadoutResult(RequestId, bAccepted, Error, Modules ? Modules->GetEquippedModules() : TArray<FASModuleInstanceData>());
	};
	if (!bProfileInitialized || !Modules || !Lobby || Lobby->LobbyPhase != EASLobbyPhase::Waiting || Lobby->bGameStarting)
	{
		Error = TEXT("게임 시작 절차가 진행 중이거나 프로필이 준비되지 않아 장착을 변경하지 못했습니다.");
		Respond(false);
		return;
	}
	const UASModuleSettings* Settings = GetDefault<UASModuleSettings>();
	TArray<FName> ResolvedUnlocked;
	if (!ResolveUnlockedModules(Unlocked, ResolvedUnlocked, Error) || !Settings->ResolveInstanceLoadout(Equipped, Error)) { Respond(false); return; }
	for (const FASModuleInstanceData& Instance : Equipped)
	{
		if (!Instance.IsEmpty() && !ResolvedUnlocked.Contains(Settings->ResolveModuleId(Instance.ModuleId)))
		{
			Error = TEXT("해금하지 않은 모듈은 장착할 수 없습니다.");
			Respond(false);
			return;
		}
	}
	TArray<FASModuleInstanceData> Normalized = Equipped;
	for (FASModuleInstanceData& Instance : Normalized)
		if (!Instance.IsEmpty()) Instance.ModuleId = Settings->ResolveModuleId(Instance.ModuleId);
	Normalized.SetNum(Settings->GetSlotCount());
	const bool bChanged = Normalized != Modules->GetEquippedModules();
	if (!Modules->ConfigureLoadout(Equipped, Error)) { Respond(false); return; }
	PersonalUnlockedModuleIds = MoveTemp(ResolvedUnlocked);
	bHasConfirmedLobbyLoadout = true;
	if (bChanged)
		if (const APlayerState* State = Cast<APlayerState>(GetOwner()))
			if (auto* Player = Cast<AASLobbyPlayerController>(State->GetPlayerController())) Player->InvalidateReadyForModuleChange();
	Respond(true);
}

void UASPlayerProfileComponent::ClientLobbyLoadoutResult_Implementation(int32 RequestId, bool bAccepted,
	const FString& Error, const TArray<FASModuleInstanceData>& Confirmed)
{
	if (RequestId != LatestModuleRequestId) return;
	GetWorld()->GetTimerManager().ClearTimer(ModuleAckTimer);
	ConfirmedLoadout = Confirmed;
	ModuleSyncState = bAccepted ? EASModuleLoadoutSyncState::Applied : EASModuleLoadoutSyncState::Failed;
	ModuleSyncMessage = bAccepted ? NSLOCTEXT("Modules", "LoadoutApplied", "저장 및 서버 장착 적용 완료") : FText::FromString(Error);
	if (!bAccepted && LocalCollection.IsValid())
	{
		TGuardValue<bool> Guard(bReconcilingLoadout, true);
		FString ReconcileError;
		if (!LocalCollection->ReconcileEquippedModules(Confirmed, ReconcileError))
			ModuleSyncMessage = FText::FromString(Error + TEXT("\n") + ReconcileError);
	}
	OnProfileChanged.Broadcast();
}

TArray<FASModuleInstanceData> UASPlayerProfileComponent::GetLobbyDisplayModules() const
{
	return ModuleSyncState == EASModuleLoadoutSyncState::Failed ? ConfirmedLoadout
		: LocalCollection.IsValid() ? LocalCollection->GetEquippedModules() : TArray<FASModuleInstanceData>();
}

bool UASPlayerProfileComponent::CanEquipModule(int32 SlotIndex, FGuid InstanceId, FString& OutError) const
{
	OutError.Reset();
	if (!bLocalProfileSubmitted || !LocalCollection.IsValid()
		|| ModuleSyncState == EASModuleLoadoutSyncState::NotReady || ModuleSyncState == EASModuleLoadoutSyncState::Pending)
	{
		OutError = TEXT("프로필 준비 또는 서버 장착 적용이 끝난 뒤 다시 시도해 주세요.");
		return false;
	}
	return LocalCollection->ValidateEquipModule(SlotIndex, InstanceId, OutError);
}

bool UASPlayerProfileComponent::RequestEquipModule(int32 SlotIndex, FGuid InstanceId, FString& OutError)
{
	if (!CanEquipModule(SlotIndex, InstanceId, OutError)) return false;
	if (const APlayerState* State = Cast<APlayerState>(GetOwner()))
		if (AASLobbyPlayerController* Player = Cast<AASLobbyPlayerController>(State->GetPlayerController())) Player->SetReady(false);
	if (!LocalCollection->EquipModule(SlotIndex, InstanceId, OutError))
	{
		ModuleSyncState = EASModuleLoadoutSyncState::Failed;
		ModuleSyncMessage = FText::FromString(OutError);
		OnProfileChanged.Broadcast();
		return false;
	}
	// An unchanged selection produces no collection event, but can retry a previously failed submission.
	if (ModuleSyncState != EASModuleLoadoutSyncState::Pending && ModuleSyncState != EASModuleLoadoutSyncState::Applied)
		SubmitLocalLobbyModules();
	return true;
}

void UASPlayerProfileComponent::HandleQuestsChanged()
{
	if (GetOwner()->HasAuthority() && bProfileInitialized)
	{
		const UASQuestComponent* Quests = GetQuests();
		if (!Quests) return;
		const FASQuestSaveData Snapshot = Quests->ExportSaveData();
		if (bHasPublishedQuests && Snapshot.IsEquivalentTo(LastPublishedQuests)) return;
		const AASGameState* State = GetWorld()->GetGameState<AASGameState>();
		if (!bHasPublishedQuests || !Snapshot.HasSameQuestStates(LastPublishedQuests) || (State && State->IsGameEnded()))
			FlushQuestProgress();
		else if (!GetWorld()->GetTimerManager().IsTimerActive(QuestSaveTimer))
			GetWorld()->GetTimerManager().SetTimer(QuestSaveTimer, this, &ThisClass::FlushQuestProgress, 0.3f, false);
	}
}

void UASPlayerProfileComponent::FlushQuestProgress()
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || !bProfileInitialized) return;
	GetWorld()->GetTimerManager().ClearTimer(QuestSaveTimer);
	if (const UASQuestComponent* Quests = GetQuests())
	{
		const FASQuestSaveData Snapshot = Quests->ExportSaveData();
		if (bHasPublishedQuests && Snapshot.IsEquivalentTo(LastPublishedQuests)) return;
		LastPublishedQuests = Snapshot;
		bHasPublishedQuests = true;
		ClientSaveQuestProgress(Snapshot);
	}
}

void UASPlayerProfileComponent::ServerSaveProfile_Implementation()
{
	// Explicit checkpoint also retries a snapshot whose previous disk write failed.
	bHasPublishedQuests = false;
	FlushQuestProgress();
}

void UASPlayerProfileComponent::ClientSaveQuestProgress_Implementation(const FASQuestSaveData& Quests)
{
	if (!bLocalProfileSubmitted || !LocalCollection.IsValid()) return;
	FString Error;
	if (!LocalCollection->SaveQuestProgress(Quests, Error))
	{
		ReportLocalProfileError(Error);
		return;
	}
	LastProfileError.Reset();
	OnProfileChanged.Broadcast();
}

void UASPlayerProfileComponent::FailInitialization(const FString& Error)
{
	bInitializationFailed = true;
	GetWorld()->GetTimerManager().ClearTimer(LoadRetryTimer);
	ClientReportProfileError(Error);
}

void UASPlayerProfileComponent::ServerReportLoadFailure_Implementation(const FString& Error)
{
	if (!bProfileInitialized && !bInitializationFailed) FailInitialization(Error.Left(1024));
}

void UASPlayerProfileComponent::ClientReportProfileError_Implementation(const FString& Error)
{
	ReportLocalProfileError(Error);
}

void UASPlayerProfileComponent::ReportLocalProfileError(const FString& Error)
{
	LastProfileError = Error;
	UE_LOG(LogTemp, Warning, TEXT("[PlayerProfile] %s"), *Error);
	OnProfileChanged.Broadcast();
}

void UASPlayerProfileComponent::OnRep_ProfileInitialized()
{
	OnProfileChanged.Broadcast();
}
