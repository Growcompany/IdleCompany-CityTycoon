#pragma once

#include "CoreMinimal.h"
#include "Global/CityMapListRules.h"
#include "Input/UIActionBindingHandle.h"
#include "UI/AnimatedActivatableWidget.h"
#include "CityMapPanelWidget.generated.h"

class UButton;
class UCityMapRowItem;
class UCityMapSubsystem;
class UCityMapViewWidget;
class UCloseButtonWidget;
class UCommonButtonBase;
class UCommonButtonGroupBase;
class UCommonListView;
class UCommonTextBlock;
class UImage;
class UWidget;
class UUserWidget;
class UButtonWidget;

UCLASS()
class COMPANYGROWTHRENEWAL_API UCityMapPanelWidget : public UAnimatedActivatableWidget
{
	GENERATED_BODY()

public:
	UCityMapPanelWidget();
	virtual TOptional<FUIInputConfig> GetDesiredInputConfig() const override;
	bool IsCompanyTabActive() const;
	bool IsAllFilterActive() const;
	bool HasPickedCompany(int32 Key) const;
	UWidget* GetCompanyTabGuideTarget() const;
	UWidget* GetAllFilterGuideTarget() const;
	UWidget* GetCompanyRowGuideTarget(int32 Key) const;
	UWidget* GetGoGuideTarget() const;
	UWidget* GetCloseButtonWidget() const;
	void ScrollCompanyIntoView(int32 Key);

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeOnActivated() override;
	virtual void NativeOnDeactivated() override;
	virtual bool NativeOnHandleBackAction() override;

	UPROPERTY(meta = (BindWidget)) TObjectPtr<UButton> BackgroundBtn;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UImage> TitleIcon;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UCommonTextBlock> TitleText;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UCommonTextBlock> SummaryText;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UCommonTextBlock> MoneyText;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UCloseButtonWidget> CloseButton;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UCityMapViewWidget> MapView;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UCommonButtonBase> ZoomInButton;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UCommonButtonBase> ZoomOutButton;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UCommonButtonBase> HomeButton;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UWidget> LegendRoot;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UImage> LegendChip0;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UImage> LegendChip1;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UImage> LegendChip2;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UCommonButtonBase> PlotTabButton;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UCommonButtonBase> CompanyTabButton;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UButtonWidget> FilterButton0;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UButtonWidget> FilterButton1;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UButtonWidget> FilterButton2;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UCommonListView> ListView;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UWidget> DetailRoot;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UCommonTextBlock> DetailNameText;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UCommonTextBlock> DetailStateText;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UCommonTextBlock> DetailLabel0;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UCommonTextBlock> DetailValue0;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UCommonTextBlock> DetailLabel1;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UCommonTextBlock> DetailValue1;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UCommonTextBlock> DetailLabel2;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UCommonTextBlock> DetailValue2;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UCommonTextBlock> DetailNoteText;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UCommonButtonBase> GoButton;

private:
	UFUNCTION() void HandleTabChanged(UCommonButtonBase* Button, int32 ButtonIndex);
	UFUNCTION() void HandleFilterChanged(UCommonButtonBase* Button, int32 ButtonIndex);
	UFUNCTION() void HandleCloseClicked();
	UFUNCTION() void HandleBackgroundClicked();
	void HandleZoomIn();
	void HandleZoomOut();
	void HandleHome();
	void HandleGo();
	void HandleMapPicked(FName PlotId, int32 CompanyKey);
	void HandleMapChanged();
	void HandleListSelection(UObject* SelectedObject);
	void HandleRowClicked(UCityMapRowItem* RowItem);
	void HandleEntryGenerated(UUserWidget& Entry);
	void CancelPendingGo();

	void RefreshList(bool bResetSelection);
	void SelectPlot(FName PlotId, bool bScroll);
	void SelectCompany(int32 CompanyKey, bool bScroll);
	void RefreshDetail();
	void SetDetailRow(int32 RowIndex, const FText& Label, const FText& Value);
	void UpdateFilterLabels();
	int64 GetMoney() const;
	UCityMapSubsystem* GetMapSubsystem() const;

	UPROPERTY(Transient) TObjectPtr<UCommonButtonGroupBase> TabGroup;
	UPROPERTY(Transient) TObjectPtr<UCommonButtonGroupBase> FilterGroup;
	UPROPERTY(Transient) TArray<TObjectPtr<UCityMapRowItem>> RowItems;
	TWeakObjectPtr<UCityMapSubsystem> MapSubsystem;
	TArray<int32> VisibleIndices;
	FName SelectedPlotId = NAME_None;
	int32 SelectedCompanyKey = 0;
	int32 PickedCompanyKey = 0;
	int32 CurrentTabIndex = 0;
	int32 CurrentFilterIndex = 0;
	bool bRefreshingList = false;
	bool bPickingMapTarget = false;
	TSharedPtr<FCityMapFlyGate> FlyGate;
	FTimerHandle GoCloseDelayHandle;
	bool bGoWaitingToClose = false;
};
