// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "FloatingNumberWidget.generated.h"

class UTextBlock;
class UCanvasPanel;
class UWidget;
class AActor;
class USkeletalMeshComponent;

// 자원 획득 시 HUD 카운터 아래에 뜨는 "+N" 플로팅 숫자.
// Pop(오버슈트) → 카운터 쪽으로 떠오름 → 페이드아웃 후 자가 제거. (BrickCollectWidget 과 동일한 NativeTick 수동 보간 패턴)
UCLASS()
class COMPANYGROWTHRENEWAL_API UFloatingNumberWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	// Counter(카운터 칩) 아래 오른쪽 끝에 +N 을 띄워 Host 캔버스에 추가하고 즉시 재생. 칩 안 숫자를 가리지 않는다.
	// Row = 같은 칩 아래 이미 떠 있는 숫자 줄 수(획득·지출이 동시에 뜰 때 아래로 한 줄씩 비킨다).
	// Offset = 기본 자리에서 더 옮길 캔버스 px(한 칩 아래 숫자를 여러 자리에 흩어 띄울 때).
	// 클래스 미등록/지오메트리 무효 시 nullptr 반환(no-op).
	static UFloatingNumberWidget* Spawn(UUserWidget* Owner, UCanvasPanel* Host, const UWidget& Counter, const FText& Text, FLinearColor Color, int32 Row = 0,
		const FVector2D& Offset = FVector2D::ZeroVector);
	static UFloatingNumberWidget* SpawnWorld(UUserWidget* WidgetOwner, UCanvasPanel* Host, AActor* AnchorActor,
		const FText& Text, FLinearColor Color);

	void Play(const FText& Text, FLinearColor Color);
	void PlayWorld(AActor* AnchorActor, const FText& Text, FLinearColor Color);
	bool IsWorldPlaying() const { return bPlaying && bWorldMode; }
	bool IsScreenPlaying() const { return bPlaying && !bWorldMode; }

	// 떠 있는 숫자를 새 합계로 바꾸고 사라질 시점을 미룬다. 새로 띄우지 않으므로 숫자끼리 겹치지 않는다.
	void Extend(const FText& Text);

protected:
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

	// WBP 에 동일 이름 TextBlock 필수(디자이너가 폰트/아웃라인 등 스타일 소유). 런타임엔 색/텍스트만 주입.
	UPROPERTY(meta = (BindWidget))
	UTextBlock* NumberText = nullptr;

private:
	float Elapsed = 0.f;
	// Extend 로 미룬 시간. 상승은 원래 수명 기준이라 합쳐도 숫자가 아래로 되튀지 않는다.
	float HoldExtension = 0.f;
	float MergeElapsed = -1.f;
	bool bPlaying = false;
	bool bWorldMode = false;
	bool bWorldOnScreen = false;
	TWeakObjectPtr<AActor> WorldAnchor;
	// 매 틱 위치 추적에서 컴포넌트를 다시 찾지 않도록 PlayWorld 에서 한 번 잡아 둔 앵커 몸 메시
	TWeakObjectPtr<USkeletalMeshComponent> WorldAnchorMesh;
	TWeakObjectPtr<UCanvasPanel> WorldHost;
	void UpdateWorldPosition();

	// 칩 아래에서 칩 쪽으로 짧게 떠올라 칩 밑변 바로 아래에 멈춘다 + 완전 불투명 구간을 길게 잡아 가독성 확보
	static constexpr float Lifetime = 1.4f;
	static constexpr float PopDuration = 0.18f;
	static constexpr float RiseDistance = 36.f;
	static constexpr float FadeStart = 1.0f;
	static constexpr float BelowCounterGap = 6.f;
	// 칩 숫자의 오른쪽 여백(ResourceWidget::AmountTextRightInset 기본값)과 오른쪽 끝을 맞춘다
	static constexpr float CounterRightInset = 12.f;
	// 합칠 때 원 크기 이하에서만 살짝 눌렀다 돌아온다(1.0 초과 금지 ― 클립에 잘리고 래스터가 깨진다)
	static constexpr float MergeDipScale = 0.94f;
	static constexpr float MergeDipDuration = 0.15f;

	static float EaseOutBack(float A);
	static float EaseOutCubic(float A);
};
