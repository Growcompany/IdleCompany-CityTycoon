#pragma once

#include "CoreMinimal.h"
#include "CommonUserWidget.h"
#include "TrainingRewardChipWidget.generated.h"

class UCommonTextBlock;
class UImage;
struct FSideDungeonLootRow;
namespace CGRewardChip { struct FDisplayEntry; }

/** 연구 성과 미리보기 칩. 폰트·배치·면은 WBP가 소유한다. */
UCLASS()
class COMPANYGROWTHRENEWAL_API UTrainingRewardChipWidget : public UCommonUserWidget
{
	GENERATED_BODY()

public:
	/** 1회 추첨 수량 범위와 DT에 저작된 확률 밴드를 표시한다. */
	void ConfigurePreview(const FSideDungeonLootRow& Loot);

	/** 이미 받은 보상 1칸(이름·확정 수량). 확률 줄은 접는다 — 스카이라인 결과의 첫 돌파 보상 합계. */
	void ConfigureEntry(const CGRewardChip::FDisplayEntry& Entry);

	/** 칸 위쪽 가는 등급 선(신화 등) — 선을 저작한 변형 WBP 에서만 보인다. */
	void SetGradeAccent(bool bShow);

protected:
	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	TObjectPtr<UImage> Icon = nullptr;
	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> NameText = nullptr;
	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> QuantityText = nullptr;
	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> OddsText = nullptr;
	// 스카이라인 보상 칸만 가진다 — 다른 변형(연구소·출장)에는 없다
	UPROPERTY(BlueprintReadWrite, meta = (BindWidgetOptional))
	TObjectPtr<UWidget> GradeAccentLine = nullptr;

	UPROPERTY(EditDefaultsOnly, Category = "Training|Odds")
	FLinearColor OddsHighColor = FLinearColor::White;
	UPROPERTY(EditDefaultsOnly, Category = "Training|Odds")
	FLinearColor OddsNormalColor = FLinearColor::White;
	UPROPERTY(EditDefaultsOnly, Category = "Training|Odds")
	FLinearColor OddsLowColor = FLinearColor::White;

private:
	void ApplyIdentity(const CGRewardChip::FDisplayEntry& Entry);
};
