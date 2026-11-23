#include "Misc/AutomationTest.h"
#include "Player/PlayerCamera.h"
#include "UI/HUD/GuideTooltipPlacement.h"
#include "UI/HUD/PanelIntroOverlayWidget.h"
#include "UI/Element/Common/GuideTooltipWidget.h"
#include "UI/HUD/GuideHoleTransition.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRGuideHoleTransitionTest,
	"CGR.GuideTooltip.HoleTransition",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRGuideHoleTransitionTest::RunTest(const FString& Parameters)
{
	FGuideHoleTransition Motion;
	FVector2D Center(100.f, 200.f);
	FVector2D Half(40.f, 60.f);
	Motion.Advance(Center, Half, 0.f);
	TestTrue(TEXT("first target appears without flying from origin"), Motion.IsSettled());
	Motion.Retarget();
	Center = FVector2D(900.f, 600.f);
	Half = FVector2D(160.f, 100.f);
	Motion.Advance(Center, Half, 0.f);
	TestEqual(TEXT("target change starts at visible center"), Center, FVector2D(100.f, 200.f));
	TestEqual(TEXT("target change starts at visible size"), Half, FVector2D(40.f, 60.f));
	TestFalse(TEXT("moving target is not yet actionable"), Motion.IsSettled());
	Center = FVector2D(900.f, 600.f);
	Half = FVector2D(160.f, 100.f);
	Motion.Advance(Center, Half, 0.12f);
	TestTrue(TEXT("center travels between targets"), Center.X > 100.f && Center.X < 900.f);
	TestTrue(TEXT("size morphs between targets"), Half.X > 40.f && Half.X < 160.f);
	const FVector2D VisibleCenter = Center;
	const FVector2D VisibleHalf = Half;
	Motion.Retarget();
	Center = FVector2D(300.f, 100.f);
	Half = FVector2D(70.f, 30.f);
	Motion.Advance(Center, Half, 0.f);
	TestEqual(TEXT("interrupted move continues from visible center"), Center, VisibleCenter);
	TestEqual(TEXT("interrupted move continues from visible size"), Half, VisibleHalf);
	Center = FVector2D(320.f, 120.f);
	Half = FVector2D(72.f, 32.f);
	Motion.Advance(Center, Half, 0.3f);
	TestTrue(TEXT("moving destination cannot prolong fixed transition"), Motion.IsSettled());
	TestEqual(TEXT("arrives at current destination"), Center, FVector2D(320.f, 120.f));
	TestEqual(TEXT("arrives at current size"), Half, FVector2D(72.f, 32.f));
	Motion.Reset();
	Center = FVector2D(1500.f, 800.f);
	Half = FVector2D(100.f, 80.f);
	Motion.Advance(Center, Half, 0.f);
	TestEqual(TEXT("reopening never flies from a hidden old target"), Center, FVector2D(1500.f, 800.f));
	TestTrue(TEXT("reopening is settled"), Motion.IsSettled());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRGuideTooltipRevealTest,
	"CGR.GuideTooltip.RevealLifecycle",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRGuideTooltipRevealTest::RunTest(const FString& Parameters)
{
	UGuideTooltipWidget* Tip = NewObject<UGuideTooltipWidget>();
	const FText Line = FText::FromString(TEXT("first hint"));
	Tip->SetContent(FText::GetEmpty(), Line);
	Tip->AdvanceReveal(0.21f);
	const float MidOpacity = Tip->GetRenderOpacity();
	TestTrue(TEXT("hint fades in"), MidOpacity > 0.f && MidOpacity < 1.f);
	TestFalse(TEXT("polling same content preserves reveal"), Tip->SetContent(FText::GetEmpty(), Line));
	Tip->AdvanceReveal(0.26f);
	TestEqual(TEXT("repeated polling can finish reveal"), Tip->GetRenderOpacity(), 1.f);
	TestEqual(TEXT("settled hint stops moving"), Tip->GetRenderTransform().Translation, FVector2D::ZeroVector);
	Tip->HideGuide();
	TestEqual(TEXT("unresolved target hides hint"), Tip->GetVisibility(), ESlateVisibility::Collapsed);
	Tip->AdvanceReveal(0.f);
	TestEqual(TEXT("reappearing hint starts transparent"), Tip->GetRenderOpacity(), 0.f);
	Tip->AdvanceReveal(0.5f);
	Tip->SetContent(FText::GetEmpty(), FText::FromString(TEXT("next hint")));
	Tip->AdvanceReveal(0.f);
	TestEqual(TEXT("new content gets its own reveal"), Tip->GetRenderOpacity(), 0.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRGuideTooltipPositionTest,
	"CGR.GuideTooltip.Position",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRGuideTooltipPositionTest::RunTest(const FString& Parameters)
{
	const FVector2D Screen(2304.0f, 1440.0f);
	const FVector2D Tip(600.0f, 200.0f);
	const FVector2D AnchorSize(268.0f, 74.0f);

	{
		// 화면 중앙 대상 + 꼬리 위 = 툴팁이 대상 아래, 가로 중앙정렬
		const FVector2D P = ComputeGuideTooltipPosition(
			FVector2D(1152.0f, 400.0f), AnchorSize, Tip,
			EGuideTooltipDir::Up, Screen, 72.0f, 30.0f);
		TestEqual(TEXT("중앙정렬 X"), P.X, 852.0);            // 1152 - 300
		TestEqual(TEXT("대상 아래 Y"), P.Y, 467.0);           // 400 + 37 + 30
	}
	{
		// 좌단 대상 — 툴팁 좌변이 안전 여백으로 밀린다
		const FVector2D P = ComputeGuideTooltipPosition(
			FVector2D(120.0f, 400.0f), AnchorSize, Tip,
			EGuideTooltipDir::Up, Screen, 72.0f, 30.0f);
		TestEqual(TEXT("좌측 클램프"), P.X, 72.0);
	}
	{
		// 우단 대상 — 툴팁 우변이 안전 여백으로 밀린다
		const FVector2D P = ComputeGuideTooltipPosition(
			FVector2D(2200.0f, 400.0f), AnchorSize, Tip,
			EGuideTooltipDir::Up, Screen, 72.0f, 30.0f);
		TestEqual(TEXT("우측 클램프"), P.X, 1632.0);          // 2304 - 72 - 600
	}
	{
		// 아래꼬리 = 툴팁이 대상 위. 높이만큼 빼야 대상에 붙는다(목업에서 실제로 틀렸던 지점)
		const FVector2D P = ComputeGuideTooltipPosition(
			FVector2D(1152.0f, 1200.0f), FVector2D(150.0f, 144.0f), Tip,
			EGuideTooltipDir::Down, Screen, 72.0f, 30.0f);
		TestEqual(TEXT("대상 위에 바닥이 붙는다"), P.Y, 898.0);  // 1200 - 72 - 30 - 200
	}
	{
		// 툴팁이 화면보다 크면 좌상단 안전 여백 고정 (음수 좌표 금지)
		const FVector2D P = ComputeGuideTooltipPosition(
			FVector2D(1152.0f, 720.0f), AnchorSize, FVector2D(4000.0f, 3000.0f),
			EGuideTooltipDir::Up, Screen, 72.0f, 30.0f);
		TestEqual(TEXT("과대 툴팁 X"), P.X, 72.0);
		TestEqual(TEXT("과대 툴팁 Y"), P.Y, 72.0);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGRGuideTooltipAdjacentTest,
	"CGR.GuideTooltip.AdjacentPlacement",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRGuideTooltipAdjacentTest::RunTest(const FString& Parameters)
{
	const FVector2D Screen(1920., 1080.);
	const FVector2D Tip(424., 164.);
	struct FCase
	{
		FVector2D Center;
		FVector2D Anchor;
		EGuideTooltipDir Preferred;
		EGuideTooltipDir Expected;
		FVector2D Position;
	};
	const FCase Cases[] = {
		{FVector2D(960., 540.), FVector2D(200., 100.), EGuideTooltipDir::Left, EGuideTooltipDir::Left, FVector2D(1090., 458.)},
		{FVector2D(1720., 540.), FVector2D(200., 100.), EGuideTooltipDir::Left, EGuideTooltipDir::Right, FVector2D(1166., 458.)},
		{FVector2D(960., 540.), FVector2D(1300., 100.), EGuideTooltipDir::Left, EGuideTooltipDir::Up, FVector2D(748., 620.)},
		{FVector2D(960., 900.), FVector2D(1300., 100.), EGuideTooltipDir::Left, EGuideTooltipDir::Down, FVector2D(748., 656.)},
		{FVector2D(960., 540.), FVector2D(200., 100.), EGuideTooltipDir::Down, EGuideTooltipDir::Down, FVector2D(748., 296.)},
		{FVector2D(600., 120.), FVector2D(200., 100.), EGuideTooltipDir::Left, EGuideTooltipDir::Left, FVector2D(730., 72.)},
	};
	for (const FCase& Case : Cases)
	{
		const FGuideTooltipLayout Result = ResolveGuideTooltipLayout(
			Case.Preferred, Case.Center, Case.Anchor, Tip, Screen, 72.f, 30.f);
		TestTrue(TEXT("a fitting side is found"), Result.bFitsSafeArea);
		TestEqual(TEXT("first fitting side or explicit preference"), Result.Direction, Case.Expected);
		TestEqual(TEXT("adjacent position with only cross-axis screen slide"), Result.Position, Case.Position);
		TestTrue(TEXT("bubble stays within the safe screen"), Result.Position.X >= 72. && Result.Position.Y >= 72.
			&& Result.Position.X + Tip.X <= 1848. && Result.Position.Y + Tip.Y <= 1008.);
		const FVector2D Half = Case.Anchor * 0.5;
		TestTrue(TEXT("bubble never covers its target"), Result.Position.X >= Case.Center.X + Half.X
			|| Result.Position.X + Tip.X <= Case.Center.X - Half.X
			|| Result.Position.Y >= Case.Center.Y + Half.Y || Result.Position.Y + Tip.Y <= Case.Center.Y - Half.Y);
	}
	// t20_tut 0078: 물리 좌표를 DPI 0.75로 나눈 값이며 오른쪽 선호에도 실제 공간은 부족하다.
	for (const double Width : {2560., 3120.})
	{
		const double Shift = (Width - 2560.) * 0.5;
		const FGuideTooltipLayout Result = ResolveGuideTooltipLayout(EGuideTooltipDir::Left,
			FVector2D(1925.67 + Shift, 1199.93), FVector2D(623.6, 174.8), FVector2D(565.33, 218.4),
			FVector2D(Width, 1440.), 72.f, 30.f);
		TestTrue(TEXT("M7 start bubble fits at both captured and estimated wide widths"), Result.bFitsSafeArea);
		TestEqual(TEXT("M7 right preference falls back left when the screen is full"), Result.Direction, EGuideTooltipDir::Right);
	}
	{
		const FGuideTooltipLayout Result = ResolveGuideTooltipLayout(EGuideTooltipDir::Left,
			FVector2D(960., 540.), FVector2D(1700., 800.), Tip, Screen, 72.f, 30.f);
		TestFalse(TEXT("no adjacent space is reported instead of covering the target"), Result.bFitsSafeArea);
		TestEqual(TEXT("no-fit fallback is not pushed onto the primary axis"), Result.Position.X, 1840.);
	}
	{
		const FGuideTooltipLayout Result = ResolveGuideTooltipLayout(EGuideTooltipDir::Up,
			FVector2D(960., 540.), FVector2D(200., 100.), FVector2D(1900., 164.), Screen, 72.f, 30.f);
		TestFalse(TEXT("cross-axis overflow cannot be declared a fit"), Result.bFitsSafeArea);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRGuideTailOffsetTest,
	"CGR.GuideTooltip.TailOffset",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRGuideTailOffsetTest::RunTest(const FString& Parameters)
{
	// 툴팁 폭 600, 시작 852, 대상 중심 1152 → 꼬리는 정중앙(300 - 15 = 285)
	TestEqual(TEXT("클램프 없으면 대상 정렬"),
		ComputeGuideTailOffset(1152.0f, 852.0f, 600.0f, 30.0f, 24.0f), 285.0f);

	// 툴팁이 오른쪽으로 밀린 경우 — 꼬리는 왼쪽 코너 인셋까지만
	TestEqual(TEXT("좌측 코너 인셋 클램프"),
		ComputeGuideTailOffset(100.0f, 72.0f, 600.0f, 30.0f, 24.0f), 24.0f);

	// 툴팁이 왼쪽으로 밀린 경우 — 꼬리는 오른쪽 코너 인셋까지만
	TestEqual(TEXT("우측 코너 인셋 클램프"),
		ComputeGuideTailOffset(2280.0f, 1632.0f, 600.0f, 30.0f, 24.0f), 546.0f);  // 600 - 24 - 30

	// 툴팁이 꼬리보다 좁은 병리 케이스에서도 인셋 아래로 안 내려간다
	TestEqual(TEXT("과소 툴팁 안전"),
		ComputeGuideTailOffset(100.0f, 90.0f, 40.0f, 30.0f, 24.0f), 24.0f);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRGuideTailPlacementTest,
	"CGR.GuideTooltip.TailPlacement",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRGuideTailPlacementTest::RunTest(const FString& Parameters)
{
	// 각 방향의 기대 모서리는 ComputeGuideTooltipPosition 이 툴팁을 어디에 놓는지에서 나온다.
	// 툴팁이 대상 반대편에 놓이므로 꼬리는 대상 쪽 모서리에 붙어야 한다.
	{
		// Up = 대상이 위 → 툴팁은 아래 → 꼬리는 툴팁 위쪽 모서리, 가로로 미끄러짐
		const FGuideTailPlacement P = ResolveGuideTailPlacement(EGuideTooltipDir::Up);
		TestEqual(TEXT("Up 각도"), P.Angle, 0.0f);
		TestEqual(TEXT("Up 앵커 X"), P.AnchorPoint.X, 0.0);
		TestEqual(TEXT("Up 앵커 Y"), P.AnchorPoint.Y, 0.0);
		TestEqual(TEXT("Up 얼라인 X"), P.Alignment.X, 0.0);
		TestEqual(TEXT("Up 얼라인 Y"), P.Alignment.Y, 0.0);
		TestTrue(TEXT("Up 은 가로축 미끄러짐"), P.bAlongX);
	}
	{
		// Down = 대상이 아래 → 툴팁은 위 → 꼬리는 툴팁 **아래쪽** 모서리 (교차축 0 고정이 틀렸던 지점)
		const FGuideTailPlacement P = ResolveGuideTailPlacement(EGuideTooltipDir::Down);
		TestEqual(TEXT("Down 각도"), P.Angle, 180.0f);
		TestEqual(TEXT("Down 앵커 X"), P.AnchorPoint.X, 0.0);
		TestEqual(TEXT("Down 앵커 Y"), P.AnchorPoint.Y, 1.0);
		TestEqual(TEXT("Down 얼라인 X"), P.Alignment.X, 0.0);
		TestEqual(TEXT("Down 얼라인 Y"), P.Alignment.Y, 1.0);
		TestTrue(TEXT("Down 은 가로축 미끄러짐"), P.bAlongX);
	}
	{
		// Left = 대상이 왼쪽 → 툴팁은 오른쪽 → 꼬리는 툴팁 왼쪽 모서리, 세로로 미끄러짐
		const FGuideTailPlacement P = ResolveGuideTailPlacement(EGuideTooltipDir::Left);
		TestEqual(TEXT("Left 각도"), P.Angle, 270.0f);
		TestEqual(TEXT("Left 앵커 X"), P.AnchorPoint.X, 0.0);
		TestEqual(TEXT("Left 앵커 Y"), P.AnchorPoint.Y, 0.0);
		TestEqual(TEXT("Left 얼라인 X"), P.Alignment.X, 0.0);
		TestEqual(TEXT("Left 얼라인 Y"), P.Alignment.Y, 0.0);
		TestFalse(TEXT("Left 는 세로축 미끄러짐"), P.bAlongX);
	}
	{
		// Right = 대상이 오른쪽 → 툴팁은 왼쪽 → 꼬리는 툴팁 **오른쪽** 모서리 (교차축 0 고정이 틀렸던 지점)
		const FGuideTailPlacement P = ResolveGuideTailPlacement(EGuideTooltipDir::Right);
		TestEqual(TEXT("Right 각도"), P.Angle, 90.0f);
		TestEqual(TEXT("Right 앵커 X"), P.AnchorPoint.X, 1.0);
		TestEqual(TEXT("Right 앵커 Y"), P.AnchorPoint.Y, 0.0);
		TestEqual(TEXT("Right 얼라인 X"), P.Alignment.X, 1.0);
		TestEqual(TEXT("Right 얼라인 Y"), P.Alignment.Y, 0.0);
		TestFalse(TEXT("Right 는 세로축 미끄러짐"), P.bAlongX);
	}

	// 앵커와 얼라인먼트가 어긋나면 꼬리가 모서리 밖으로 튀어나온다 ― 네 방향 모두 같아야 한다
	const EGuideTooltipDir AllDirs[] = {
		EGuideTooltipDir::Up, EGuideTooltipDir::Down,
		EGuideTooltipDir::Left, EGuideTooltipDir::Right };
	for (const EGuideTooltipDir Dir : AllDirs)
	{
		const FGuideTailPlacement P = ResolveGuideTailPlacement(Dir);
		TestEqual(TEXT("앵커 X == 얼라인 X"), P.Alignment.X, P.AnchorPoint.X);
		TestEqual(TEXT("앵커 Y == 얼라인 Y"), P.Alignment.Y, P.AnchorPoint.Y);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRGuideTooltipSideTest,
	"CGR.GuideTooltip.Side",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRGuideTooltipSideTest::RunTest(const FString& Parameters)
{
	const FVector2D Screen(2304.0, 1440.0);
	const FVector2D Tip(600.0, 200.0);
	const FVector2D Anchor(206.0, 86.0);   // Bar 150x30 + 스포트라이트 패딩 28 사방 → half (103, 43)
	const float Margin = 72.0f;
	const float Gap = 30.0f;

	auto Side = [&](EGuideTooltipDir Preferred, const FVector2D& Center, const FVector2D& TipSize)
	{
		return static_cast<int32>(
			ResolveGuideTooltipSide(Preferred, Center, Anchor, TipSize, Screen, Margin, Gap));
	};
	const int32 Up = static_cast<int32>(EGuideTooltipDir::Up);
	const int32 Down = static_cast<int32>(EGuideTooltipDir::Down);
	const int32 Left = static_cast<int32>(EGuideTooltipDir::Left);
	const int32 Right = static_cast<int32>(EGuideTooltipDir::Right);

	// ===== 자리가 있으면 선호 유지 =====
	TestEqual(TEXT("중앙 Right 유지"),  Side(EGuideTooltipDir::Right, FVector2D(1152.0, 720.0), Tip), Right);
	TestEqual(TEXT("중앙 Left 유지"),   Side(EGuideTooltipDir::Left,  FVector2D(1152.0, 720.0), Tip), Left);
	TestEqual(TEXT("상단 Up 유지"),     Side(EGuideTooltipDir::Up,    FVector2D(1152.0, 100.0), Tip), Up);
	TestEqual(TEXT("하단 Down 유지"),   Side(EGuideTooltipDir::Down,  FVector2D(1152.0, 1300.0), Tip), Down);

	// ===== 자리가 없으면 오른쪽·왼쪽·아래·위 순서로 =====
	// 좌단 건물 + Right(툴팁 왼쪽) = -583 → 클램프 72 라 Bar 를 덮는다
	TestEqual(TEXT("좌단이면 Right→Left"), Side(EGuideTooltipDir::Right, FVector2D(150.0, 720.0), Tip), Left);
	// 우단 건물 + Left(툴팁 오른쪽) = 2333+600 → 오른쪽 안전선 초과
	TestEqual(TEXT("우단이면 Left→Right"), Side(EGuideTooltipDir::Left,  FVector2D(2200.0, 720.0), Tip), Right);
	TestEqual(TEXT("하단이면 오른쪽부터 재시도"), Side(EGuideTooltipDir::Up, FVector2D(1300.0, 1300.0), Tip), Left);
	TestEqual(TEXT("상단이면 오른쪽부터 재시도"), Side(EGuideTooltipDir::Down, FVector2D(1152.0, 120.0), Tip), Left);

	// ===== 모든 방향이 불가하면 선호 유지, Layout의 bFitsSafeArea는 false =====
	TestEqual(TEXT("과대 툴팁은 선호 유지"),
		Side(EGuideTooltipDir::Right, FVector2D(1152.0, 720.0), FVector2D(2400.0, 200.0)), Right);

	// ===== 미끄러짐 축의 클램프는 뒤집을 이유가 아니다 =====
	// 하단 대상 + Left 는 Y 가 클램프되지만 꼬리(Y축)가 보정하므로 방향은 그대로
	TestEqual(TEXT("교차축 클램프는 무시"), Side(EGuideTooltipDir::Left, FVector2D(1152.0, 1400.0), Tip), Left);

	// ===== 회귀 근거 — 뒤집기 전에는 실제로 대상을 덮었다 =====
	{
		const FVector2D Center(150.0, 720.0);
		const double HoleRight = Center.X + Anchor.X * 0.5;   // 253
		const FVector2D Bad = ComputeGuideTooltipPosition(
			Center, Anchor, Tip, EGuideTooltipDir::Right, Screen, Margin, Gap);
		TestEqual(TEXT("뒤집기 전엔 안전선에 박힌다"), Bad.X, 72.0);
		TestTrue(TEXT("그 자리는 구멍을 가로지른다"), Bad.X < HoleRight && (Bad.X + Tip.X) > Center.X);

		const FVector2D Good = ComputeGuideTooltipPosition(
			Center, Anchor, Tip, EGuideTooltipDir::Left, Screen, Margin, Gap);
		TestTrue(TEXT("뒤집으면 구멍 오른쪽 바깥"), Good.X >= HoleRight);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGRCameraFocusSettleTest,
	"CGR.Camera.FocusSettle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGRCameraFocusSettleTest::RunTest(const FString& Parameters)
{
	const float Settle = 0.6f;
	const float LocTol = 50.f;
	const float ZoomTol = 0.01f;

	// 이동 중이 아니면 무조건 도착 ― 취소(StopCameraTransition)·미시작 경로가 여기로 빠진다
	TestTrue(TEXT("미이동"), ShouldTreatFocusAsSettled(false, 0.f, Settle, 99999.f, LocTol, 1.f, ZoomTol));

	// 시간이 주 판정 ― 아직 멀어도 0.6초면 통과(83% 도착)
	TestTrue(TEXT("경계 0.6초"), ShouldTreatFocusAsSettled(true, 0.6f, Settle, 5000.f, LocTol, 0.5f, ZoomTol));
	TestTrue(TEXT("0.6초 초과"), ShouldTreatFocusAsSettled(true, 2.0f, Settle, 5000.f, LocTol, 0.5f, ZoomTol));
	TestFalse(TEXT("0.6초 직전 + 멀다"), ShouldTreatFocusAsSettled(true, 0.599f, Settle, 5000.f, LocTol, 0.5f, ZoomTol));

	// 거리 보조 탈출로 ― 짧은 이동은 시간을 안 기다린다
	TestTrue(TEXT("가까우면 즉시"), ShouldTreatFocusAsSettled(true, 0.f, Settle, 10.f, LocTol, 0.001f, ZoomTol));

	// 한 축만 만족하면 보조 탈출로는 안 열린다(둘 다여야 한다)
	TestFalse(TEXT("위치만 가까움"), ShouldTreatFocusAsSettled(true, 0.f, Settle, 10.f, LocTol, 0.5f, ZoomTol));
	TestFalse(TEXT("줌만 가까움"), ShouldTreatFocusAsSettled(true, 0.f, Settle, 5000.f, LocTol, 0.001f, ZoomTol));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRPanelIntroAnchorActionTest,
	"CGR.GuideTooltip.AnchorAction",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRPanelIntroAnchorActionTest::RunTest(const FString& Parameters)
{
	const float Timeout = 0.5f;

	// 해결됐고 사각형도 유효 = 그린다
	TestEqual(TEXT("정상 앵커"),
		ResolvePanelIntroAnchorAction(true, true, 0.0f, Timeout),
		EPanelIntroAnchorAction::Draw);

	// 레이아웃 전 1~2프레임 ― 진짜 앵커도 여기 걸린다. 기다려야 한다
	TestEqual(TEXT("레이아웃 전은 대기"),
		ResolvePanelIntroAnchorAction(true, false, 0.016f, Timeout),
		EPanelIntroAnchorAction::Wait);

	// 상한을 넘도록 못 잡으면 화면에 없는 앵커다 ― 건너뛴다
	TestEqual(TEXT("상한 초과는 스킵"),
		ResolvePanelIntroAnchorAction(true, false, 0.6f, Timeout),
		EPanelIntroAnchorAction::Skip);

	// 앵커 자체를 못 찾은 경우도 같은 상한을 탄다
	TestEqual(TEXT("미해결 앵커도 상한 적용"),
		ResolvePanelIntroAnchorAction(false, false, 0.6f, Timeout),
		EPanelIntroAnchorAction::Skip);

	// 경계값 ― 같으면 아직 대기(초과해야 스킵)
	TestEqual(TEXT("경계는 대기"),
		ResolvePanelIntroAnchorAction(true, false, Timeout, Timeout),
		EPanelIntroAnchorAction::Wait);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
