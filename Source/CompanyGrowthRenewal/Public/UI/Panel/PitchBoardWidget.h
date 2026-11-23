#pragma once

#include "CoreMinimal.h"
#include "CommonActivatableWidget.h"
#include "Engine/TimerHandle.h"
#include "Data/ProjectBoardData.h"
#include "Enum/CompanyType.h"
#include "Enum/CountryType.h"
#include "Enum/QualityGrade.h"
#include "Table/ProjectDataTable.h"
#include "UI/PitchBoardText.h"
#include "Manager/LaunchLootManagerSubsystem.h"
#include "PitchBoardWidget.generated.h"

class UBorder;
class UButton;
class UModalFrameWidget;
class UCommonTextBlock;
class UTextBlock;
class UCommonButtonBase;
class UCommonButtonStyle;
class UCommonButtonGroupBase;
class UImage;
class UOverlay;
class UPanelWidget;
class UProgressBar;
class UScrollBox;
class UOfficeRequestCardWidget;
class UPitchTileWidget;
class UPitchTierTabWidget;
class UUniformGridPanel;
class UOfficeStageProgressManager;
class UTableManagerSubsystem;
class UHorizontalBox;
class UProbabilityInfoPanelWidget;
class UButtonWidget;
class UWidget;
class UManufacturingDevelopmentManager;
class UProductionOrderManager;
class UWidgetSwitcher;
class UMaterialInstanceDynamic;
struct FPitchTileData;
struct FManufacturingResearchStatus;

/**
 * 착수 = 기획 보드 (UI_PitchBoardPanel). 현재 티어 프로젝트를 타일로 깔고, 선택한 프로젝트를 우측 카드로 보여준다.
 * 판정/수익은 열 때마다 현재 착석 로스터로 재계산하고 저장하지 않는다.
 * 스펙: docs/superpowers/specs/2026-09-19-pitch-board-polish-design.md
 */
UCLASS()
class COMPANYGROWTHRENEWAL_API UPitchBoardWidget : public UCommonActivatableWidget
{
	GENERATED_BODY()

public:
	// 튜토리얼 M6 앵커 — 지금 카드가 실제로 보이는 CTA
	UWidget* GetRecommendCardCtaWidget() const;
	UWidget* GetExpectationWidget() const;
	UWidget* GetOperationEstimateWidget() const;
	UWidget* GetProjectTileWidget(int32 ProjectIndex) const;
	UWidget* GetProjectCardCtaWidget(int32 ProjectIndex) const;
	bool IsProjectCardGateRisk(int32 ProjectIndex) const;
	UWidget* GetCloseButtonWidget() const;

	// 제조 보드 앵커 — 카드 대신 제품 목록 + 상세 버튼을 쓴다
	bool IsManufacturingBoard() const { return IsManufacturingType(Industry); }
	UWidget* GetManufacturingRowWidget(int32 ProjectIndex) const;
	UWidget* GetManufacturingCtaWidget(int32 ProjectIndex) const;
	int32 GetManufacturingSelectedQuantity() const { return ManufacturingQuantity; }

	// 보드를 특정 티어로 연다 (범위 밖은 현재 티어로 클램프)
	void OpenTier(int32 Tier);

	// 완료 결과에서 이어 온 제품의 티어와 수량 확보 카드를 선택한다.
	void OpenProject(int32 ProjectIndex);

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeOnActivated() override;
	virtual void NativeOnDeactivated() override;
	virtual bool NativeOnHandleBackAction() override;

	// 최초 진입 코치마크 (DT_PanelIntro PanelKey="PitchBoard")
	void TryPlayPanelIntro();
	void HandlePanelIntroFinished();
	FTimerHandle PanelIntroTimer;
	TWeakObjectPtr<class UPanelIntroOverlayWidget> PanelIntroOverlay;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

	// ── 헤더 ──
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UModalFrameWidget> ModalFrame;

	UPROPERTY(meta = (BindWidgetOptional))
	UButton* BackgroundBtn;

	// ── 좌측 세로 티어 레일 ──
	// 탭은 런타임 생성(UPitchTierTabWidget). 디자이너에선 비어 있는 게 정상.
	UPROPERTY(meta = (BindWidget))
	UPanelWidget* TierRailBox;

	UPROPERTY(meta = (BindWidgetOptional))
	UScrollBox* TierRailScroll;

	// 그리드 상단 진행 안내와 다음 단계 해금 진행 바. C++ 주입.
	UPROPERTY(meta = (BindWidget))
	UCommonTextBlock* Text_GridSub;

	UPROPERTY(meta = (BindWidget))
	UProgressBar* HeaderProgressBar;

