#include "MapSystem/Shared/ASMapShapeUtils.h"

#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/ShapeComponent.h"
#include "Components/SphereComponent.h"
#include "GameFramework/Actor.h"
#include "GeomTools.h"
#include "MapSystem/Shared/ASMapPolygonAreaComponent.h"

namespace ASMapShapeUtils
{
	static const FName NotAreaTag(TEXT("NotArea"));

	// 위치와 변의 거리를 cm 단위로 비교해 긴 변에서도 같은 경계 허용 오차를 사용한다.
	static bool PointOnSegment(const FVector2D& A, const FVector2D& B, const FVector2D& Point)
	{
		const double Tolerance = UE_KINDA_SMALL_NUMBER;
		const FVector2D Edge = B - A;
		const double LengthSquared = Edge.SizeSquared();
		if (LengthSquared <= FMath::Square(Tolerance))
		{
			return (Point - A).SizeSquared() <= FMath::Square(Tolerance);
		}
		const double Alpha = FMath::Clamp(FVector2D::DotProduct(Point - A, Edge) / LengthSquared, 0.0, 1.0);
		return (Point - (A + Alpha * Edge)).SizeSquared() <= FMath::Square(Tolerance);
	}

	static bool SegmentsIntersect(const FVector2D& A, const FVector2D& B, const FVector2D& C, const FVector2D& D)
	{
		if (PointOnSegment(A, B, C) || PointOnSegment(A, B, D)
			|| PointOnSegment(C, D, A) || PointOnSegment(C, D, B))
		{
			return true;
		}
		const double ABC = (B - A) ^ (C - A);
		const double ABD = (B - A) ^ (D - A);
		const double CDA = (D - C) ^ (A - C);
		const double CDB = (D - C) ^ (B - C);
		return ((ABC > 0.0 && ABD < 0.0) || (ABC < 0.0 && ABD > 0.0))
			&& ((CDA > 0.0 && CDB < 0.0) || (CDA < 0.0 && CDB > 0.0));
	}

	bool PolygonContainsPoint(const TArray<FVector2D>& Polygon, const FVector2D& Point)
	{
		if (Polygon.Num() < 3)
		{
			return false;
		}
		bool bInside = false;
		for (int32 Index = 0; Index < Polygon.Num(); ++Index)
		{
			const FVector2D& A = Polygon[Index];
			const FVector2D& B = Polygon[(Index + 1) % Polygon.Num()];
			if (PointOnSegment(A, B, Point))
			{
				return true;
			}
			// 수평 변은 제외하고 꼭짓점은 한쪽 변에서만 센다.
			if ((A.Y > Point.Y) != (B.Y > Point.Y)
				&& Point.X < A.X + (Point.Y - A.Y) * (B.X - A.X) / (B.Y - A.Y))
			{
				bInside = !bInside;
			}
		}
		return bInside;
	}

	bool ValidatePolygon(const TArray<FVector2D>& Polygon, FString& OutError)
	{
		OutError.Reset();
		if (Polygon.Num() < 3)
		{
			OutError = TEXT("Polygon needs at least 3 points.");
			return false;
		}
		for (const FVector2D& Point : Polygon)
		{
			if (!FMath::IsFinite(Point.X) || !FMath::IsFinite(Point.Y))
			{
				OutError = TEXT("Polygon points must be finite.");
				return false;
			}
		}
		for (int32 A = 0; A < Polygon.Num(); ++A)
		{
			const int32 NextA = (A + 1) % Polygon.Num();
			for (int32 B = A + 1; B < Polygon.Num(); ++B)
			{
				const int32 NextB = (B + 1) % Polygon.Num();
				if (NextA == B || NextB == A)
				{
					continue;
				}
				if (SegmentsIntersect(Polygon[A], Polygon[NextA], Polygon[B], Polygon[NextB]))
				{
					OutError = FString::Printf(TEXT("Polygon self-intersection between edges %d and %d."), A, B);
					return false;
				}
			}
		}

		// 큰 월드 좌표의 상쇄 오차를 줄이기 위해 첫 점 기준으로 면적을 합산한다.
		double TwiceArea = 0.0;
		for (int32 Index = 1; Index + 1 < Polygon.Num(); ++Index)
		{
			TwiceArea += (Polygon[Index] - Polygon[0]) ^ (Polygon[Index + 1] - Polygon[0]);
		}
		if (FMath::Abs(TwiceArea) < 2.0)
		{
			OutError = TEXT("Polygon area is near zero (less than 1 cm²).");
			return false;
		}
		return true;
	}

