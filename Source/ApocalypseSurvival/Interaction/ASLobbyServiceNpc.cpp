#include "Interaction/ASLobbyServiceNpc.h"
#include "Interaction/UI/ASNpcNameplateComponent.h"
#include "Blueprint/UserWidget.h"
#include "Core/Framework/ASLobbyPlayerController.h"
#include "Core/Framework/ASPrivateLobbyGameMode.h"
#include "Core/Framework/ASPlayerController.h"
#include "Core/UI/ASUIManagerSubsystem.h"
#include "Modules/UI/ASModuleMenuSubsystem.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "UObject/ConstructorHelpers.h"

AASLobbyServiceNpc::AASLobbyServiceNpc()
{
	bReplicates = true;
	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	SetRootComponent(Mesh);
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Shape(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	if (Shape.Succeeded()) Mesh->SetStaticMesh(Shape.Object);
	Mesh->SetRelativeScale3D(FVector(.6f, .6f, 1.6f));
	Nameplate = CreateDefaultSubobject<UASNpcNameplateComponent>(TEXT("Nameplate"));
	Nameplate->SetupAttachment(Mesh);
}

void AASLobbyServiceNpc::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	RefreshNameplate();
}

void AASLobbyServiceNpc::BeginPlay()
{
	Super::BeginPlay();
	RefreshNameplate();
}

FText AASLobbyServiceNpc::GetServiceLabel() const
{
	switch (Service)
	{
	case EASLobbyService::Modules: return NSLOCTEXT("LobbyNPC", "Modules", "모듈 설정");
	case EASLobbyService::Characters: return NSLOCTEXT("LobbyNPC", "Characters", "캐릭터 변경");
	default: return NSLOCTEXT("LobbyNPC", "Matchmaking", "매칭");
	}
}

void AASLobbyServiceNpc::RefreshNameplate()
{
	if (Nameplate) Nameplate->SetNpcText(DisplayName, GetServiceLabel());
}

bool AASLobbyServiceNpc::CanInteract_Implementation(AActor* Interactor) const
{
	const APawn* Pawn = Cast<APawn>(Interactor);
	const AASPlayerController* Player = Pawn ? Cast<AASPlayerController>(Pawn->GetController()) : nullptr;
	return AASPrivateLobbyGameMode::IsPrivateLobby(GetWorld()) && Player
		&& FVector::DistSquared(GetActorLocation(), Pawn->GetActorLocation()) <= FMath::Square(InteractionRange);
}

void AASLobbyServiceNpc::Interact_Implementation(AActor* Interactor)
{
	if (!CanInteract_Implementation(Interactor)) return;
	if (!HasAuthority()) return;
	auto* Player = Cast<AASLobbyPlayerController>(Cast<APawn>(Interactor)->GetController());
	if (!Player) return;
	const AASPrivateLobbyGameMode* Mode = GetWorld()->GetAuthGameMode<AASPrivateLobbyGameMode>();
	const TSubclassOf<UUserWidget> Class = WidgetClass ? WidgetClass :
		(Service == EASLobbyService::Matchmaking ? Mode->MatchmakingWidgetClass : Mode->CharacterWidgetClass);
	Player->ClientOpenLobbyService(Service, Class);
}
