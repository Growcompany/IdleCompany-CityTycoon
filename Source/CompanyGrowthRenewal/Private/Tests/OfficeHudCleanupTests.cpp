#include "Misc/AutomationTest.h"

#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS

#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetBlueprintGeneratedClass.h"
#include "Blueprint/WidgetTree.h"
#include "CommonButtonBase.h"
#include "Components/Button.h"
#include "Components/ButtonSlot.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/GridPanel.h"
#include "Components/GridSlot.h"
#include "Components/Image.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/PanelWidget.h"
#include "Components/SafeZoneSlot.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/WidgetSwitcher.h"
#include "UI/Element/Common/DiamondProgressWidget.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOfficeHudCleanupRosterPlateTest,
	"CGR.Office.HudCleanup.RosterPlate",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOfficeHudCleanupFeatureBackingTest,
	"CGR.Office.HudCleanup.FeatureBacking",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOfficeHudCleanupTopBandStructureTest,
	"CGR.Office.HudCleanup.TopBandStructure",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOfficeHudCleanupMissionClearanceTest,
	"CGR.Office.HudCleanup.MissionClearance",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOfficeHudCleanupActionDockTest,
	"CGR.Office.HudCleanup.ActionDock",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOfficeHudCleanupOpCardTest,
	"CGR.Office.HudCleanup.OpCard",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

// 익명 ns 금지 ― 유니티 TU 병합 시 재정의 충돌
namespace OfficeHudCleanupTests
{
	static const TCHAR* RosterSummaryClassPath = TEXT("/Game/CompanyGrowth/UI/Elements/Office/UIE_OfficeRosterSummary.UIE_OfficeRosterSummary_C");
	static const TCHAR* ResearchButtonClassPath = TEXT("/Game/CompanyGrowth/UI/Elements/Buttons/UIE_OfficeResearchButton.UIE_OfficeResearchButton_C");
	static const TCHAR* TripButtonClassPath = TEXT("/Game/CompanyGrowth/UI/Elements/Buttons/UIE_OfficeTripButton.UIE_OfficeTripButton_C");
	static const TCHAR* OfficeLayerClassPath = TEXT("/Game/CompanyGrowth/UI/Panels/OfficeMap/UI_OfficeLayer.UI_OfficeLayer_C");
	static const TCHAR* OfficeMapMainClassPath = TEXT("/Game/CompanyGrowth/UI/Panels/OfficeMap/UI_OfficeMapMain.UI_OfficeMapMain_C");
	static const TCHAR* InGameLayerClassPath = TEXT("/Game/CompanyGrowth/UI/Panels/MainMap/UI_InGameLayer.UI_InGameLayer_C");
	static const TCHAR* ConfirmCancelClassPath = TEXT("/Game/CompanyGrowth/UI/Elements/Common/ConfirmCancelWidget.ConfirmCancelWidget_C");
	// Overlay 로 감싼 뒤에도 버튼 자체는 그대로여야 뒤로 키 이름 조회와 튜토리얼 링이 같은 대상을 잡는다
	static const TCHAR* BackButtonClassName = TEXT("UI_Element_IconWithButton_Vertical_C");

	// 월드 없이 컴파일된 클래스의 저작 트리만 본다
	static UWidgetTree* LoadTree(FAutomationTestBase& Test, const TCHAR* ClassPath)
	{
		UWidgetBlueprintGeneratedClass* WidgetClass = Cast<UWidgetBlueprintGeneratedClass>(LoadClass<UUserWidget>(nullptr, ClassPath));
		if (!Test.TestNotNull(*FString::Printf(TEXT("WBP class %s"), ClassPath), WidgetClass)) { return nullptr; }
		UWidgetTree* Tree = WidgetClass->GetWidgetTreeArchetype();
		Test.TestNotNull(*FString::Printf(TEXT("widget tree of %s"), ClassPath), Tree);
		return Tree;
	}

	static FString BrushResourceName(const UImage* Image)
	{
		const UObject* Resource = Image ? Image->GetBrush().GetResourceObject() : nullptr;
		return Resource ? Resource->GetName() : FString(TEXT("<none>"));
	}

	static UPanelSlot* SlotOf(const UWidgetTree* Tree, const TCHAR* Name)
	{
		const UWidget* Widget = Tree ? Tree->FindWidget(Name) : nullptr;
		return Widget ? Widget->Slot : nullptr;
	}

	// 직계 자식이면 그 인덱스, 아니면 INDEX_NONE
	static int32 ChildIndexIn(const UPanelWidget* Parent, const UWidget* Child)
	{
		return (Parent && Child && Child->GetParent() == Parent) ? Parent->GetChildIndex(Child) : INDEX_NONE;
	}
}

bool FOfficeHudCleanupRosterPlateTest::RunTest(const FString& Parameters)
{
	using namespace OfficeHudCleanupTests;
	UWidgetTree* Tree = LoadTree(*this, RosterSummaryClassPath);
	if (!Tree) { return false; }

	const UImage* PlateBG = Tree->FindWidget<UImage>(TEXT("PlateBG"));
	const UImage* PlateLine = Tree->FindWidget<UImage>(TEXT("PlateLine"));
	if (!TestNotNull(TEXT("PlateBG is an Image"), PlateBG) || !TestNotNull(TEXT("PlateLine is an Image"), PlateLine)) { return false; }

	TestEqual(TEXT("PlateBG brush"), BrushResourceName(PlateBG), FString(TEXT("MI_UI_ChipBG_OfficeFloat")));
	TestEqual(TEXT("PlateLine brush"), BrushResourceName(PlateLine), FString(TEXT("MI_UI_ChipLine_OfficeFloat")));

	// 테 층은 바탕 바로 위 형제라야 같은 칸을 덮고 줄(Rows)보다 뒤에 그려진다
	const UPanelWidget* PlateParent = PlateBG->GetParent();
	if (!TestNotNull(TEXT("PlateBG has a parent panel"), PlateParent)) { return false; }
	const int32 BGIndex = ChildIndexIn(PlateParent, PlateBG);
	const int32 LineIndex = ChildIndexIn(PlateParent, PlateLine);
	TestTrue(*FString::Printf(TEXT("PlateLine shares PlateBG's parent (%s)"), *PlateParent->GetName()), LineIndex != INDEX_NONE);
	TestEqual(*FString::Printf(TEXT("PlateLine index %d == PlateBG index %d + 1"), LineIndex, BGIndex), LineIndex, BGIndex + 1);
	return true;
}

