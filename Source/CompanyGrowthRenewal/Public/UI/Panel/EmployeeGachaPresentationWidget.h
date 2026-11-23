#pragma once

#include "CoreMinimal.h"
#include "CommonActivatableWidget.h"
#include "Data/GachaRecruitmentData.h"
#include "Enum/GachaTier.h"
#include "Enum/LootBoxRarity.h"
#include "EmployeeGachaPresentationWidget.generated.h"

class UTextBlock;
class UImage;
class UCanvasPanel;
class UButtonWidget;
class UCloseButtonWidget;
class URecruitmentManagerSubsystem;
class AGachaCaptureStage;
class UEmployeeIdCardMiniWidget;
class UEmployeeManager;
class UAudioComponent;

/**
 * 오피스 채용 도착 카드 — 채용된 직원의 사원증을 뽑기 순서대로 각자의 책상 위에 공개하고 좌석으로 이동시킨다.
 * 1명이면 센터 사원증(IdCardBox), 2명 이상이면 직원마다 미니 사원증을 만든다. 증명사진은 촬영된 초상 PNG.
 * 흐름 서브시스템이 실제로 고용을 확정한 결과만 넘긴다(고용하지 못한 몫은 환급되고 카드도 없다).
 * 채용은 흐름이 이미 저장했으므로 이 위젯은 적립을 수행하지 않는다.
 * 사원증 외형 SOT: docs/superpowers/specs/2026-07-11-employee-gacha-idcard-reveal-design.md
 */
UCLASS()
class COMPANYGROWTHRENEWAL_API UEmployeeGachaPresentationWidget : public UCommonActivatableWidget
{
	GENERATED_BODY()

public:
	/** 이미 채용된 결과를 뽑기 순서대로 각자의 책상 위에 공개한다. Tier 는 호출 계약만 유지하고 표시에는 쓰지 않는다. */
	void SetupOfficeArrival(const TArray<FGachaResultData>& Results, EGachaTier Tier, int32 BuildingIndex,
		const TArray<FVector>& SeatTargets);
	void NotifyOfficeEmployeeArrived(int32 RollIndex);
	bool IsOfficePortraitReady(int32 RollIndex) const
	{
		return OfficePortraitReady.IsValidIndex(RollIndex) && OfficePortraitReady[RollIndex];
	}
	bool IsOfficeArrivalFinished() const { return bOfficeArrivalFinished; }

	// M4 미션 가이드 — [확인] 버튼 하이라이트 타겟
	UWidget* GetConfirmButtonWidget() const;

	// WBP 기본값으로 저장된 캡처 무대 클래스. 이 위젯은 읽지 않지만 에셋에 직렬화돼 있어 에셋 정리 전까지 유지한다.
	UPROPERTY(EditDefaultsOnly, Category = "Gacha")
	TSubclassOf<AGachaCaptureStage> CaptureStageClass;

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;

	// 사원증 텍스트/사진 (라이트 플레이트 위)
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional)) UTextBlock* ResultNameText;
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional)) UImage* ResultDepartmentIcon;
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional)) UImage* CharacterImage; // 증명사진 칸 (초상 PNG)

	// 도착 카드에서는 늘 숨긴다 — 미션 가이드가 GetConfirmButtonWidget 으로 조회한다
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget)) UButtonWidget* ConfirmButton;
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional)) UCloseButtonWidget* UIE_CloseButton;

	// 사원증 트리 요소 (전부 Optional). 도착 카드는 사원증·포토링·착지 링 브러시만 쓰고 나머지 연출 요소는 숨긴다.
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional)) UImage* DimBG;
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional)) UCanvasPanel* StageCanvas; // 카드·착지 링을 올리는 캔버스
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional)) UImage* SlotGlow;
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional)) UWidget* SlotBar;
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional)) UWidget* PeekClip;
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional)) UWidget* PeekCard;
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional)) UWidget* IdCardBox; // 센터 사원증 루트 (1명 도착 카드)
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional)) UImage* PhotoRing;
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional)) UImage* CardShine;
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional)) UImage* CardBackGlow;
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional)) UImage* BeamImage;
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional)) UImage* FlashOverlay;
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional)) UImage* ShockwaveRing; // 착지 링이 브러시를 복사해 쓴다
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional)) UWidget* StampBox;
	// 트리에 남아 있는 풀스크린 FX 레이어. C++ 는 쓰지 않지만 WBP 트리 정리 전까지 바인딩을 유지한다.
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional)) UCanvasPanel* FXLayer;

private:
	void DisplayCard(const FGachaResultData& Result);
	// 트리 저작 상태와 무관하게 연출 요소·버튼을 숨긴 출발 상태로 맞춘다
	void ResetStagingVisuals();

	void SpawnSideCards();  // 직원별 미니 사원증 생성 + StageCanvas 배치 (공개 전 Hidden)
	void UpdateOfficeArrival(float DeltaTime);
	UWidget* GetOfficeCardForRoll(int32 RollIndex) const;
	void RebuildOfficeLandingEffects();
	void ClearOfficeLandingEffects();
	void RefreshOfficePortrait(int32 RollIndex);
	void HandleOfficePortraitUpdated(int32 EmployeeID, int64 Revision);

	int32 CurrentBuildingIndex = INDEX_NONE;
	bool bOfficeArrival = false;
	bool bOfficeArrivalFinished = false;
	bool bReduceMotion = false;
	float OfficeTime = 0.f;
	float OfficeNextLandingSoundTime = 0.f;
	TArray<TWeakObjectPtr<UAudioComponent>> OfficeLandingSounds;
	TArray<FVector> OfficeSeatTargets; // 뽑기 순서와 동일
	TArray<float> OfficeRevealTimes; // 뽑기 순서. 음수는 시작 전
	// 배정된 직원이 착석하면 앞 카드와 간격을 두고 공개한다.
	TArray<bool> OfficeRevealRequested;
	TArray<bool> OfficePortraitReady;
	UPROPERTY() TArray<TObjectPtr<UImage>> OfficeLandingPulses;
	bool bOfficeCardsPlaced = false;

	// 뽑기 순서(사번 순서)
	TArray<FGachaResultData> BatchResults;
	UPROPERTY() TArray<TObjectPtr<UEmployeeIdCardMiniWidget>> SideCards; // BatchResults 와 같은 순서

	UPROPERTY() URecruitmentManagerSubsystem* RecruitmentManager = nullptr;
	UPROPERTY() UEmployeeManager* OfficeEmployeeManager = nullptr;
};
