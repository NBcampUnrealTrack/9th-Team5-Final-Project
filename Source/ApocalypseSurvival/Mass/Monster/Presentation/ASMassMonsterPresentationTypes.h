#pragma once

#include "CoreMinimal.h"
#include "MassEntityTypes.h"
#include "UObject/ObjectKey.h"
#include "ASMassMonsterPresentationTypes.generated.h"

class UAnimSequence;
class UAnimToTextureDataAsset;
class UMaterialInterface;
class USkeletalMesh;
class UTexture;

enum class EASMassMonsterVATClip : uint8
{
	Idle,
	Walk,
	Attack,
	Death,
	Run,
	DownedLoop,
	GetUp,
	Cast
};

UENUM()
enum class EASMassMonsterVisualState : uint8
{
	Automatic,
	Downed,
	GettingUp,
	Enraged,
	Casting
};

/** 서버가 결정한 선택 표현 상태. 렌더링이 없는 서버에서도 이 상태를 복제한다. */
USTRUCT()
struct FASMassMonsterVisualStateFragment : public FMassFragment
{
	GENERATED_BODY()

	EASMassMonsterVisualState State = EASMassMonsterVisualState::Automatic;
	double StartTimeSeconds = 0.0;
	float PlayRate = 1.0f;
};

/** Ground-plane bounds and fall timing shared by server movement and client presentation. */
USTRUCT()
struct FASMassMonsterProneTraversalConfigFragment : public FMassConstSharedFragment
{
	GENERATED_BODY()

	UPROPERTY()
	FVector2D FootprintMin = FVector2D::ZeroVector;

	UPROPERTY()
	FVector2D FootprintMax = FVector2D::ZeroVector;

	UPROPERTY()
	FVector2D GetUpFootprintMin = FVector2D::ZeroVector;

	UPROPERTY()
	FVector2D GetUpFootprintMax = FVector2D::ZeroVector;

	UPROPERTY()
	float FallDuration = 0.0f;

	UPROPERTY()
	float ClearanceHeight = 0.0f;
};

namespace ASMassMonsterBodyCollision
{
	struct FBody;
}

namespace ASMassMonsterProneTraversal
{
	bool IsProne(const FASMassMonsterVisualStateFragment* Visual,
		const FASMassMonsterProneTraversalConfigFragment* Profile, double Now);
	void ForEachStandingReservation(const ASMassMonsterBodyCollision::FBody& Standing, const FTransform& Transform,
		const FASMassMonsterProneTraversalConfigFragment* Profile,
		TFunctionRef<void(const ASMassMonsterBodyCollision::FBody&)> Visitor);
}