bool FOfficeHudCleanupFeatureBackingTest::RunTest(const FString& Parameters)
{
	using namespace OfficeHudCleanupTests;
	// 받침은 필수 바인딩이라 지우지 않고 숨긴다 ― Hidden 은 자리를 지켜 아이콘·라벨 배치가 안 바뀐다
	const TCHAR* const ButtonClassPaths[] = { ResearchButtonClassPath, TripButtonClassPath };
	for (const TCHAR* ClassPath : ButtonClassPaths)
	{
		UWidgetTree* Tree = LoadTree(*this, ClassPath);
		if (!Tree) { continue; }
		const UImage* Backing = Tree->FindWidget<UImage>(TEXT("BackingImage"));
		if (!TestNotNull(*FString::Printf(TEXT("%s BackingImage is an Image"), ClassPath), Backing)) { continue; }
		const ESlateVisibility Visibility = Backing->GetVisibility();
		TestTrue(*FString::Printf(TEXT("%s BackingImage visibility %s == Hidden"), ClassPath, *UEnum::GetValueAsString(Visibility)),
			Visibility == ESlateVisibility::Hidden);
	}
	return true;
}

bool FOfficeHudCleanupTopBandStructureTest::RunTest(const FString& Parameters)
{
	using namespace OfficeHudCleanupTests;
	UWidgetTree* Tree = LoadTree(*this, OfficeLayerClassPath);
	UWidgetTree* City = LoadTree(*this, InGameLayerClassPath);
	if (!Tree || !City) { return false; }

	// 띠 바탕(10-21)과 옛 회사 배너(이름 두 줄·칩 밑 페이드·업종 색 판, 10-22 도시 짜임으로 교체)
	const TCHAR* const RemovedWidgets[] = {
		TEXT("TopBandBG"), TEXT("TopBandSheet"), TEXT("TopBandLine"), TEXT("BandEdgeShadow"),
		TEXT("BannerRow"), TEXT("PlateInner"), TEXT("LevelBadgeHost"), TEXT("LevelBadgeStack"), TEXT("CompanyPlate"), TEXT("FrameGlint"),
		TEXT("NamePlateFade"), TEXT("NamePlateSolid"), TEXT("BannerNameCol"), TEXT("CompanyIndustryText"),
		TEXT("ResourceRowLift"), TEXT("ResourceRowLift2") };
	for (const TCHAR* Name : RemovedWidgets)
	{
		TestNull(*FString::Printf(TEXT("%s is removed"), Name), Tree->FindWidget(Name));
	}

	// 회사 블록 = 도시 화면 TopBlock 과 같은 짜임·같은 값 [사용자 결정 2026-10-22]
	const UPanelWidget* BandRow = Tree->FindWidget<UPanelWidget>(TEXT("BandRow"));
	const UOverlay* TopBlock = Tree->FindWidget<UOverlay>(TEXT("TopBlock"));
	const UButton* PlateButton = Tree->FindWidget<UButton>(TEXT("CompanyPlateButton"));
	const UOverlay* PlateHitRoot = Tree->FindWidget<UOverlay>(TEXT("PlateHitRoot"));
	const UWidget* ResourceRow = Tree->FindWidget(TEXT("ResourceRow"));
	const USizeBox* NamePlateBox = Tree->FindWidget<USizeBox>(TEXT("NamePlateBox"));
	const USizeBox* ProfileFrameBox = Tree->FindWidget<USizeBox>(TEXT("ProfileFrameBox"));
	if (!TestNotNull(TEXT("BandRow is a panel"), BandRow) || !TestNotNull(TEXT("TopBlock is an Overlay"), TopBlock)
		|| !TestNotNull(TEXT("CompanyPlateButton is a Button"), PlateButton) || !TestNotNull(TEXT("PlateHitRoot is an Overlay"), PlateHitRoot)
		|| !TestNotNull(TEXT("ResourceRow exists"), ResourceRow) || !TestNotNull(TEXT("NamePlateBox is a SizeBox"), NamePlateBox)
		|| !TestNotNull(TEXT("ProfileFrameBox is a SizeBox"), ProfileFrameBox)) { return false; }

	TestEqual(TEXT("TopBlock is BandRow's first child"), ChildIndexIn(BandRow, TopBlock), 0);
	TestEqual(TEXT("TopBlock children = [CompanyPlateButton, ResourceRow]"),
		FString::Printf(TEXT("%d,%d"), ChildIndexIn(TopBlock, PlateButton), ChildIndexIn(TopBlock, ResourceRow)), FString(TEXT("0,1")));
	TestTrue(TEXT("CompanyPlateButton content is PlateHitRoot"), PlateButton->GetContent() == PlateHitRoot);
	if (const UButtonSlot* ButtonSlot = Cast<UButtonSlot>(PlateButton->GetContentSlot()); TestNotNull(TEXT("button content slot"), ButtonSlot))
	{
		TestTrue(TEXT("button content slot padding 0, Fill/Fill"), ButtonSlot->GetPadding() == FMargin(0.f)
			&& ButtonSlot->GetHorizontalAlignment() == HAlign_Fill && ButtonSlot->GetVerticalAlignment() == VAlign_Fill);
	}
	// 판이 앞 칸이라 액자가 판 위에 그려지고, 판 왼쪽 20 이 액자 뒤로 들어간다
	TestEqual(TEXT("PlateHitRoot children = [NamePlateBox, ProfileFrameBox]"),
		FString::Printf(TEXT("%d,%d"), ChildIndexIn(PlateHitRoot, NamePlateBox), ChildIndexIn(PlateHitRoot, ProfileFrameBox)), FString(TEXT("0,1")));

	// 위치: 도시 SafeZone 여백 = 블록 왼쪽·위, TopBlock 칸 여백 = 판·칩 자리
	const UOverlaySlot* CitySafe = Cast<UOverlaySlot>(SlotOf(City, TEXT("SafeZone")));
	const USafeZoneSlot* BandSafe = Cast<USafeZoneSlot>(SlotOf(Tree, TEXT("BandRow")));
	const UHorizontalBoxSlot* BlockSlot = Cast<UHorizontalBoxSlot>(TopBlock->Slot);
	if (TestNotNull(TEXT("city SafeZone slot"), CitySafe) && TestNotNull(TEXT("BandRow SafeZone slot"), BandSafe) && TestNotNull(TEXT("TopBlock slot"), BlockSlot))
	{
		TestEqual(TEXT("block left = city SafeZone left"), BandSafe->GetPadding().Left, CitySafe->GetPadding().Left);
		TestEqual(TEXT("block top = city SafeZone top"), BlockSlot->GetPadding().Top, CitySafe->GetPadding().Top);
		TestTrue(TEXT("TopBlock VAlign Top"), BlockSlot->GetVerticalAlignment() == VAlign_Top);
	}
	struct FSlotPair { const TCHAR* Office; const TCHAR* CityName; };
	const FSlotPair BlockSlots[] = { { TEXT("NamePlateBox"), TEXT("NamePlateBox") }, { TEXT("ResourceRow"), TEXT("ResourceBox") }, { TEXT("ProfileFrameBox"), TEXT("ProfileFrameBox") } };
	for (const FSlotPair& Pair : BlockSlots)
	{
		const UOverlaySlot* Mine = Cast<UOverlaySlot>(SlotOf(Tree, Pair.Office));
		const UOverlaySlot* Theirs = Cast<UOverlaySlot>(SlotOf(City, Pair.CityName));
		if (TestNotNull(*FString::Printf(TEXT("%s overlay slot"), Pair.Office), Mine) && TestNotNull(*FString::Printf(TEXT("city %s overlay slot"), Pair.CityName), Theirs))
		{
			TestTrue(*FString::Printf(TEXT("%s slot = city %s slot"), Pair.Office, Pair.CityName), Mine->GetPadding() == Theirs->GetPadding()
				&& Mine->GetHorizontalAlignment() == Theirs->GetHorizontalAlignment() && Mine->GetVerticalAlignment() == Theirs->GetVerticalAlignment());
		}
	}

	// 크기·브러시·글꼴은 도시 위젯 값 그대로
	const TCHAR* const SameSizeBoxes[] = { TEXT("NamePlateBox"), TEXT("ProfileFrameBox"), TEXT("LevelBadgeBox"), TEXT("LvTextBox") };
	for (const TCHAR* Name : SameSizeBoxes)
	{
		const USizeBox* Mine = Tree->FindWidget<USizeBox>(Name);
		const USizeBox* Theirs = City->FindWidget<USizeBox>(Name);
		if (TestNotNull(*FString::Printf(TEXT("%s is a SizeBox"), Name), Mine) && TestNotNull(*FString::Printf(TEXT("city %s"), Name), Theirs))
		{
			TestTrue(*FString::Printf(TEXT("%s size %.0fx%.0f = city %.0fx%.0f"), Name, Mine->GetWidthOverride(), Mine->GetHeightOverride(), Theirs->GetWidthOverride(), Theirs->GetHeightOverride()),
				Mine->GetWidthOverride() == Theirs->GetWidthOverride() && Mine->GetHeightOverride() == Theirs->GetHeightOverride());
		}
	}
	const FSlotPair SameImages[] = { { TEXT("Shadow_Img"), TEXT("Shadow_Img") }, { TEXT("FrameBG"), TEXT("FrameBG") }, { TEXT("InnerPlate"), TEXT("InnerPlate") },
		{ TEXT("ThumbGlow"), TEXT("ThumbGlow") }, { TEXT("LevelBadgeBG"), TEXT("LevelBadgeBG") }, { TEXT("PlateSolid"), TEXT("PlateSolid") }, { TEXT("PlateFade"), TEXT("PlateFade") } };
	for (const FSlotPair& Pair : SameImages)
	{
		const UImage* Mine = Tree->FindWidget<UImage>(Pair.Office);
		const UImage* Theirs = City->FindWidget<UImage>(Pair.CityName);
		if (TestNotNull(*FString::Printf(TEXT("%s is an Image"), Pair.Office), Mine) && TestNotNull(*FString::Printf(TEXT("city %s"), Pair.CityName), Theirs))
		{
			TestTrue(*FString::Printf(TEXT("%s brush = city"), Pair.Office), Mine->GetBrush() == Theirs->GetBrush());
			TestTrue(*FString::Printf(TEXT("%s colour/opacity = city"), Pair.Office), Mine->GetColorAndOpacity().Equals(Theirs->GetColorAndOpacity()));
			TestTrue(*FString::Printf(TEXT("%s render transform = city"), Pair.Office), Mine->GetRenderTransform().Translation.Equals(Theirs->GetRenderTransform().Translation)
				&& Mine->GetRenderTransform().Angle == Theirs->GetRenderTransform().Angle && Mine->GetRenderTransformPivot().Equals(Theirs->GetRenderTransformPivot()));
		}
	}
	const UWidget* OfficeBadge = Tree->FindWidget(TEXT("LevelBadgeBox"));
	const UWidget* CityBadge = City->FindWidget(TEXT("LevelBadgeBox"));
	if (OfficeBadge && CityBadge)
	{
		TestTrue(TEXT("LevelBadgeBox docks on the frame corner like the city (render translation)"),
			OfficeBadge->GetRenderTransform().Translation.Equals(CityBadge->GetRenderTransform().Translation));
	}
	const FSlotPair SameTexts[] = { { TEXT("CompanyNameText"), TEXT("PlayerNameText") }, { TEXT("CompanyLevelText"), TEXT("PlayerLevelText") } };
	for (const FSlotPair& Pair : SameTexts)
	{
		const UTextBlock* Mine = Tree->FindWidget<UTextBlock>(Pair.Office);
		const UTextBlock* Theirs = City->FindWidget<UTextBlock>(Pair.CityName);
		if (TestNotNull(*FString::Printf(TEXT("%s is a text block"), Pair.Office), Mine) && TestNotNull(*FString::Printf(TEXT("city %s"), Pair.CityName), Theirs))
		{
			TestTrue(*FString::Printf(TEXT("%s font = city %s font"), Pair.Office, Pair.CityName), Mine->GetFont() == Theirs->GetFont());
			TestTrue(*FString::Printf(TEXT("%s colour = city"), Pair.Office), Mine->GetColorAndOpacity() == Theirs->GetColorAndOpacity());
		}
	}

	// 액자 안 칸 순서·여백: 도시의 ProfileImage 자리에 건물 아이콘, 도시의 투명 버튼 자리는 없다(바깥 CompanyPlateButton 이 받는다)
	const FSlotPair FrameSlots[] = { { TEXT("Shadow_Img"), TEXT("Shadow_Img") }, { TEXT("FrameBG"), TEXT("FrameBG") }, { TEXT("InnerPlate"), TEXT("InnerPlate") },
		{ TEXT("ThumbGlow"), TEXT("ThumbGlow") }, { TEXT("CompanyProfileIcon"), TEXT("ProfileImage") }, { TEXT("LevelBadgeBox"), TEXT("LevelBadgeBox") } };
	const UOverlay* FrameOverlay = Tree->FindWidget<UOverlay>(TEXT("ProfileFrameOverlay"));
	if (TestNotNull(TEXT("ProfileFrameOverlay is an Overlay"), FrameOverlay))
	{
		TestTrue(TEXT("ProfileFrameOverlay is ProfileFrameBox content"), ProfileFrameBox->GetContent() == FrameOverlay);
		for (int32 Index = 0; Index < static_cast<int32>(UE_ARRAY_COUNT(FrameSlots)); ++Index)
		{
			const UWidget* Mine = Tree->FindWidget(FrameSlots[Index].Office);
			const UWidget* Theirs = City->FindWidget(FrameSlots[Index].CityName);
			TestEqual(*FString::Printf(TEXT("%s index in ProfileFrameOverlay"), FrameSlots[Index].Office), ChildIndexIn(FrameOverlay, Mine), Index);
			const UOverlaySlot* MineSlot = Mine ? Cast<UOverlaySlot>(Mine->Slot) : nullptr;
			const UOverlaySlot* TheirSlot = Theirs ? Cast<UOverlaySlot>(Theirs->Slot) : nullptr;
			if (MineSlot && TheirSlot)
			{
				TestTrue(*FString::Printf(TEXT("%s slot = city %s slot"), FrameSlots[Index].Office, FrameSlots[Index].CityName), MineSlot->GetPadding() == TheirSlot->GetPadding()
					&& MineSlot->GetHorizontalAlignment() == TheirSlot->GetHorizontalAlignment() && MineSlot->GetVerticalAlignment() == TheirSlot->GetVerticalAlignment());
			}
		}
	}
	const FSlotPair PlateSlots[] = { { TEXT("PlateSolid"), TEXT("PlateSolid") }, { TEXT("PlateFade"), TEXT("PlateFade") }, { TEXT("NameClampBox"), TEXT("PlayerNameText") } };
	const UOverlay* PlateRoot = Tree->FindWidget<UOverlay>(TEXT("PlateRoot"));
	if (TestNotNull(TEXT("PlateRoot is an Overlay"), PlateRoot))
	{
		TestTrue(TEXT("PlateRoot is NamePlateBox content"), NamePlateBox->GetContent() == PlateRoot);
		for (int32 Index = 0; Index < static_cast<int32>(UE_ARRAY_COUNT(PlateSlots)); ++Index)
		{
			const UWidget* Mine = Tree->FindWidget(PlateSlots[Index].Office);
			const UWidget* Theirs = City->FindWidget(PlateSlots[Index].CityName);
			TestEqual(*FString::Printf(TEXT("%s index in PlateRoot"), PlateSlots[Index].Office), ChildIndexIn(PlateRoot, Mine), Index);
			const UOverlaySlot* MineSlot = Mine ? Cast<UOverlaySlot>(Mine->Slot) : nullptr;
			const UOverlaySlot* TheirSlot = Theirs ? Cast<UOverlaySlot>(Theirs->Slot) : nullptr;
			if (MineSlot && TheirSlot)
			{
				TestTrue(*FString::Printf(TEXT("%s slot = city %s slot"), PlateSlots[Index].Office, PlateSlots[Index].CityName), MineSlot->GetPadding() == TheirSlot->GetPadding()
					&& MineSlot->GetHorizontalAlignment() == TheirSlot->GetHorizontalAlignment() && MineSlot->GetVerticalAlignment() == TheirSlot->GetVerticalAlignment());
			}
		}
	}

	// 진행 게이지는 뱃지 테두리 위에 겹친다: 바탕 다음·숫자 앞, 바깥으로 12 넓혀 선이 테두리 위에 오고, 트랙은 투명이라 0% 면 도시 뱃지와 같다
	const UOverlay* BadgeOverlay = Tree->FindWidget<UOverlay>(TEXT("LevelBadgeOverlay"));
	const UDiamondProgressWidget* Gauge = Tree->FindWidget<UDiamondProgressWidget>(TEXT("CompanyLevelProgress"));
	if (TestNotNull(TEXT("LevelBadgeOverlay is an Overlay"), BadgeOverlay) && TestNotNull(TEXT("CompanyLevelProgress is a DiamondProgressWidget"), Gauge))
	{
		TestEqual(TEXT("LevelBadgeOverlay children = [LevelBadgeBG, CompanyLevelProgress, LvTextBox]"),
			FString::Printf(TEXT("%d,%d,%d"), ChildIndexIn(BadgeOverlay, Tree->FindWidget(TEXT("LevelBadgeBG"))), ChildIndexIn(BadgeOverlay, Gauge),
				ChildIndexIn(BadgeOverlay, Tree->FindWidget(TEXT("LvTextBox")))), FString(TEXT("0,1,2")));
		if (const UOverlaySlot* GaugeSlot = Cast<UOverlaySlot>(Gauge->Slot); TestNotNull(TEXT("gauge overlay slot"), GaugeSlot))
		{
			TestTrue(TEXT("gauge slot padding -12, Fill/Fill"), GaugeSlot->GetPadding() == FMargin(-12.f)
				&& GaugeSlot->GetHorizontalAlignment() == HAlign_Fill && GaugeSlot->GetVerticalAlignment() == VAlign_Fill);
		}
		TestEqual(TEXT("gauge track alpha"), Gauge->TrackColor.A, 0.f);
		TestEqual(TEXT("gauge thickness"), Gauge->Thickness, 3.f);
	}

	// 띠 높이는 블록 위 여백 + 액자 160 을 담고, 나가기는 옛 띠(160) 가운데였던 자리(위 28)에 그대로 있다
	if (const UCanvasPanelSlot* BandSlot = Cast<UCanvasPanelSlot>(SlotOf(Tree, TEXT("OfficeTopBand"))); TestNotNull(TEXT("OfficeTopBand canvas slot"), BandSlot))
	{
		TestEqual(TEXT("OfficeTopBand height"), BandSlot->GetOffsets().Bottom, 210.f);
	}
	if (const UHorizontalBoxSlot* BackSlot = Cast<UHorizontalBoxSlot>(SlotOf(Tree, TEXT("BackButtonBox"))); TestNotNull(TEXT("BackButtonBox slot"), BackSlot))
	{
		TestTrue(TEXT("BackButtonBox VAlign Top, top 28"), BackSlot->GetVerticalAlignment() == VAlign_Top && BackSlot->GetPadding().Top == 28.f);
	}

	// 나가기 판: 판(SizeBox)이 버튼보다 먼저라 버튼 뒤에 깔린다
	const UWidget* BackButtonWidget = Tree->FindWidget(TEXT("BackButton"));
	const UOverlay* BackPlateBox = Tree->FindWidget<UOverlay>(TEXT("BackPlateBox"));
	if (TestNotNull(TEXT("BackPlateBox is an Overlay"), BackPlateBox))
	{
		const int32 PlateSizeIndex = ChildIndexIn(BackPlateBox, Tree->FindWidget(TEXT("BackPlateSize")));
		const int32 ButtonIndex = ChildIndexIn(BackPlateBox, BackButtonWidget);
		TestTrue(*FString::Printf(TEXT("BackPlateSize/BackButton are BackPlateBox children (%d, %d)"), PlateSizeIndex, ButtonIndex),
			PlateSizeIndex != INDEX_NONE && ButtonIndex != INDEX_NONE);
		TestTrue(*FString::Printf(TEXT("back plate order BackPlateSize < BackButton (%d, %d)"), PlateSizeIndex, ButtonIndex),
			PlateSizeIndex != INDEX_NONE && PlateSizeIndex < ButtonIndex);
	}
	if (TestNotNull(TEXT("BackButton exists"), BackButtonWidget))
	{
		TestEqual(TEXT("BackButton keeps its authored class"), BackButtonWidget->GetClass()->GetName(), FString(BackButtonClassName));
	}

	TestNotNull(TEXT("CompanyPlateButton exists"), Tree->FindWidget(TEXT("CompanyPlateButton")));
	TestNotNull(TEXT("InGameCanvas exists"), Tree->FindWidget(TEXT("InGameCanvas")));
	return true;
}

