#pragma once

#include "CoreMinimal.h"
#include "CommonUserWidget.h"
#include "RerunCompanyRowWidget.generated.h"

class UBorder;
class UButtonWidget;
class UCommonTextBlock;
class UImage;
class UToggleSwitchWidget;

/** 재출시 관리 창의 회사 한 줄 ― 표지 · 「회사 · 작품」 · 상태 · 자동 스위치 · [재출시] */
UCLASS(meta = (DisableNativeTick))
class COMPANYGROWTHRENEWAL_API URerunCompanyRowWidget : public UCommonUserWidget
{
	GENERATED_BODY()

public:
	void Configure(int32 InBuildingID);
	// 상태 줄·스위치·버튼만 다시 채운다(표지·이름은 Configure 때 한 번)
	void RefreshState();
	int32 GetBuildingID() const { return BuildingID; }

	DECLARE_EVENT_OneParam(URerunCompanyRowWidget, FRerunRequestedEvent, int32 /*BuildingID*/);
	FRerunRequestedEvent& OnRerunRequested() { return RerunRequestedEvent; }

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	// 새 프로젝트 운영 중인 줄은 판을 연하게 둔다
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UWidget> RowPlate;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UImage> CoverImage;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UCommonTextBlock> TitleText;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UCommonTextBlock> StatusText;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UToggleSwitchWidget> AutoSwitch;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UButtonWidget> RerunButton;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UBorder> GradeBadgeBox;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UCommonTextBlock> GradeBadgeText;

	UPROPERTY(EditAnywhere, Category = "Rerun Row")
	float PausedPlateOpacity = 0.55f;

private:
	void HandleAutoToggled(bool bNowOn);
	void HandleRerunClicked();

	FRerunRequestedEvent RerunRequestedEvent;
	int32 BuildingID = INDEX_NONE;
};
