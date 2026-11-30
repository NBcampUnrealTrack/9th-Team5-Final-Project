#include "MapSystem/Vision/ASFogDisplayComponent.h"

// UASFogDisplayComponent 구현: 로컬 표시 확정과 A 채널 페이드, 텍스처 업로드, 월드 안개 머티리얼과 포스트 프로세스.

#include "Containers/ArrayView.h"
#include "Core/Framework/ASGameState.h"
#include "Core/Framework/ASPlayerCameraManager.h"
#include "GameFramework/PlayerController.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "MapSystem/Shared/ASMapAbilityUtils.h"
#include "MapSystem/Shared/ASMapCoords.h"
#include "MapSystem/Vision/ASVisionDefinition.h"
#include "MapSystem/Vision/ASFogMask.h"
#include "MapSystem/Vision/ASFogOfWarManager.h"
#include "MapSystem/Vision/ASVisionWorldSubsystem.h"
#include "MapSystem/Zone/ASMapDefinition.h"
#include "MapSystem/Zone/ASMapFunctionLibrary.h"
#include "MapSystem/Zone/ASMapStateComponent.h"
#include "MapSystem/Zone/Effects/ASRadiationAttributeSet.h"
#include "MapSystem/Zone/Effects/ASZoneEffectDefinition.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Math/RandomStream.h"
#include "Misc/Crc.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "TextureResource.h"

namespace
{
	const FName StormAlphaParameterName(TEXT("StormAlpha"));
	const FName StormBrightnessParameterName(TEXT("StormFogBrightness"));
	const FName StormSandParameterName(TEXT("StormFogSand"));
	const FName StormColorParameterName(TEXT("StormFogColor"));
	const FName StormHazeParameterName(TEXT("StormFogHaze"));
	const FName EventDarknessParameterName(TEXT("EventDarkness"));
	const FName EventVignetteParameterName(TEXT("EventVignette"));
	const FName EventRainParameterName(TEXT("EventRain"));
	const FName EventDustParameterName(TEXT("EventDust"));
	const FName EventDustTimeParameterName(TEXT("EventDustTime"));
	const FName EventDustWindParameterName(TEXT("EventDustWind"));
	const FName EventGlitchParameterName(TEXT("EventGlitch"));
	const FName RadiationAmountParameterName(TEXT("RadiationAmount"));
	const FName RadiationPulseParameterName(TEXT("RadiationPulse"));
	constexpr float EventScreenInterpSpeed = 12.0f;
	constexpr float EventScreenSoftInterpSpeed = 2.0f;
	constexpr float EventGlitchSoftInterpSpeed = 4.0f;
	// 비·먼지는 1초쯤에 걸쳐 나타나고 사라진다.
	constexpr float EventWeatherInterpSpeed = 1.0f;
	// 먼지 속도는 0.78~0.936 사이에서 느린 노이즈로 부드럽게 바뀐다.
	constexpr float EventDustMinSpeed = 0.78f;
	constexpr float EventDustMaxSpeed = 0.936f;
	constexpr float EventDustSpeedNoiseFrequency = 0.15f;
	// 바람 방향은 기본 방향에서 ±50도 안에서 천천히 돈다.
	constexpr float EventDustWindDriftDegrees = 50.0f;
	constexpr float EventDustWindDriftFrequency = 0.04f;
	constexpr float RadiationAmountInterpSpeed = 1.5f;
	constexpr float RadiationPulseHz = 1.2f;

	float ClampUnit(float Value)
	{
		return FMath::IsFinite(Value) ? FMath::Clamp(Value, 0.0f, 1.0f) : 0.0f;
	}

	uint32 HashNameText(FName Name)
	{
		TCHAR NameText[FName::StringBufferSize];
		Name.ToString(NameText);
		return FCrc::StrCrc32(FCString::Strupr(NameText));
	}

	struct FFlickerWindow
	{
		double Min;
		double Max;
	};

	// 경고·종료는 남은 시간, 시작 직후는 경과 시간 기준이다.
	constexpr FFlickerWindow WarningFlickerWindows[] = { { 2.5, 2.6 }, { 1.38, 1.5 }, { 0.8, 0.9 }, { 0.25, 0.45 } };
	constexpr FFlickerWindow StartFlickerWindows[] = { { 0.35, 0.43 } };
	constexpr FFlickerWindow EndFlickerWindows[] = { { 1.1, 1.2 }, { 0.45, 0.6 } };

	bool IsInFlickerWindow(double Seconds, TArrayView<const FFlickerWindow> Windows)
	{
		for (const FFlickerWindow& Window : Windows)
		{
			if (Seconds >= Window.Min && Seconds <= Window.Max)
			{
				return true;
			}
		}
		return false;
	}

	float ComputeEventScreenFactor(const FASZoneEventSettings& Event, const FASZoneEventStatus& Status)
	{
		if (!Event.bScreenFlicker)
		{
			return Status.bActive ? 1.0f : 0.0f;
		}
		if (Status.bWarning)
		{
			return IsInFlickerWindow(Status.SecondsLeft, WarningFlickerWindows) ? 1.0f : 0.0f;
		}
		if (Status.bActive)
		{
			const double Elapsed = Event.DurationSeconds - Status.SecondsLeft;
			const bool bLightsOn = IsInFlickerWindow(Elapsed, StartFlickerWindows)
				|| IsInFlickerWindow(Status.SecondsLeft, EndFlickerWindows);
			return bLightsOn ? 0.0f : 1.0f;
		}
		return 0.0f;
	}
}

