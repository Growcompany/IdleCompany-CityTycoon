#pragma once

#include "CoreMinimal.h"
#include "Enum/MissionTypes.h"
#include "Manager/MissionGuidePhases.h"
#include "UI/Element/Common/GestureHintTypes.h"

enum class EGestureAnchorKind : uint8 { None, BrickFactory, PlacementPreview, SpotlightActor };

// 페이즈 → 제스처/앵커/딤 계수. 매니저 상태(미션 없음·클레임·결과 창)는 호출자가 먼저 거른다 — 여기는 표만 안다.
namespace GuideGestureRules
{
	inline bool IsPlacementDragPhase(EMissionConditionType Cond, int32 Phase)
	{
		return (Cond == EMissionConditionType::BuildFirstBuilding && Phase == BuildGuide::PlaceBuilding)
			|| (Cond == EMissionConditionType::PlaceDesks && (Phase == DeskGuide::Confirm || Phase == DeskGuide::PlaceMore));
	}
	inline bool IsFactoryHoldPhase(EMissionConditionType Cond, int32 Phase)
	{
		return (Cond == EMissionConditionType::CollectBricks
			&& (Phase == BrickGuide::BoostLaborers || Phase == BrickGuide::CollectBricks))
			|| (Cond == EMissionConditionType::RaiseBuildingFloor && Phase == RaiseFloorGuide::HoldFactory)
			|| (Cond == EMissionConditionType::ReinvestFactory && Phase == ReinvestFactoryGuide::HoldFactory);
	}
	inline bool IsWorldTapPhase(EMissionConditionType Cond, int32 Phase)
	{
		return Cond == EMissionConditionType::EnterOffice && Phase == EnterOfficeGuide::ClickBuilding;
	}
	inline EGestureHintKind ResolveGesture(EMissionConditionType Cond, int32 Phase)
	{
		if (IsFactoryHoldPhase(Cond, Phase)) return EGestureHintKind::Hold;
		if (IsPlacementDragPhase(Cond, Phase)) return EGestureHintKind::Drag;
		if (IsWorldTapPhase(Cond, Phase)) return EGestureHintKind::Tap;
		return EGestureHintKind::None;
	}
	inline EGestureAnchorKind ResolveAnchor(EMissionConditionType Cond, int32 Phase)
	{
		if (IsFactoryHoldPhase(Cond, Phase)) return EGestureAnchorKind::BrickFactory;
		if (IsPlacementDragPhase(Cond, Phase)) return EGestureAnchorKind::PlacementPreview;
		if (IsWorldTapPhase(Cond, Phase)) return EGestureAnchorKind::SpotlightActor;
		return EGestureAnchorKind::None;
	}
	// 딤은 3D 장면에서 대상을 찾게 돕는 월드 탭·홀드 걸음에만 ― 버튼은 입력 게이트가 엉뚱한 탭을 막으므로 강조만 한다
	inline float ResolveDimScale(EMissionConditionType Cond, int32 Phase)
	{
		return (IsFactoryHoldPhase(Cond, Phase) || IsWorldTapPhase(Cond, Phase)) ? 1.f : 0.f;
	}
	inline float ResolveDerivedDimScale(bool bWorldTarget, bool bObserve)
	{
		return (bWorldTarget && !bObserve) ? 1.f : 0.f;
	}
	// 걸음 진입 직후에만 어둡게 ― 이후엔 링·셰브론·손만 남아 화면을 계속 잠그지 않는다
	inline float ResolveTimedDimScale(float ElapsedSeconds, float FadeSeconds)
	{
		return FadeSeconds > 0.f ? FMath::Clamp(1.f - ElapsedSeconds / FadeSeconds, 0.f, 1.f) : 0.f;
	}
}
