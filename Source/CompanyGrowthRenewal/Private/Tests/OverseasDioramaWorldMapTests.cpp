#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/Image.h"
#include "Components/CanvasPanelSlot.h"
#include "Engine/DataTable.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Entity/OverseasDiorama/OverseasDioramaTypes.h"
#include "Enum/MedallionAnchor.h"
#include "Enum/WidgetType.h"
#include "Framework/Application/SlateApplication.h"
#include "Manager/TableManagerSubsystem.h"
#include "Materials/MaterialInterface.h"
#include "Table/WidgetDataTable.h"
#include "UI/Element/Trade/CountryNameWidget.h"
#include "UI/Panel/WorldMapPanelWidget.h"
#include "UObject/StrongObjectPtr.h"

// 익명 ns 금지 ― 유니티 TU 병합 시 형제 시험 파일의 익명 ns 와 이름이 겹친다.
namespace OverseasDioramaWorldMapTest
{
	static void RunFullEnter(FDioramaViewTransition& Transition)
	{
		Transition.Enter();
		Transition.Tick(FDioramaViewTransition::EnterDelay);
		Transition.Tick(FDioramaViewTransition::EnterDuration);
	}

	static UWorld* FindPlayWorld()
	{
		if (!GEngine)
		{
			return nullptr;
		}
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			UWorld* ContextWorld = Context.World();
			if ((Context.WorldType == EWorldType::PIE || Context.WorldType == EWorldType::Game)
				&& ContextWorld && ContextWorld->GetGameInstance())
			{
				return ContextWorld;
			}
		}
		return nullptr;
	}

	static TSubclassOf<UUserWidget> ResolveCountryNameClass()
	{
		if (const UWorld* PlayWorld = FindPlayWorld())
		{
			if (const UTableManagerSubsystem* Tables = PlayWorld->GetGameInstance()->GetSubsystem<UTableManagerSubsystem>())
			{
				return Tables->GetWidgetClass(EWidgetType::CountryName);
			}
		}
		// 헤드리스 실행에는 게임 인스턴스가 없다 ― 테이블 관리자가 읽는 같은 DT_WidgetClass 행을 EWidgetType 으로 찾는다.
		const UDataTable* WidgetTable = TSoftObjectPtr<UDataTable>(FSoftObjectPath(
			TEXT("/Game/CompanyGrowth/Table/UI/DT_WidgetClass.DT_WidgetClass"))).LoadSynchronous();
		if (!WidgetTable)
		{
			return nullptr;
		}
		TArray<FWidgetDataTable*> Rows;
		WidgetTable->GetAllRows<FWidgetDataTable>(TEXT("OverseasDioramaWorldMapTest"), Rows);
		for (const FWidgetDataTable* Row : Rows)
		{
			if (Row && Row->WidgetType == EWidgetType::CountryName)
			{
				return Row->WidgetClass;
			}
		}
		return nullptr;
	}

	enum class ESetupResult : uint8
	{
		Ready,
		Skipped,
		Failed
	};

	struct FMiniatureFixture
	{
		UWorld* PreviewWorld = nullptr;
		TStrongObjectPtr<UCountryNameWidget> Pin;
		// UWidget 은 Slate 위젯을 약하게만 잡는다 ― 여기서 붙들지 않으면 TakeWidget 직후 사라져 desired 가 0 이 된다.
		TSharedPtr<SWidget> PinSlate;
		TStrongObjectPtr<UTexture2D> Still;
		TStrongObjectPtr<UMaterialInterface> RTMaterial;

		~FMiniatureFixture()
		{
			PinSlate.Reset();
			Pin.Reset();
			if (PreviewWorld)
			{
				if (GEngine)
				{
					GEngine->DestroyWorldContext(PreviewWorld);
				}
				PreviewWorld->DestroyWorld(false);
			}
		}

		ESetupResult Setup(FAutomationTestBase& Test)
		{
			if (!FSlateApplication::IsInitialized())
			{
				Test.AddWarning(TEXT("Slate 가 초기화되지 않은 실행이라 메달리온 레이아웃을 잴 수 없어 건너뜁니다."));
				return ESetupResult::Skipped;
			}
			const TSubclassOf<UUserWidget> PinClass = ResolveCountryNameClass();
			if (!PinClass || !PinClass->IsChildOf(UCountryNameWidget::StaticClass()))
			{
				Test.AddError(TEXT("EWidgetType::CountryName 위젯 클래스를 못 찾았습니다(DT_WidgetClass 확인)."));
				return ESetupResult::Failed;
			}
			RTMaterial.Reset(TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(
				TEXT("/Game/CompanyGrowth/UI/Materials/M_GachaRevealRT.M_GachaRevealRT"))).LoadSynchronous());
			Still.Reset(UTexture2D::CreateTransient(4, 4));
			if (!RTMaterial.IsValid() || !Still.IsValid())
			{
				Test.AddError(TEXT("M_GachaRevealRT 또는 임시 텍스처를 준비하지 못했습니다."));
				return ESetupResult::Failed;
			}

			PreviewWorld = UWorld::CreateWorld(EWorldType::EditorPreview, false);
			if (!PreviewWorld)
			{
				Test.AddError(TEXT("메달리온을 띄울 임시 월드를 만들지 못했습니다."));
				return ESetupResult::Failed;
			}
			if (GEngine)
			{
				GEngine->CreateNewWorldContext(EWorldType::EditorPreview).SetCurrentWorld(PreviewWorld);
			}
			Pin.Reset(CreateWidget<UCountryNameWidget>(PreviewWorld, PinClass));
			if (!Pin.IsValid())
			{
				Test.AddError(TEXT("UIE_CountryName 인스턴스를 만들지 못했습니다."));
				return ESetupResult::Failed;
			}
			if (!Pin->GetWidgetFromName(TEXT("MiniatureImage")))
			{
				Test.AddWarning(TEXT("UIE_CountryName 에 MiniatureImage 가 아직 없습니다(Task 8 저작 전) ― 미니어처 판정을 건너뜁니다."));
				return ESetupResult::Skipped;
			}

			Pin->SetCountryType(ECountryType::Korea);
			Pin->SetCountryName(FText::FromString(TEXT("대한민국")));
			Pin->SetStatusLine(FText::FromString(TEXT("공장 1/3")));
			PinSlate = Pin->TakeWidget();
			Pin->ForceLayoutPrepass();
			return ESetupResult::Ready;
		}

		static FDioramaStillInfo FixtureInfo()
		{
			FDioramaStillInfo Info;
			Info.SizePx = FIntPoint(300, 200);
			Info.PivotPx = FVector2D(150.0, 120.0);
			return Info;
		}

		void ShowMiniature()
		{
			Pin->SetMiniature(Still.Get(), FixtureInfo(), RTMaterial.Get());
			Pin->ForceLayoutPrepass();
		}

		ESlateVisibility VisibilityOf(const TCHAR* WidgetName) const
		{
			const UWidget* Part = Pin->GetWidgetFromName(WidgetName);
			return Part ? Part->GetVisibility() : ESlateVisibility::Collapsed;
		}
	};
}