// 로컬 G/R은 매 UpdateLocalMask에서 목표값으로 확정하므로 A 채널만 페이드한다.
void UASFogDisplayComponent::CommitLocalMaterialChannels(const FIntRect& Region)
{
	const FIntRect Clamped(
		FMath::Clamp(Region.Min.X, 0, ResolutionX), FMath::Clamp(Region.Min.Y, 0, ResolutionY),
		FMath::Clamp(Region.Max.X, 0, ResolutionX), FMath::Clamp(Region.Max.Y, 0, ResolutionY));
	if (Clamped.Width() <= 0 || Clamped.Height() <= 0)
	{
		return;
	}

	for (int32 Y = Clamped.Min.Y; Y < Clamped.Max.Y; ++Y)
	{
		const int32 Start = Y * ResolutionX + Clamped.Min.X;
		const int32 Width = Clamped.Width();
		FMemory::Memcpy(DisplayShownAlpha.GetData() + Start, DisplayTargetAlpha.GetData() + Start, Width);
		FMemory::Memcpy(OthersShownAlpha.GetData() + Start, OthersTargetAlpha.GetData() + Start, Width);
	}
}

void UASFogDisplayComponent::ResolveExitedLocalRegion(const FIntRect& PreviousLocalRegion,
	TArray<FIntRect>& OutUploadRegions)
{
	const FIntRect Previous(
		FMath::Clamp(PreviousLocalRegion.Min.X, 0, ResolutionX), FMath::Clamp(PreviousLocalRegion.Min.Y, 0, ResolutionY),
		FMath::Clamp(PreviousLocalRegion.Max.X, 0, ResolutionX), FMath::Clamp(PreviousLocalRegion.Max.Y, 0, ResolutionY));
	if (Previous.Width() <= 0 || Previous.Height() <= 0)
	{
		return;
	}

	const FIntRect Overlap(
		FMath::Max(Previous.Min.X, LocalRegion.Min.X), FMath::Max(Previous.Min.Y, LocalRegion.Min.Y),
		FMath::Min(Previous.Max.X, LocalRegion.Max.X), FMath::Min(Previous.Max.Y, LocalRegion.Max.Y));
	TArray<FIntRect, TInlineAllocator<4>> ExitedRegions;
	auto AddIfValid = [&ExitedRegions](const FIntRect& Region)
	{
		if (Region.Width() > 0 && Region.Height() > 0)
		{
			ExitedRegions.Add(Region);
		}
	};

	if (Overlap.Width() <= 0 || Overlap.Height() <= 0)
	{
		AddIfValid(Previous);
	}
	else
	{
		AddIfValid(FIntRect(Previous.Min.X, Previous.Min.Y, Previous.Max.X, Overlap.Min.Y));
		AddIfValid(FIntRect(Previous.Min.X, Overlap.Max.Y, Previous.Max.X, Previous.Max.Y));
		AddIfValid(FIntRect(Previous.Min.X, Overlap.Min.Y, Overlap.Min.X, Overlap.Max.Y));
		AddIfValid(FIntRect(Overlap.Max.X, Overlap.Min.Y, Previous.Max.X, Overlap.Max.Y));
	}

	for (const FIntRect& Region : ExitedRegions)
	{
		for (int32 Y = Region.Min.Y; Y < Region.Max.Y; ++Y)
		{
			const int32 Start = Y * ResolutionX + Region.Min.X;
			const int32 Width = Region.Width();
			FMemory::Memcpy(ShownAlpha.GetData() + Start, TargetAlpha.GetData() + Start, Width);
			FMemory::Memcpy(FadeFromAlpha.GetData() + Start, TargetAlpha.GetData() + Start, Width);

			// 이탈한 셀은 더 이상 G/R 전용 영역이 아니다. 다음 프레임에 재진입해도
			// 이전 로컬 시야의 밝은 값이 재사용되지 않도록 전부 현재 A 목표값으로 정리한다.
			FMemory::Memcpy(DisplayRawAlpha.GetData() + Start, TargetAlpha.GetData() + Start, Width);
			FMemory::Memcpy(DisplayTargetAlpha.GetData() + Start, TargetAlpha.GetData() + Start, Width);
			FMemory::Memcpy(DisplayShownAlpha.GetData() + Start, TargetAlpha.GetData() + Start, Width);
			FMemory::Memcpy(OthersRawAlpha.GetData() + Start, TargetAlpha.GetData() + Start, Width);
			FMemory::Memcpy(OthersTargetAlpha.GetData() + Start, TargetAlpha.GetData() + Start, Width);
			FMemory::Memcpy(OthersShownAlpha.GetData() + Start, TargetAlpha.GetData() + Start, Width);
		}
		OutUploadRegions.Add(Region);
	}
}

