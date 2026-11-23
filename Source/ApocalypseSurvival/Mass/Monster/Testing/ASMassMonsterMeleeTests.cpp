#include "Misc/AutomationTest.h"

#include "Mass/Monster/Data/ASMassMonsterFragments.h"
#include "Mass/Monster/Data/Combat/ASMassMonsterMeleeFragments.h"
#include "Mass/Monster/Subsystems/ASMassMonsterEngagementSubsystem.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FASMassMonsterMeleeGeometryTest,
	"AS.Mass.Monster.Melee.Geometry",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASMassMonsterMeleeGeometryTest::RunTest(const FString& Parameters)
{
	const FVector Origin = FVector::ZeroVector;
	const FVector Forward = FVector::ForwardVector;
	constexpr float Range = 180.0f;
	constexpr float TargetRadius = 40.0f;
	constexpr float FullAngle = 90.0f;

	TestTrue(TEXT("정면 공격 범위의 대상은 적중한다."),
		ASMassMonsterMelee::IsPointInsideAttackCone(
			FVector(180.0f, 0.0f, 0.0f), TargetRadius, Origin, Forward, Range, FullAngle));
	TestFalse(TEXT("선딜 중 측면으로 회피한 대상은 빗나간다."),
		ASMassMonsterMelee::IsPointInsideAttackCone(
			FVector(80.0f, 180.0f, 0.0f), TargetRadius, Origin, Forward, Range, FullAngle));
	TestFalse(TEXT("공격자 뒤로 이동한 대상은 빗나간다."),
		ASMassMonsterMelee::IsPointInsideAttackCone(
			FVector(-100.0f, 0.0f, 0.0f), TargetRadius, Origin, Forward, Range, FullAngle));
	TestFalse(TEXT("확장 반경까지 벗어난 대상은 빗나간다."),
		ASMassMonsterMelee::IsPointInsideAttackCone(
			FVector(221.0f, 0.0f, 0.0f), TargetRadius, Origin, Forward, Range, FullAngle));

	FASMassMonsterCombatFragment Combat;
	Combat.BeginAttack(EASMassMonsterAttackState::Windup, 12.5, 12.95);
	TestEqual(TEXT("첫 공격 Sequence"), Combat.AttackSequence, static_cast<uint8>(1));
	TestEqual(TEXT("공격 시작 서버 시간"), Combat.AttackStartTimeSeconds, 12.5);
	TestEqual(TEXT("선딜 종료 서버 시간"), Combat.PhaseEndTimeSeconds, 12.95);
	Combat.BeginAttack(EASMassMonsterAttackState::Windup, 20.0, 20.45);
	TestEqual(TEXT("연속 공격 Sequence"), Combat.AttackSequence, static_cast<uint8>(2));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FASMassMonsterMeleeMovementLockTest,
	"AS.Mass.Monster.Melee.MovementLock",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASMassMonsterMeleeMovementLockTest::RunTest(const FString& Parameters)
{
	FASMassMonsterCombatFragment Combat;
	Combat.BeginAttack(EASMassMonsterAttackState::Windup, 10.0, 10.55);
	TestTrue(TEXT("선딜 중 이동을 잠근다."), ASMassMonsterMelee::IsMovementLocked(Combat, 10.25));
	Combat.AttackState = EASMassMonsterAttackState::Executing;
	TestTrue(TEXT("타격 프레임에도 이동을 잠근다."), ASMassMonsterMelee::IsMovementLocked(Combat, 10.55));

	Combat.AttackState = EASMassMonsterAttackState::Recovering;
	Combat.PhaseEndTimeSeconds = 10.85;
	Combat.NextAttackTimeSeconds = 12.0;
	TestTrue(TEXT("회복 자세를 마치기 전까지 이동을 잠근다."), ASMassMonsterMelee::IsMovementLocked(Combat, 10.84));
	TestFalse(TEXT("다음 공격 쿨다운 중에도 회복 종료 시 이동을 재개한다."),
		ASMassMonsterMelee::IsMovementLocked(Combat, 10.85));

	Combat.AttackState = EASMassMonsterAttackState::Ready;
	TestFalse(TEXT("공격이 취소되면 남은 회복 시각으로 이동을 잠그지 않는다."),
		ASMassMonsterMelee::IsMovementLocked(Combat, 10.60));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FASMassMonsterMeleeRingSpacingTest,
	"AS.Mass.Monster.Melee.EngagementRingSpacing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASMassMonsterMeleeRingSpacingTest::RunTest(const FString& Parameters)
{
	constexpr float Radius = 90.0f;
	constexpr float Spacing = 70.0f;
	const int32 NumSlots = ASMassMonsterEngagement::CalculateSlotCount(Radius, Spacing);
	TestTrue(TEXT("타깃 둘레의 물리적 공간이 충분할 때 4개보다 많은 슬롯을 만든다."), NumSlots > 4);
	TestTrue(TEXT("인접 슬롯의 현 길이가 필요한 몸체 간격 이상이다."),
		2.0 * Radius * FMath::Sin(UE_PI / NumSlots) >= Spacing);
	TestTrue(TEXT("슬롯을 하나 더 배치하면 필요한 간격을 침범한다."),
		2.0 * Radius * FMath::Sin(UE_PI / (NumSlots + 1)) < Spacing);
	TestTrue(TEXT("타깃 반경이 커지면 같은 몬스터가 설 수 있는 자리가 늘어난다."),
		ASMassMonsterEngagement::CalculateSlotCount(150.0f, Spacing) > NumSlots);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FASMassMonsterMeleePathBlockingTest,
	"AS.Mass.Monster.Melee.EngagementPathBlocking",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASMassMonsterMeleePathBlockingTest::RunTest(const FString& Parameters)
{
	const FVector Origin = FVector::ZeroVector;
	const FVector TargetSurface(100.0, 0.0, 0.0);
	constexpr float BodyRadius = 32.0f;
	TestTrue(TEXT("공격선 앞을 점유한 몬스터가 타격 경로를 차단한다."),
		ASMassMonsterEngagement::BlocksAttack(Origin, TargetSurface, FVector(50.0, 10.0, 0.0), BodyRadius));
	TestFalse(TEXT("옆 슬롯의 몬스터는 공격 경로를 차단하지 않는다."),
		ASMassMonsterEngagement::BlocksAttack(Origin, TargetSurface, FVector(50.0, 40.0, 0.0), BodyRadius));
	TestFalse(TEXT("타깃 표면 뒤의 몬스터는 공격 경로를 차단하지 않는다."),
		ASMassMonsterEngagement::BlocksAttack(Origin, TargetSurface, FVector(115.0, 0.0, 0.0), BodyRadius));
	TestFalse(TEXT("다른 층의 몬스터는 공격 경로를 차단하지 않는다."),
		ASMassMonsterEngagement::BlocksAttack(Origin, TargetSurface, FVector(50.0, 0.0, 120.0), BodyRadius));
	return true;
}

#endif