	bool TriangulatePolygon(const TArray<FVector2D>& Polygon, TArray<FVector2D>& OutTriangles)
	{
		// UE 5.8의 귀 자르기는 양의 외적(CCW)을 요구한다. 출력 배열은 비워서 전달한다.
		OutTriangles.Reset();
		TArray<FVector2D> CounterClockwise;
		FGeomTools2D::CorrectPolygonWinding(CounterClockwise, Polygon, false);
		if (!FGeomTools2D::TriangulatePoly(OutTriangles, CounterClockwise))
		{
			OutTriangles.Reset();
			return false;
		}
		return true;
	}

	static bool TriangleHasSeparatingAxis(const FVector2D* A, const FVector2D* B)
	{
		for (int32 EdgeIndex = 0; EdgeIndex < 3; ++EdgeIndex)
		{
			const FVector2D& Origin = A[EdgeIndex];
			const FVector2D Edge = A[(EdgeIndex + 1) % 3] - Origin;
			double MinA = 0.0;
			double MaxA = 0.0;
			double MinB = Edge ^ (B[0] - Origin);
			double MaxB = MinB;
			for (int32 Index = 0; Index < 3; ++Index)
			{
				const double ProjectionA = Edge ^ (A[Index] - Origin);
				const double ProjectionB = Edge ^ (B[Index] - Origin);
				MinA = FMath::Min(MinA, ProjectionA);
				MaxA = FMath::Max(MaxA, ProjectionA);
				MinB = FMath::Min(MinB, ProjectionB);
				MaxB = FMath::Max(MaxB, ProjectionB);
			}
			if (FMath::Min(MaxA, MaxB) - FMath::Max(MinA, MinB) <= UE_KINDA_SMALL_NUMBER * Edge.Size())
			{
				return true;
			}
		}
		return false;
	}

	bool OutlinesOverlap(const TArray<FVector2D>& A, const TArray<FVector2D>& B)
	{
		FString Error;
		if (!ValidatePolygon(A, Error) || !ValidatePolygon(B, Error))
		{
			return false;
		}

		FBox2D BoundsA(ForceInit);
		FBox2D BoundsB(ForceInit);
		for (const FVector2D& Point : A)
		{
			BoundsA += Point;
		}
		for (const FVector2D& Point : B)
		{
			BoundsB += Point;
		}
		if (BoundsA.Max.X <= BoundsB.Min.X || BoundsB.Max.X <= BoundsA.Min.X
			|| BoundsA.Max.Y <= BoundsB.Min.Y || BoundsB.Max.Y <= BoundsA.Min.Y)
		{
			return false;
		}

		// 삼각분할 후 삼각형 쌍 분리축 검사, 접촉은 분리로 본다
		TArray<FVector2D> TrianglesA;
		TArray<FVector2D> TrianglesB;
		if (!TriangulatePolygon(A, TrianglesA) || !TriangulatePolygon(B, TrianglesB))
		{
			return false;
		}

		for (int32 IndexA = 0; IndexA + 2 < TrianglesA.Num(); IndexA += 3)
		{
			for (int32 IndexB = 0; IndexB + 2 < TrianglesB.Num(); IndexB += 3)
			{
				const FVector2D* TriangleA = &TrianglesA[IndexA];
				const FVector2D* TriangleB = &TrianglesB[IndexB];
				if (!TriangleHasSeparatingAxis(TriangleA, TriangleB) && !TriangleHasSeparatingAxis(TriangleB, TriangleA))
				{
					return true;
				}
			}
		}
		return false;
	}

	void MakeBoxOutline(const FTransform& ComponentToWorld, const FVector& UnscaledExtent, TArray<FVector2D>& Out)
	{
		Out.Reset(4);
		const FVector Corners[] = {
			FVector(-UnscaledExtent.X, -UnscaledExtent.Y, 0.0),
			FVector(UnscaledExtent.X, -UnscaledExtent.Y, 0.0),
			FVector(UnscaledExtent.X, UnscaledExtent.Y, 0.0),
			FVector(-UnscaledExtent.X, UnscaledExtent.Y, 0.0)
		};
		for (const FVector& Corner : Corners)
		{
			const FVector World = ComponentToWorld.TransformPosition(Corner);
			Out.Emplace(World.X, World.Y);
		}
	}

	void MakeCircleOutline(const FTransform& ComponentToWorld, float UnscaledRadius, int32 Segments, TArray<FVector2D>& Out)
	{
		Out.Reset();
		if (Segments < 3 || UnscaledRadius <= 0.0f)
		{
			return;
		}
		Out.Reserve(Segments);
		for (int32 Index = 0; Index < Segments; ++Index)
		{
			const double Angle = 2.0 * UE_PI * Index / Segments;
			const FVector Local(FMath::Cos(Angle) * UnscaledRadius, FMath::Sin(Angle) * UnscaledRadius, 0.0);
			const FVector World = ComponentToWorld.TransformPosition(Local);
			Out.Emplace(World.X, World.Y);
		}
	}