void UASFogDisplayComponent::StartTeamFogFade(float FadeSeconds)
{
	if (bInitializeShownAlpha)
	{
		FMemory::Memcpy(ShownAlpha.GetData(), TargetAlpha.GetData(), TargetAlpha.Num());
		for (int32 Y = LocalRegion.Min.Y; Y < LocalRegion.Max.Y; ++Y)
		{
			const int32 Start = Y * ResolutionX + LocalRegion.Min.X;
			FMemory::Memcpy(DisplayShownAlpha.GetData() + Start, DisplayTargetAlpha.GetData() + Start, LocalRegion.Width());
			FMemory::Memcpy(OthersShownAlpha.GetData() + Start, OthersTargetAlpha.GetData() + Start, LocalRegion.Width());
		}
		bInitializeShownAlpha = false;
		FMemory::Memzero(PendingFadeTiles.GetData(), PendingFadeTiles.Num());
		bHasPendingFade = false;
		UploadTexture({ FIntRect(0, 0, ResolutionX, ResolutionY) });
	}
	else if (FadeSeconds <= 0.0f)
	{
		UpdateShownAlpha(1.0f);
	}
	else
	{
		// 진행 중인 타일도 현재 표시값에서 다시 보간한다.
		for (int32 TileIndex = 0; TileIndex < PendingFadeTiles.Num(); ++TileIndex)
		{
			if (!PendingFadeTiles[TileIndex])
			{
				continue;
			}
			const FIntRect Region = TileRegion(TileIndex);
			bool bSettled = true;
			for (int32 Y = Region.Min.Y; Y < Region.Max.Y; ++Y)
			{
				const int32 Start = Y * ResolutionX + Region.Min.X;
				if (FMemory::Memcmp(ShownAlpha.GetData() + Start, TargetAlpha.GetData() + Start, Region.Width()) != 0)
				{
					bSettled = false;
					break;
				}
			}
			// 이미 목표에 도달한 타일은 대기에서 뺀다.
			if (bSettled)
			{
				PendingFadeTiles[TileIndex] = 0;
				continue;
			}
			for (int32 Y = Region.Min.Y; Y < Region.Max.Y; ++Y)
			{
				const int32 Start = Y * ResolutionX + Region.Min.X;
				FMemory::Memcpy(FadeFromAlpha.GetData() + Start, ShownAlpha.GetData() + Start, Region.Width());
			}
		}
		bHasPendingFade = PendingFadeTiles.Contains(1);
		if (bHasPendingFade)
		{
			FadeStartTime = GetWorld()->GetTimeSeconds();
		}
	}
}

void UASFogDisplayComponent::AdvancePendingFade()
{
	// 타이머가 tick보다 먼저 온다.
	if (bHasPendingFade)
	{
		const float FadeSeconds = VisionDefinition->Settings.FogFadeSeconds;
		const float Fraction = FadeSeconds <= 0.0f ? 1.0f
			: FMath::Clamp((GetWorld()->GetTimeSeconds() - FadeStartTime) / FadeSeconds, 0.0f, 1.0f);
		UpdateShownAlpha(Fraction);
	}
}

void UASFogDisplayComponent::UpdateShownAlpha(float Fraction)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(ASFogOfWar_FadeStep);

	ShownChangedRegions.Reset();
	for (int32 TileIndex = 0; TileIndex < PendingFadeTiles.Num(); ++TileIndex)
	{
		if (!PendingFadeTiles[TileIndex])
		{
			continue;
		}
		const FIntRect Region = TileRegion(TileIndex);
		FIntRect Dirty;
		bool bChanged = ASFogMask::LerpToward(ShownAlpha, FadeFromAlpha, TargetAlpha, ResolutionX, ResolutionY,
			Fraction, Region, Dirty);
		if (bChanged)
		{
			ShownChangedRegions.Add(Dirty);
		}
		if (Fraction >= 1.0f)
		{
			PendingFadeTiles[TileIndex] = 0;
		}
	}
	UploadTexture(ShownChangedRegions);
	if (Fraction >= 1.0f)
	{
		bHasPendingFade = false;
	}
}

void UASFogDisplayComponent::UploadLogicalChanges()
{
	if (bDebugMapRevealed)
	{
		return;
	}

	// 앞선 업로드로 동기화된 타일은 제외한다.
	LogicalChangedRegions.RemoveAll([this](const FIntRect& Region)
	{
		for (int32 Y = Region.Min.Y; Y < Region.Max.Y; ++Y)
		{
			const int32 Start = Y * ResolutionX + Region.Min.X;
			if (!UploadedVisibleCells.IsValidIndex(Start + Region.Width() - 1)
				|| FMemory::Memcmp(UploadedVisibleCells.GetData() + Start, VisibleCells.GetData() + Start, Region.Width()) != 0)
			{
				return false;
			}
		}
		return true;
	});
	if (!LogicalChangedRegions.IsEmpty())
	{
		UploadTexture(LogicalChangedRegions);
	}
}

