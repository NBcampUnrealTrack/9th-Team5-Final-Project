#include "Characters/Player/ASOverheadActivityComponent.h"

#include "Characters/Player/ASOverheadActivitySettings.h"
#include "Characters/Player/ASPlayerCharacter.h"
#include "Characters/Player/UI/ASOverheadActivityWidget.h"
#include "Characters/Player/UI/ViewModels/ASOverheadActivityViewModel.h"
#include "Components/PrimitiveComponent.h"
#include "Components/WidgetComponent.h"
#include "Engine/Texture2D.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "Net/UnrealNetwork.h"

UASOverheadActivityComponent::UASOverheadActivityComponent()
{
	SetIsReplicatedByDefault(true);
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	PrimaryComponentTick.TickInterval = .1f;
}

void UASOverheadActivityComponent::BeginPlay()
{
	Super::BeginPlay();
	if (!GetWorld() || GetWorld()->GetNetMode() == NM_DedicatedServer) return;

	ActivityWidgetComponent = NewObject<UWidgetComponent>(GetOwner(), TEXT("OverheadActivityWidget"));
	if (!ActivityWidgetComponent) return;
	ActivityWidgetComponent->SetupAttachment(GetOwner()->GetRootComponent());
	ActivityWidgetComponent->SetWidgetSpace(EWidgetSpace::Screen);
	ActivityWidgetComponent->SetDrawAtDesiredSize(false);
	ActivityWidgetComponent->SetPivot(FVector2D(.5f, 1.f));
	ActivityWidgetComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	ActivityWidgetComponent->SetGenerateOverlapEvents(false);
	ActivityWidgetComponent->SetCanEverAffectNavigation(false);
	ActivityWidgetComponent->SetWindowFocusable(false);
	ActivityWidgetComponent->SetTickWhenOffscreen(false);
	ActivityWidgetComponent->SetUsingAbsoluteScale(true);
	ActivityWidgetComponent->RegisterComponent();
	ApplyActivity();
}

void UASOverheadActivityComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (GetOwner() && GetOwner()->HasAuthority()) ClearActivity();
	if (ActivityWidgetComponent) ActivityWidgetComponent->DestroyComponent();
	ActivityWidgetComponent = nullptr;
	Super::EndPlay(EndPlayReason);
}

void UASOverheadActivityComponent::ServerSetActivity_Implementation(const EASOverheadActivity NewActivity)
{
	if (GetOwner() && GetOwner()->HasAuthority()) SetActivityInternal(SanitizeActivity(NewActivity));
}

void UASOverheadActivityComponent::ClearActivity()
{
	if (GetOwner() && GetOwner()->HasAuthority()) SetActivityInternal(EASOverheadActivity::None);
}

EASOverheadActivity UASOverheadActivityComponent::SanitizeActivity(const EASOverheadActivity NewActivity)
{
	return static_cast<uint8>(NewActivity) <= static_cast<uint8>(EASOverheadActivity::Crafting)
		? NewActivity : EASOverheadActivity::None;
}

void UASOverheadActivityComponent::SetActivityInternal(const EASOverheadActivity NewActivity)
{
	if (Activity == NewActivity) return;
	Activity = NewActivity;
	ApplyActivity();
	OnActivityChanged.Broadcast(Activity);
	if (GetOwner() && GetOwner()->HasAuthority()) GetOwner()->ForceNetUpdate();
}

void UASOverheadActivityComponent::OnRep_Activity()
{
	ApplyActivity();
	OnActivityChanged.Broadcast(Activity);
}

void UASOverheadActivityComponent::ApplyActivity()
{
	if (!ActivityWidgetComponent) return;
	const UASOverheadActivitySettings* Settings = GetDefault<UASOverheadActivitySettings>();
	if (!Settings) return;

	ActivityWidgetComponent->SetDrawSize(FVector2D(Settings->IconSize));
	if (!ActivityWidgetComponent->GetWidgetClass())
		ActivityWidgetComponent->SetWidgetClass(Settings->WidgetClass.LoadSynchronous());
	ActivityWidgetComponent->InitWidget();

	UTexture2D* Icon = Activity == EASOverheadActivity::Inventory ? Settings->InventoryIcon.LoadSynchronous()
		: Activity == EASOverheadActivity::Crafting ? Settings->CraftingIcon.LoadSynchronous() : nullptr;
	if (UASOverheadActivityWidget* Widget = Cast<UASOverheadActivityWidget>(ActivityWidgetComponent->GetUserWidgetObject()))
	{
		if (!ViewModel) ViewModel = NewObject<UASOverheadActivityViewModel>(this);
		Widget->SetActivityViewModel(ViewModel);
		ViewModel->SetActivity(Activity, Icon, Settings->FadeTime);
	}
	RefreshAnchor();
	UpdateVisibility();
	SetComponentTickEnabled(Activity != EASOverheadActivity::None || (ViewModel && ViewModel->GetIsVisible()));
}

void UASOverheadActivityComponent::UpdateVisibility()
{
	if (!ActivityWidgetComponent || !GetWorld()) return;
	const UASOverheadActivitySettings* Settings = GetDefault<UASOverheadActivitySettings>();
	const AASPlayerCharacter* Character = Cast<AASPlayerCharacter>(GetOwner());
	bool bShouldShow = ViewModel && ViewModel->GetIsVisible();
	if (Character && Character->IsLocallyControlled() && Settings && !Settings->bShowForLocalPlayer) bShouldShow = false;
	if (bShouldShow && Settings && Settings->MaxVisibleDistance > 0.f)
	{
		const float MaxDistanceSq = FMath::Square(Settings->MaxVisibleDistance);
		bool bInRange = false;
		for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
		{
			const APlayerController* Controller = It->Get();
			if (!Controller || !Controller->IsLocalController() || !Controller->GetPawn()) continue;
			if (FVector::DistSquared(Controller->GetPawn()->GetActorLocation(), GetOwner()->GetActorLocation()) <= MaxDistanceSq)
			{
				bInRange = true;
				break;
			}
		}
		bShouldShow = bInRange;
	}
	ActivityWidgetComponent->SetVisibility(bShouldShow, true);
}

void UASOverheadActivityComponent::RefreshAnchor()
{
	if (!ActivityWidgetComponent) return;
	const UASOverheadActivitySettings* Settings = GetDefault<UASOverheadActivitySettings>();
	if (auto* Mesh = Cast<UPrimitiveComponent>(Cast<ACharacter>(GetOwner()) ? Cast<ACharacter>(GetOwner())->GetMesh() : nullptr))
	{
		Mesh->UpdateBounds();
		ActivityWidgetComponent->SetWorldLocation(Mesh->Bounds.Origin + FVector(0, 0, Mesh->Bounds.BoxExtent.Z + (Settings ? Settings->HeightAboveHead : 30.f)));
	}
}

void UASOverheadActivityComponent::TickComponent(const float DeltaTime, const ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	UpdateVisibility();
	RefreshAnchor();
	if (Activity == EASOverheadActivity::None && (!ViewModel || !ViewModel->GetIsVisible())) SetComponentTickEnabled(false);
}

void UASOverheadActivityComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UASOverheadActivityComponent, Activity);
}
