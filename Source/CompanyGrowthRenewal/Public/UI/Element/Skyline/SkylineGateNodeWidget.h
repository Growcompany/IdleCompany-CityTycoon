#pragma once

#include "CoreMinimal.h"
#include "CommonUserWidget.h"
#include "SkylineGateNodeWidget.generated.h"

class UCommonTextBlock;

/** 사다리 관문 하나의 상태. 색 + 크기 + 장식(뿔)으로 구분한다 — 색만으로 전하지 않는다. */
UENUM()
enum class ESkylineGateNodeState : uint8
{
	Ahead,    // 아직 먼 관문
	Cleared,  // 돌파한 관문
	Next      // 다음 관문(금색·뿔·큰 원)
};

/**
 * 스카이라인 로비 10층 단위 관문 사다리의 노드 1개 (WBP: UIE_SkylineGateNode).
 * 세 상태의 판은 WBP 가 각각 저작해 두고(정적 모양), 여기서는 층 숫자와 보일 판만 고른다.
 */
UCLASS()
class COMPANYGROWTHRENEWAL_API USkylineGateNodeWidget : public UCommonUserWidget
{
	GENERATED_BODY()

public:
	void SetGate(int32 Floor, ESkylineGateNodeState State);

protected:
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UWidget> AheadRoot = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UWidget> ClearedRoot = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UWidget> NextRoot = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> AheadText = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> ClearedText = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> NextText = nullptr;
};