	// ── 본문 ──
	// 카드 뒤 판정 글로우 — RenderCard 가 표시 카드의 판정색(통과 그린/미달 레드)으로 색+알파를 준다(기본 알파 0).
	// Optional 이라 새 트리 붙여넣기 전 구 WBP 도 컴파일된다(전환 창).
	UPROPERTY(meta = (BindWidgetOptional))
	UImage* VerdictGlow;

	// 카드 전환 애니메이션 대상 — 글로우+카드를 함께 감싼 오버레이. 페이드/슬라이드는 RenderTransform 만(레이아웃 무영향).
	UPROPERTY(meta = (BindWidgetOptional))
	UOverlay* CardOverlay;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> TitleText;

	UPROPERTY(meta = (BindWidget))
	UOfficeRequestCardWidget* Card;

	// 제조 전용 상세. 시각 구성은 WBP에 저장하고 값과 상태만 주입한다.
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UWidget> ManufacturingDetailRoot;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UCommonTextBlock> ManufacturingProductName;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UImage> ManufacturingCoverImage;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UCommonTextBlock> MfgSubName;

	// 그림 위 상태: 미개발 / 개발 중 / 개발 완료 / 포인트 부족 / 확보 완료.
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UWidgetSwitcher> MfgStatusSwitcher;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UWidget> MfgStageProgress;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UProgressBar> MfgStatusProgressBar;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UCommonTextBlock> MfgStatusProgressText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UCommonTextBlock> MfgStatusSecuredText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UWidget> MfgQuantitySection;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UCommonTextBlock> ManufacturingQuantityText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButtonWidget> ManufacturingMinButton;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButtonWidget> ManufacturingMinusButton;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButtonWidget> ManufacturingPlusButton;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButtonWidget> ManufacturingMaxButton;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UWidget> MfgShortageNotice;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UCommonTextBlock> MfgShortageTitle;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UWidget> MfgPointsSection;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UCommonTextBlock> MfgPointsHeading;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UWidget> MfgTimeSection;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UCommonTextBlock> MfgTimeHeading;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UCommonTextBlock> MfgTimeValue;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButtonWidget> ManufacturingReserveButton;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UCommonTextBlock> MfgReserveLabel;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UCommonTextBlock> MfgReserveMoreLabel;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UWidget> MfgFactoryRoot;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButtonWidget> MfgFactoryButton;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UWidget> MfgListHeader;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UCommonTextBlock> MfgListTitle;
	UPROPERTY(EditAnywhere, Category = "PitchBoard|Manufacturing") TSubclassOf<UCommonButtonStyle> ManufacturingPrimaryButtonStyle;
	UPROPERTY(EditAnywhere, Category = "PitchBoard|Manufacturing") TSubclassOf<UCommonButtonStyle> ManufacturingSecondaryButtonStyle;

	UPROPERTY(EditAnywhere, Category = "PitchBoard|Manufacturing") float ManufacturingRailWidth = 0.f;
	UPROPERTY(EditAnywhere, Category = "PitchBoard|Manufacturing") float ManufacturingListWidth = 0.f;
	UPROPERTY(EditAnywhere, Category = "PitchBoard|Manufacturing") float ManufacturingDetailWidth = 0.f;
	UPROPERTY(EditAnywhere, Category = "PitchBoard|Manufacturing") float ManufacturingTierGap = 0.f;
	UPROPERTY(EditAnywhere, Category = "PitchBoard|Manufacturing") float ManufacturingListHeaderHeight = 0.f;
	UPROPERTY(EditAnywhere, Category = "PitchBoard|Manufacturing") bool bOverrideManufacturingInsets = false;
	UPROPERTY(EditAnywhere, Category = "PitchBoard|Manufacturing") FMargin ManufacturingRailPadding;
	UPROPERTY(EditAnywhere, Category = "PitchBoard|Manufacturing") FMargin ManufacturingTrayPadding;
	UPROPERTY(EditAnywhere, Category = "PitchBoard|Manufacturing") FMargin ManufacturingGridPadding;
	UPROPERTY(EditAnywhere, Category = "PitchBoard|Manufacturing") FMargin ManufacturingScrollPadding;
	UPROPERTY(EditAnywhere, Category = "PitchBoard|Manufacturing") FLinearColor ManufacturingValueInk = FLinearColor::White;
	UPROPERTY(EditAnywhere, Category = "PitchBoard|Manufacturing") FLinearColor ManufacturingDisabledInk = FLinearColor::FromSRGBColor(FColor(0xC9, 0xD1, 0xDC));
	UPROPERTY(EditAnywhere, Category = "PitchBoard|Manufacturing") FLinearColor ManufacturingSubInk = FLinearColor::FromSRGBColor(FColor(0x9A, 0xA7, 0xB8));
	UPROPERTY(EditAnywhere, Category = "PitchBoard|Manufacturing") FLinearColor ManufacturingSubShortInk = FLinearColor::FromSRGBColor(FColor(0xFF, 0x85, 0x89));

