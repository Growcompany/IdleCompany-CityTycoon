#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Enum/CountryType.h"
#include "Enum/ResourceType.h"
#include "MineResourceCardWidget.generated.h"

class UImage;
class UCommonTextBlock;
class UButtonWidget;
class UWidget;

UCLASS(meta=(DisableNativeTick))
class COMPANYGROWTHRENEWAL_API UMineResourceCardWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnResourceCardSelected, EResourceType, Resource);

	UPROPERTY(BlueprintAssignable, Category = "MineResourceCard|Events")
	FOnResourceCardSelected OnSelected;

	UFUNCTION(BlueprintCallable, Category = "MineResourceCard")
	void SetResource(ECountryType Country, EResourceType Resource);
	UFUNCTION(BlueprintCallable, Category = "MineResourceCard")
	void SetSelected(bool bInSelected);
	UFUNCTION(BlueprintCallable, Category = "MineResourceCard")
	void SetOccupied(int32 LineNumber);

	UFUNCTION(BlueprintPure, Category = "MineResourceCard")
	EResourceType GetResource() const { return CachedResource; }

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	TObjectPtr<UImage> EntityImage;
	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> ProductionNameText;
	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	TObjectPtr<UButtonWidget> AcceptButton;
	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> RateText;
	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> OccupiedLineText;
	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> UnavailableText;
	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	TObjectPtr<UWidget> SelectRing;
	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	TObjectPtr<UWidget> SelectCheck;
	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	TObjectPtr<UWidget> CardFace;

private:
	ECountryType CachedCountry = ECountryType::None;
	EResourceType CachedResource = EResourceType::None;
	int32 OccupiedLineNumber = 0;
	bool bSelected = false;
	void RefreshDisplay();
	void ApplyState();

	UFUNCTION()
	void HandleSelectClicked();

};