// ── Task 9: 확대 화면 진행 상태 · 크기 · 탭 ─────────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGROverseasWorldMapEnterCurveTest, "CGR.Overseas.WorldMap.EnterCurve",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FCGROverseasWorldMapEnterCurveTest::RunTest(const FString& Parameters)
{
	FDioramaViewTransition Transition;
	TestEqual(TEXT("before enter map is opaque"), Transition.MapOpacity(), 1.0f);
	Transition.Enter();
	TestFalse(TEXT("delay tick does not end"), Transition.Tick(0.1f));
	TestEqual(TEXT("0.1s delay keeps K at 0"), Transition.K, 0.0f);
	TestEqual(TEXT("view starts 40px low"), Transition.OffsetY(), 40.0f);
	TestFalse(TEXT("enter tick does not end"), Transition.Tick(0.45f));
	TestEqual(TEXT("0.45s reaches K 1"), Transition.K, 1.0f);
	TestEqual(TEXT("view fully opaque"), Transition.ViewOpacity(), 1.0f);
	TestEqual(TEXT("map dims to 0.15"), Transition.MapOpacity(), 0.15f);
	TestEqual(TEXT("view risen"), Transition.OffsetY(), 0.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGROverseasWorldMapExitFasterTest, "CGR.Overseas.WorldMap.ExitFaster",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FCGROverseasWorldMapExitFasterTest::RunTest(const FString& Parameters)
{
	FDioramaViewTransition Transition;
	OverseasDioramaWorldMapTest::RunFullEnter(Transition);
	TestEqual(TEXT("entered"), Transition.K, 1.0f);
	Transition.Exit(false);
	TestTrue(TEXT("exit ends at 0.3s (0.45/1.5)"), Transition.Tick(0.3f));
	TestEqual(TEXT("K back to 0"), Transition.K, 0.0f);
	TestEqual(TEXT("map opaque again"), Transition.MapOpacity(), 1.0f);
	TestFalse(TEXT("end signal fires once"), Transition.Tick(0.016f));
	TestTrue(TEXT("idle after exit"), Transition.IsIdle());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGROverseasWorldMapSwitchCountryTest, "CGR.Overseas.WorldMap.SwitchCountryWhileLive",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FCGROverseasWorldMapSwitchCountryTest::RunTest(const FString& Parameters)
{
	FDioramaViewTransition Transition;
	Transition.Enter();
	Transition.Tick(0.1f);
	Transition.Tick(0.225f);
	TestEqual(TEXT("halfway in"), Transition.K, 0.5f);

	Transition.Enter();
	TestEqual(TEXT("re-enter keeps K"), Transition.K, 0.5f);
	TestFalse(TEXT("no end signal on re-enter"), Transition.Tick(0.0f));
	TestFalse(TEXT("still no end signal while finishing"), Transition.Tick(1.0f));
	TestEqual(TEXT("finishes entering"), Transition.K, 1.0f);
	TestEqual(TEXT("map stays dimmed, not reset"), Transition.MapOpacity(), 0.15f);

	// 나가는 도중 다른 나라를 누르면 지연 없이 그 자리에서 다시 올라온다.
	Transition.Exit(false);
	Transition.Tick(0.15f);
	TestEqual(TEXT("halfway out"), Transition.K, 0.5f);
	Transition.Enter();
	TestFalse(TEXT("re-enter during exit does not end"), Transition.Tick(0.045f));
	TestTrue(TEXT("re-enter during exit resumes without delay"), Transition.K > 0.5f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGROverseasWorldMapCloseWhileLiveTest, "CGR.Overseas.WorldMap.CloseWhileLive",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FCGROverseasWorldMapCloseWhileLiveTest::RunTest(const FString& Parameters)
{
	FDioramaViewTransition Transition;
	OverseasDioramaWorldMapTest::RunFullEnter(Transition);
	Transition.Exit(true);
	TestEqual(TEXT("immediate exit zeroes K"), Transition.K, 0.0f);
	TestEqual(TEXT("immediate exit restores map opacity"), Transition.MapOpacity(), 1.0f);
	TestEqual(TEXT("immediate exit hides view"), Transition.ViewOpacity(), 0.0f);
	TestTrue(TEXT("next tick signals end once"), Transition.Tick(0.016f));
	TestFalse(TEXT("only once"), Transition.Tick(0.016f));
	TestTrue(TEXT("idle"), Transition.IsIdle());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGROverseasWorldMapLiveRectNarrowTest, "CGR.Overseas.WorldMap.LiveRectNarrow",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FCGROverseasWorldMapLiveRectNarrowTest::RunTest(const FString& Parameters)
{
	TestTrue(TEXT("zero geometry defers"), WorldMapDiorama::ClampLiveSize(FVector2D(0.0, 0.0)) == FIntPoint::ZeroValue);
	TestTrue(TEXT("16:10 visible area 1144 wide kept"), WorldMapDiorama::ClampLiveSize(FVector2D(1144.0, 1440.0)) == FIntPoint(1144, 1440));
	TestTrue(TEXT("oversize clamps per axis"), WorldMapDiorama::ClampLiveSize(FVector2D(2400.0, 1600.0)) == FIntPoint(1600, 1440));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGROverseasWorldMapTabToModuleTest, "CGR.Overseas.WorldMap.TabToModule",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FCGROverseasWorldMapTabToModuleTest::RunTest(const FString& Parameters)
{
	TestTrue(TEXT("info tab -> primary"), WorldMapDiorama::ModuleForTab(0, EDioramaModule::Port) == EDioramaModule::Port);
	TestTrue(TEXT("factory tab -> factory"), WorldMapDiorama::ModuleForTab(1, EDioramaModule::Port) == EDioramaModule::Factory);
	TestTrue(TEXT("mine tab -> mine"), WorldMapDiorama::ModuleForTab(2, EDioramaModule::Factory) == EDioramaModule::Mine);
	TestTrue(TEXT("unknown tab -> primary"), WorldMapDiorama::ModuleForTab(99, EDioramaModule::Mine) == EDioramaModule::Mine);
	return true;
}

// ── Task 10: 지도 미니어처(메달리온 그림 모드) ──────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGROverseasWorldMapMiniatureAlignmentTest, "CGR.Overseas.WorldMap.MiniatureAlignment",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FCGROverseasWorldMapMiniatureAlignmentTest::RunTest(const FString& Parameters)
{
	OverseasDioramaWorldMapTest::FMiniatureFixture Fixture;
	const OverseasDioramaWorldMapTest::ESetupResult Setup = Fixture.Setup(*this);
	if (Setup != OverseasDioramaWorldMapTest::ESetupResult::Ready)
	{
		return Setup == OverseasDioramaWorldMapTest::ESetupResult::Skipped;
	}

	TestTrue(TEXT("disc alignment is centre"), Fixture.Pin->GetAnchorAlignment().Equals(FVector2D(0.5, 0.5), 1e-4));
	Fixture.ShowMiniature();
	TestTrue(TEXT("miniature mode on"), Fixture.Pin->HasMiniature());
	const FVector2D Alignment = Fixture.Pin->GetAnchorAlignment();
	TestTrue(*FString::Printf(TEXT("pivot (150,120) in 300x200 -> (0.5,0.6), got %s"), *Alignment.ToString()),
		Alignment.Equals(FVector2D(0.5, 0.6), 1e-4));
	FDioramaStillInfo SmallInfo;
	SmallInfo.SizePx = FIntPoint(96, 80);
	SmallInfo.PivotPx = FVector2D(48, 52);
	Fixture.Pin->SetMiniature(Fixture.Still.Get(), SmallInfo, Fixture.RTMaterial.Get());
	Fixture.Pin->ForceLayoutPrepass();
	const UImage* Image = Cast<UImage>(Fixture.Pin->GetWidgetFromName(TEXT("MiniatureImage")));
	const UCanvasPanelSlot* ImageSlot = Image ? Cast<UCanvasPanelSlot>(Image->Slot) : nullptr;
	if (!TestNotNull(TEXT("miniature canvas slot"), ImageSlot)) { return false; }
	const FVector2D ImageSize = ImageSlot->GetSize();
	TestTrue(TEXT("small mine stays readable"), ImageSize.X >= 128.0);
	TestTrue(TEXT("enlargement preserves image aspect"), FMath::IsNearlyEqual(ImageSize.X / ImageSize.Y, 96.0 / 80.0, 1e-4));
	TestTrue(TEXT("small mine preserves normalized pivot"), Fixture.Pin->GetAnchorAlignment().Equals(FVector2D(0.5, 0.65), 1e-4));
	const FVector2D Desired = Fixture.Pin->GetDesiredSize();
	TestTrue(TEXT("button covers every corner of the enlarged image"), Desired.X >= ImageSize.X - 0.5 && Desired.Y >= ImageSize.Y - 0.5);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGROverseasWorldMapMiniatureHidesDiscTest, "CGR.Overseas.WorldMap.MiniatureHidesDisc",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FCGROverseasWorldMapMiniatureHidesDiscTest::RunTest(const FString& Parameters)
{
	OverseasDioramaWorldMapTest::FMiniatureFixture Fixture;
	const OverseasDioramaWorldMapTest::ESetupResult Setup = Fixture.Setup(*this);
	if (Setup != OverseasDioramaWorldMapTest::ESetupResult::Ready)
	{
		return Setup == OverseasDioramaWorldMapTest::ESetupResult::Skipped;
	}

	Fixture.ShowMiniature();
	TestTrue(TEXT("ring collapsed"), Fixture.VisibilityOf(TEXT("RingImage")) == ESlateVisibility::Collapsed);
	TestTrue(TEXT("disc face collapsed"), Fixture.VisibilityOf(TEXT("BGImage")) == ESlateVisibility::Collapsed);
	TestTrue(TEXT("country code collapsed"), Fixture.VisibilityOf(TEXT("CodeText")) == ESlateVisibility::Collapsed);
	TestTrue(TEXT("miniature Visible (not HitTestInvisible)"), Fixture.VisibilityOf(TEXT("MiniatureImage")) == ESlateVisibility::Visible);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGROverseasWorldMapMiniatureClearTest, "CGR.Overseas.WorldMap.MiniatureClearRestores",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FCGROverseasWorldMapMiniatureClearTest::RunTest(const FString& Parameters)
{
	OverseasDioramaWorldMapTest::FMiniatureFixture Fixture;
	const OverseasDioramaWorldMapTest::ESetupResult Setup = Fixture.Setup(*this);
	if (Setup != OverseasDioramaWorldMapTest::ESetupResult::Ready)
	{
		return Setup == OverseasDioramaWorldMapTest::ESetupResult::Skipped;
	}

	const ESlateVisibility RingBefore = Fixture.VisibilityOf(TEXT("RingImage"));
	const ESlateVisibility FaceBefore = Fixture.VisibilityOf(TEXT("BGImage"));
	const FVector2D DesiredBefore = Fixture.Pin->GetDesiredSize();
	Fixture.ShowMiniature();
	Fixture.Pin->ClearMiniature();
	Fixture.Pin->ForceLayoutPrepass();

	TestFalse(TEXT("miniature mode off"), Fixture.Pin->HasMiniature());
	TestTrue(TEXT("ring visible again"), Fixture.VisibilityOf(TEXT("RingImage")) != ESlateVisibility::Collapsed);
	TestTrue(TEXT("ring visibility restored as authored"), Fixture.VisibilityOf(TEXT("RingImage")) == RingBefore);
	TestTrue(TEXT("disc face restored as authored"), Fixture.VisibilityOf(TEXT("BGImage")) == FaceBefore);
	TestTrue(TEXT("miniature collapsed"), Fixture.VisibilityOf(TEXT("MiniatureImage")) == ESlateVisibility::Collapsed);
	TestTrue(TEXT("alignment back to centre"), Fixture.Pin->GetAnchorAlignment().Equals(FVector2D(0.5, 0.5), 1e-4));
	TestTrue(*FString::Printf(TEXT("desired size back to the disc box %s, got %s"), *DesiredBefore.ToString(),
		*Fixture.Pin->GetDesiredSize().ToString()), Fixture.Pin->GetDesiredSize().Equals(DesiredBefore, 0.5));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGROverseasWorldMapContentSpacingTest, "CGR.Overseas.WorldMap.MiniatureContentSpacing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FCGROverseasWorldMapContentSpacingTest::RunTest(const FString& Parameters)
{
	using namespace OverseasDioramaWorldMapTest;
	FMiniatureFixture Fixture;
	const ESetupResult Setup = Fixture.Setup(*this);
	if (Setup != ESetupResult::Ready) { return Setup == ESetupResult::Skipped; }
	UCountryNameWidget* Pin = Fixture.Pin.Get();
	const auto SlotOf = [Pin](const TCHAR* Name)
	{
		const UWidget* Part = Pin->GetWidgetFromName(Name);
		return Part ? Cast<UCanvasPanelSlot>(Part->Slot) : nullptr;
	};
	const UCanvasPanelSlot* PlateSlot = SlotOf(TEXT("StatusPlate"));
	const UCanvasPanelSlot* ReadySlot = SlotOf(TEXT("ClaimReadyHost"));
	const UCanvasPanelSlot* ProgressSlot = SlotOf(TEXT("ProductionProgressHost"));
	if (!TestNotNull(TEXT("plate"), PlateSlot) || !TestNotNull(TEXT("ready"), ReadySlot)
		|| !TestNotNull(TEXT("progress"), ProgressSlot)) { return false; }
	Pin->SetAnchorSide(EMedallionAnchor::Bottom);
	const double AuthoredGap = PlateSlot->GetPosition().Y;
	const FVector2D ReadyBase = ReadySlot->GetPosition();
	const FVector2D ProgressBase = ProgressSlot->GetPosition();
	FDioramaStillInfo Info = FMiniatureFixture::FixtureInfo();
	Info.ContentBoundsPx = FBox2D(FVector2D(40.0, 20.0), FVector2D(270.0, 160.0));
	Pin->SetMiniature(Fixture.Still.Get(), Info, Fixture.RTMaterial.Get());
	Pin->ForceLayoutPrepass();
	const FVector2D FrameSize = Pin->GetDesiredSize();
	const double Scale = FrameSize.X / Info.SizePx.X;
	FSlateRect Content;
	if (!TestTrue(TEXT("content is measurable"), Pin->GetMiniatureContentBounds(Content))) { return false; }
	TestTrue(TEXT("asymmetric content scales with the unchanged frame"),
		FVector2D(Content.Left, Content.Top).Equals(Info.ContentBoundsPx.Min * Scale, 0.01)
		&& FVector2D(Content.Right, Content.Bottom).Equals(Info.ContentBoundsPx.Max * Scale, 0.01));
	TestTrue(TEXT("geographic pivot is preserved"), Pin->GetAnchorAlignment().Equals(FVector2D(0.5, 0.6), 0.001));
	TestTrue(TEXT("label gap is measured below content, not transparent frame"),
		FMath::IsNearlyEqual(FrameSize.Y + PlateSlot->GetPosition().Y - Content.Bottom, AuthoredGap, 0.01));
	TestTrue(TEXT("ready marker uses content upper-right"), ReadySlot->GetPosition().Equals(
		ReadyBase + FVector2D(Content.Right - FrameSize.X, Content.Top), 0.01));
	TestTrue(TEXT("progress follows content bottom"), ProgressSlot->GetPosition().Equals(
		ProgressBase + FVector2D(0.0, Content.Bottom - FrameSize.Y), 0.01));
	const FVector2D FirstReady = ReadySlot->GetPosition();
	for (int32 Repeat = 0; Repeat < 5; ++Repeat) { Pin->SetMiniature(Fixture.Still.Get(), Info, Fixture.RTMaterial.Get()); }
	TestTrue(TEXT("cached refresh never accumulates spacing"), ReadySlot->GetPosition().Equals(FirstReady, 0.001));
	Info.ContentBoundsPx = FBox2D(FVector2D(50.0, 30.0), FVector2D(250.0, 150.0));
	Pin->SetMiniature(Fixture.Still.Get(), Info, Fixture.RTMaterial.Get());
	Pin->ForceLayoutPrepass();
	Pin->GetMiniatureContentBounds(Content);
	TestTrue(TEXT("new content metadata updates a reused texture"), !ReadySlot->GetPosition().Equals(FirstReady, 0.001)
		&& FVector2D(Content.Right, Content.Bottom).Equals(Info.ContentBoundsPx.Max * Scale, 0.01));
	FSlateRect Focus;
	TestTrue(TEXT("focus excludes transparent top padding"), Pin->GetFocusVisualBounds(Focus)
		&& FMath::IsNearlyEqual(Focus.Top, Content.Top, 0.01));
	Pin->SetLabelOffset(FVector2D(13.0, 0.0));
	TestTrue(TEXT("DT label offset remains additive"), FMath::IsNearlyEqual(PlateSlot->GetPosition().X, 13.0, 0.01));
	Pin->ClearMiniature();
	TestTrue(TEXT("clear restores authored ready and progress slots"), ReadySlot->GetPosition().Equals(ReadyBase, 0.001)
		&& ProgressSlot->GetPosition().Equals(ProgressBase, 0.001));
	TestFalse(TEXT("clear disc has no content bounds"), Pin->GetMiniatureContentBounds(Content));
	Info.ContentBoundsPx = FBox2D(FVector2D(-10.0, 0.0), FVector2D(400.0, 200.0));
	Pin->SetMiniature(Fixture.Still.Get(), Info, Fixture.RTMaterial.Get());
	TestTrue(TEXT("invalid metadata safely falls back to full frame"), Pin->GetMiniatureContentBounds(Content)
		&& FMath::IsNearlyZero(Content.Left) && FMath::IsNearlyZero(Content.Top)
		&& FVector2D(Content.Right, Content.Bottom).Equals(FrameSize, 0.01));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGROverseasWorldMapMiniatureBoundsTest, "CGR.Overseas.WorldMap.MiniatureFocusBounds",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FCGROverseasWorldMapMiniatureBoundsTest::RunTest(const FString& Parameters)
{
	OverseasDioramaWorldMapTest::FMiniatureFixture Fixture;
	const OverseasDioramaWorldMapTest::ESetupResult Setup = Fixture.Setup(*this);
	if (Setup != OverseasDioramaWorldMapTest::ESetupResult::Ready)
	{
		return Setup == OverseasDioramaWorldMapTest::ESetupResult::Skipped;
	}

	Fixture.ShowMiniature();
	const UImage* Image = Cast<UImage>(Fixture.Pin->GetWidgetFromName(TEXT("MiniatureImage")));
	const UCanvasPanelSlot* ImageSlot = Image ? Cast<UCanvasPanelSlot>(Image->Slot) : nullptr;
	if (!TestNotNull(TEXT("miniature canvas slot"), ImageSlot)) { return false; }
	const UWidget* Plate = Fixture.Pin->GetWidgetFromName(TEXT("StatusPlate"));
	const UCanvasPanelSlot* PlateSlot = Plate ? Cast<UCanvasPanelSlot>(Plate->Slot) : nullptr;
	if (!TestNotNull(TEXT("label plate canvas slot"), PlateSlot)) { return false; }
	const FVector2D PinSize = Fixture.Pin->GetDesiredSize();
	const FVector2D ImageSize = ImageSlot->GetSize();
	const FAnchors ImageAnchors = ImageSlot->GetAnchors();
	const FVector2D ImageMin = PinSize * ImageAnchors.Minimum
		+ ImageSlot->GetPosition() - ImageSize * ImageSlot->GetAlignment();
	const FVector2D ImageMax = ImageMin + ImageSize;
	float Gap = 0.0f;
	struct FSideCase
	{
		EMedallionAnchor Side;
		FVector2D Anchor;
		FVector2D Alignment;
		FVector2D Direction;
	};
	const FSideCase Cases[] = {
		{ EMedallionAnchor::Bottom, FVector2D(0.5, 1.0), FVector2D(0.5, 0.0), FVector2D(0.0, 1.0) },
		{ EMedallionAnchor::Top, FVector2D(0.5, 0.0), FVector2D(0.5, 1.0), FVector2D(0.0, -1.0) },
		{ EMedallionAnchor::Left, FVector2D(0.0, 0.5), FVector2D(1.0, 0.5), FVector2D(-1.0, 0.0) },
		{ EMedallionAnchor::Right, FVector2D(1.0, 0.5), FVector2D(0.0, 0.5), FVector2D(1.0, 0.0) }
	};
	for (const FSideCase& Case : Cases)
	{
		Fixture.Pin->SetAnchorSide(Case.Side);
		Fixture.Pin->ForceLayoutPrepass();
		const FString SideName = StaticEnum<EMedallionAnchor>()->GetNameStringByValue(static_cast<int64>(Case.Side));
		const FAnchors Anchors = PlateSlot->GetAnchors();
		TestTrue(SideName + TEXT(" anchors"), Anchors.Minimum.Equals(Case.Anchor, 1e-4)
			&& Anchors.Maximum.Equals(Case.Anchor, 1e-4));
		TestTrue(SideName + TEXT(" alignment"), PlateSlot->GetAlignment().Equals(Case.Alignment, 1e-4));
		TestTrue(SideName + TEXT(" auto size"), PlateSlot->GetAutoSize());
		if (Case.Side == EMedallionAnchor::Bottom)
		{
			Gap = static_cast<float>(PlateSlot->GetPosition().Y);
			TestTrue(TEXT("positive label gap"), Gap > 0.0f);
		}
		TestTrue(SideName + TEXT(" directed position"), PlateSlot->GetPosition().Equals(Case.Direction * Gap, 1e-4));
		const FVector2D PlateSize = Plate->GetDesiredSize();
		TestTrue(SideName + TEXT(" nonzero plate"), PlateSize.X > 0.0 && PlateSize.Y > 0.0);
		const FVector2D PlateMin = PinSize * Anchors.Minimum
			+ PlateSlot->GetPosition() - PlateSize * PlateSlot->GetAlignment();
		const FVector2D PlateMax = PlateMin + PlateSize;
		const bool bSeparated = PlateMax.X <= ImageMin.X || ImageMax.X <= PlateMin.X
			|| PlateMax.Y <= ImageMin.Y || ImageMax.Y <= PlateMin.Y;
		TestTrue(SideName + TEXT(" label and miniature do not overlap"), bSeparated);
		FSlateRect Bounds;
		if (!TestTrue(SideName + TEXT(" focus bounds measurable"), Fixture.Pin->GetFocusVisualBounds(Bounds)))
		{
			continue;
		}
		const FVector2D ExpectedMin(FMath::Min(0.0, FMath::Min(ImageMin.X, PlateMin.X)),
			FMath::Min(0.0, FMath::Min(ImageMin.Y, PlateMin.Y)));
		const FVector2D ExpectedMax(FMath::Max(PinSize.X, FMath::Max(ImageMax.X, PlateMax.X)),
			FMath::Max(PinSize.Y, FMath::Max(ImageMax.Y, PlateMax.Y)));
		TestTrue(SideName + TEXT(" focus includes image and plate"),
			FMath::IsNearlyEqual(Bounds.Left, ExpectedMin.X, 0.5f)
			&& FMath::IsNearlyEqual(Bounds.Top, ExpectedMin.Y, 0.5f)
			&& FMath::IsNearlyEqual(Bounds.Right, ExpectedMax.X, 0.5f)
			&& FMath::IsNearlyEqual(Bounds.Bottom, ExpectedMax.Y, 0.5f));
		const double PinAnchorY = PinSize.Y * Fixture.Pin->GetAnchorAlignment().Y;
		const double BubbleTopEdge = PinAnchorY - Fixture.Pin->GetHeightAboveAnchor();
		TestTrue(SideName + TEXT(" bubble height covers the highest visual"), BubbleTopEdge <= Bounds.Top + 0.5);
		if (Case.Side == EMedallionAnchor::Top)
		{
			TestTrue(TEXT("top label raises bubble above miniature"), BubbleTopEdge < ImageMin.Y - 1.0);
			TestTrue(TEXT("top label determines bubble height"), FMath::IsNearlyEqual(BubbleTopEdge, PlateMin.Y, 0.5));
		}
	}
	Fixture.Pin->SetAnchorSide(EMedallionAnchor::Top);
	Fixture.Pin->ForceLayoutPrepass();
	const FVector2D BasePosition = PlateSlot->GetPosition();
	FSlateRect BaseBounds;
	if (!TestTrue(TEXT("unshifted top bounds measurable"), Fixture.Pin->GetFocusVisualBounds(BaseBounds)))
	{
		return false;
	}
	const float BaseHeight = Fixture.Pin->GetHeightAboveAnchor();
	const FVector2D TestOffset(13.0, -7.0);
	Fixture.Pin->SetLabelOffset(TestOffset);
	Fixture.Pin->ForceLayoutPrepass();
	TestTrue(TEXT("label offset reaches canvas slot"),
		PlateSlot->GetPosition().Equals(BasePosition + TestOffset, 1e-4));
	const FVector2D PlateSize = Plate->GetDesiredSize();
	const FVector2D PlateMin = PinSize * PlateSlot->GetAnchors().Minimum
		+ PlateSlot->GetPosition() - PlateSize * PlateSlot->GetAlignment();
	const FVector2D PlateMax = PlateMin + PlateSize;
	TestTrue(TEXT("shifted top label remains separate from image"), PlateMax.Y <= ImageMin.Y);
	FSlateRect ShiftedBounds;
	if (!TestTrue(TEXT("shifted focus bounds measurable"), Fixture.Pin->GetFocusVisualBounds(ShiftedBounds)))
	{
		return false;
	}
	const FVector2D ShiftedExpectedMin(FMath::Min(0.0, FMath::Min(ImageMin.X, PlateMin.X)),
		FMath::Min(0.0, FMath::Min(ImageMin.Y, PlateMin.Y)));
	const FVector2D ShiftedExpectedMax(FMath::Max(PinSize.X, FMath::Max(ImageMax.X, PlateMax.X)),
		FMath::Max(PinSize.Y, FMath::Max(ImageMax.Y, PlateMax.Y)));
	TestTrue(TEXT("focus union includes shifted plate"),
		FMath::IsNearlyEqual(ShiftedBounds.Left, ShiftedExpectedMin.X, 0.5f)
		&& FMath::IsNearlyEqual(ShiftedBounds.Top, ShiftedExpectedMin.Y, 0.5f)
		&& FMath::IsNearlyEqual(ShiftedBounds.Right, ShiftedExpectedMax.X, 0.5f)
		&& FMath::IsNearlyEqual(ShiftedBounds.Bottom, ShiftedExpectedMax.Y, 0.5f));
	TestTrue(TEXT("shifted top label raises bubble height"),
		FMath::IsNearlyEqual(Fixture.Pin->GetHeightAboveAnchor(), BaseHeight - TestOffset.Y, 0.5f));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
