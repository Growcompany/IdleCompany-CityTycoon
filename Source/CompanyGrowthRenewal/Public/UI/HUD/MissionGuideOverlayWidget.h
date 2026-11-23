#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "UI/HUD/GuideHoleTransition.h"
#include "UI/HUD/GuideTooltipPlacement.h"
#include "MissionGuideOverlayWidget.generated.h"

class UMissionManagerSubsystem;
class UMaterialInstanceDynamic;
class UCanvasPanel;
class UButton;
class UImage;
class UGuideTooltipWidget;
class UGestureHintWidget;
enum class EGestureHintKind : uint8;

/**
 * 미션 가이드 오버레이 — 현 페이즈의 하이라이트 타겟 위젯을 소프트 유도.
 * 타겟 바깥에 밝은 라운드 외곽선과 퍼지는 파동을 그려 버튼 내용이 가려지지 않게 한다.
 * 설명은 대상 옆 말풍선에 한 문장으로 표시한다.
 * 또한 매니저가 월드 액터 스포트라이트 대상을 지정하면(GetCurrentSpotlightActor) 걸음 진입 후 2초 동안 화면을 어둡게
 * 딤 처리하고 그 액터 위만 부드러운 라운드박스로 컷아웃해 밝게 비춘다(M_UI_SpotlightCutout MID).
 * 스포트라이트 활성 동안 컷아웃은 숨쉬듯 브리딩하고, 구멍 위에 바운싱하는 아래 방향 셰브론 2겹을 그린다.
 * 말풍선은 입력을 통과시키고, 입력 게이트와 보상 수령은 별도 차단 레이어가 처리한다.
 * 매니저가 CreateWidget 직후 InitGuideOverlay 호출 → AddToViewport(9000, 프롬프트 모달 위).
 */
UCLASS()
class COMPANYGROWTHRENEWAL_API UMissionGuideOverlayWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void InitGuideOverlay(UMissionManagerSubsystem* InManager);

	// 자동 플레이어 조회 ― 구멍이 이동 중이면 클릭이 지나가는 옛 구멍을 친다
	bool IsGuideTransitionSettled() const { return !bSpotlightMoving; }
	// 지금 보이는 말풍선(0번)의 절대 좌표 사각형. 숨김·투명·이동 중이면 false
	bool GetVisibleTooltipRect(FSlateRect& OutAbsoluteRect) const;
	UWidget* GetExplainTapTargetWidget() const;
	// 구멍 밖 입력을 지금 실제로 막고 있는가 ― 뒤로가기도 같은 판정을 써야 탭과 어긋나지 않는다
	bool IsGateBlocking() const { return (CurrentBlockMode == EBlockMode::Gate || CurrentBlockMode == EBlockMode::Explain) && IsVisible(); }
	// 지금 화면에 깔린 딤 알파(0~1). 딤이 없거나 오버레이가 숨었으면 0
	float GetCurrentDimAlpha() const;

protected:
	virtual void NativeConstruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