/** Entity Config에 보관하는 몬스터 종류별 표현 리소스다. */
USTRUCT()
struct APOCALYPSESURVIVAL_API FASMassMonsterPresentationConfigFragment : public FMassConstSharedFragment
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Skeletal")
	TObjectPtr<USkeletalMesh> SkeletalMesh;

	UPROPERTY(EditAnywhere, Category = "Skeletal")
	TObjectPtr<UAnimSequence> IdleAnimation;

	UPROPERTY(EditAnywhere, Category = "Skeletal")
	TObjectPtr<UAnimSequence> WalkAnimation;

	UPROPERTY(EditAnywhere, Category = "Skeletal")
	TObjectPtr<UAnimSequence> AttackAnimation;

	UPROPERTY(EditAnywhere, Category = "Skeletal")
	TObjectPtr<UAnimSequence> DeathAnimation;

	UPROPERTY(EditAnywhere, Category = "Skeletal")
	TObjectPtr<UAnimSequence> RunAnimation;

	UPROPERTY(EditAnywhere, Category = "Skeletal")
	TObjectPtr<UAnimSequence> DownedLoopAnimation;

	UPROPERTY(EditAnywhere, Category = "Skeletal")
	TObjectPtr<UAnimSequence> GetUpAnimation;

	UPROPERTY(EditAnywhere, Category = "Skeletal")
	TObjectPtr<UAnimSequence> CastAnimation;

	UPROPERTY(EditAnywhere, Category = "VAT|Blend", meta = (ClampMin = "0.0", Units = "s"))
	float BlendDuration = 0.15f;

	UPROPERTY(EditAnywhere, Category = "VAT|Blend", meta = (ClampMin = "0.0", Units = "s"))
	float AttackBlendDuration = 0.08f;

	UPROPERTY(EditAnywhere, Category = "VAT|Blend", meta = (ClampMin = "0.0", Units = "s"))
	float DeathBlendDuration = 0.1f;

	UPROPERTY(EditAnywhere, Category = "VAT")
	bool bUseExtendedVATCustomData = false;

	/** ISM 메시와 같은 세트로 생성한 VAT 데이터. 정적 ISM을 쓰는 종류는 비워 둔다. */
	UPROPERTY(EditAnywhere, Category = "VAT")
	TObjectPtr<UAnimToTextureDataAsset> VertexAnimation;

	/** 외부 SkeletalMesh의 Material을 수정하지 않고 덮어쓸 프로젝트 소유 Material이다. */
	UPROPERTY(EditAnywhere, Category = "Material")
	TObjectPtr<UMaterialInterface> OverrideMaterial;

	UPROPERTY(EditAnywhere, Category = "Material")
	TObjectPtr<UTexture> DiffuseTexture;

	UPROPERTY(EditAnywhere, Category = "Material")
	FName DiffuseTextureParameter = TEXT("DiffuseTexture");

	UPROPERTY(EditAnywhere, Category = "Material")
	FName ColorParameter = TEXT("Color");

	UPROPERTY(EditAnywhere, Category = "Material")
	FName EnrageParameter;

	UPROPERTY(EditAnywhere, Category = "Material")
	FLinearColor BaseColor = FLinearColor::White;

	UPROPERTY(EditAnywhere, Category = "Material")
	FLinearColor HitFlashColor = FLinearColor(1.0f, 0.03f, 0.03f, 1.0f);

	UPROPERTY(EditAnywhere, Category = "Material", meta = (ClampMin = "0.0", Units = "s"))
	float HitFlashDuration = 0.12f;

	/** Mass Entity의 지면 기준 Skeletal Mesh 상대 Transform. 연결된 VAT ISM도 이 Scale을 사용한다. */
	UPROPERTY(EditAnywhere, Category = "Transform")
	FTransform MeshRelativeTransform = FTransform::Identity;

	/** Clearance above the ground for the prone pose. Zero uses the measured height when available. */
	UPROPERTY(EditAnywhere, Category = "Transform", meta = (ClampMin = "0.0", Units = "cm"))
	float ProneClearanceHeight = 0.0f;

	/** 복제 클라이언트에서는 Behavior 대신 위치 변화량으로 Walk를 판별할 때 사용한다. */
	UPROPERTY(EditAnywhere, Category = "Animation", meta = (ClampMin = "0.0", Units = "cm/s"))
	float WalkSpeedThreshold = 10.0f;

	UAnimSequence* GetAnimation(EASMassMonsterVATClip Clip) const;
	int32 GetVATAnimationIndex(EASMassMonsterVATClip Clip) const;
};

struct FASMassMonsterVATPoseSample
{
	float Frame = 0.0f;
	float BlendFrame = 0.0f;
	float BlendWeight = 0.0f;
};

/** Local history of the pose actually queued for an ISM, independent of the animation clock. */
struct FASMassMonsterVATRenderHistory
{
	FASMassMonsterVATPoseSample SubmittedPose;
	FASMassMonsterVATPoseSample PreviousPose;
	FObjectKey Component;
	FObjectKey Source;
	FObjectKey Atlas;
	uint64 EngineFrame = MAX_uint64;
	int32 InstanceId = INDEX_NONE;
	int16 ComponentBatchRevision = 0;
	bool bPreviousPoseValid = false;
};

/** 표현 종류가 바뀌어도 Entity에 유지되는 로컬 재생 상태. */
USTRUCT()
struct FASMassMonsterVATPlaybackFragment : public FMassFragment
{
	GENERATED_BODY()

	FASMassMonsterVATRenderHistory RenderHistory;
	FVector PreviousLocation = FVector::ZeroVector;
	float PlaybackTime = 0.0f;
	float Frame = 0.0f;
	EASMassMonsterVATClip Clip = EASMassMonsterVATClip::Idle;
	EASMassMonsterVATClip PreviousClip = EASMassMonsterVATClip::Idle;
	float PreviousPlaybackTime = 0.0f;
	float PreviousFrame = 0.0f;
	float PreviousWeight = 0.0f;
	float BlendTimeRemaining = 0.0f;
	float ActiveBlendDuration = 0.0f;
	float HitFlashTimeRemaining = 0.0f;
	float HitFlashAmount = 0.0f;
	float EnrageAmount = 0.0f;
	EASMassMonsterVisualState ExplicitVisualState = EASMassMonsterVisualState::Automatic;
	double ExplicitVisualStartTimeSeconds = 0.0;
	uint8 AttackSequence = 0;
	uint8 ReactionSequence = 0;
	uint8 DamageSequence = 0;
	bool bHasPreviousLocation = false;
	bool bAttackInterrupted = false;
};
