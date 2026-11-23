#include "Misc/AutomationTest.h"
#include "Manager/GuideGestureRules.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRGuideGestureRulesTest,
	"CGR.Tutorial.GuideGestureRules",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRGuideGestureRulesTest::RunTest(const FString& Parameters)
{
	using namespace GuideGestureRules;
	using EC = EMissionConditionType;

	TestEqual(TEXT("M1 observation has no hold hint"), ResolveGesture(EC::CollectBricks, BrickGuide::ObserveLaborers), EGestureHintKind::None);
	TestEqual(TEXT("M1 expansion observation has no hold hint"), ResolveGesture(EC::CollectBricks, BrickGuide::WatchExpansion), EGestureHintKind::None);
	TestEqual(TEXT("M9 brick shortfall = Hold"), ResolveGesture(EC::RaiseBuildingFloor, RaiseFloorGuide::HoldFactory), EGestureHintKind::Hold);
	TestEqual(TEXT("M9 shortfall close has no Hold"), ResolveGesture(EC::RaiseBuildingFloor, RaiseFloorGuide::CloseForBricks), EGestureHintKind::None);
	TestEqual(TEXT("M9 factory hold anchor"), ResolveAnchor(EC::RaiseBuildingFloor, RaiseFloorGuide::HoldFactory), EGestureAnchorKind::BrickFactory);
	TestEqual(TEXT("M1 boost = Hold"), ResolveGesture(EC::CollectBricks, BrickGuide::BoostLaborers), EGestureHintKind::Hold);
	TestEqual(TEXT("M1 collection keeps holding"), ResolveGesture(EC::CollectBricks, BrickGuide::CollectBricks), EGestureHintKind::Hold);
	TestEqual(TEXT("M1 OpenFactory = None"), ResolveGesture(EC::CollectBricks, BrickGuide::OpenFactory), EGestureHintKind::None);
	TestEqual(TEXT("M2 PlaceBuilding = Drag"), ResolveGesture(EC::BuildFirstBuilding, BuildGuide::PlaceBuilding), EGestureHintKind::Drag);
	TestEqual(TEXT("M2 PressBuild = None"), ResolveGesture(EC::BuildFirstBuilding, BuildGuide::PressBuild), EGestureHintKind::None);
	TestEqual(TEXT("M4 Confirm = Drag"), ResolveGesture(EC::PlaceDesks, DeskGuide::Confirm), EGestureHintKind::Drag);
	TestEqual(TEXT("M4 PlaceMore = Drag"), ResolveGesture(EC::PlaceDesks, DeskGuide::PlaceMore), EGestureHintKind::Drag);
	TestEqual(TEXT("M4 OpenPlacement = None"), ResolveGesture(EC::PlaceDesks, DeskGuide::OpenPlacement), EGestureHintKind::None);
	TestEqual(TEXT("M4 PickDesk = None"), ResolveGesture(EC::PlaceDesks, DeskGuide::PickDesk), EGestureHintKind::None);
	TestEqual(TEXT("M5 = None"), ResolveGesture(EC::RecruitEmployees, RecruitGuide::PressPull), EGestureHintKind::None);
	TestEqual(TEXT("Company selection teaches Tap"), ResolveGesture(EC::EnterOffice, EnterOfficeGuide::ClickBuilding), EGestureHintKind::Tap);
	TestEqual(TEXT("Office entry button has no world Tap"), ResolveGesture(EC::EnterOffice, EnterOfficeGuide::PressEnter), EGestureHintKind::None);

	TestEqual(TEXT("Factory boost anchor"), ResolveAnchor(EC::CollectBricks, BrickGuide::BoostLaborers), EGestureAnchorKind::BrickFactory);
	TestEqual(TEXT("Observation has no anchor"), ResolveAnchor(EC::CollectBricks, BrickGuide::ObserveLaborers), EGestureAnchorKind::None);
	TestEqual(TEXT("Collection holds the factory building"), ResolveAnchor(EC::CollectBricks, BrickGuide::CollectBricks), EGestureAnchorKind::BrickFactory);
	TestEqual(TEXT("Preview anchor"), ResolveAnchor(EC::PlaceDesks, DeskGuide::PlaceMore), EGestureAnchorKind::PlacementPreview);
	TestEqual(TEXT("No anchor"), ResolveAnchor(EC::EnterOffice, EnterOfficeGuide::PressEnter), EGestureAnchorKind::None);
	TestEqual(TEXT("Company Tap follows the spotlight actor"), ResolveAnchor(EC::EnterOffice, EnterOfficeGuide::ClickBuilding), EGestureAnchorKind::SpotlightActor);

	TestEqual(TEXT("Factory observation has no dim"), ResolveDimScale(EC::CollectBricks, BrickGuide::ObserveLaborers), 0.f);
	TestEqual(TEXT("Expansion observation has no dim"), ResolveDimScale(EC::CollectBricks, BrickGuide::WatchExpansion), 0.f);
	TestEqual(TEXT("Factory hold dims the world"), ResolveDimScale(EC::CollectBricks, BrickGuide::BoostLaborers), 1.f);
	TestEqual(TEXT("Company tap dims the world"), ResolveDimScale(EC::EnterOffice, EnterOfficeGuide::ClickBuilding), 1.f);
	TestEqual(TEXT("Collection hold uses the timed world dim"), ResolveDimScale(EC::CollectBricks, BrickGuide::CollectBricks), 1.f);
	TestEqual(TEXT("Factory button has no dim"), ResolveDimScale(EC::CollectBricks, BrickGuide::OpenFactory), 0.f);
	TestEqual(TEXT("Placement dim 0"), ResolveDimScale(EC::BuildFirstBuilding, BuildGuide::PlaceBuilding), 0.f);
	TestEqual(TEXT("Build button has no dim"), ResolveDimScale(EC::BuildFirstBuilding, BuildGuide::PressBuild), 0.f);
	TestEqual(TEXT("Desk dim 0"), ResolveDimScale(EC::PlaceDesks, DeskGuide::Confirm), 0.f);
	TestEqual(TEXT("Desk catalog has no dim"), ResolveDimScale(EC::PlaceDesks, DeskGuide::PickDesk), 0.f);
	TestEqual(TEXT("Office entry button has no dim"), ResolveDimScale(EC::EnterOffice, EnterOfficeGuide::PressEnter), 0.f);
	TestEqual(TEXT("M6 open board has no dim"), ResolveDimScale(EC::LaunchFirstInHouseProject, InHouseGuide::OpenBoard), 0.f);
	TestEqual(TEXT("M6 launch has no dim"), ResolveDimScale(EC::LaunchFirstInHouseProject, InHouseGuide::PressLaunch), 0.f);
	TestEqual(TEXT("Recruit pull has no dim"), ResolveDimScale(EC::RecruitEmployees, RecruitGuide::PressPull), 0.f);
	TestEqual(TEXT("Failed launch result keeps the report visible"), ResolveDimScale(EC::LaunchFirstInHouseProject, InHouseGuide::DiscardFailed), 0.f);

	TestEqual(TEXT("Derived world tap dims"), ResolveDerivedDimScale(true, false), 1.f);
	TestEqual(TEXT("Derived world observation has no dim"), ResolveDerivedDimScale(true, true), 0.f);
	TestEqual(TEXT("Derived button has no dim"), ResolveDerivedDimScale(false, false), 0.f);

	TestEqual(TEXT("Dim is full on step entry"), ResolveTimedDimScale(0.f, 2.f), 1.f);
	TestEqual(TEXT("Dim is half way at 1s"), ResolveTimedDimScale(1.f, 2.f), 0.5f);
	TestEqual(TEXT("Dim is gone after 2s"), ResolveTimedDimScale(2.f, 2.f), 0.f);
	TestEqual(TEXT("Dim stays gone"), ResolveTimedDimScale(9.f, 2.f), 0.f);
	TestEqual(TEXT("Zero fade time never dims"), ResolveTimedDimScale(0.f, 0.f), 0.f);
	return true;
}

#endif
