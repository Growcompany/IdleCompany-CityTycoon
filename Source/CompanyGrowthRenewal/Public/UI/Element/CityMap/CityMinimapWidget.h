#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "CityMinimapWidget.generated.h"

class UButton;
class UButtonWidget;
class UCityMapSubsystem;
class UCityMapViewWidget;
class UImage;
class UTextBlock;
class UUIBase;

UCLASS()
class COMPANYGROWTHRENEWAL_API UCityMinimapWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	static void ApplyBadgeState(UWidget& Badge, UTextBlock& Text, int32 BuyableCount, int32 DemolishCount);
	UWidget* GetOpenMapGuideTarget() const;

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UCityMapViewWidget> MapView = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButtonWidget> FoldButton = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> OpenButton = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> BuyableCountText = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> DemolishCountText = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UWidget> ExpandedRoot = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UWidget> FoldedRoot = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButtonWidget> FoldedButton = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UWidget> BadgeRoot = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> BadgeText = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UImage> TitleIcon = nullptr;

private:
	void HandleMapChanged();
	void HandlePromptCountChanged(int32 PromptCount);
	void RefreshVisibility();
	void RefreshCounts();
	void ApplyFoldState(bool bAnimate);
	void HandleFoldClicked();
	void HandleUnfoldClicked();
	UFUNCTION()
	void HandleOpenClicked();

	TWeakObjectPtr<UCityMapSubsystem> MapSource;
	TWeakObjectPtr<UUIBase> PromptSource;
	FDelegateHandle MapChangedHandle;
	FDelegateHandle PromptCountHandle;
	int32 CurrentPromptCount = 0;
	float FoldAnimationTime = 0.f;
	bool bFoldAnimationPlaying = false;
};
