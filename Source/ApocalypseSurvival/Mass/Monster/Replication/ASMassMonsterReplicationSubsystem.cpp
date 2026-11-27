#include "Mass/Monster/Replication/ASMassMonsterReplicationSubsystem.h"

#include "ApocalypseSurvival.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Core/Framework/ASPrivateLobbyGameMode.h"
#include "Core/Loading/ASLoadingFlowSubsystem.h"
#include "Engine/ChildConnection.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/NetDriver.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "Mass/EntityHandle.h"
#include "Mass/Monster/Replication/ASMassMonsterClientBubble.h"
#include "Mass/Monster/Traits/ASMassMonsterReplicationTrait.h"
#include "MassClientBubbleInfoBase.h"
#include "MassEntityConfigAsset.h"
#include "MassReplicationSubsystem.h"
#include "MassSpawnerSubsystem.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ASMassMonsterReplicationSubsystem)

bool UASMassMonsterReplicationSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	// 월드 서브시스템 생성 시점에는 아직 NetDriver가 붙지 않아, 나중에 Listen Server가 될 월드도
	// NM_Standalone으로 보일 수 있다. BubbleInfoClass는 클라이언트가 동기화되기 전에 등록해야 한다.
	return World && World->IsGameWorld();
}

void UASMassMonsterReplicationSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Collection.InitializeDependency<UMassReplicationSubsystem>();
	Collection.InitializeDependency<UMassSpawnerSubsystem>();

	SeamlessTravelTransitionHandle = FWorldDelegates::OnSeamlessTravelTransition.AddUObject(
		this, &ThisClass::HandleSeamlessTravelTransition);
}

void UASMassMonsterReplicationSubsystem::Deinitialize()
{
	FWorldDelegates::OnSeamlessTravelTransition.Remove(SeamlessTravelTransitionHandle);
	SeamlessTravelTransitionHandle.Reset();

	Super::Deinitialize();
}

void UASMassMonsterReplicationSubsystem::PostInitialize()
{
	Super::PostInitialize();

	UWorld* World = GetWorld();
	UMassReplicationSubsystem* ReplicationSubsystem = World
		? World->GetSubsystem<UMassReplicationSubsystem>()
		: nullptr;
	if (!ensureMsgf(ReplicationSubsystem,
		TEXT("[MassMonsterReplication] UMassReplicationSubsystem is unavailable.")))
	{
		return;
	}

	UE_LOG(LogApocalypseSurvival, Log,
		TEXT("[MassMonsterReplication] Register BubbleInfoClass: World=%s NetMode=%d Class=%s"),
		*GetNameSafe(World), static_cast<int32>(World->GetNetMode()),
		*GetNameSafe(AASMassMonsterClientBubbleInfo::StaticClass()));
	ReplicationSubsystem->RegisterBubbleInfoClass(AASMassMonsterClientBubbleInfo::StaticClass());

	// PendingNetGame이 이미 설정된 클라이언트 월드는 이 시점에 미리 준비한다.
	RegisterClientEntityTemplates();
}

void UASMassMonsterReplicationSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);

	// 일부 travel 경로에서는 PostInitialize 뒤에 NetDriver가 연결된다. 최종 NetMode에서 한 번 더
	// 확인해 클라이언트 Entity Template 사전 생성을 보장한다.
	RegisterClientEntityTemplates();
}

bool UASMassMonsterReplicationSubsystem::IsMonsterRelevantToPlayer(
	const FMassEntityHandle Entity, const APlayerController& Player) const
{
	const UWorld* World = GetWorld();
	if (!World || World != Player.GetWorld() || !Player.HasAuthority() || !Entity.IsSet())
	{
		return false;
	}

	// 호스트는 서버 Mass 엔티티를 직접 표시하며 별도의 복제 버블이 없다.
	if (Player.GetLocalPlayer())
	{
		return true;
	}

	UNetConnection* PlayerConnection = Player.GetNetConnection();
	if (UChildConnection* ChildConnection = PlayerConnection ? PlayerConnection->GetUChildConnection() : nullptr)
	{
		PlayerConnection = ChildConnection->GetParentConnection();
	}
	const UMassReplicationSubsystem* Replication = World->GetSubsystem<UMassReplicationSubsystem>();
	if (!PlayerConnection || !Replication)
	{
		return false;
	}

	const FMassBubbleInfoClassHandle BubbleClass = Replication->GetBubbleInfoClassHandle(
		AASMassMonsterClientBubbleInfo::StaticClass());
	if (!BubbleClass.IsValid())
	{
		return false;
	}

	for (const FMassClientHandle Client : Replication->GetClientReplicationHandles())
	{
		const AMassClientBubbleInfoBase* Bubble = Replication->GetClientBubble(BubbleClass, Client);
		if (Bubble && Bubble->GetNetConnection() == PlayerConnection)
		{
			const FMassClientReplicationInfo& ClientInfo = Replication->GetClientReplicationInfoChecked(Client);
			const FMassReplicatedAgentData* Agent = ClientInfo.AgentsData.Find(Entity);
			return Agent && Agent->Handle.IsValid() && !Agent->bPendingDestruction;
		}
	}
	return false;
}

