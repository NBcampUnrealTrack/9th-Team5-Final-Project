#include "MapSystem/Zone/ASMapWorldSubsystem.h"

#include "Engine/World.h"
#include "MapSystem/Zone/ASMapDefinition.h"
#include "MapSystem/Zone/ASMapFunctionLibrary.h"
#include "MapSystem/Zone/ASMapZone.h"

UASMapWorldSubsystem* UASMapWorldSubsystem::Get(const UObject* WorldContextObject)
{
	const UWorld* World = WorldContextObject ? WorldContextObject->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UASMapWorldSubsystem>() : nullptr;
}

bool UASMapWorldSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE || WorldType == EWorldType::Editor;
}

void UASMapWorldSubsystem::RegisterZone(AASMapZone* Zone)
{
	if (!Zone)
	{
		return;
	}

	bSortedZonesDirty = true;
	Zones.RemoveAll([](const TWeakObjectPtr<AASMapZone>& Item) { return !Item.IsValid(); });
	Zones.AddUnique(Zone);
}

void UASMapWorldSubsystem::UnregisterZone(AASMapZone* Zone)
{
	bSortedZonesDirty = true;
	Zones.Remove(Zone);
}

const TArray<AASMapZone*>& UASMapWorldSubsystem::GetZones() const
{
	if (bSortedZonesDirty)
	{
		SortedZones.Reset(Zones.Num());
		for (const TWeakObjectPtr<AASMapZone>& Zone : Zones)
		{
			if (AASMapZone* Resolved = Zone.Get())
			{
				SortedZones.Add(Resolved);
			}
		}
		SortedZones.Sort([](const AASMapZone& A, const AASMapZone& B)
		{
			return A.GetZoneId().LexicalLess(B.GetZoneId());
		});
		bSortedZonesDirty = false;
	}
	return SortedZones;
}

AASMapZone* UASMapWorldSubsystem::FindZone(FName ZoneId) const
{
	for (const TWeakObjectPtr<AASMapZone>& Zone : Zones)
	{
		if (Zone.IsValid() && Zone->GetZoneId() == ZoneId)
		{
			return Zone.Get();
		}
	}
	return nullptr;
}

AASMapZone* UASMapWorldSubsystem::FindZoneAtLocation(const FVector& Location) const
{
	for (AASMapZone* Zone : GetZones())
	{
		if (Zone->ContainsLocation(Location))
		{
			return Zone;
		}
	}
	return nullptr;
}

FName UASMapWorldSubsystem::FindZoneIdAtLocation(const FVector& Location) const
{
	const AASMapZone* Zone = FindZoneAtLocation(Location);
	return Zone ? Zone->GetZoneId() : NAME_None;
}

bool UASMapWorldSubsystem::HasPlayArea() const
{
	return !GetZones().IsEmpty();
}

bool UASMapWorldSubsystem::IsInsidePlayArea(const FVector& Location) const
{
	return GetZones().IsEmpty() || FindZoneAtLocation(Location) != nullptr;
}

bool UASMapWorldSubsystem::FindFirstOutsideSample(const FVector& From, const FVector& To, bool bEndInside,
	FVector& Inside, FVector& Outside) const
{
	constexpr int32 MaxSamples = 2000;
	const double Distance = FVector::Dist2D(From, To);
	const double Step = FMath::Max(50.0, Distance / MaxSamples);
	Inside = From;

	// 시작점부터 전진하며 처음으로 구역 밖에 있는 샘플을 찾는다.
	for (int32 Index = 1; Index <= MaxSamples; ++Index)
	{
		const double SampleDistance = Index * Step;
		const bool bAtEnd = Index == MaxSamples || SampleDistance >= Distance;
		Outside = bAtEnd ? To : FMath::Lerp(From, To, SampleDistance / Distance);
		if (!(bAtEnd ? bEndInside : IsInsidePlayArea(Outside)))
		{
			return true;
		}
		if (bAtEnd)
		{
			break;
		}
		Inside = Outside;
	}
	return false;
}

bool UASMapWorldSubsystem::IsSegmentInsidePlayArea(const FVector& From, const FVector& To) const
{
	if (GetZones().IsEmpty())
	{
		return true;
	}

	FVector Inside;
	FVector Outside;
	return IsInsidePlayArea(From) && IsInsidePlayArea(To) && !FindFirstOutsideSample(From, To, true, Inside, Outside);
}

FVector UASMapWorldSubsystem::ClampMoveToPlayArea(const FVector& From, const FVector& To) const
{
	const UASMapDefinition* Definition = UASMapFunctionLibrary::GetMapDefinition(this);
	const FBox2D Bounds = Definition ? FBox2D(Definition->MapWorldMin, Definition->MapWorldMax) : FBox2D(ForceInit);
	const auto ClampToMap = [&Bounds](const FVector& Location)
	{
		return Bounds.bIsValid ? FVector(Bounds.GetClosestPointTo(FVector2D(Location)), Location.Z) : Location;
	};
	const FVector Destination = ClampToMap(To);
	if (IsInsidePlayArea(Destination) || !IsInsidePlayArea(From))
	{
		return Destination;
	}

	const FVector Start(From.X, From.Y, Destination.Z);
	const auto ClampSegment = [this, &Start](const FVector& End, bool bEndInside)
	{
		FVector Inside;
		FVector Outside;
		if (!FindFirstOutsideSample(Start, End, bEndInside, Inside, Outside))
		{
			return End;
		}

		// 마지막 내부 샘플과 첫 외부 샘플 사이를 1cm 미만으로 좁힌다.
		while (FVector::DistSquared2D(Inside, Outside) >= 1.0)
		{
			const FVector Midpoint = FMath::Lerp(Inside, Outside, 0.5);
			if (IsInsidePlayArea(Midpoint))
			{
				Inside = Midpoint;
			}
			else
			{
				Outside = Midpoint;
			}
		}
		return Inside;
	};

	FVector Best = ClampSegment(Destination, false);
	double BestDistanceSquared = FVector::DistSquared2D(Best, Destination);
	const FVector Slides[] = { FVector(Destination.X, From.Y, Destination.Z), FVector(From.X, Destination.Y, Destination.Z) };
	for (const FVector& Slide : Slides)
	{
		const double DistanceSquared = FVector::DistSquared2D(Slide, Destination);
		if (DistanceSquared < BestDistanceSquared && IsInsidePlayArea(Slide) && ClampSegment(Slide, true) == Slide)
		{
			Best = Slide;
			BestDistanceSquared = DistanceSquared;
		}
	}
	// 시작점이 맵 밖이면 구역 보정 결과도 범위 안으로 제한한다.
	return ClampToMap(Best);
}