void UASFogDisplayComponent::UploadTexture(const TArray<FIntRect>& DirtyRegions)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(ASFogOfWar_Upload);
	if (!FogTexture || ResolutionX <= 0 || ResolutionY <= 0 || DirtyRegions.IsEmpty())
	{
		return;
	}

	// 모든 영역에 같은 행 간격을 쓰고 세로로 쌓아 한 번에 업로드한다.
	int32 PitchWidth = 0;
	int32 TotalRows = 0;
	for (const FIntRect& Dirty : DirtyRegions)
	{
		PitchWidth = FMath::Max(PitchWidth, Dirty.Width());
		TotalRows += Dirty.Height();
	}
	uint8* Pixels = new uint8[PitchWidth * TotalRows * 4];
	FUpdateTextureRegion2D* Regions = new FUpdateTextureRegion2D[DirtyRegions.Num()];
	int32 SourceY = 0;
	for (int32 RegionIndex = 0; RegionIndex < DirtyRegions.Num(); ++RegionIndex)
	{
		const FIntRect& Dirty = DirtyRegions[RegionIndex];
		Regions[RegionIndex] = FUpdateTextureRegion2D(Dirty.Min.X, Dirty.Min.Y, 0, SourceY, Dirty.Width(), Dirty.Height());
		for (int32 Y = 0; Y < Dirty.Height(); ++Y)
		{
			for (int32 X = 0; X < Dirty.Width(); ++X)
			{
				uint8* Pixel = Pixels + ((SourceY + Y) * PitchWidth + X) * 4;
				if (bDebugMapRevealed)
				{
					Pixel[0] = 255;
					Pixel[1] = Pixel[2] = Pixel[3] = 0;
					continue;
				}
				const int32 GridX = Dirty.Min.X + X;
				const int32 GridY = Dirty.Min.Y + Y;
				const int32 Index = GridY * ResolutionX + GridX;
				// FogTexture는 PF_B8G8R8A8이다.
				// B: 현재 로컬 팀 논리 시야 (0 = 시야 밖, 255 = 현재 시야).
				// G/R/A: 기존 월드 안개와 미니맵의 페이드된 알파 표현.
				Pixel[0] = VisibleCells.IsValidIndex(Index) && VisibleCells[Index] ? 255 : 0;
				if (UploadedVisibleCells.IsValidIndex(Index))
				{
					UploadedVisibleCells[Index] = Pixel[0] ? 1 : 0;
				}
				const bool bLocal = GridX >= LocalRegion.Min.X && GridX < LocalRegion.Max.X
					&& GridY >= LocalRegion.Min.Y && GridY < LocalRegion.Max.Y;
				Pixel[1] = bLocal ? DisplayShownAlpha[Index] : ShownAlpha[Index]; // G
				Pixel[2] = bLocal ? OthersShownAlpha[Index] : ShownAlpha[Index]; // R
				Pixel[3] = ShownAlpha[Index];
				if (bBossIntroActive)
				{
					const FVector2D WorldLocation = ASMapCoords::UVToWorld(
						FVector2D((GridX + 0.5) / ResolutionX, (GridY + 0.5) / ResolutionY), FogWorldMin, GetFogWorldSize());
					const float OpacityScale = GetBossIntroFogOpacityScale(WorldLocation);
					for (int32 Channel = 1; Channel < 4; ++Channel)
					{
						Pixel[Channel] = static_cast<uint8>(FMath::RoundToInt(Pixel[Channel] * OpacityScale));
					}
				}
			}
		}
		SourceY += Dirty.Height();
	}

	FogTexture->UpdateTextureRegions(
		0,
		static_cast<uint32>(DirtyRegions.Num()),
		Regions,
		static_cast<uint32>(PitchWidth * 4),
		4,
		Pixels,
		[](uint8* SrcData, const FUpdateTextureRegion2D* Regions)
		{
			delete[] SrcData;
			delete[] Regions;
		});
}

const UASZoneEffectDefinition* UASFogDisplayComponent::GetViewZoneEventStatuses(TArray<FASZoneEventStatus>& OutStatuses) const
{
	// 확장 맵으로 시점을 옮기면 화면이 보는 구역의 이벤트를 따른다.
	const UWorld* World = GetWorld();
	const APlayerController* Controller = World ? World->GetFirstPlayerController() : nullptr;
	const AASPlayerCameraManager* Camera = Controller ? Cast<AASPlayerCameraManager>(Controller->PlayerCameraManager) : nullptr;
	const APawn* ViewPawn = UASMapFunctionLibrary::GetLocalViewPawn(this);
	if (Camera)
	{
		return GetZoneEventStatusesAt(Camera->GetFocusLocation(), OutStatuses);
	}
	if (ViewPawn)
	{
		return GetZoneEventStatusesAt(ViewPawn->GetActorLocation(), OutStatuses);
	}

	OutStatuses.Reset();
	return nullptr;
}

