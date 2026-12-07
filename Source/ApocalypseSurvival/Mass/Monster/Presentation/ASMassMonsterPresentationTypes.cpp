#include "Mass/Monster/Presentation/ASMassMonsterPresentationTypes.h"

#include "Animation/AnimSequence.h"
#include "Mass/Monster/Combat/ASMassMonsterBodyCollision.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ASMassMonsterPresentationTypes)

bool ASMassMonsterProneTraversal::IsProne(const FASMassMonsterVisualStateFragment* Visual,
	const FASMassMonsterProneTraversalConfigFragment* Profile, const double Now)
{
	return Visual && Visual->State == EASMassMonsterVisualState::Downed
		&& (!Profile || Now >= Visual->StartTimeSeconds + Profile->FallDuration);
}

void ASMassMonsterProneTraversal::ForEachStandingReservation(const ASMassMonsterBodyCollision::FBody& Standing,
	const FTransform& Transform, const FASMassMonsterProneTraversalConfigFragment* Profile,
	TFunctionRef<void(const ASMassMonsterBodyCollision::FBody&)> Visitor)
{
	Visitor(Standing);
	if (!Profile)
	{
		return;
	}

	const FVector2D Size = Profile->GetUpFootprintMax - Profile->GetUpFootprintMin;
	const double Width = FMath::Min(Size.X, Size.Y);
	if (Width <= UE_SMALL_NUMBER)
	{
		return;
	}

	// Cover the animated ground-plane bounds with circles along their long axis.
	const bool bAlongX = Size.X >= Size.Y;
	const double Length = FMath::Max(Size.X, Size.Y);
	const int32 Count = FMath::Max(1, FMath::CeilToInt(Length / FMath::Max<double>(Width, Standing.Radius)));
	const double SegmentLength = Length / Count;
	const float Radius = static_cast<float>(FVector2D(SegmentLength, Width).Size() * 0.5);
	const FVector2D Center = (Profile->GetUpFootprintMin + Profile->GetUpFootprintMax) * 0.5;
	for (int32 Index = 0; Index < Count; ++Index)
	{
		const double Along = (Index + 0.5) * SegmentLength - Length * 0.5;
		const FVector Offset(Center.X + (bAlongX ? Along : 0.0), Center.Y + (bAlongX ? 0.0 : Along), 0.0);
		const FVector Base = Standing.Base + Transform.TransformVectorNoScale(Offset);
		Visitor({FVector(Base.X, Base.Y, Standing.Base.Z), Radius, Standing.Height});
	}
}

UAnimSequence* FASMassMonsterPresentationConfigFragment::GetAnimation(const EASMassMonsterVATClip Clip) const
{
	switch (Clip)
	{
	case EASMassMonsterVATClip::Idle: return IdleAnimation.Get();
	case EASMassMonsterVATClip::Walk: return WalkAnimation.Get();
	case EASMassMonsterVATClip::Attack: return AttackAnimation.Get();
	case EASMassMonsterVATClip::Death: return DeathAnimation.Get();
	case EASMassMonsterVATClip::Run: return RunAnimation.Get();
	case EASMassMonsterVATClip::DownedLoop: return DownedLoopAnimation.Get();
	case EASMassMonsterVATClip::GetUp: return GetUpAnimation.Get();
	case EASMassMonsterVATClip::Cast: return CastAnimation.Get();
	}
	return nullptr;
}

int32 FASMassMonsterPresentationConfigFragment::GetVATAnimationIndex(const EASMassMonsterVATClip Clip) const
{
	if (Clip <= EASMassMonsterVATClip::Death)
	{
		return static_cast<int32>(Clip);
	}
	if (!GetAnimation(Clip))
	{
		return INDEX_NONE;
	}
	int32 Index = static_cast<int32>(EASMassMonsterVATClip::Run);
	for (int32 Value = Index; Value < static_cast<int32>(Clip); ++Value)
	{
		Index += GetAnimation(static_cast<EASMassMonsterVATClip>(Value)) != nullptr;
	}
	return Index;
}
