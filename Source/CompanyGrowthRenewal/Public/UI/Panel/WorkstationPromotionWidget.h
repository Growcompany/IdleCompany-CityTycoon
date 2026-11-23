#pragma once

#include "CoreMinimal.h"
#include "UI/AnimatedActivatableWidget.h"
#include "Utils/FWidgetAnimationUtils.h"
#include "WorkstationPromotionWidget.generated.h"

class UButton;
class UImage;
class UOverlay;
class UCommonTextBlock;
class UTexture2D;

/** 책상 강화 성공 전체 화면 — 메달형 연출(빛줄기·펀치·컨페티·스파클)을 이 창이 소유한다. */
UCLASS()
class COMPANYGROWTHRENEWAL_API UWorkstationPromotionWidget : public UAnimatedActivatableWidget
{
	GENERATED_BODY()

public:
	void SetPromotionInfo(int32 OldGradeNumber, int32 NewGradeNumber, const FText& EquipmentChange,
		float GradeSpeedDeltaPercentPoints, TSoftObjectPtr<UTexture2D> NewGradeImage);

	// 튜토리얼 안내가 짚을 닫기 자리 — 등장 연출이 끝나 터치로 닫힐 때만. 글자 아래 전체 화면 버튼이 탭을 받는다
	UWidget* GetCloseTargetWidget() const;

protected:
	virtual void NativeOnActivated() override;
	virtual void NativeOnDeactivated() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	UButton* BackgroundBtn;

	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	UImage* RayEffectImage;

	UPROPERTY(BlueprintReadWrite, meta = (BindWidgetOptional))
	UImage* FlashOverlay;

	UPROPERTY(BlueprintReadWrite, meta = (BindWidgetOptional))
	UOverlay* TitleContainer = nullptr;

	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	UCommonTextBlock* EyebrowText;

	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	UCommonTextBlock* LevelUpTitleText;

	UPROPERTY(BlueprintReadWrite, meta = (BindWidgetOptional))
	UCommonTextBlock* OldLevelText;

	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	UCommonTextBlock* NewLevelText;

	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	UCommonTextBlock* RewardDescText;

	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	UCommonTextBlock* TouchToCloseText;

	// ===== 메달 히어로 (2026-07-20 리디자인 B안) =====

	// WBP 기본값이 보이는 상태라 C++ 가 접어 둔다
	UPROPERTY(BlueprintReadWrite, meta = (BindWidgetOptional))
	UWidget* MedalBox = nullptr;

	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	UWidget* LevelRow = nullptr;

	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	UWidget* RewardPlate = nullptr;

	UPROPERTY(BlueprintReadWrite, meta = (BindWidgetOptional))
	UImage* SparkleA = nullptr;

	UPROPERTY(BlueprintReadWrite, meta = (BindWidgetOptional))
	UImage* SparkleB = nullptr;

	UPROPERTY(BlueprintReadWrite, meta = (BindWidgetOptional))
	UImage* SparkleC = nullptr;

	// ===== VFX 레이어 (WBP에 넣은 것만 동작) =====

	UPROPERTY(BlueprintReadWrite, meta = (BindWidgetOptional))
	UImage* GlowImage = nullptr;

	UPROPERTY(BlueprintReadWrite, meta = (BindWidgetOptional))
	UImage* GlowSmallImage = nullptr;

	UPROPERTY(BlueprintReadWrite, meta = (BindWidgetOptional))
	UImage* RaySubImage = nullptr;

	UPROPERTY(BlueprintReadWrite, meta = (BindWidgetOptional))
	UImage* SparkelsImage = nullptr;

	UPROPERTY(BlueprintReadWrite, meta = (BindWidgetOptional))
	UImage* ShineImage = nullptr;

	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	UImage* PromotionImage = nullptr;

	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	UCommonTextBlock* EffectDeltaText = nullptr;

	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	UCommonTextBlock* RetainedNoteText = nullptr;

private:
	UFUNCTION()
	void OnBackgroundClicked();

	FText CachedOldTitle;
	FText CachedNewTitle;

	// 회전 상태
	float RayRotation = 0.f;
	float RaySubRotation = 0.f;
	float SparkelsRotation = 0.f;

	// 등장 연출 타이머
	float IntroTimer = 0.f;
	bool bIntroComplete = false;

	// 새 등급 글자 강조 펀치 (0.6s 1회)
	FScalePunchAnimation MedalPunchAnim;
	bool bMedalPunchFired = false;

	// 스파클 팝 (StartTime부터 0.5s, scale 0→1.15→0)
	void DriveSparklePop(UImage* Sparkle, float StartTime) const;

	// 위젯 Opacity 보간 헬퍼
	static void LerpOpacity(UWidget* Widget, float Alpha);

	FText CachedEquipmentChange;
	float CachedGradeSpeedDeltaPercentPoints = 0.f;
	TSoftObjectPtr<UTexture2D> CachedGradeImage;
	float RevealElapsed = 0.f;
};
