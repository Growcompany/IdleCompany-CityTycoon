#pragma once

#include "CoreMinimal.h"
#include "CommonActivatableWidget.h"
#include "Table/MissionTable.h"
#include "Utils/RewardToastMotionMath.h"
#include "RewardRevealPresentationWidget.generated.h"

class UHorizontalBox;
class USizeBox;
class UCommonTextBlock;
class UButtonWidget;
class UItemCardSlotWidget;
class UWidget;
class UTexture2D;

/**
 * 미션 보상 연출 베이스 — WBP 변형 2종이 이 클래스를 공유한다.
 *   UI_RewardReveal : 딤 + [받기] + 카운트다운 모달. 아이템(티켓) 보상 미션 전용.
 *   UI_RewardToast  : 딤/버튼 없는 센터 밴드 토스트. 자원 전용 보상 미션.
 * 박스는 UIE_ItemCard_QtyBelow 재사용. 모달은 전부 한 번에, 토스트는 「A 펼침」(RewardToastMotionMath.h). 보상은 이미 지급됨(연출 전용).
 */
UCLASS()
class COMPANYGROWTHRENEWAL_API URewardRevealPresentationWidget : public UCommonActivatableWidget
{
	GENERATED_BODY()

public:
	URewardRevealPresentationWidget(const FObjectInitializer& ObjectInitializer);

	// 매니저가 AddToViewport 직후 1회 호출 — 박스 구성 + 등장 시작.
	// bInToastMode = 밴드 토스트(입력 통과, 짧은 홀드). false = 기존 모달.
	void SetupRewards(const TArray<FMissionReward>& InRewards, const FText& InTitle, bool bInToastMode = false, bool bInShowToastTitle = false);
	void SetupPackageRewards(const TArray<FMissionReward>& InRewards, const FText& InTitle);
	bool IsPackageMode() const { return bPackageMode; }

	// 카드가 전부 나타나고 홀드 카운트가 시작됐는가
	bool IsRevealComplete() const;

	// 화면에서 내려갈 때 한 번 — 닫기 버튼·자동 닫기·맵 전환 정리 모두
	FSimpleMulticastDelegate OnPresentationClosed;

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget)) UHorizontalBox* BoxRow;
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional)) USizeBox* PackageScrollCap;
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional)) UCommonTextBlock* TitleText;
	// 아래 둘은 모달 트리에만 존재 — 토스트 트리엔 없어서 Optional
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional)) UCommonTextBlock* CountdownText;
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional)) UButtonWidget* ReceiveButton;
	// 아래는 토스트 트리에만 존재 — 움직임 대상. 빠진 조각은 움직이지 않고 제자리에 보인다
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional)) UWidget* ToastBandRoot;
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional)) UWidget* ToastFadeBG;
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional)) UWidget* ToastRuleTopBox;
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional)) UWidget* ToastRuleBottomBox;
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional)) UWidget* ToastDividerL;
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional)) UWidget* ToastDividerR;

	UFUNCTION() void OnReceiveClicked();

	// ── 토스트 튜닝 노브 (UI_RewardToast 의 Class Defaults 가 튜닝 표면 — 값 바꾸려고 재빌드하지 말 것) ──
	// 미션 이름 표시. 끄면 보상만 뜨고 밴드가 세로로 짧아진다 (기본 끔 — 카드를 방금 탭했으므로 맥락은 이미 안다).
	// 패키지 격자 한 칸(카드+이름)의 폭 — 이름이 길면 이 폭 안에서 두 줄로 접힌다
	UPROPERTY(EditAnywhere, Category = "Package", meta = (ClampMin = "80")) float PackageEntryWidth = 170.f;
	UPROPERTY(EditAnywhere, Category = "Toast") bool bToastShowTitle = false;
	// 등장·퇴장 빠르기 배수. 칸 사이 시간과 머무는 시간에는 곱하지 않는다
	UPROPERTY(EditAnywhere, Category = "Toast", meta = (ClampMin = "0.3")) float ToastMotionSpeed = 1.0f;
	UPROPERTY(EditAnywhere, Category = "Toast") float ToastStaggerSeconds = 0.07f;
	// 마지막 칸이 자리 잡은 뒤부터 센다
	UPROPERTY(EditAnywhere, Category = "Toast") float ToastHoldSeconds = 2.2f;
	UPROPERTY(EditAnywhere, Category = "Toast") float ToastCardRisePx = 36.f;
	// 1.0 을 넘기면 클립 부모에서 잘리고 확대 래스터가 흐려진다
	UPROPERTY(EditAnywhere, Category = "Toast", meta = (ClampMin = "0.5", ClampMax = "1.0")) float ToastCardStartScale = 0.90f;
	UPROPERTY(EditAnywhere, Category = "Toast", meta = (ClampMin = "0.0", ClampMax = "0.1")) float ToastCardLandSquash = 0.035f;
	UPROPERTY(EditAnywhere, Category = "Toast") bool bToastCardsFromCenter = false;
	// 카드 사이 간격만 여기서. 카드 자체의 크기/간격/필 색은 UIE_ItemCard_QtyBelow_Toast 가 소유한다
	// (공유 카드를 코드로 비틀면 플레이트·수량필 비례가 어긋난다 — 2026-07-27 3회 반복 후 변형 WBP 로 분리).
	UPROPERTY(EditAnywhere, Category = "Toast") float ToastCardGapPx = 44.f;