bool FOfficeHudCleanupMissionClearanceTest::RunTest(const FString& Parameters)
{
	using namespace OfficeHudCleanupTests;
	UWidgetTree* Tree = LoadTree(*this, OfficeMapMainClassPath);
	if (!Tree) { return false; }

	// 성장 퀘스트 판은 회사 블록(위 50 + 액자 160, 모서리 마름모가 그 아래로 걸침) 밑에서 시작한다 ― 옛 띠 아래 166 에서 70 내렸다
	const UOverlaySlot* AnchorSlot = Cast<UOverlaySlot>(SlotOf(Tree, TEXT("MissionAnchorBox")));
	if (TestNotNull(TEXT("MissionAnchorBox overlay slot"), AnchorSlot))
	{
		TestEqual(TEXT("MissionAnchorBox top"), AnchorSlot->GetPadding().Top, 236.f);
		TestEqual(TEXT("MissionAnchorBox left unchanged"), AnchorSlot->GetPadding().Left, 38.f);
	}
	// 저작 위치 264 = 블록 밑(제조 연구 중 자리). 개발 중에는 OfficeMainWidget 이 맨 위로 올리고 블록을 숨기며, 운영 중에는 줄을 접는다
	const UOverlaySlot* StripSlot = Cast<UOverlaySlot>(SlotOf(Tree, TEXT("StripRailColumn")));
	if (TestNotNull(TEXT("StripRailColumn overlay slot"), StripSlot))
	{
		TestEqual(TEXT("StripRailColumn top"), StripSlot->GetPadding().Top, 264.f);
	}
	return true;
}