void UASMassMonsterReplicationSubsystem::HandleSeamlessTravelTransition(UWorld* TravelingWorld)
{
	UWorld* World = GetWorld();
	if (!World || TravelingWorld != World || World->GetNetMode() != NM_Client)
	{
		return;
	}

	// 클라이언트의 seamless travel은 권한이 없는 복제 액터를 EndPlay 없이 다음 월드로 그대로 옮긴다
	// (FSeamlessTravelHandler::Tick의 bKeepNonOwnedActor). client bubble이 그렇게 넘어가면 serializer가
	// 들고 있던 이전 월드 참조는 GC로 비워진 채 Tick만 계속 돌아, 서버가 채널을 닫기 전에
	// TClientBubbleHandlerBase::Tick의 check(World)에 걸린다. 그래서 떠나는 월드에서 미리 정리한다.
	// 다음 매치에서는 서버가 새 bubble을 만들어 다시 복제한다.
	TArray<AMassClientBubbleInfoBase*> ClientBubbles;
	for (TActorIterator<AMassClientBubbleInfoBase> It(World); It; ++It)
	{
		ClientBubbles.Add(*It);
	}

	UNetDriver* NetDriver = World->GetNetDriver();
	for (AMassClientBubbleInfoBase* ClientBubble : ClientBubbles)
	{
		UE_LOG(LogApocalypseSurvival, Log,
			TEXT("[MassMonsterReplication] Drop client bubble before seamless travel: World=%s Bubble=%s"),
			*GetNameSafe(World), *GetNameSafe(ClientBubble));

		// 엔진이 다음 월드로 가져가지 않는 복제 액터에 하는 처리와 같다. 채널은 서버가 닫을 때까지 두고
		// 액터 참조만 끊어, 서버가 아직 이전 맵에서 보내는 갱신이 정리된 bubble로 들어오지 않게 한다.
		if (NetDriver)
		{
			NetDriver->NotifyActorLevelUnloaded(ClientBubble);
		}
		ClientBubble->Destroy(true);
	}
}

void UASMassMonsterReplicationSubsystem::RegisterClientEntityTemplates()
{
	UWorld* World = GetWorld();
	if (bClientEntityTemplatesRegistered || !World || World->GetNetMode() != NM_Client)
	{
		return;
	}

	int32 RegisteredTemplateCount = 0;
	const auto RegisterTemplate = [&RegisteredTemplateCount, World](const UMassEntityConfigAsset* EntityConfig)
	{
		if (!EntityConfig || !EntityConfig->FindTrait(UASMassMonsterReplicationTrait::StaticClass()))
		{
			return;
		}

		if (ensureMsgf(EntityConfig->GetOrCreateEntityTemplate(*World).IsValid(),
			TEXT("[MassMonsterReplication] Failed to register Entity Template: %s"),
			*EntityConfig->GetPathName()))
		{
			++RegisteredTemplateCount;
		}
	};

	const UGameInstance* Instance = World->GetGameInstance();
	const UASLoadingFlowSubsystem* Loading = Instance ? Instance->GetSubsystem<UASLoadingFlowSubsystem>() : nullptr;
	const auto* PreparedConfigs = Loading ? Loading->GetPreparedMassConfigs(*World) : nullptr;
	if (PreparedConfigs)
	{
		for (const UMassEntityConfigAsset* Config : *PreparedConfigs) RegisterTemplate(Config);
	}
	else
	{
		if (!GEngine || !GEngine->GetWorldContextFromWorld(World) || World->IsInSeamlessTravel()
			|| AASPrivateLobbyGameMode::IsPrivateLobby(World)
			|| (Loading && Loading->IsLoadingLevelMap(World->GetOutermost()->GetName())))
		{
			return;
		}

		// Direct map entry (including test maps) has no match preload to supply the list.
		IAssetRegistry& AssetRegistry = IAssetRegistry::GetChecked();
		AssetRegistry.WaitForCompletion();
		TArray<FAssetData> EntityConfigAssets;
		AssetRegistry.GetAssetsByClass(UMassEntityConfigAsset::StaticClass()->GetClassPathName(),
			EntityConfigAssets, /*bSearchSubClasses=*/true);
		for (const FAssetData& Asset : EntityConfigAssets)
		{
			RegisterTemplate(Cast<UMassEntityConfigAsset>(Asset.GetAsset()));
		}
	}

	UE_LOG(LogApocalypseSurvival, Log,
		TEXT("[MassMonsterReplication] Registered client Entity Templates: World=%s Count=%d"),
		*GetNameSafe(World), RegisteredTemplateCount);
	bClientEntityTemplatesRegistered = true;
}