	void MakeBoundsOutline(const FBox& Bounds, TArray<FVector2D>& Out)
	{
		Out = {
			FVector2D(Bounds.Min.X, Bounds.Min.Y), FVector2D(Bounds.Max.X, Bounds.Min.Y),
			FVector2D(Bounds.Max.X, Bounds.Max.Y), FVector2D(Bounds.Min.X, Bounds.Max.Y)
		};
	}

	bool ComputeInsetOutline(const TArray<FVector2D>& Outline, double Inset, TArray<FVector2D>& OutVertices)
	{
		OutVertices.Reset();
		// 길이가 없는 변과 중복된 마지막 점을 제거한 뒤 안쪽 중심선을 계산한다.
		TArray<FVector2D> Vertices;
		Vertices.Reserve(Outline.Num());
		for (const FVector2D& Vertex : Outline)
		{
			if (Vertices.IsEmpty() || (Vertex - Vertices.Last()).SizeSquared() > FMath::Square(UE_KINDA_SMALL_NUMBER))
			{
				Vertices.Add(Vertex);
			}
		}
		if (Vertices.Num() > 1 && (Vertices.Last() - Vertices[0]).SizeSquared() <= FMath::Square(UE_KINDA_SMALL_NUMBER))
		{
			Vertices.Pop();
		}
		if (Vertices.Num() < 3)
		{
			return false;
		}
		// 부호 있는 면적으로 안쪽 법선 방향을 판단한다.
		double TwiceArea = 0.0;
		for (int32 Index = 1; Index + 1 < Vertices.Num(); ++Index)
		{
			TwiceArea += (Vertices[Index] - Vertices[0]) ^ (Vertices[Index + 1] - Vertices[0]);
		}
		if (FMath::IsNearlyZero(TwiceArea))
		{
			return false;
		}
		TArray<FVector2D> InwardNormals;
		InwardNormals.Reserve(Vertices.Num());
		for (int32 Index = 0; Index < Vertices.Num(); ++Index)
		{
			const FVector2D Edge = Vertices[(Index + 1) % Vertices.Num()] - Vertices[Index];
			const FVector2D Direction = Edge / Edge.Size();
			InwardNormals.Add(FVector2D(-Direction.Y, Direction.X) * (TwiceArea > 0.0 ? 1.0 : -1.0));
		}
		OutVertices.Reserve(Vertices.Num());
		for (int32 Index = 0; Index < Vertices.Num(); ++Index)
		{
			const FVector2D& IncomingNormal = InwardNormals[(Index + Vertices.Num() - 1) % Vertices.Num()];
			const FVector2D& OutgoingNormal = InwardNormals[Index];
			const FVector2D NormalSum = IncomingNormal + OutgoingNormal;
			const double Denominator = 1.0 + FVector2D::DotProduct(IncomingNormal, OutgoingNormal);
			FVector2D Offset;
			// 예각의 긴 돌출과 반대 방향 법선의 영벡터를 피한다.
			if (NormalSum.IsNearlyZero())
			{
				Offset = IncomingNormal * Inset;
			}
			else if (Denominator < 0.25)
			{
				Offset = NormalSum.GetSafeNormal() * Inset;
			}
			else
			{
				Offset = NormalSum * (Inset / Denominator);
			}
			OutVertices.Add(Vertices[Index] + Offset);
		}
		return true;
	}

