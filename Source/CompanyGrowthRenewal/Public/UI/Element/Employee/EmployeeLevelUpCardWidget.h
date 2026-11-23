#pragma once

#include "CoreMinimal.h"
#include "CommonUserWidget.h"
#include "EmployeeLevelUpCardWidget.generated.h"

class UButtonWidget;
class UCommonButtonStyle;
class UCommonTextBlock;
class UTextBlock;
class UEmployeeManager;
class UImage;
class UProgressBar;
class UTexture2D;

/** Shows the selected employee's next level, rewards and personal experience cost. */
UCLASS()
class COMPANYGROWTHRENEWAL_API UEmployeeLevelUpCardWidget : public UCommonUserWidget
{
	GENERATED_BODY()

public:
	void Configure(int32 InEmployeeID);
	UWidget* GetLevelUpButtonWidget() const;
	/** The owning window drives this with its shared CTA sweep clock. */
	UImage* GetLevelUpShineImage() const { return LevelUpShine; }
	bool IsLevelUpReady() const { return bLevelUpReady; }

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	UPROPERTY(meta = (BindWidget)) TObjectPtr<UCommonTextBlock> CurrentLevelText;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UCommonTextBlock> NextLevelText;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UWidget> NextLevelGroup;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UCommonTextBlock> PrimaryDisciplineText;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UCommonTextBlock> CurrentWorkPowerText;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UCommonTextBlock> NextWorkPowerText;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UCommonTextBlock> CurrentStatPointText;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UCommonTextBlock> NextStatPointText;
	// 사무실 패널 띠의 「SP +N」 칩 숫자 — 레벨업 1번에 받는 SP. 직원창 카드에는 없다
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> SPChipGain;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UCommonTextBlock> ExperienceText;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UCommonTextBlock> LevelUpCostText;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UProgressBar> ExperienceBar;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UImage> PrimaryDisciplineIcon;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UButtonWidget> LevelUpButton;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UImage> LevelUpShine;
	// 보유 경험치 옆 「/ 4,800」 — bBarOnlyWhenShort 변형에서 모자랄 때만 보인다
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> ExperienceNeedText;
	// 버튼 안 비용 줄의 어두운 받침 — 비용이 없으면(최대 레벨) 같이 접는다
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UWidget> LevelUpCostPlate;

	// 사무실 띠 변형 — 경험치가 비용 이상이면 막대를 접고, 모자랄 때만 막대와 「/ 비용」을 보인다. 버튼 안 비용 글자도 상태색을 탄다
	UPROPERTY(EditDefaultsOnly, Category = "Level Up Strip") bool bBarOnlyWhenShort = false;
	UPROPERTY(EditDefaultsOnly, Category = "Level Up Strip") FLinearColor ReadyCostTextColor = FLinearColor::White;
	UPROPERTY(EditDefaultsOnly, Category = "Level Up Strip") FLinearColor ShortCostTextColor = FLinearColor::FromSRGBColor(FColor(0xFF, 0xD6, 0xD3));
	// 비용 받침(Border) 면 — 초록 버튼 위 진한 초록, 회색 버튼 위 진한 남색
	UPROPERTY(EditDefaultsOnly, Category = "Level Up Strip") FLinearColor ReadyCostPlateColor = FLinearColor::FromSRGBColor(FColor(20, 70, 10, 82));
	UPROPERTY(EditDefaultsOnly, Category = "Level Up Strip") FLinearColor ShortCostPlateColor = FLinearColor::FromSRGBColor(FColor(30, 40, 60, 77));

	// Runtime state colors; static fonts and layout stay in the WBP.
	UPROPERTY(EditDefaultsOnly, Category = "State Colors") FLinearColor ShortBalanceColor = FLinearColor(0.552f, 0.033f, 0.028f);
	UPROPERTY(EditDefaultsOnly, Category = "State Colors") FLinearColor ReadyBalanceColor = FLinearColor(0.028f, 0.34f, 0.18f);
	UPROPERTY(EditDefaultsOnly, Category = "State Colors") FLinearColor ShortBarColor = FLinearColor(0.239f, 0.608f, 0.878f);
	UPROPERTY(EditDefaultsOnly, Category = "State Colors") FLinearColor ReadyBarColor = FLinearColor(0.263f, 0.788f, 0.369f);
	UPROPERTY(EditDefaultsOnly, Category = "State Colors") FLinearColor ReadyLabelColor = FLinearColor(1.0f, 0.939f, 0.871f);
	UPROPERTY(EditDefaultsOnly, Category = "State Colors") FLinearColor BlockedLabelColor = FLinearColor(0.011f, 0.017f, 0.030f);

	// Shown while the button is blocked; a disabled button would grey out its reason label.
	UPROPERTY(EditDefaultsOnly, Category = "Level Up Button") TSubclassOf<UCommonButtonStyle> BlockedButtonStyle;
	// 최대 레벨 버튼(금색). 비우면 지금처럼 Blocked 스타일 + 꺼진 버튼
	UPROPERTY(EditDefaultsOnly, Category = "Level Up Button") TSubclassOf<UCommonButtonStyle> MaxButtonStyle;
	UPROPERTY(EditDefaultsOnly, Category = "Level Up Button") FLinearColor MaxLabelColor = FLinearColor::White;


private:
	UPROPERTY() TObjectPtr<UEmployeeManager> EmployeeManager;
	int32 CurrentEmployeeID = INDEX_NONE;
	bool bLevelUpReady = false;
	UPROPERTY(Transient) TSubclassOf<UCommonButtonStyle> ReadyButtonStyle;
	// WBP 가 버튼 안 비용 줄 자리로 비워 둔 라벨 여백 — 비용이 없을 때만 0 으로 돌린다
	TOptional<FMargin> AuthoredLevelUpTextPadding;

	void RefreshFromData();
	void HandleLevelUpClicked();
	void HandleEmployeeExperienceChanged(int32 EmployeeID);
	void HandleEmployeeLevelUp(int32 EmployeeID, int32 NewLevel);
	void HandleDisciplineChanged(int32 EmployeeID);
};