bool FOfficeHudCleanupOpCardTest::RunTest(const FString& Parameters)
{
	using namespace OfficeHudCleanupTests;
	UWidgetTree* Tree = LoadTree(*this, OfficeMapMainClassPath);
	if (!Tree) { return false; }

	// 운영 중 내용 = 오른쪽 열 카드 한 장(시안 docs/05_UI/mockups/OfficeOpCard_2026-10-22, 가운데 자리). 진행 줄의 운영 페이지는 없다
	const USizeBox* Card = Cast<USizeBox>(Tree->FindWidget(TEXT("OpCard")));
	if (!TestNotNull(TEXT("OpCard size box"), Card)) { return false; }
	// 오른쪽 열(OfficeContentRail)은 대기 중에만 보이므로(RefreshPlacementEditControls) 카드는 그 안이 아니라 같은 겹판의 형제다
	const UWidget* Rail = Tree->FindWidget(TEXT("OfficeContentRail"));
	const UWidget* ContentRoot = Tree->FindWidget(TEXT("OfficeContentRoot"));
	TestTrue(TEXT("OpCard is the rail's sibling under OfficeContentRoot"),
		ContentRoot != nullptr && Rail != nullptr && Card->GetParent() == ContentRoot && Rail->GetParent() == ContentRoot);
	// 시안 409 × 1.25(사용자 선택 2026-10-23 ― 1.0 은 왼쪽 성장 퀘스트 판 옆에서 작았다)
	TestEqual(TEXT("OpCard width"), Card->GetWidthOverride(), 511.25f);
	TestTrue(TEXT("OpCard collapsed until operating"), Card->GetVisibility() == ESlateVisibility::Collapsed);
	const UOverlaySlot* CardSlot = Cast<UOverlaySlot>(Card->Slot);
	const UOverlaySlot* RosterSlot = Cast<UOverlaySlot>(SlotOf(Tree, TEXT("OfficeRosterSummary")));
	if (TestNotNull(TEXT("OpCard overlay slot"), CardSlot) && TestNotNull(TEXT("OfficeRosterSummary overlay slot"), RosterSlot))
	{
		// 윗선 = 왼쪽 성장 퀘스트 카드 윗선, 오른쪽 끝 = 오른쪽 열 공통 끝선
		TestEqual(TEXT("OpCard top"), CardSlot->GetPadding().Top, 322.f);
		TestEqual(TEXT("OpCard right edge on the rail line"), CardSlot->GetPadding().Right, RosterSlot->GetPadding().Right);
		TestTrue(TEXT("OpCard anchored top-right"),
			CardSlot->GetHorizontalAlignment() == HAlign_Right && CardSlot->GetVerticalAlignment() == VAlign_Top);
	}
	// C++ 갱신 경로는 이름으로 묶여 있어 카드 안으로 옮긴 뒤에도 같은 위젯이어야 한다
	for (const TCHAR* Name : { TEXT("OpCardStatusRow"), TEXT("OpThumb"), TEXT("OpThumbInner"), TEXT("OpThumbQ"),
		TEXT("OpGradeBadgeBox"), TEXT("OpGradeBadge"), TEXT("OpProjectNameBox"), TEXT("OpProjectName"), TEXT("RevPerSecText"),
		TEXT("SalesCurve"), TEXT("TotalRevText"), TEXT("OpTimeLabel"), TEXT("OpModeBadgeText"), TEXT("StripStopButton") })
	{
		bool bInCard = false;
		for (const UWidget* Up = Tree->FindWidget(Name); Up; Up = Up->GetParent()) { bInCard |= Up == Card; }
		TestTrue(*FString::Printf(TEXT("%s is inside OpCard"), Name), bInCard);
	}
	if (const USizeBox* TitleBox = Cast<USizeBox>(Tree->FindWidget(TEXT("OpProjectNameBox"))); TestNotNull(TEXT("OpProjectNameBox"), TitleBox))
	{
		// 제목 줄 나눔(OfficeMainWidget FitOpCardTitle)의 기준 폭 = 이 칸 폭
		TestEqual(TEXT("title column width"), TitleBox->GetWidthOverride(), 206.25f);
	}
	if (const UWidgetSwitcher* Switcher = Cast<UWidgetSwitcher>(Tree->FindWidget(TEXT("ProjectWidgetSwitcher"))); TestNotNull(TEXT("ProjectWidgetSwitcher"), Switcher))
	{
		TestEqual(TEXT("strip pages = idle + dev"), Switcher->GetChildrenCount(), 2);
	}
	TestNull(TEXT("old operating page gone"), Tree->FindWidget(TEXT("OpPage")));
	// 운영 종료 = 실제 ConfirmCancelWidget.CancelButton 의 Pattern 클래스·공용 Gray, 전용 뒤판 없음(사용자 결정 2026-10-25 「운영 카드 같은 줄 가속·공용 종료 버튼」)
	if (const UCommonButtonBase* Stop = Cast<UCommonButtonBase>(Tree->FindWidget(TEXT("StripStopButton"))); TestNotNull(TEXT("StripStopButton"), Stop))
	{
		const UCommonButtonStyle* StopStyle = Stop->GetStyle();
		TestTrue(TEXT("stop button uses CUI_Style2_Btn_Gray"),
			StopStyle != nullptr && StopStyle->GetClass()->GetName().Equals(TEXT("CUI_Style2_Btn_Gray_C"), ESearchCase::CaseSensitive));
		if (UWidgetTree* CancelTree = LoadTree(*this, ConfirmCancelClassPath))
		{
			const UCommonButtonBase* Cancel = Cast<UCommonButtonBase>(CancelTree->FindWidget(TEXT("CancelButton")));
			if (TestNotNull(TEXT("ConfirmCancelWidget CancelButton"), Cancel))
			{
				TestTrue(TEXT("stop button class == CancelButton class"), Stop->GetClass() == Cancel->GetClass());
				TestTrue(TEXT("stop button style == CancelButton style"), StopStyle == Cancel->GetStyle());
			}
		}
		// 등급 메달은 표지 모서리가 아니라 이름 바로 아래(시안 OfficeOpCardHeader_2026-10-23 B안)
		const UWidget* Medal = Tree->FindWidget(TEXT("OpGradeHost"));
		TestTrue(TEXT("grade medal sits under the name in OpCardTitleCol"),
			Medal != nullptr && Medal->GetParent() != nullptr && Medal->GetParent() == Tree->FindWidget(TEXT("OpCardTitleCol")));
		TestNull(TEXT("dedicated stop slab is removed"), Tree->FindWidget(TEXT("OpStopButtonBase")));
		TestTrue(TEXT("stop button stays under OpStopButtonRoot"),
			Stop->GetParent() != nullptr && Stop->GetParent() == Tree->FindWidget(TEXT("OpStopButtonRoot")));
	}
	return true;
}

