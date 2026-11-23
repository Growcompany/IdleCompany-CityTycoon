#pragma once

#include "CoreMinimal.h"
#include "CommonUserWidget.h"
#include "SkylineLogRowWidget.generated.h"

class UCommonTextBlock;

/**
 * 스카이라인 등반 장면 오른쪽 「돌파 기록」 한 줄 (WBP: UIE_SkylineLogRow) — 층 · 입주사 이름 · 체크.
 * 보스 줄은 금빛 판 + 체크 대신 왕관(색만으로 전하지 않는다). 새 줄은 오른쪽에서 짧게 밀려 들어온다.
 */
UCLASS()
class COMPANYGROWTHRENEWAL_API USkylineLogRowWidget : public UCommonUserWidget
{
	GENERATED_BODY()

public:
	void SetRow(int32 Floor, const FText& Label, bool bBoss);

	/** 밀려 들어오는 등장. bInstant 면 바로 제자리. */
	void PlayEnter(bool bInstant);

protected:
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

	/** 등장 이동·투명도가 걸리는 판. */
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UWidget> RowBody = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UWidget> BossFace = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UWidget> CheckIcon = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UWidget> BossIcon = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> FloorText = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> LabelText = nullptr;

	/** 시안 B throwIn — 오른쪽 화면 밖 720 에서 날아와 살짝 튕기며 붙는다. */
	UPROPERTY(EditAnywhere, Category = "Skyline")
	float EnterOffset = 720.f;

	/** UI 모션 0.3초 이내(시안 0.28초 cubic-bezier(.2,1.3,.4,1)). */
	UPROPERTY(EditAnywhere, Category = "Skyline")
	float EnterSeconds = 0.28f;

private:
	void ApplyEnter(float Alpha);

	float EnterAlpha = 1.f;
};
