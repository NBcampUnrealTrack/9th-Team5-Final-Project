#include "Interaction/UI/ASNpcNameplateComponent.h"
#include "Interaction/UI/ASNpcNameplateWidget.h"
#include "Components/PrimitiveComponent.h"
#include "Engine/World.h"

UASNpcNameplateComponent::UASNpcNameplateComponent()
{
	SetWidgetSpace(EWidgetSpace::Screen);
	SetDrawAtDesiredSize(true);
	SetPivot(FVector2D(.5f, 1.f));
	SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SetGenerateOverlapEvents(false);
	SetCanEverAffectNavigation(false);
	SetWindowFocusable(false);
	SetTickWhenOffscreen(false);
	SetUsingAbsoluteScale(true);
	DefaultNameplateClass = FSoftObjectPath(TEXT("/Game/ApocalypseSurvival/Core/UI/World/WBP_NpcNameplate.WBP_NpcNameplate_C"));
}

void UASNpcNameplateComponent::BeginPlay()
{
	Super::BeginPlay();
	RefreshAnchor();
	RefreshWidget();
}

void UASNpcNameplateComponent::SetNpcText(const FText& Name, const FText& Role)
{
	NpcName = Name;
	NpcRole = Role;
	RefreshAnchor();
	if (HasBegunPlay()) RefreshWidget();
}

void UASNpcNameplateComponent::RefreshAnchor()
{
	if (auto* Mesh = Cast<UPrimitiveComponent>(GetAttachParent()))
	{
		Mesh->UpdateBounds();
		SetWorldLocation(Mesh->Bounds.Origin + FVector(0, 0, Mesh->Bounds.BoxExtent.Z + HeightAboveMesh));
	}
}

void UASNpcNameplateComponent::RefreshWidget()
{
	if (!GetWorld() || GetWorld()->GetNetMode() == NM_DedicatedServer) return;
	if (!GetWidgetClass()) SetWidgetClass(DefaultNameplateClass.LoadSynchronous());
	InitWidget();
	if (auto* Label = Cast<UASNpcNameplateWidget>(GetUserWidgetObject()))
	{
		if (ULocalPlayer* LocalPlayer = GetOwnerPlayer()) Label->SetOwningLocalPlayer(LocalPlayer);
		Label->SetNpcActor(GetOwner());
		Label->SetNpcText(NpcName, NpcRole);
	}
}