	// 현재 티어 프로젝트의 스크롤 그리드 — 타일은 런타임 생성
	UPROPERTY(meta = (BindWidget))
	UUniformGridPanel* TileGrid;

	UPROPERTY(meta = (BindWidgetOptional))
	UHorizontalBox* RewardPreviewBox;

	UPROPERTY(meta = (BindWidgetOptional))
	UBorder* RewardPreviewPanel;

	UPROPERTY(meta = (BindWidgetOptional))
	UCommonTextBlock* Text_RewardTitle;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UButtonWidget> RewardOddsButton;

	UPROPERTY(EditAnywhere, Category = "PitchBoard|Rewards")
	FVector2D RewardCardSize = FVector2D(112.f, 112.f);

	UPROPERTY(EditAnywhere, Category = "PitchBoard|Rewards")
	FVector2D RewardIconSize = FVector2D(96.f, 96.f);

private:
	// 보드 1칸의 계산 결과 묶음. 타일·카드·추천이 모두 이 한 벌에서 나온다.
	struct FBoardRow
	{
		FProjectData Project;
		FProjectBoardSlot BoardSlot;
		PitchBoardText::FPitchBoardEntry Entry;
		PitchBoardText::ETileVerdict Verdict = PitchBoardText::ETileVerdict::Short;
		bool bDeveloped = false;
		bool bResearchInProgress = false;
		bool bQuantitySecured = false;
		bool bHasShipped = false;
		EQualityGrade ReleaseGrade = EQualityGrade::Max;
		// 제조 전용 ― 이 건물의 확보 잔량 합 / 최초 개발 진행률(0~1)
		int32 SecuredQuantity = 0;
		float ResearchFraction = 0.f;
	};

	// 로스터 수집 → 행 계산 → 레일/타일/카드/헤더 렌더. 여는 순간에만 돈다(틱 금지).
	void Rebuild();
	void RenderTiles();
	void RenderCard();
	FPitchTileData BuildTileData(const FBoardRow& BoardRow) const;
	// 상태가 바뀌면 기존 타일의 상태 표시를 갱신한다.
	void RefreshManufacturingTiles();
	void RenderManufacturingDetail();
	void RenderManufacturingResearch(const FManufacturingResearchStatus& Research, bool bLocked, bool bLabelsValid);
	void RenderManufacturingQuantity(const FBoardRow& BoardRow, bool bLocked, bool bLabelsValid);
	void SetManufacturingFieldRow(int32 FieldIndex, bool bVisible, const FText& Value, const FText& Sub, bool bShort);
	void SetManufacturingCta(const FText& Label, bool bEnabled, bool bMore = false);
	void CacheManufacturingFieldWidgets();
	void ApplyManufacturingLayout();
	void SetManufacturingQuantity(int32 NewQuantity);
	int32 GetManufacturingMaxQuantity() const;
	void HandleManufacturingReserve();
	void HandleManufacturingMinus();
	void HandleManufacturingPlus();
	void HandleManufacturingMin();
	void HandleManufacturingMax();
	void HandleManufacturingFactoryMove();
	ECountryType FindManufacturingFactoryCountry(int32 ProjectIndex) const;
	void HandleManufacturingPointsChanged(int32 BuildingID);
	int32 ManufacturingQuantity = 1;
	// 최대를 따라가는 중 ― 포인트가 늘면 수량도 늘어난다. 사용자가 다른 값을 고르면 끈다.
	bool bManufacturingQuantityAtMax = true;
	int32 DisplayedManufacturingCoverProject = INDEX_NONE;
	int32 DisplayedResearchProjectIndex = INDEX_NONE;

	// − / + 길게 누르기 ― 0.35초 뒤부터 반복하고 오래 누를수록 한 번에 크게 움직인다.
	void HandleManufacturingMinusPressed();
	void HandleManufacturingPlusPressed();
	void HandleManufacturingStepReleased();
	void TickManufacturingRepeat();
	FTimerHandle ManufacturingRepeatTimer;
	int32 ManufacturingRepeatDirection = 0;
	int32 ManufacturingRepeatTicks = 0;
	// 길게 누르기로 이미 움직였으면 손을 뗄 때 오는 클릭 1회를 무시한다.
	bool bManufacturingRepeatFired = false;

