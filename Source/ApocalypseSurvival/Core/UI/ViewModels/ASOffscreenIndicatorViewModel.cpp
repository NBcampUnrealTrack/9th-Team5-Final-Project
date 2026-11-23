#include "Core/UI/ViewModels/ASOffscreenIndicatorViewModel.h"

#include "Core/UI/ASOffscreenIndicatorMath.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/Pawn.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/GameStateBase.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "MapSystem/Shared/ASMapAbilityUtils.h"

void UASOffscreenIndicatorViewModel::Refresh(APlayerController* Owner, const FVector2D& ViewportSize)
{
	TArray<FASOffscreenIndicatorEntry> NewEntries;
	UWorld* World = Owner ? Owner->GetWorld() : nullptr;
	AGameStateBase* GameState = World ? World->GetGameState() : nullptr;
	if (Owner && Owner->IsLocalPlayerController() && GameState && ViewportSize.X > 0.0f && ViewportSize.Y > 0.0f)
	{
		const float ViewportScale = FMath::Max(UWidgetLayoutLibrary::GetViewportScale(Owner), KINDA_SMALL_NUMBER);
		const APlayerState* LocalPlayerState = Owner->PlayerState;
		const FVector CameraLocation = Owner->PlayerCameraManager ? Owner->PlayerCameraManager->GetCameraLocation() : FVector::ZeroVector;
		const FVector CameraForward = Owner->PlayerCameraManager ? Owner->PlayerCameraManager->GetCameraRotation().Vector() : FVector::ForwardVector;
		for (int32 PlayerIndex = 0; PlayerIndex < GameState->PlayerArray.Num(); ++PlayerIndex)
		{
			APlayerState* PlayerState = GameState->PlayerArray[PlayerIndex];
			if (!IsValid(PlayerState) || PlayerState->IsInactive() || PlayerState->IsOnlyASpectator()) continue;
			APawn* Pawn = PlayerState->GetPawn();
			if (!IsValid(Pawn) || ASMapAbilityUtils::HasDeadTag(Pawn)) continue;

			const bool bLocal = PlayerState == LocalPlayerState;
			FVector2D ProjectedPosition = FVector2D::ZeroVector;
			const bool bProjected = Owner->ProjectWorldLocationToScreen(Pawn->GetActorLocation(), ProjectedPosition, true);
			ProjectedPosition /= ViewportScale;
			const bool bBehindCamera = FVector::DotProduct(Pawn->GetActorLocation() - CameraLocation, CameraForward) <= 0.0f || !bProjected;
			const FASOffscreenIndicatorMathResult Placement = ASOffscreenIndicatorMath::Calculate(
				ProjectedPosition, bBehindCamera, ViewportSize, Margin);
			if (Placement.bIsOnScreen) continue;

			FASOffscreenIndicatorEntry& Entry = NewEntries.AddDefaulted_GetRef();
			Entry.PlayerState = PlayerState;
			Entry.Name = PlayerState->GetPlayerName();
			Entry.ScreenPosition = Placement.ScreenPosition;
			Entry.AngleDegrees = Placement.AngleDegrees;
			Entry.bLocal = bLocal;
			Entry.PaletteIndex = PlayerIndex;
			const FASOffscreenIndicatorEntry* Previous = Entries.FindByPredicate([PlayerState](const FASOffscreenIndicatorEntry& OldEntry)
			{
				return OldEntry.PlayerState == PlayerState;
			});
			if (Previous)
			{
				Entry.Color = Previous->Color;
			}
		}
	}
	if (Entries != NewEntries) UE_MVVM_SET_PROPERTY_VALUE(Entries, NewEntries);
}

void UASOffscreenIndicatorViewModel::SetColors(const TArray<FLinearColor>& AllyColors, const FLinearColor& LocalColor)
{
	TArray<FASOffscreenIndicatorEntry> NewEntries = Entries;
	for (FASOffscreenIndicatorEntry& Entry : NewEntries)
	{
		if (Entry.bLocal)
		{
			Entry.Color = LocalColor;
		}
		else if (AllyColors.Num() > 0)
		{
			Entry.Color = AllyColors[FMath::Max(Entry.PaletteIndex, 0) % AllyColors.Num()];
		}
	}
	if (Entries != NewEntries) UE_MVVM_SET_PROPERTY_VALUE(Entries, NewEntries);
}