private:
	TWeakObjectPtr<UMissionManagerSubsystem> Manager;

	// 타겟 렉트(내 로컬 공간 — 틱에서 캐시, 페인트에서 읽기만)
	bool bHasTarget = false;
	FVector2D TargetCenterLocal = FVector2D::ZeroVector;
	FVector2D TargetSizeLocal = FVector2D::ZeroVector;
	// 예상치 설명과 개발 요구점수의 두 번째 링.
	bool bHasSecondaryTarget = false;
	FVector2D SecondaryTargetCenterLocal = FVector2D::ZeroVector;
	FVector2D SecondaryTargetSizeLocal = FVector2D::ZeroVector;

	// 외곽선 밝기와 바깥 파동의 위상 (0~1 주기 반복)
	float PulsePhase = 0.f;

	static constexpr float PulseCycle = 1.2f;    // 밝기 맥동 주기(초)
	static constexpr float BasePadding = 8.f;    // 타겟 윤곽과 외곽선 중심 사이 여백 px
	static constexpr float CornerRadius = 20.f;  // 라운드렉트 기본 코너 반경 px
	static constexpr int32 WaveCount = 3;       // 바깥으로 퍼지는 파동 수
	static constexpr float WaveMaxExpand = 52.f;// 파동의 바깥 확장 거리 px
	// 딤 없이 강조만 하는 튜토리얼 버튼 대상 ― 어둠 대신 링이 시선을 끌어야 해서 더 크고 굵게
	static constexpr float WaveMaxExpandStrong = 72.f;
	static constexpr float CoreThickness = 4.f;
	static constexpr float CoreThicknessStrong = 5.f;

	// 이번 프레임 튜토리얼 버튼 대상을 딤 없이 강조하는가(강한 파동·포커스 링·셰브론·오탭 반응)
	bool bEmphasizeTarget = false;
	// 이번 프레임 대상이 관찰 걸음(누를 곳 아님)인가 ― 말풍선 자리로만 쓰고 링은 그리지 않는다
	bool bObserveTarget = false;

	// 대상이 바뀌면 큰 링이 대상 둘레로 오므라든다
	TWeakObjectPtr<UObject> FocusRingTarget;
	float FocusRingElapsed = 0.f;
	static constexpr float FocusRingSeconds = 0.5f;
	static constexpr float FocusRingMinExtraPx = 160.f; // 작은 버튼도 시작 링이 충분히 크게

	// 작거나 화면 가장자리에 붙은 버튼은 링만으로 놓치기 쉽다 ― 셰브론을 더한다
	static constexpr float ChevronSmallTargetPx = 90.f;
	static constexpr float ChevronEdgeMarginPx = 40.f;
	static constexpr float WidgetChevronGapPx = 26.f;   // 대상 변 ↔ 셰브론 꼭짓점(링 바깥)
	void ResolveWidgetChevron();
	// 셰브론이 가리키는 방향(단위 벡터). 기본 = 아래. 구석 버튼은 옆에서 가리킬 수 있다
	FVector2D ChevronDir = FVector2D(0.f, 1.f);

	// 막힌 탭에도 반응이 있어야 멈춘 게임처럼 보이지 않는다 ― 잠깐 딤 + 강한 파동 1회
	UFUNCTION()
	void OnBlockerPressed();
	float WrongTapElapsed = 1.f;
	static constexpr float WrongTapSeconds = 0.8f;
	static constexpr float WrongTapDimAlpha = 0.35f;
	static constexpr float WrongTapBurstExpand = 96.f;

	// ===== 월드 액터 스포트라이트 (화면 딤 + 라운드박스 컷아웃) =====
	// 첫 사용 시 소프트 로드 후 MID 생성, 멤버로 캐시(GC 보호). 로드 실패 시 스포트라이트 영구 생략(딤 없음).
	void EnsureSpotlightMID();

	// 액터 바운드 8코너를 화면 투영해 구멍 렉트 산출 + MID 파라미터 갱신 (틱에서 호출)
	// DimScale = 딤 알파 배율(체인·미션판 모두 걸음 진입 후 2초에 걸쳐 0으로 흘려보낸다, 관찰 걸음은 0)
	void UpdateSpotlight(AActor* SpotActor, float DimScale = 1.f);

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> SpotlightMID = nullptr;

	// 컷아웃 머티리얼 로드 시도 완료 여부 (실패해도 매 틱 재시도하지 않도록)
	bool bSpotlightLoadAttempted = false;

	// 화면 딤 = 루트 캔버스 최하단 자식(브러시 = SpotlightMID). NativePaint 로 그리면 툴팁 같은 자식 위에 깔린다 —
	// SCompoundWidget::OnPaint 가 자식 트리를 먼저 그리고 그 MaxLayer 를 NativePaint 의 LayerId 로 넘기기 때문.
	void EnsureDimLayer();

	// bHasSpotlight 가 매 틱 재계산되므로 딤 가시성도 매 틱 맞춘다 (없을 때 화면이 계속 어두우면 안 된다)
	void SyncDimVisibility();

	UPROPERTY(Transient)
	TObjectPtr<UImage> DimImage = nullptr;

	// 캔버스는 ZOrder 오름차순으로 그린다 — 음수라야 차단 레이어/툴팁(기본 0) 아래로 고정된다
	static constexpr int32 DimZOrder = -100;

	// 이번 프레임 딤을 원하는가.
	// 실제 가시성은 SyncDimVisibility 가 정한다 — 딤 레이어(DimImage)가 붙었고 MID 가 있을 때만 보인다.
	// 아래 단일 구멍 렉트는 내 로컬 공간(틱에서 캐시→페인트에서 읽기)
	bool bHasSpotlight = false;
	FVector2D HoleCenterLocal = FVector2D::ZeroVector;
	FVector2D HoleSizeLocal = FVector2D::ZeroVector;

	// 지금 뚫려 있는 구멍 목록(최대 3) — 모든 스포트라이트 경로가 자기 구멍을 여기 게시한다(단일 구멍도 1칸 배열).
	TArray<FVector2D> HoleCentersLocal;
	TArray<FVector2D> HoleSizesLocal;

	void AdvanceSpotlightTransition(float DeltaSeconds);
	FGuideHoleTransition SpotlightTransition;
	TWeakObjectPtr<UObject> RequestedSpotlightTarget;
	TWeakObjectPtr<UObject> PreviousSpotlightTarget;
	FVector2D RequestedSpotlightHalf = FVector2D::ZeroVector;
	bool bSpotlightMoving = false;

	static constexpr float SpotlightPadding = 28.f;  // 액터 화면 렉트 바깥 여백 px
	static constexpr float SpotlightRadiusPx = 28.f; // 컷아웃 코너 라운드 px
	static constexpr float SpotlightFeatherPx = 26.f;// 컷아웃 가장자리 소프트 px
	static constexpr float SpotlightDimAlpha = 0.55f;// 구멍 밖 딤 알파

	// 소프트 로드 경로 (CLAUDE.md 에셋 로딩 규칙 — TSoftObjectPtr + LoadSynchronous)
	static const TCHAR* SpotlightMaterialPath;

	// ===== 스포트라이트 juice (브리딩 / 바운싱 셰브론) — 스포트라이트 활성 동안만 =====
	// 펄스 위상(PulsePhase)과 별개의 누적 시간. 브리딩/셰브론 바운스 sin 위상 소스 (틱에서 누적).
	float SpotlightElapsed = 0.f;

	static constexpr float BreatheCycle = 1.6f;      // 컷아웃 브리딩 1주기(초)
	static constexpr float BreatheAmpPx = 6.f;       // 컷아웃 half-size 가산 진폭 px
	static constexpr float ChevronBounceCycle = 1.0f;// 셰브론 바운스 1주기(초, 브리딩과 다른 주기)
	static constexpr float ChevronBounceAmpPx = 8.f; // 셰브론 ±바운스 진폭 px

	// 바운싱 셰브론 꼭짓점(바운스 가산 전 기준) — UpdateSpotlight 에서 구멍 top 위로 산출
	FVector2D ChevronTipLocal = FVector2D::ZeroVector;

	// ===== 입력 게이트 / 클레임 (2026-06-21) =====
	// 위젯 기준 스포트라이트 구멍 산출(딤/패딩/브리딩/셰브론 파라미터화). 클레임=트래커 크게, 진행중 버튼=라이트 딤.
	// 성공 시 bHasSpotlight=true + OutCenter/OutSize(로컬 렉트) 반환(호출자가 링에 사용).
	void UpdateSpotlightFromWidget(UWidget* TargetWidget, float DimAlpha, float Pad, float BreatheAmp, bool bChevron,
		FVector2D& OutCenter, FVector2D& OutSize);

	// 위젯 하이라이트 타겟 해석(NativeTick 후반부 추출 — early-return 없이 멤버 플래그만 세팅)
	void ResolveWidgetTarget(UMissionManagerSubsystem* Mgr, UWidget* Target, float DimScale = 1.f);

	// 미션판(체인 종료 후) 안내. 그렸으면 true — 호출자는 그대로 return 한다
	bool TickTrackedGoalGuide(float InDeltaTime);

	// NativeTick 본체 — 분기마다 early return 이라 딤 동기화는 호출자가 뒤에서 한 번에 한다
	void UpdateGuideState(float InDeltaTime);

	// 입력 차단 레이어 — 코드 생성(루트 패널에 투명 버튼 자식). 구멍 밖 4버튼=차단 / 풀스크린 1버튼=클레임 탭.
	enum class EBlockMode : uint8 { None, Gate, Claim, Explain };
	EBlockMode CurrentBlockMode = EBlockMode::None;
	void EnsureBlockerLayer();
	void ApplyBlockMode(EBlockMode Mode, const FVector2D& HoleMin, const FVector2D& HoleMax);

	UFUNCTION()
	void OnClaimButtonClicked();

	UPROPERTY(Transient) TObjectPtr<UCanvasPanel> BlockerCanvas = nullptr;
	UPROPERTY(Transient) TObjectPtr<UButton> BlockTop = nullptr;
	UPROPERTY(Transient) TObjectPtr<UButton> BlockBottom = nullptr;
	UPROPERTY(Transient) TObjectPtr<UButton> BlockLeft = nullptr;
	UPROPERTY(Transient) TObjectPtr<UButton> BlockRight = nullptr;
	UPROPERTY(Transient) TObjectPtr<UButton> ClaimButton = nullptr;
	bool bBlockerReady = false;

	// NativePaint 가 클레임 분기(셰브론 확대)에 사용
	bool bClaimMode = false;

	// 이번 프레임 셰브론을 그릴지 (액터/클레임/작거나 구석인 버튼=true, 일반 버튼=false — 패널 위 화살표 클러터 회피)
	bool bSpotlightChevron = false;

	// 딤 없는 게이트 구멍 = 타겟 + 이 여유. 링(대상 밖 8~20px)을 누른 탭도 대상으로 통과시킨다
	static constexpr float GateHolePadding = 24.f;

	// 소프트 존 지연 힌트 — 페이즈 진입 후 이 시간 동안 무진전일 때만 가이드 점등 (스펙 2026-08-02 §4)
	static constexpr float HintDelaySeconds = 5.f;

	// 미션판 안내·체인 월드 대상·수령 대기 — 점등 직후 이 시간에 걸쳐 딤이 걷힌다. 이후엔 링/셰브론/손만 남는다
	static constexpr float GuideDimFadeSeconds = 2.0f;

	// 미션판 안내 누적 시간 + 직전 대상 (대상이 바뀌면 딤을 처음부터 다시 태운다)
	float TrackedElapsed = 0.f;
	FName LastTrackedID = NAME_None;

	// 체인 걸음 딤 시계 ― 미션·대상·딤 종류 중 하나라도 바뀌면 처음부터.
	// 페이즈 번호는 키로 쓰지 않는다 ― 도출형은 걸음보다 0.25초 늦게 따라와 딤이 두 번 시작된다
	enum class EStepDimKind : uint8 { None, World, Claim };
	void TickStepDimClock(const UMissionManagerSubsystem* Mgr, UObject* Subject, EStepDimKind Kind, float InDeltaTime);
	float StepDimElapsed = 0.f;
	FName StepDimMission = NAME_None;
	EStepDimKind StepDimKind = EStepDimKind::None;
	TWeakObjectPtr<UObject> StepDimSubject;

	// 마지막으로 MID 에 쓴 딤 알파 ― 자동 플레이 타임라인 증거용
	float CurrentDimAlpha = 0.f;

	// 이번 틱 0번 말풍선 자리(내 로컬) ― 셰브론이 말풍선을 피해 자리를 고른다
	FSlateRect PlacedTooltipRectLocal;
	// 셰브론이 피할 화면 내용(내 로컬) ― 옆 버튼·글자 위에 겹치지 않게. 셰브론이 실제로 자리를 고를 때만 채운다
	TArray<FSlateRect> ChevronAvoidRectsLocal;

	// 말풍선 배치가 남기는 회피 수집 요청 ― 위젯 트리 스캔은 무거워서 셰브론이 쓰는 프레임에만 한다
	bool bChevronAvoidRequested = false;
	bool bChevronAvoidKeepNearAnchor = false;
	TWeakObjectPtr<UWidget> ChevronAvoidHintTarget;
	FVector2D ChevronAvoidAnchorCenter = FVector2D::ZeroVector;
	void GatherChevronAvoidRects();

	// 화면 내용 스캔(최대 1024 위젯) + 앉은 직원 투영 결과 캐시 ― 같은 창·같은 화면 크기면 이 주기 안에서는 다시 쓴다
	FGuideTooltipAvoid CachedAvoid;
	TWeakObjectPtr<UWidget> CachedAvoidScanRoot;
	TWeakObjectPtr<UWidget> CachedAvoidWindow;
	FVector2D CachedAvoidOverlaySize = FVector2D::ZeroVector;
	bool bCachedAvoidScanned = false;
	double CachedAvoidTime = -1.0;
	static constexpr double AvoidCacheSeconds = 0.2;

	// 버튼 하이라이트 딤(미션판 안내 진입 직후 · 체인은 막힌 탭 플래시의 기준) — 액터(0.55)/클레임(0.63)보다 약간 옅게 (2026-06-21 사용자 조정: 0.40→0.52, "더 진하게")
	static constexpr float WidgetSpotlightDimAlpha = 0.52f;

	// 클레임 전용 튜닝 (살짝 더 진한 딤 + 큰 스포트라이트/브리딩 — "엄청 크게크게")
	static constexpr float ClaimDimAlpha = 0.63f;        // 기존 0.55 대비 살짝만 진하게
	static constexpr float ClaimSpotlightPadding = 48.f; // 트래커를 크게 감싸는 컷아웃 여백
	static constexpr float ClaimBreatheAmpPx = 12.f;     // 클레임 컷아웃 브리딩 진폭

	// ===== 대상 옆 안내 말풍선 =====
	// HintTarget = 말풍선이 짚는 위젯 ― 그 위젯이 든 창(스택 밖 팝업·지도 위 서랍)의 내용을 먼저 피한다
	void LayoutExplainTooltips(const TArray<FVector2D>& Centers, const TArray<FVector2D>& Sizes,
		const TArray<struct FGuideExplainCopy>& Copy, bool bKeepNearAnchor = false, UWidget* HintTarget = nullptr);
	void ClearExplainTooltips();
	UGuideTooltipWidget* GetOrCreateExplainTooltip(int32 Index);

	UPROPERTY(Transient)
	TArray<TObjectPtr<UGuideTooltipWidget>> ExplainTooltipPool;
	bool bTooltipShownThisTick = false;

	// DT_WidgetClass 행 누락 경고 1회 래치 — 매 틱 × 툴팁 3장이면 로그가 프레임마다 쏟아진다
	bool bExplainTooltipClassMissingLogged = false;

	static constexpr float ExplainSafeMargin = 72.f;       // 화면 가장자리(코너 라운딩 대비)
	static constexpr float ExplainTooltipGap = 30.f;       // 구멍 가장자리 ↔ 툴팁
	static constexpr float ExplainTailSize = 30.f;
	static constexpr float ExplainTailCornerInset = 24.f;  // 꼬리가 코너 라운딩을 안 침범하게
	// 부족 걸음인데 꺼진 버튼도 화면에 없을 때 말풍선 윗변 ― 화면 위 가운데에서 재화 바(알림 줄 시작 128)와 알림 한 줄 높이를 비운 자리
	static constexpr float ShortfallTopBubbleY = 260.f;

	// ===== 제스처 힌트 (스펙 2026-08-22) — 손끝을 앵커 액터 투영 중심에 둔다. 딤/게이트 상태와 독립 =====
	UGestureHintWidget* GetOrCreateGestureHint();
	// 액터 바운드 중심을 내 로컬로 투영. 화면 밖/레이아웃 미산출이면 false
	bool ProjectActorCenterToLocal(AActor* Actor, FVector2D& OutLocal) const;
	void UpdateGestureHint(UMissionManagerSubsystem* Mgr);
	void UpdateGestureHintForActor(EGestureHintKind Kind, AActor* Actor);
	// UpdateGuideState 는 분기마다 return 이라 표시 여부를 플래그로 모아 NativeTick 끝에서 한 번에 접는다 (딤과 같은 패턴)
	void SyncGestureHintVisibility();

	UPROPERTY(Transient)
	TObjectPtr<UGestureHintWidget> GestureHint = nullptr;

	bool bGestureShownThisTick = false;
	bool bGestureHintClassMissingLogged = false;
};