	TArray<FBoundarySegment> CollectUnionBoundarySegments(const TArray<TArray<FVector2D>>& Outlines, int32 OutlineIndex)
	{
		TArray<FBoundarySegment> Segments;
		const TArray<FVector2D>& Outline = Outlines[OutlineIndex];
		double TwiceArea = 0.0;
		for (int32 Index = 1; Index + 1 < Outline.Num(); ++Index)
		{
			TwiceArea += (Outline[Index] - Outline[0]) ^ (Outline[Index + 1] - Outline[0]);
		}
		for (int32 EdgeIndex = 0; EdgeIndex < Outline.Num(); ++EdgeIndex)
		{
			const FVector2D& Start = Outline[EdgeIndex];
			const FVector2D Edge = Outline[(EdgeIndex + 1) % Outline.Num()] - Start;
			const double EdgeLength = Edge.Size();
			if (EdgeLength <= UE_KINDA_SMALL_NUMBER)
			{
				continue;
			}
			const FVector2D Outward = FVector2D(Edge.Y, -Edge.X) / EdgeLength * (TwiceArea > 0.0 ? 1.0 : -1.0);
			TArray<double> Splits = { 0.0, 1.0 };
			for (int32 OtherIndex = 0; OtherIndex < Outlines.Num(); ++OtherIndex)
			{
				if (OtherIndex == OutlineIndex)
				{
					continue;
				}
				const TArray<FVector2D>& Other = Outlines[OtherIndex];
				for (int32 Index = 0; Index < Other.Num(); ++Index)
				{
					const FVector2D& A = Other[Index];
					const FVector2D& B = Other[(Index + 1) % Other.Num()];
					const FVector2D OtherEdge = B - A;
					const double Cross = Edge ^ OtherEdge;
					if (!FMath::IsNearlyZero(Cross))
					{
						const double Alpha = ((A - Start) ^ OtherEdge) / Cross;
						const double OtherAlpha = ((A - Start) ^ Edge) / Cross;
						if (Alpha >= 0.0 && Alpha <= 1.0 && OtherAlpha >= 0.0 && OtherAlpha <= 1.0)
						{
							Splits.Add(Alpha);
						}
					}
					else
					{
						// 겹치는 직선 변도 양 끝에서 나눈다.
						for (const FVector2D& Point : { A, B })
						{
							if (PointOnSegment(Start, Start + Edge, Point))
							{
								Splits.Add(FMath::Clamp(FVector2D::DotProduct(Point - Start, Edge) / Edge.SizeSquared(), 0.0, 1.0));
							}
						}
					}
				}
			}
			Splits.Sort();
			for (int32 Index = 0; Index + 1 < Splits.Num(); ++Index)
			{
				if ((Splits[Index + 1] - Splits[Index]) * EdgeLength <= UE_KINDA_SMALL_NUMBER)
				{
					continue;
				}
				// 바깥쪽 1cm가 다른 도형 안이면 합집합의 내부 변이다.
				const FVector2D Probe = Start + Edge * ((Splits[Index] + Splits[Index + 1]) * 0.5) + Outward;
				bool bCovered = false;
				for (int32 OtherIndex = 0; OtherIndex < Outlines.Num(); ++OtherIndex)
				{
					if (OtherIndex != OutlineIndex && PolygonContainsPoint(Outlines[OtherIndex], Probe))
					{
						bCovered = true;
						break;
					}
				}
				if (!bCovered)
				{
					Segments.Add({ EdgeIndex, Splits[Index], Splits[Index + 1] });
				}
			}
		}
		return Segments;
	}

	bool HasFlatRotation(const UPrimitiveComponent* Component, float ToleranceDegrees)
	{
		if (!Component)
		{
			return false;
		}
		const FRotator Rotation = Component->GetComponentRotation();
		return FMath::Abs(Rotation.Pitch) <= ToleranceDegrees && FMath::Abs(Rotation.Roll) <= ToleranceDegrees;
	}

	bool ShapeContainsLocation(const UPrimitiveComponent* Component, const FVector& Location, bool bIgnoreHeight)
	{
		if (!Component || Component->ComponentHasTag(NotAreaTag))
		{
			return false;
		}
		if (const UASMapPolygonAreaComponent* Polygon = Cast<UASMapPolygonAreaComponent>(Component))
		{
			return Polygon->ContainsLocation(Location, bIgnoreHeight);
		}
		const UShapeComponent* Shape = Cast<UShapeComponent>(Component);
		if (!Shape)
		{
			return false;
		}

		const FVector Scale = Shape->GetComponentTransform().GetScale3D();
		if (FMath::IsNearlyZero(FMath::Abs(Scale.X)) || FMath::IsNearlyZero(FMath::Abs(Scale.Y)))
		{
			return false;
		}

		// 로컬 공간에 컴포넌트 스케일이 포함되므로 스케일을 적용하지 않은 크기를 비교한다.
		const FVector Local = Shape->GetComponentTransform().InverseTransformPosition(Location);

		if (const UBoxComponent* Box = Cast<UBoxComponent>(Shape))
		{
			const FVector Extent = Box->GetUnscaledBoxExtent();
			return FMath::Abs(Local.X) <= Extent.X
				&& FMath::Abs(Local.Y) <= Extent.Y
				&& (bIgnoreHeight || FMath::Abs(Local.Z) <= Extent.Z);
		}

		if (const USphereComponent* Sphere = Cast<USphereComponent>(Shape))
		{
			const float Radius = Sphere->GetUnscaledSphereRadius();
			return bIgnoreHeight
				? FVector2D(Local.X, Local.Y).SizeSquared() <= FMath::Square(Radius)
				: Local.SizeSquared() <= FMath::Square(Radius);
		}

		if (const UCapsuleComponent* Capsule = Cast<UCapsuleComponent>(Shape))
		{
			const float Radius = Capsule->GetUnscaledCapsuleRadius();
			const float HalfHeight = Capsule->GetUnscaledCapsuleHalfHeight();
			return FVector2D(Local.X, Local.Y).SizeSquared() <= FMath::Square(Radius)
				&& (bIgnoreHeight || FMath::Abs(Local.Z) <= HalfHeight);
		}

		// 알 수 없는 도형 유형: 월드 경계로 대체한다.
		const FBox Bounds = Shape->Bounds.GetBox();
		return bIgnoreHeight
			? (Location.X >= Bounds.Min.X && Location.X <= Bounds.Max.X && Location.Y >= Bounds.Min.Y && Location.Y <= Bounds.Max.Y)
			: Bounds.IsInsideOrOn(Location);
	}

