#pragma once

#include "CoreMinimal.h"
#include "UI/AnimatedActivatableWidget.h"
#include "RerunManagerPanelWidget.generated.h"

class UCommonActivatableWidgetStack;
class UCommonTextBlock;
class UModalFrameWidget;
class UPanelWidget;
class URerunCompanyRowWidget;
class UToggleSwitchWidget;
enum class EItemType : uint8;

/**
 * 재출시 관리 창 ― 전체 자동 스위치 + 출시 기록이 있는 회사 목록(벌이 좋은 순).
 * 줄의 [재출시] 는 이 창 안쪽 스택에 재출시 창을 겹쳐 연다(프롬프트 스택에 올리면 이 창이 가려진다).
 */
UCLASS()
class COMPANYGROWTHRENEWAL_API URerunManagerPanelWidget : public UAnimatedActivatableWidget
{
	GENERATED_BODY()

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeOnActivated() override;
	virtual void NativeOnDeactivated() override;

	UPROPERTY(meta = (BindWidget)) TObjectPtr<UModalFrameWidget> ModalFrame;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UToggleSwitchWidget> MasterSwitch;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UCommonTextBlock> WalletText;
	// 회사 줄을 쌓는 세로 상자(스크롤 안)
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UPanelWidget> CompanyList;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UWidget> EmptyState;
	// 재출시 창을 겹쳐 띄우는 안쪽 스택. 비면 접는다.
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UCommonActivatableWidgetStack> RerunStack;

private:
	void RebuildList();
	void RefreshRows();
	void RefreshWallet();
	void HandleMasterToggled(bool bNowOn);
	void HandleRowRerunRequested(int32 BuildingID);
	void HandleRerunChanged(int32 ChangedBuildingID);
	void HandleItemChanged(EItemType Type, int32 NewCount, int32 Delta);
	void HandleStackChanged(class UCommonActivatableWidget* Displayed);
	void TickCountdown();
	UFUNCTION() void HandleCloseClicked();

	UPROPERTY(Transient) TArray<TObjectPtr<URerunCompanyRowWidget>> Rows;
	TArray<int32> ListedBuildings;
	FTimerHandle CountdownTimer;
};