const UASZoneEffectDefinition* UASFogDisplayComponent::GetZoneEventStatusesAt(const FVector& Location, TArray<FASZoneEventStatus>& OutStatuses) const
{
	OutStatuses.Reset();
	const UWorld* World = GetWorld();
	const AASGameState* GameState = World ? World->GetGameState<AASGameState>() : nullptr;
	if (!GameState || GameState->GetCurrentPhase() == EGamePhase::Ready)
	{
		return nullptr;
	}

	const UASMapStateComponent* MapState = UASMapFunctionLibrary::GetMapStateComponent(this);
	if (!MapState || !MapState->GetSnapshot().bMapReady || !MapState->GetSnapshot().bMapRunning)
	{
		return nullptr;
	}
	const UASMapDefinition* MapDefinition = MapState->GetMapDefinition();
	const UASZoneEffectDefinition* Definition = MapDefinition ? MapDefinition->ZoneEffectDefinition.Get() : nullptr;
	if (!Definition)
	{
		return nullptr;
	}

	const FName ZoneId = UASMapFunctionLibrary::FindZoneIdAtLocation(this, Location);
	if (ZoneId.IsNone() || !MapState->GetSnapshot().FindZone(ZoneId))
	{
		return nullptr;
	}

	MapState->GetZoneEventStates(ZoneId, GameState->GetServerWorldTimeSeconds(), OutStatuses);
	return Definition;
}

const FASZoneEventSettings* UASFogDisplayComponent::GetStormFogTarget(float& OutAlpha) const
{
	OutAlpha = 0.0f;
	TArray<FASZoneEventStatus> Statuses;
	const UASZoneEffectDefinition* Definition = GetViewZoneEventStatuses(Statuses);
	if (!Definition)
	{
		return nullptr;
	}

	for (const FASZoneEventStatus& Status : Statuses)
	{
		const FASZoneEventSettings* Event = Definition->FindEvent(Status.EventId);
		const float Alpha = Event ? ClampUnit(Event->FogAlpha) : 0.0f;
		if (Alpha > 0.0f)
		{
			OutAlpha = Status.bActive ? Alpha : Alpha * 0.5f;
			return Event;
		}
	}
	return nullptr;
}

void UASFogDisplayComponent::UpdateStormFog(float DeltaTime)
{
	float StormTargetAlpha = 0.0f;
	const FASZoneEventSettings* TargetEvent = bBossIntroActive ? nullptr : GetStormFogTarget(StormTargetAlpha);
	const bool bChangingEvent = TargetEvent && TargetEvent->EventId != DisplayedFogEventId;

	// 이전 안개가 완전히 사라진 뒤에 색과 흐림을 바꾼다.
	const float NewStormAlpha = bBossIntroActive ? 0.0f : FMath::FInterpConstantTo(StormAlpha,
		bChangingEvent && StormAlpha > 0.0f ? 0.0f : StormTargetAlpha, DeltaTime, 0.5f);
	const bool bChangedEvent = bChangingEvent && (StormAlpha == 0.0f || NewStormAlpha == 0.0f);
	if (bChangedEvent)
	{
		DisplayedFogEventId = TargetEvent->EventId;
		const FLinearColor& Color = TargetEvent->FogColor;
		DisplayedFogColor = FLinearColor(ClampUnit(Color.R), ClampUnit(Color.G), ClampUnit(Color.B), ClampUnit(Color.A));
		DisplayedFogHaze = ClampUnit(TargetEvent->FogHaze);
	}

	const AASFogOfWarManager* Manager = Cast<AASFogOfWarManager>(GetOwner());
	const float NewStormNightAlpha = Manager ? Manager->GetNightAlpha() : 0.0f;
	if (bChangedEvent || NewStormAlpha != StormAlpha || NewStormNightAlpha != StormNightAlpha)
	{
		StormAlpha = NewStormAlpha;
		StormNightAlpha = NewStormNightAlpha;
		ApplyStormFogParameters();
	}
}

void UASFogDisplayComponent::ApplyStormFogParameters()
{
	if (!WorldFogMaterial)
	{
		return;
	}
	// 낮은 안개에 이벤트 색을 입힌다. 밤은 검은 안개를 두고 시야 안만 뿌옇게 한다.
	WorldFogMaterial->SetScalarParameterValue(StormAlphaParameterName, StormAlpha);
	WorldFogMaterial->SetScalarParameterValue(StormSandParameterName, 1.0f - StormNightAlpha);
	WorldFogMaterial->SetScalarParameterValue(StormBrightnessParameterName, FMath::Lerp(0.75f, 0.5f, StormNightAlpha));
	if (!DisplayedFogEventId.IsNone())
	{
		WorldFogMaterial->SetVectorParameterValue(StormColorParameterName, DisplayedFogColor);
		WorldFogMaterial->SetScalarParameterValue(StormHazeParameterName, DisplayedFogHaze);
	}
}