	// 분야 행 위젯 캐시(이름 규칙 조회).
	struct FManufacturingFieldWidgets
	{
		TWeakObjectPtr<UWidget> Row;
		TWeakObjectPtr<UWidget> Alert;
		TWeakObjectPtr<UCommonTextBlock> Name;
		TWeakObjectPtr<UCommonTextBlock> Value;
		TWeakObjectPtr<UCommonTextBlock> Sub;
	};
	FManufacturingFieldWidgets ManufacturingFieldWidgets[3];
	bool bManufacturingFieldWidgetsCached = false;

	// 프로젝트 모드로 재사용될 때 되돌릴 원래 열 폭(첫 적용 때 기록).
	TOptional<float> OriginalRailWidth;
	TOptional<float> OriginalListWidth;
	TOptional<float> OriginalDetailWidth;
	TOptional<float> OriginalListHeaderHeight;
	TOptional<FMargin> OriginalRailPadding;
	TOptional<FMargin> OriginalTrayPadding;
	TOptional<FLinearColor> OriginalRailTint;
	TOptional<FLinearColor> OriginalTrayTint;
	TOptional<ESlateVisibility> OriginalRailHairlineVisibility;
	TOptional<FMargin> OriginalGridPadding;
	TOptional<FMargin> OriginalScrollPadding;
	TOptional<ESlateVisibility> OriginalScrollBarVisibility;

	// 상세 그림 무대의 제품 키 재질 MID(흰 배경을 무대에 녹인다).
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> ManufacturingCoverMID;

	// 좌측 레일 = MaxTier() 개 티어탭을 런타임 생성해 TierRailBox 에 채운다
	void RenderTierRail();
	// 그리드 상단의 다음 단계 해금 안내와 진행 바를 다시 채운다
	void RenderGridHeader();
	void RenderRewardPreview();
	void HandleRewardOddsClicked();
	void HideRewardOdds();

	TArray<FLaunchLootPreviewEntry> RewardPreviewEntries;

	UPROPERTY(Transient)
	TObjectPtr<UProbabilityInfoPanelWidget> RewardOddsPopup;

	// 선택 링만 다시 칠한다 — 타일 재생성 없이 선택을 옮기는 경로
	void UpdateTileSelection();
	// 레일 탭 선택만 다시 칠한다 (타일의 UpdateTileSelection 미러)
	void UpdateTierRailSelection();

	const FBoardRow* FindRow(int32 ProjectIndex) const;

	// 카드와 같은 식(ComputeDisciplineTarget)으로 최저 달성률 직능을 뽑는다
	static void ComputeWorstDiscipline(const FProjectBoardSlot& BoardSlot, float& OutRatio, int32& OutSlot);

	UFUNCTION()
	void HandleTileClicked(int32 ProjectIndex);

	UFUNCTION()
	void HandleCardAccepted(int32 SlotIndex);

	// 잠금 탭 클릭은 토스트로 안내하고, 열린 탭 전환은 그룹 선택 변경에서 처리한다.
	UFUNCTION()
	void HandleTierTabClicked(int32 Tier);

	UFUNCTION()
	void HandleTierSelectionChanged(UCommonButtonBase* SelectedButton, int32 ButtonIndex);

	UFUNCTION()
	void OnCloseClicked();

	UFUNCTION()
	void OnBackgroundClicked();

	UTableManagerSubsystem* GetTableMgr() const;
	UOfficeStageProgressManager* GetStageMgr() const;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UPitchTileWidget>> Tiles;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UPitchTierTabWidget>> TierTabs;

	UPROPERTY(Transient)
	TObjectPtr<UCommonButtonGroupBase> TierButtonGroup;

	bool bUpdatingTierRail = false;
	bool bScrollSelectedTierPending = false;

	TArray<FBoardRow> Rows;

	ECompanyType Industry = ECompanyType::Game;
	int32 ViewTier = 0;          // 0 = 미결정(첫 Rebuild 에서 현재 티어로)
	int32 CurrentTier = 1;

	// 둘 다 ProjectIndex (배열 인덱스 아님) — 티어를 넘나들어도 같은 키로 남는다
	int32 RecommendedIndex = INDEX_NONE;
	int32 SelectedIndex = INDEX_NONE;

	// ── 카드 전환 애니메이션 ── 타일 선택 시 카드가 페이드아웃+슬라이드다운 → 새 내용 → 페이드인+슬라이드업.
	// NativeTick 이 RenderTransform(오버레이)만 굴린다. 나가는 페이즈 끝에서 RenderCard() 로 내용을 교체.
	void BeginCardChangeTransition();
	bool bCardTransitioning = false;
	bool bCardExiting = false;
	float CardTransElapsed = 0.0f;
};