	void GatherAreaComponents(const AActor* Actor, TArray<TWeakObjectPtr<UPrimitiveComponent>>& OutComponents)
	{
		OutComponents.Reset();
		if (!Actor)
		{
			return;
		}

		TArray<UPrimitiveComponent*> Components;
		Actor->GetComponents<UPrimitiveComponent>(Components);
		for (UPrimitiveComponent* Component : Components)
		{
			if (Component && !Component->ComponentHasTag(NotAreaTag)
				&& (Component->IsA<UShapeComponent>() || Component->IsA<UASMapPolygonAreaComponent>()))
			{
				OutComponents.Add(Component);
			}
		}
	}

	void DisableAreaShapeCollision(const TArray<TWeakObjectPtr<UPrimitiveComponent>>& Components)
	{
		for (const TWeakObjectPtr<UPrimitiveComponent>& WeakComponent : Components)
		{
			if (UPrimitiveComponent* Component = WeakComponent.Get())
			{
				Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
				Component->SetGenerateOverlapEvents(false);
			}
		}
	}

	bool AnyShapeContainsLocation(const TArray<TWeakObjectPtr<UPrimitiveComponent>>& Components, const FVector& Location, bool bIgnoreHeight)
	{
		for (const TWeakObjectPtr<UPrimitiveComponent>& Component : Components)
		{
			if (ShapeContainsLocation(Component.Get(), Location, bIgnoreHeight))
			{
				return true;
			}
		}
		return false;
	}

	void GetAreaOutlines(const TArray<TWeakObjectPtr<UPrimitiveComponent>>& Components, TArray<TArray<FVector2D>>& OutOutlines)
	{
		OutOutlines.Reset();
		for (const TWeakObjectPtr<UPrimitiveComponent>& WeakComponent : Components)
		{
			const UPrimitiveComponent* Component = WeakComponent.Get();
			if (!Component || Component->ComponentHasTag(NotAreaTag))
			{
				continue;
			}

			TArray<FVector2D> Outline;
			if (const UASMapPolygonAreaComponent* Polygon = Cast<UASMapPolygonAreaComponent>(Component))
			{
				Polygon->GetWorldPolygon(Outline);
			}
			else if (const UBoxComponent* Box = Cast<UBoxComponent>(Component))
			{
				MakeBoxOutline(Box->GetComponentTransform(), Box->GetUnscaledBoxExtent(), Outline);
			}
			else if (const USphereComponent* Sphere = Cast<USphereComponent>(Component))
			{
				MakeCircleOutline(Sphere->GetComponentTransform(), Sphere->GetUnscaledSphereRadius(), 24, Outline);
			}
			else if (const UCapsuleComponent* Capsule = Cast<UCapsuleComponent>(Component))
			{
				MakeCircleOutline(Capsule->GetComponentTransform(), Capsule->GetUnscaledCapsuleRadius(), 24, Outline);
			}
			else if (Component->IsA<UShapeComponent>())
			{
				// 알 수 없는 도형 유형: 월드 경계 사각형으로 대체한다.
				MakeBoundsOutline(Component->Bounds.GetBox(), Outline);
			}
			else
			{
				continue;
			}
			OutOutlines.Add(MoveTemp(Outline));
		}
	}

	void ConfigureAreaShape(UShapeComponent* Shape, const FColor& EditorColor)
	{
		if (!Shape)
		{
			return;
		}

		Shape->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Shape->SetGenerateOverlapEvents(false);
		Shape->SetCanEverAffectNavigation(false);
		Shape->SetHiddenInGame(true);
		Shape->ShapeColor = EditorColor;
	}
}
