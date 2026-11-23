#pragma once

#include "CoreMinimal.h"
#include "CommonUserWidget.h"
#include "ToggleSwitchWidget.generated.h"

class UButton;
class UCommonTextBlock;

/**
 * 켬/끔 스위치 한 개(공용). 손잡이 위치 + 「켬/끔」 글자로 상태를 알린다 ― 트랙 색만으로 전하지 않는다.
 * 누르면 상태를 뒤집고 OnToggled 를 낸다. 값을 정하는 쪽(매니저)이 다시 SetIsOn 으로 되돌릴 수 있다.
 */
UCLASS(meta = (DisableNativeTick))
class COMPANYGROWTHRENEWAL_API UToggleSwitchWidget : public UCommonUserWidget
{
	GENERATED_BODY()

public:
	// 화면만 바꾼다(OnToggled 를 내지 않는다)
	void SetIsOn(bool bOn);
	bool IsOn() const { return bIsOn; }

	DECLARE_EVENT_OneParam(UToggleSwitchWidget, FToggledEvent, bool /*bNowOn*/);
	FToggledEvent& OnToggled() { return ToggledEvent; }

protected:
	virtual void NativePreConstruct() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	// 스위치 전체가 누르는 자리
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UButton> SwitchButton;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UWidget> TrackOn;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UWidget> TrackOff;
	// Overlay 칸 안의 손잡이 ― 켜지면 오른쪽, 꺼지면 왼쪽
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UWidget> Knob;
	// 손잡이 반대편에 놓이는 「켬」/「끔」
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UCommonTextBlock> StateText;

	// 디자이너 미리보기 상태
	UPROPERTY(EditAnywhere, Category = "Toggle Switch")
	bool bPreviewOn = true;

	UPROPERTY(EditAnywhere, Category = "Toggle Switch")
	FSlateColor OnTextColor = FSlateColor(FLinearColor(0.0144f, 0.0469f, 0.0060f, 1.0f));

	UPROPERTY(EditAnywhere, Category = "Toggle Switch")
	FSlateColor OffTextColor = FSlateColor(FLinearColor(0.0742f, 0.0844f, 0.1022f, 1.0f));

private:
	UFUNCTION() void HandleClicked();
	void ApplyVisual();

	FToggledEvent ToggledEvent;
	bool bIsOn = false;
};
