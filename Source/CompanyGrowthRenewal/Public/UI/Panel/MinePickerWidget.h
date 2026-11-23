#pragma once

#include "CoreMinimal.h"
#include "CommonActivatableWidget.h"
#include "Enum/CountryType.h"
#include "Enum/ResourceType.h"
#include "Manager/MineManager.h"
#include "MinePickerWidget.generated.h"

class UScrollBox;
class UUniformGridPanel;
class UCommonTextBlock;
class UButton;
class UCostActionButtonWidget;
class UModalFrameWidget;
class UCloseButtonWidget;
class UMineResourceCardWidget;
class UResourceItemManager;

UCLASS(meta=(DisableNativeTick))
class COMPANYGROWTHRENEWAL_API UMinePickerWidget : public UCommonActivatableWidget
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "MinePicker")
	void InitializeForCountry(ECountryType Country);
	// 성장 안내가 고를 자원 카드·[시작]을 짚는다
	UWidget* GetResourceCardWidget(EResourceType Resource) const;
	UWidget* GetStartButtonWidget() const;
	EResourceType GetSelectedResource() const { return SelectedResource; }

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	TObjectPtr<UModalFrameWidget> ModalFrame;
	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> SubtitleText;
	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	TObjectPtr<UUniformGridPanel> ResourceGrid;
	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> SelectedResourceText;
	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> AutoDepositText;
	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	TObjectPtr<UCostActionButtonWidget> StartButton;
	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	TObjectPtr<UButton> BackgroundBtn;
	UPROPERTY(BlueprintReadWrite, meta = (BindWidgetOptional))
	TObjectPtr<UCommonTextBlock> TitleText;
	UPROPERTY(BlueprintReadWrite, meta = (BindWidgetOptional))
	TObjectPtr<UScrollBox> ResourceScrollBox;
	UPROPERTY(BlueprintReadWrite, meta = (BindWidgetOptional))
	TObjectPtr<UCloseButtonWidget> CloseButton;

private:
	ECountryType CurrentCountry = ECountryType::None;
	EResourceType SelectedResource = EResourceType::None;
	bool bCreatingLine = false;

	UPROPERTY()
	TArray<TObjectPtr<UMineResourceCardWidget>> SpawnedCards;

	UPROPERTY(Transient)
	TObjectPtr<UMineManager> MineMgr;

	UPROPERTY(Transient)
	TObjectPtr<UResourceItemManager> ResourceMgr;

	void RebuildResourceList();
	void RefreshSelected();
	void RefreshSubtitle();
	int32 CountInstalledLines(EResourceType Resource) const;
	float GetNewLineRatePerMinute(EResourceType Resource) const;
	void HandleResourceChanged(EResourceType Resource, int64 NewValue);

	UFUNCTION()
	void HandleResourceSelected(EResourceType Resource);

	UFUNCTION()
	void HandleLineCreated(ECountryType Country, FMineLineState LineState);

	UFUNCTION()
	void HandleUpgradeChanged(ECountryType Country, EMineUpgradeType UpgradeType, int32 NewLevel);

	UFUNCTION()
	void HandleCloseClicked();

	UFUNCTION()
	void HandleBackgroundClicked();
	void HandleStartClicked();
	void PlayCloseSound();
};