bool FOfficeHudCleanupActionDockTest::RunTest(const FString& Parameters)
{
	using namespace OfficeHudCleanupTests;
	UWidgetTree* Tree = LoadTree(*this, OfficeMapMainClassPath);
	if (!Tree) { return false; }

	// 연구소·출장은 다음 업데이트로 보류(사용자 결정 2026-10-25): 트레이째 접고, 기획안 보기 묶음만 트레이가 있던 앵커로 오른쪽 열에 올린다
	const UWidget* Rail = Tree->FindWidget(TEXT("OfficeContentRail"));
	const UGridPanel* ActionGrid = Tree->FindWidget<UGridPanel>(TEXT("OfficeActionGrid"));
	const UWidget* IdleZone = Tree->FindWidget(TEXT("RightIdleZone"));
	const UWidget* TrainingButton = Tree->FindWidget(TEXT("TrainingCenterOpenButton"));
	const UWidget* TripButton = Tree->FindWidget(TEXT("BusinessTripOpenButton"));
	if (!TestNotNull(TEXT("OfficeContentRail exists"), Rail) || !TestNotNull(TEXT("OfficeActionGrid is a GridPanel"), ActionGrid)
		|| !TestNotNull(TEXT("RightIdleZone exists"), IdleZone) || !TestNotNull(TEXT("TrainingCenterOpenButton exists"), TrainingButton)
		|| !TestNotNull(TEXT("BusinessTripOpenButton exists"), TripButton)) { return false; }

	TestTrue(TEXT("OfficeActionGrid is collapsed until the feature update"), ActionGrid->GetVisibility() == ESlateVisibility::Collapsed);
	TestTrue(TEXT("OfficeActionGrid stays in OfficeContentRail"), ActionGrid->GetParent() == Rail);
	// 접힌 트레이 안에 남으면 기획안 보기까지 사라진다
	TestTrue(TEXT("RightIdleZone moved out to OfficeContentRail"), IdleZone->GetParent() == Rail);
	const UOverlaySlot* GridAnchor = Cast<UOverlaySlot>(ActionGrid->Slot);
	const UOverlaySlot* IdleAnchor = Cast<UOverlaySlot>(IdleZone->Slot);
	if (TestNotNull(TEXT("OfficeActionGrid overlay slot"), GridAnchor) && TestNotNull(TEXT("RightIdleZone overlay slot"), IdleAnchor))
	{
		TestTrue(TEXT("RightIdleZone right 48 / bottom 204, anchored bottom-right"), IdleAnchor->GetPadding() == FMargin(0.f, 0.f, 48.f, 204.f)
			&& IdleAnchor->GetHorizontalAlignment() == HAlign_Right && IdleAnchor->GetVerticalAlignment() == VAlign_Bottom);
		TestTrue(TEXT("RightIdleZone keeps the tray anchor"), IdleAnchor->GetPadding() == GridAnchor->GetPadding()
			&& IdleAnchor->GetHorizontalAlignment() == GridAnchor->GetHorizontalAlignment()
			&& IdleAnchor->GetVerticalAlignment() == GridAnchor->GetVerticalAlignment());
	}

	// 보류 중에도 저작은 남긴다: 가로 트레이(사용자 결정 2026-10-25 「Office 메인 HUD」) ― 연구소 왼쪽·출장 오른쪽 두 칸, 판 한 장, 가운데 세로 구분선
	const float PlateOverhang = 12.f;
	const UGridSlot* TrainingSlot = Cast<UGridSlot>(TrainingButton->Slot);
	const UGridSlot* TripSlot = Cast<UGridSlot>(TripButton->Slot);
	const int32 TrainingIndex = ChildIndexIn(ActionGrid, TrainingButton);
	if (!TestTrue(TEXT("TrainingCenterOpenButton and BusinessTripOpenButton are OfficeActionGrid children"),
		TrainingSlot != nullptr && TripSlot != nullptr && TrainingIndex != INDEX_NONE && ChildIndexIn(ActionGrid, TripButton) != INDEX_NONE)) { return false; }

	TestEqual(TEXT("BusinessTripOpenButton row == TrainingCenterOpenButton row"), TripSlot->GetRow(), TrainingSlot->GetRow());
	TestEqual(TEXT("BusinessTripOpenButton column == TrainingCenterOpenButton column + 1"), TripSlot->GetColumn(), TrainingSlot->GetColumn() + 1);
	TestTrue(TEXT("TrainingCenterOpenButton Fill/Fill"), TrainingSlot->GetHorizontalAlignment() == HAlign_Fill && TrainingSlot->GetVerticalAlignment() == VAlign_Fill);
	TestTrue(TEXT("BusinessTripOpenButton Fill/Fill"), TripSlot->GetHorizontalAlignment() == HAlign_Fill && TripSlot->GetVerticalAlignment() == VAlign_Fill);
	const FMargin TrainingPad = TrainingSlot->GetPadding();
	const FMargin TripPad = TripSlot->GetPadding();
	TestTrue(TEXT("TrainingCenterOpenButton padding 12,12,0,42"), TrainingPad == FMargin(12.f, 12.f, 0.f, 42.f));
	TestTrue(TEXT("BusinessTripOpenButton padding 0,12,12,42"), TripPad == FMargin(0.f, 12.f, 12.f, 42.f));

	// 판 한 장이 한 행 두 칸을 덮고 버튼보다 앞 인덱스(= 뒤에 그려짐), 두 버튼 바깥으로 사방 12 넓다
	FMargin PlatePadding;
	const TCHAR* const DockPlateNames[] = { TEXT("ActionDockPlateBG"), TEXT("ActionDockPlateLine") };
	for (const TCHAR* Name : DockPlateNames)
	{
		const UImage* DockPlate = Tree->FindWidget<UImage>(Name);
		if (!TestNotNull(*FString::Printf(TEXT("%s is an Image"), Name), DockPlate)) { continue; }
		const UGridSlot* PlateSlot = Cast<UGridSlot>(DockPlate->Slot);
		const int32 PlateIndex = ChildIndexIn(ActionGrid, DockPlate);
		if (!TestTrue(*FString::Printf(TEXT("%s is an OfficeActionGrid child"), Name), PlateSlot != nullptr && PlateIndex != INDEX_NONE)) { continue; }
		TestEqual(*FString::Printf(TEXT("%s row == TrainingCenterOpenButton row"), Name), PlateSlot->GetRow(), TrainingSlot->GetRow());
		TestEqual(*FString::Printf(TEXT("%s row span"), Name), PlateSlot->GetRowSpan(), 1);
		TestEqual(*FString::Printf(TEXT("%s column == TrainingCenterOpenButton column"), Name), PlateSlot->GetColumn(), TrainingSlot->GetColumn());
		TestEqual(*FString::Printf(TEXT("%s column span"), Name), PlateSlot->GetColumnSpan(), 2);
		TestTrue(*FString::Printf(TEXT("%s index %d < TrainingCenterOpenButton index %d"), Name, PlateIndex, TrainingIndex), PlateIndex < TrainingIndex);
		TestTrue(*FString::Printf(TEXT("%s VAlign Fill"), Name), PlateSlot->GetVerticalAlignment() == VAlign_Fill);
		const FMargin PlatePad = PlateSlot->GetPadding();
		TestEqual(*FString::Printf(TEXT("%s extends left of TrainingCenterOpenButton"), Name), TrainingPad.Left - PlatePad.Left, PlateOverhang);
		TestEqual(*FString::Printf(TEXT("%s extends above TrainingCenterOpenButton"), Name), TrainingPad.Top - PlatePad.Top, PlateOverhang);
		TestEqual(*FString::Printf(TEXT("%s extends right of BusinessTripOpenButton"), Name), TripPad.Right - PlatePad.Right, PlateOverhang);
		TestEqual(*FString::Printf(TEXT("%s reaches below BusinessTripOpenButton by (Trip bottom pad %.1f - plate bottom pad %.1f)"), Name, TripPad.Bottom, PlatePad.Bottom),
			TripPad.Bottom - PlatePad.Bottom, PlateOverhang);
		// 판의 원하는 높이는 행 높이의 하한이 된다(SGridPanel.cpp:446-450) ― 브러시가 높으면 행이 늘어나 버튼이 칸에서 밀린다
		const float PlateBrushHeight = DockPlate->GetBrush().GetImageSize().Y;
		TestTrue(*FString::Printf(TEXT("%s brush ImageSize.Y %.1f <= 1 (plate must not set the row heights)"), Name, PlateBrushHeight), PlateBrushHeight <= 1.f);
		PlatePadding = PlatePad;
	}

	// 구분선: 판과 같은 칸·같은 여백의 가운데에 2×72 세로선 ― 두 버튼 사이에 온다
	const UImage* Divider = Tree->FindWidget<UImage>(TEXT("ActionDockDivider"));
	if (TestNotNull(TEXT("ActionDockDivider is an Image"), Divider))
	{
		const UGridSlot* DividerSlot = Cast<UGridSlot>(Divider->Slot);
		const int32 DividerIndex = ChildIndexIn(ActionGrid, Divider);
		if (TestTrue(TEXT("ActionDockDivider is an OfficeActionGrid child"), DividerSlot != nullptr && DividerIndex != INDEX_NONE))
		{
			TestTrue(*FString::Printf(TEXT("ActionDockDivider index %d < TrainingCenterOpenButton index %d"), DividerIndex, TrainingIndex), DividerIndex < TrainingIndex);
			TestEqual(TEXT("ActionDockDivider row == TrainingCenterOpenButton row"), DividerSlot->GetRow(), TrainingSlot->GetRow());
			TestEqual(TEXT("ActionDockDivider row span"), FMath::Max(1, DividerSlot->GetRowSpan()), 1);
			TestEqual(TEXT("ActionDockDivider column == TrainingCenterOpenButton column"), DividerSlot->GetColumn(), TrainingSlot->GetColumn());
			TestEqual(TEXT("ActionDockDivider column span"), DividerSlot->GetColumnSpan(), 2);
			TestTrue(TEXT("ActionDockDivider VAlign Center"), DividerSlot->GetVerticalAlignment() == VAlign_Center);
			TestTrue(TEXT("ActionDockDivider HAlign Center"), DividerSlot->GetHorizontalAlignment() == HAlign_Center);
			const FVector2f DividerSize = Divider->GetBrush().GetImageSize();
			TestTrue(*FString::Printf(TEXT("ActionDockDivider brush %.1fx%.1f == 2x72"), DividerSize.X, DividerSize.Y), DividerSize.Equals(FVector2f(2.f, 72.f)));
			TestTrue(TEXT("ActionDockDivider padding == plate padding"), DividerSlot->GetPadding() == PlatePadding);
		}
	}

	// 진행 줄을 띠에 붙이려고 건 잘림이 풀려야 둥근 위 모서리가 보인다
	const UWidget* StripClip = Tree->FindWidget(TEXT("StripClip"));
	if (TestNotNull(TEXT("StripClip exists"), StripClip))
	{
		const EWidgetClipping Clipping = StripClip->GetClipping();
		TestTrue(*FString::Printf(TEXT("StripClip clipping %d != ClipToBounds"), static_cast<int32>(Clipping)), Clipping != EWidgetClipping::ClipToBounds);
	}
	return true;
}

#endif
