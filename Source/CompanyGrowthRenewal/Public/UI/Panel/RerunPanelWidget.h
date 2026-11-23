#pragma once

#include "CoreMinimal.h"
#include "UI/AnimatedActivatableWidget.h"
#include "RerunPanelWidget.generated.h"

class UBorder;
class UButtonWidget;
class UCommonTextBlock;
class UImage;
class UModalFrameWidget;
class UProjectOperationManager;
class UToggleSwitchWidget;
enum class EItemType : uint8;
struct FShopPurchaseOutcome;

/**
 * 재출시 창 ― 회사 하나의 최고 출시작을 재출시권 N장만큼 다시 운영한다.
 * 여는 쪽이 SetBuildingID 후 프롬프트 스택(사무실) 또는 관리 창의 안쪽 스택에 올린다.
 */
UCLASS()
class COMPANYGROWTHRENEWAL_API URerunPanelWidget : public UAnimatedActivatableWidget
{
	GENERATED_BODY()

public:
	void SetBuildingID(int32 InBuildingID);
	int32 GetBuildingID() const { return BuildingID; }

	// 상점 행 이름(서버 카탈로그와 같은 키)
	static FName GetTicketShopRow();

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeOnActivated() override;
	virtual void NativeOnDeactivated() override;

	UPROPERTY(meta = (BindWidget)) TObjectPtr<UModalFrameWidget> ModalFrame;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UImage> ProjectIcon;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UCommonTextBlock> ProjectName;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UBorder> GradeBadgeBox;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UCommonTextBlock> GradeBadgeText;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UCommonTextBlock> WalletText;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UCommonTextBlock> CountText;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UButtonWidget> MinusButton;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UButtonWidget> PlusButton;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UButtonWidget> MaxButton;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UCommonTextBlock> TimeValueText;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UCommonTextBlock> RevenueValueText;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UToggleSwitchWidget> AutoSwitch;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UButtonWidget> BuyButton;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UButtonWidget> StartButton;
	// 보유한 재출시권을 이 회사에 지금 못 쓰는 이유(본사 레벨·운영 중 등). 쓸 수 있으면 접는다.
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UCommonTextBlock> NoticeText;

private:
	void RefreshStatic();
	void RefreshDynamic();
	void SetCount(int32 NewCount);

	void HandleMinus();
	void HandlePlus();
	void HandleMax();
	void HandleBuy();
	void ConfirmBuy();
	void HandleStart();
	void HandleAutoToggled(bool bNowOn);
	void HandleUseResult(bool bApplied);
	void HandleItemChanged(EItemType Type, int32 NewCount, int32 Delta);
	void HandleRerunChanged(int32 ChangedBuildingID);
	void HandleShopStockChanged();
	void HandlePurchaseCompleted(const FShopPurchaseOutcome& Outcome);
	UFUNCTION() void HandleCloseClicked();

	UProjectOperationManager* GetOperationManager() const;

	int32 BuildingID = INDEX_NONE;
	int32 SelectedCount = 1;
	bool bUsePending = false;
	bool bBuyPending = false;
	// 이 창이 UI 입력 모드로 바꿨을 때만 닫으며 되돌린다 ― 관리 창 위에서 열리면 그 창이 입력 모드를 소유한다
	bool bEnteredUIMode = false;
};