void UASFogDisplayComponent::UpdateEventScreen(float DeltaTime)
{
	// 보스 등장 연출 중에는 구역 화면 연출을 끈다.
	if (bBossIntroActive)
	{
		if (EventDarkness != 0.0f || EventVignette != 0.0f || EventRain != 0.0f || EventDust != 0.0f
			|| EventGlitch != 0.0f)
		{
			EventDarkness = 0.0f;
			EventVignette = 0.0f;
			EventRain = 0.0f;
			EventDust = 0.0f;
			EventGlitch = 0.0f;
			ApplyEventScreenParameters(false);
		}
		return;
	}

	float TargetDarkness = 0.0f;
	float TargetVignette = 0.0f;
	float TargetRain = 0.0f;
	float TargetDust = 0.0f;
	TArray<FASZoneEventStatus> Statuses;
	if (const UASZoneEffectDefinition* Definition = GetViewZoneEventStatuses(Statuses))
	{
		for (const FASZoneEventStatus& Status : Statuses)
		{
			const FASZoneEventSettings* Event = Definition->FindEvent(Status.EventId);
			if (!Event)
			{
				continue;
			}

			const float Darkness = ClampUnit(Event->ScreenDarkness);
			const float Vignette = ClampUnit(Event->ScreenVignette);
			const float Rain = ClampUnit(Event->ScreenRain);
			const float Dust = ClampUnit(Event->ScreenDust);
			if (Darkness > 0.0f || Vignette > 0.0f || Rain > 0.0f || Dust > 0.0f)
			{
				const float ScreenFactor = ComputeEventScreenFactor(*Event, Status);
				// UpdateStormFog가 먼저 밤 정도를 갱신한다.
				const float NightScale = ClampUnit(Event->ScreenNightScale);
				const float NightAdjustedFactor = ScreenFactor * FMath::Lerp(1.0f, NightScale, StormNightAlpha);
				TargetDarkness = Darkness * NightAdjustedFactor;
				TargetVignette = Vignette * NightAdjustedFactor;
				TargetRain = Rain * ScreenFactor;
				TargetDust = Dust * NightAdjustedFactor;
				if (Dust > 0.0f)
				{
					// 모래폭풍마다 바람 방향을 무작위로 정한다.
					// 시작 시각으로 시드를 만들어 모든 클라이언트가 같은 방향을 본다.
					const uint32 Seed = HashCombine(HashNameText(Status.EventId),
						HashCombine(HashNameText(Status.ZoneId), GetTypeHash(Status.StartServerTime)));
					if (!bHasEventDustWind || Seed != EventDustWindSeed)
					{
						const FRandomStream Random(static_cast<int32>(Seed));
						EventDustBaseAngle = static_cast<float>(Random.FRandRange(0.0, UE_DOUBLE_TWO_PI));
						EventDustDriftOffset = static_cast<float>(Random.FRandRange(0.0, 1000.0));
						EventDustStartServerTime = Status.StartServerTime;
						EventDustWindSeed = Seed;
						bHasEventDustWind = true;
					}
				}
				bEventScreenFlicker = Event->bScreenFlicker;
				break;
			}
		}
	}

	float TargetGlitch = 0.0f;
	const APawn* Pawn = UASMapFunctionLibrary::GetLocalViewPawn(this);
	if (Pawn)
	{
		if (const UASZoneEffectDefinition* Definition = GetZoneEventStatusesAt(Pawn->GetActorLocation(), Statuses))
		{
			for (const FASZoneEventStatus& Status : Statuses)
			{
				const FASZoneEventSettings* Event = Definition->FindEvent(Status.EventId);
				if (Event && Event->bJamsSignal)
				{
					bGlitchFlicker = Event->bScreenFlicker;
					if (Status.bWarning || (Status.bActive && ASMapAbilityUtils::HasJammedTag(Pawn)))
					{
						TargetGlitch = ClampUnit(Event->ScreenGlitch) * ComputeEventScreenFactor(*Event, Status);
					}
					break;
				}
			}
		}
	}

	const float ScreenInterpSpeed = bEventScreenFlicker ? EventScreenInterpSpeed : EventScreenSoftInterpSpeed;
	const float NewDarkness = FMath::FInterpConstantTo(EventDarkness, TargetDarkness, DeltaTime, ScreenInterpSpeed);
	const float NewVignette = FMath::FInterpConstantTo(EventVignette, TargetVignette, DeltaTime, ScreenInterpSpeed);
	const float NewRain = FMath::FInterpConstantTo(EventRain, TargetRain, DeltaTime, EventWeatherInterpSpeed);
	const float NewDust = FMath::FInterpConstantTo(EventDust, TargetDust, DeltaTime, EventWeatherInterpSpeed);
	const float GlitchInterpSpeed = bGlitchFlicker ? EventScreenInterpSpeed : EventGlitchSoftInterpSpeed;
	const float NewGlitch = FMath::FInterpConstantTo(EventGlitch, TargetGlitch, DeltaTime, GlitchInterpSpeed);
	if (NewDarkness != EventDarkness || NewVignette != EventVignette || NewRain != EventRain || NewDust != EventDust
		|| NewGlitch != EventGlitch)
	{
		EventDarkness = NewDarkness;
		EventVignette = NewVignette;
		EventRain = NewRain;
		EventDust = NewDust;
		EventGlitch = NewGlitch;
		ApplyEventScreenParameters(false);
	}

	if (EventDust > 0.0f)
	{
		const float Noise = FMath::PerlinNoise1D(
			static_cast<float>(GetWorld()->GetRealTimeSeconds() * EventDustSpeedNoiseFrequency));
		const float Speed = FMath::Lerp(EventDustMinSpeed, EventDustMaxSpeed,
			FMath::Clamp(0.5f + 0.5f * Noise, 0.0f, 1.0f));
		EventDustTime += DeltaTime * Speed;
		if (EventScreenMID)
		{
			EventScreenMID->SetScalarParameterValue(EventDustTimeParameterName, static_cast<float>(EventDustTime));
		}

		if (bHasEventDustWind)
		{
			// 시작 후 경과 시간(서버 시각)으로 방향이 천천히 바뀌어 클라이언트끼리 같다.
			const AGameStateBase* GameState = GetWorld()->GetGameState();
			const double Elapsed = GameState
				? FMath::Max(0.0, GameState->GetServerWorldTimeSeconds() - EventDustStartServerTime)
				: 0.0;
			const float DriftNoise = FMath::PerlinNoise1D(
				EventDustDriftOffset + static_cast<float>(Elapsed * EventDustWindDriftFrequency));
			const float Angle = EventDustBaseAngle + FMath::DegreesToRadians(EventDustWindDriftDegrees) * DriftNoise;
			FMath::SinCos(&EventDustWind.Y, &EventDustWind.X, Angle);
			if (EventScreenMID)
			{
				EventScreenMID->SetVectorParameterValue(EventDustWindParameterName,
					FLinearColor(EventDustWind.X, EventDustWind.Y, 0.0f, 0.0f));
			}
		}
	}
}

