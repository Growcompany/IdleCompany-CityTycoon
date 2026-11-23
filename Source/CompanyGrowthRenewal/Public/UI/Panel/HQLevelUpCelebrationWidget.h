#pragma once

#include "CoreMinimal.h"
#include "UI/AnimatedActivatableWidget.h"
#include "UI/Element/HQ/HQPanelTypes.h"
#include "Utils/HQTowerClimbFxMath.h"
#include "HQLevelUpCelebrationWidget.generated.h"

class UButton;
class UImage;
class UCanvasPanel;
class UHorizontalBox;
class UVerticalBox;
class UCommonTextBlock;
class UMaterialInstanceDynamic;
class UHQCelebrationRewardCardWidget;
class USoundManagerSubsystem;

/**
 * 본사 레벨업·기업 등급 승급 축하 — 로비에서 빌딩을 타고 올라가 꼭대기에 새 층이 박히고 뒤로 빠지는 장면.
 * 시각·위치 계산은 HQTowerClimbFxMath.h, 모양은 WBP 가 갖고 이 클래스는 그 결과를 위젯에 옮기기만 한다.
 */
UCLASS()
class COMPANYGROWTHRENEWAL_API UHQLevelUpCelebrationWidget : public UAnimatedActivatableWidget
{
	GENERATED_BODY()

public:
	UHQLevelUpCelebrationWidget(const FObjectInitializer& ObjectInitializer);

	void SetLevelUpInfo(int32 InOldLevel, int32 InNewLevel, const TArray<FHQRewardSlot>& InRewardSlots);

	// 기업 등급 승급도 같은 등반 장면을 쓴다. 명판에서는 숫자 대신 등급 이름이 넘어간다.
	void SetTitlePromotion(const FText& InOldTitle, const FText& InNewTitle, int32 InOldTier, int32 InNewTier);

	// 튜토리얼 안내가 짚을 닫기 자리 — 연출이 끝나 터치로 닫힐 때만(그 전엔 nullptr).
	UWidget* GetCloseTargetWidget() const;

	// 튜토리얼 말풍선이 붙을 자리(명판) — 닫기 안내는 카드 줄 아래라 그 옆에 붙이면 카드를 덮는다.
	UWidget* GetGuideBubbleAnchorWidget() const { return Plaque.Get(); }

protected:
	virtual void NativeOnActivated() override;
	virtual void NativeOnDeactivated() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

	// ===== 바탕·월드 (월드 = 카메라가 움직이는 층) =====

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> BackgroundBtn = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UImage> SkyImage = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UCanvasPanel> WorldCanvas = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UImage> CityGlow = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UCanvasPanel> NeighborLayer = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UCanvasPanel> TowerRoot = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UImage> Scaffold = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UCanvasPanel> TopPiece = nullptr;

	// 새 층 창 8칸(앞 6 + 옆 2)
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UCanvasPanel> NewWindows = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UImage> Beacon = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UImage> BeaconGlow = nullptr;

	// 먼지 10
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UCanvasPanel> DustLayer = nullptr;

	// 불꽃 16
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UCanvasPanel> SparkLayer = nullptr;

	// ===== 제목 =====

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> EyebrowText = nullptr;

	// 「LEVEL UP!」 9칸 — 칸마다 UOverlay[글자 UImage, 광택 UImage]
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UHorizontalBox> TitleRowLevel = nullptr;

	// 「RANK UP!」 8칸, 같은 구조
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UHorizontalBox> TitleRowRank = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UImage> TitleBloom = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UImage> TitleRing = nullptr;

	// 제목 착지 불꽃 16
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UCanvasPanel> TitleSparkLayer = nullptr;

	// 반짝이 별 3
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UCanvasPanel> StarLayer = nullptr;

	// ===== 명판 =====

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UWidget> Plaque = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> PlaqueLvText = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UWidget> NumberClip = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> PlaqueNumOld = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> PlaqueNumNew = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UWidget> NameClip = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> PlaqueNameOld = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> PlaqueNameNew = nullptr;

	// ===== 보상·닫기 =====

	// 자식 UHorizontalBox 2줄, 줄마다 UHQCelebrationRewardCardWidget 4장
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UVerticalBox> RewardArea = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> TouchToCloseText = nullptr;

private:
	UFUNCTION()
	void OnBackgroundClicked();

	bool ValidateBindings() const;
	void ApplySetup();
	void CacheAnimatedWidgets();
	void ApplyModeAndTexts();
	void ApplyRewardCards();
	void ApplyRewardRowShift(bool bTwoRows);
	void ApplyMotionPivots();
	void DrawFrame(float T);
	void SkipToEnd();
	void ResumeAtEnd();
	void PlayDueSounds(float T);
	bool EnsureTitleRowMetrics();
	UHorizontalBox* GetActiveTitleRow() const;
	USoundManagerSubsystem* GetSoundManager() const;

	int32 OldLevel = 1;
	int32 NewLevel = 2;
	bool bTitleMode = false;
	FText OldTitle;
	FText NewTitle;
	TArray<FHQRewardSlot> RewardSlots;

	// FHQRewardSlot 은 리플렉션 구조체가 아니라 카드에 넣기 전까지 아이콘을 GC 에서 지켜 줄 곳이 따로 필요하다
	UPROPERTY(Transient)
	TArray<TObjectPtr<UObject>> RewardIconRefs;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UWidget>> NewWindowWidgets;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UWidget>> DustWidgets;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UWidget>> SparkWidgets;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UWidget>> TitleSparkWidgets;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UWidget>> StarWidgets;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UWidget>> LetterWidgets;

	// LetterWidgets 와 같은 순서. 광택 그림이 없는 칸(공백)은 nullptr
	UPROPERTY(Transient)
	TArray<TObjectPtr<UWidget>> GlossWidgets;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UHQCelebrationRewardCardWidget>> RewardCards;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> GlossMIDs;

	HQTowerClimbFx::FClimbTimeline Timeline = HQTowerClimbFx::FClimbTimeline();
	float IntroTimer = 0.f;
	float LastSkipTime = -1.f;
	bool bReduceMotion = false;

	// 바인딩 검사를 통과하고 캐시까지 끝났을 때만 그린다 — 아니면 탭 한 번에 닫히는 빈 창으로 남는다
	bool bSceneReady = false;
	// 새 내용이 들어왔거나 닫혔던 창이다 — 다음 활성화에서 처음부터 그린다(다른 창에 덮였다 돌아오면 아님)
	bool bReplayPending = true;
	// 마지막 별까지 끝난 뒤엔 닫기 안내 맥동만 계산한다
	bool bSettled = false;

	bool bWhooshPlayed = false;
	bool bLandPlayed = false;
	bool bFanfarePlayed = false;

	bool bBeaconLit = false;
	bool bGlossShown = false;
	int32 VisibleCardCount = 0;

	// 두 줄 보상일 때 올리기 전 WBP 저작 위치(재사용 인스턴스에서 한 줄로 돌아올 때 복원)
	bool bRewardSlotBaseCached = false;
	FVector2D PlaqueSlotBase = FVector2D::ZeroVector;
	FVector2D RewardAreaSlotBase = FVector2D::ZeroVector;

	// 제목 줄 배치 — 첫 배치가 끝난 뒤 한 번 읽어 광택 위치·별 위치에 쓴다
	bool bTitleRowMetricsReady = false;
	float TitleRowWidth = 0.f;
	TArray<float> LetterOffsets;
	TArray<float> LetterWidths;
	TArray<float> StarOffsetsX;
};