private:
	// Icon/Label = 시각, 뒤 3개 = 클릭 툴팁 데이터(이름/설명/단가). 토스트는 입력 통과라 툴팁을 걸지 않는다.
	UItemCardSlotWidget* MakeBox(UObject* Icon, const FText& Label, const FText& TooltipName, const FText& TooltipDesc, int32 TooltipPrice = 0);
	void BeginClose();

	void TickToastMotion();
	// 순서 = ToastBaseTransforms 순서 = ApplyToastFrame 의 포즈 순서
	TArray<UWidget*, TInlineAllocator<6>> GetToastChrome() const;
	void ApplyToastFrame(const RewardToastMotion::FFrame& Frame);

	// 모달용 / 토스트용 카드. 토스트 변형은 검은 밴드 위 기준으로 수량필 색(S3)·간격·글자를 자체 보유.
	UPROPERTY() TSubclassOf<UUserWidget> BoxWidgetClass;
	UPROPERTY() TSubclassOf<UUserWidget> ToastBoxWidgetClass;

	// 보상 칸 — 토스트는 한 칸씩 움직인다
	UPROPERTY() TArray<TObjectPtr<UWidget>> Boxes;

	bool bToastMode = false;
	bool bPackageMode = false;
	float HoldDelay = 5.0f;         // 모달 자동 닫힘까지 (토스트 시간은 ToastTimeline 이 소유)

	float AutoCloseElapsed = -1.f;  // <0 = 등장 미완. 등장 완료 시 0 으로 시작
	int32 LastShownSec = -1;        // 카운트다운 갱신 게이트(초 바뀔 때만 SetText)
	bool bClosing = false;
	float CloseElapsed = 0.f;

	// 토스트 시계 — 띠 높이를 아는 첫 틱에 켠다(<0 = 레이아웃 대기). 실제 흐른 시간으로 센다
	float ToastClock = -1.f;
	double ToastLastRealTime = 0.0;
	int32 ToastLayoutWaitTicks = 0;
	float ToastBandHeight = 0.f;
	bool bToastSoundPlayed = false;
	RewardToastMotion::FParams ToastParams;
	RewardToastMotion::FTimeline ToastTimeline;
	// 저작된 변형 위에 움직임을 얹는다 — 오른쪽 장식은 좌우 반전(Scale X=-1)이 저작돼 있다
	TArray<FWidgetTransform, TInlineAllocator<6>> ToastBaseTransforms;

	static constexpr float AutoCloseDelay = 5.0f;
	static constexpr float CloseDuration = 0.3f;
	static constexpr float ReducedFadeSeconds = 0.15f;
	static constexpr int32 MaxToastLayoutWaitTicks = 3;
};