void UASFogDisplayComponent::ApplyEventScreenParameters(bool bInitializeDustTime)
{
	if (!EventScreenMID)
	{
		return;
	}
	EventScreenMID->SetScalarParameterValue(EventDarknessParameterName, EventDarkness);
	EventScreenMID->SetScalarParameterValue(EventVignetteParameterName, EventVignette);
	EventScreenMID->SetScalarParameterValue(EventRainParameterName, EventRain);
	EventScreenMID->SetScalarParameterValue(EventDustParameterName, EventDust);
	EventScreenMID->SetVectorParameterValue(EventDustWindParameterName,
		FLinearColor(EventDustWind.X, EventDustWind.Y, 0.0f, 0.0f));
	EventScreenMID->SetScalarParameterValue(EventGlitchParameterName, EventGlitch);
	if (bInitializeDustTime)
	{
		EventScreenMID->SetScalarParameterValue(EventDustTimeParameterName, static_cast<float>(EventDustTime));
	}
}

void UASFogDisplayComponent::UpdateRadiationScreen(float DeltaTime)
{
	float NewAmount = 0.0f;
	float NewPulse = 0.0f;
	if (!bBossIntroActive)
	{
		const APawn* Pawn = UASMapFunctionLibrary::GetLocalViewPawn(this);
		float Radiation = 0.0f;
		// 방사능 누출이 진행 중인 구역 안에서만 화면에 피폭 연출을 보인다. 누출이 끝나거나 구역을 벗어나면 게이지만 남긴다.
		const bool bShowRadiation = ASMapAbilityUtils::GetRadiation(Pawn, Radiation) && IsInActiveRadiationEvent(Pawn);
		const float TargetAmount = bShowRadiation ? Radiation / UASRadiationAttributeSet::MaxRadiation : 0.0f;
		NewAmount = FMath::FInterpConstantTo(RadiationAmount, TargetAmount, DeltaTime, RadiationAmountInterpSpeed);
		NewPulse = bShowRadiation && ASMapAbilityUtils::HasIrradiatedTag(Pawn)
			? static_cast<float>(0.5 + 0.5 * FMath::Sin(GetWorld()->GetRealTimeSeconds() * UE_DOUBLE_TWO_PI * RadiationPulseHz))
			: 0.0f;
	}

	if (NewAmount != RadiationAmount || NewPulse != RadiationPulse)
	{
		RadiationAmount = NewAmount;
		RadiationPulse = NewPulse;
		ApplyRadiationScreenParameters();
	}
}

bool UASFogDisplayComponent::IsInActiveRadiationEvent(const APawn* Pawn) const
{
	TArray<FASZoneEventStatus> Statuses;
	const UASZoneEffectDefinition* Definition = Pawn ? GetZoneEventStatusesAt(Pawn->GetActorLocation(), Statuses) : nullptr;
	if (!Definition)
	{
		return false;
	}
	// 진행 중인 이벤트가 이 구역에서 방사능을 쌓는 행을 켜는지 본다.
	TArray<FASZoneEffectGroup> Groups;
	for (const FASZoneEventStatus& Status : Statuses)
	{
		if (!Status.bActive)
		{
			continue;
		}
		for (const FName GroupZoneId : { FName(NAME_None), Status.ZoneId })
		{
			Definition->FindRows(GroupZoneId, EASZoneEffectTarget::Players, Groups);
			for (const FASZoneEffectGroup& Group : Groups)
			{
				for (const FASZoneEffectRow* Row : Group)
				{
					if (Row->RequiredEvent == Status.EventId && Row->DataTag == ASZoneEffectTags::RadiationGainTag)
					{
						return true;
					}
				}
			}
		}
	}
	return false;
}

void UASFogDisplayComponent::ApplyRadiationScreenParameters()
{
	if (!EventScreenMID)
	{
		return;
	}
	EventScreenMID->SetScalarParameterValue(RadiationAmountParameterName, RadiationAmount);
	EventScreenMID->SetScalarParameterValue(RadiationPulseParameterName, RadiationPulse);
}

void UASFogDisplayComponent::UpdateWorldFog()
{
	UMaterialInterface* FogMaterial = VisionDefinition ? VisionDefinition->WorldFogMaterial.Get() : nullptr;
	if (!FogMaterial || !FogTexture)
	{
		RemoveWorldFog();
		return;
	}

	const bool bFogMaterialChanged = !WorldFogMaterial || WorldFogMaterial->Parent != FogMaterial;
	if (bFogMaterialChanged)
	{
		WorldFogMaterial = UMaterialInstanceDynamic::Create(FogMaterial, GetOwner());
		ApplyStormFogParameters();
	}

	UMaterialInterface* EventMaterial = VisionDefinition->EventScreenMaterial.Get();
	const bool bEventMaterialChanged = EventMaterial
		? !EventScreenMID || EventScreenMID->Parent != EventMaterial
		: EventScreenMID != nullptr;
	if (bEventMaterialChanged)
	{
		EventScreenMID = EventMaterial ? UMaterialInstanceDynamic::Create(EventMaterial, GetOwner()) : nullptr;
		ApplyEventScreenParameters(true);
		ApplyRadiationScreenParameters();
	}

	if (bFogMaterialChanged || bEventMaterialChanged)
	{
		RefreshWorldFogBlendables();
	}

	UpdateLocalVisionParameters();

	// 시야 정의나 해상도가 바뀌면 텍스처를 다시 생성한다.
	WorldFogMaterial->SetTextureParameterValue(TEXT("FogTexture"), FogTexture);
	const FVector2D WorldSize = GetFogWorldSize();
	WorldFogMaterial->SetVectorParameterValue(TEXT("MapWorldMin"), FLinearColor(FogWorldMin.X, FogWorldMin.Y, 0.0f, 0.0f));
	WorldFogMaterial->SetVectorParameterValue(TEXT("MapWorldSize"), FLinearColor(WorldSize.X, WorldSize.Y, 0.0f, 0.0f));
	WorldFogMaterial->SetScalarParameterValue(TEXT("FogExemptStencil"), VisionDefinition->FogExemptStencilValue);

	if (!WorldFogVolume)
	{
		// 로컬 표시 전용: 각 머신은 자기 팀의 안개를 그린다.
		FActorSpawnParameters SpawnParams;
		SpawnParams.Owner = GetOwner();
		SpawnParams.ObjectFlags |= RF_Transient;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

		WorldFogVolume = GetWorld()->SpawnActor<APostProcessVolume>(SpawnParams);
		if (WorldFogVolume)
		{
			WorldFogVolume->SetReplicates(false);
			WorldFogVolume->bUnbound = true;
			WorldFogVolume->Priority = 1000.0f;
			RefreshWorldFogBlendables();
		}
	}
}

void UASFogDisplayComponent::RefreshWorldFogBlendables()
{
	if (!WorldFogVolume)
	{
		return;
	}

	WorldFogVolume->Settings.WeightedBlendables.Array.Reset();
	WorldFogVolume->Settings.AddBlendable(WorldFogMaterial, 1.0f);
	if (EventScreenMID)
	{
		WorldFogVolume->Settings.AddBlendable(EventScreenMID, 1.0f);
	}
}

void UASFogDisplayComponent::RemoveWorldFog()
{
	if (WorldFogVolume)
	{
		WorldFogVolume->Destroy();
		WorldFogVolume = nullptr;
	}
	WorldFogMaterial = nullptr;
	EventScreenMID = nullptr;
}

void UASFogDisplayComponent::UpdateLocalVisionParameters()
{
	// FogTexture와 같은 UpdateLocalMask Snapshot만 렌더링에 공개한다.
	// 여기서 현재 Pawn 위치나 낮/밤 반경을 다시 계산하면, 텍스처와 서로 다른 시점의
	// 시야가 섞여 대시·반경 축소 때 밝은 잔상이 생긴다.
	if (UASVisionWorldSubsystem* Subsystem = UASVisionWorldSubsystem::Get(this))
	{
		Subsystem->RefreshFogMaterials();
	}
	if (WorldFogMaterial)
	{
		WorldFogMaterial->SetVectorParameterValue(TEXT("LocalVisionCenter"),
			FLinearColor(LocalVisionCenter.X, LocalVisionCenter.Y, 0.0f, 0.0f));
		WorldFogMaterial->SetScalarParameterValue(TEXT("LocalVisionRadius"), LocalVisionRadius);
		WorldFogMaterial->SetScalarParameterValue(TEXT("LocalVisionSoftness"), LocalVisionSoftness);
	}
	if (EventScreenMID)
	{
		EventScreenMID->SetVectorParameterValue(TEXT("LocalVisionCenter"),
			FLinearColor(LocalVisionCenter.X, LocalVisionCenter.Y, 0.0f, 0.0f));
		EventScreenMID->SetScalarParameterValue(TEXT("LocalVisionRadius"), LocalVisionRadius);
	}
}
