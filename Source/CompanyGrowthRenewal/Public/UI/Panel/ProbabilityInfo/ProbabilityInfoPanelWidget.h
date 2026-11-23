#pragma once

#include "CoreMinimal.h"
#include "CommonUserWidget.h"
#include "Enum/WidgetType.h"
#include "UI/Panel/ProbabilityInfo/ProbabilityInfoTypes.h"
#include "ProbabilityInfoPanelWidget.generated.h"

class APlayerController;
class UButton;
class UCloseButtonWidget;
class UCommonButtonBase;
class UCommonButtonGroupBase;
class UGridPanel;
class UHorizontalBox;
class UImage;
class UMaterialInstanceDynamic;
class UPanelWidget;
class UScrollBox;
class USizeBox;
class UTextBlock;
class UUniformGridPanel;
class UVerticalBox;
class UWidget;

/**
 * 공용 확률 창(UI_ProbabilityInfoPanel). 채용·특성/스킨·장비·잠재·출시 보상이 같은 창을 쓴다.
 * 받은 FProbabilityInfoSpec 만 그린다 ― 값 조립은 화면별 빌더 몫.
 * 뷰포트에 바로 올리고, X·딤·뒤로가기(CGBackNav 가 UCloseButtonWidget 을 찾음)로 닫는다.
 */
UCLASS(meta = (DisableNativeTick))
class COMPANYGROWTHRENEWAL_API UProbabilityInfoPanelWidget : public UCommonUserWidget
{
	GENERATED_BODY()

public:
	static UProbabilityInfoPanelWidget* Open(APlayerController* PC, const FProbabilityInfoSpec& Spec, int32 ZOrder);

	void SetSpec(const FProbabilityInfoSpec& InSpec);
	void SelectTab(int32 Index);
	int32 GetSelectedTab() const { return SelectedTab; }
	const FProbabilityInfoSpec& GetSpec() const { return CurrentSpec; }
	void Close();

	FSimpleMulticastDelegate OnClosed;

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UCloseButtonWidget> UIE_CloseButton;

	// 판 바깥 딤 ― 누르면 닫힌다(뒤로가기 대체 이름 BackgroundBtn)
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> BackgroundBtn;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<USizeBox> PanelSize;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> TitleText;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UHorizontalBox> TabRow;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UWidget> BandBox;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> BandText;

	// 자식 = WBP 에 미리 놓은 칩 판(안에 TextBlock 하나). 앞에서부터 채우고 남는 칩은 접는다
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UPanelWidget> BandChipRow;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UWidget> DecisionBox;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> DecisionWhoText;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> DecisionSubText;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> DecisionFromText;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> DecisionToText;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> DecisionPercentText;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UUniformGridPanel> SummaryRow;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UGridPanel> MatrixGrid;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UScrollBox> ListScroll;

	// 등급 띠 그룹(머리 + 2열 격자)과 출시 보상 줄이 들어간다
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UVerticalBox> ListBox;

	// ListScroll 안, ListBox 아래 ― 「높은 티어에서 열리는 보상」과 그 잠금 줄
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> LockedHeaderText;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UVerticalBox> LockedBox;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UHorizontalBox> PityRow;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> NoteText;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> FootText;

	// 칸을 감싼 판(트레이·우물·띠). 칸이 접히면 판과 그 위 간격도 같이 접혀야 빈 판이 남지 않는다
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UWidget> TabTray;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UWidget> MatrixWell;

	// ListScroll 과 그 뒤 우물(ListWell)을 함께 담는 칸
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UWidget> ListSection;

	// 등급 띠 목록에만 깔리는 우물 ― 출시 보상 줄은 우물 없이 본문 폭 그대로 놓인다
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UWidget> ListWell;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UWidget> NoteBand;

	// 셸 판(M_UIPanel_Rounded). 반경·테가 짧은 변에 비례하는 재질이라, 높이가 탭마다 달라도 px 가 같도록 그릴 때 다시 넣는다
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> ShellImage;

	// 셸 재질 스칼라 이름 → px. 값 = 2 × px / 짧은 변 (재질 좌표가 짧은 변 [-1, 1])
	UPROPERTY(EditAnywhere, Category = "ProbabilityInfo")
	TMap<FName, float> ShellPixelParams;

	// 등급 띠 목록의 안쪽 여백. 스크롤 막대(두께 8 + 여백 14)는 SScrollBox 가 내용 옆 칸에 따로 두므로 오른쪽엔 그 몫을 뺀 22. 출시 보상 줄은 0
	UPROPERTY(EditAnywhere, Category = "ProbabilityInfo")
	FMargin GroupListPadding = FMargin(28.f, 4.f, 22.f, 8.f);

	// 런타임에 만드는 칸 사이 간격(시안 px). 값은 WBP 클래스 기본값이 갖는다
	UPROPERTY(EditAnywhere, Category = "ProbabilityInfo")
	float TabGap = 8.f;

	UPROPERTY(EditAnywhere, Category = "ProbabilityInfo")
	float PityGap = 28.f;

	UPROPERTY(EditAnywhere, Category = "ProbabilityInfo")
	float RewardRowGap = 12.f;

	// 품목 2열 격자: 칸마다 좌우 반 간격, 격자 바깥은 음수로 되돌려 목록 가장자리에 붙인다
	UPROPERTY(EditAnywhere, Category = "ProbabilityInfo")
	FMargin ItemGridSlotPadding = FMargin(28.f, 0.f);

	UPROPERTY(EditAnywhere, Category = "ProbabilityInfo")
	FMargin ItemGridOuterPadding = FMargin(-28.f, 0.f, -28.f, 0.f);

	// 결정 띠 「상한」 잉크 ― 잠재 표 상한 칸(UIE CapText #5F6B7E)과 같은 색
	UPROPERTY(EditAnywhere, Category = "ProbabilityInfo")
	FSlateColor DecisionCapColor = FSlateColor(FLinearColor(FColor(0x5F, 0x6B, 0x7E)));

private:
	void RebuildAll();
	void RebuildTabs();
	void DrawDecision();
	void DrawMatrix();
	void DrawSelectedTab();
	void DrawBand(const FProbabilityInfoTab& Tab);
	void DrawSummary(const FProbabilityInfoTab& Tab);
	void DrawList(const FProbabilityInfoTab& Tab);
	void DrawPity(const FProbabilityInfoTab& Tab);

	void HandleTabSelected(UCommonButtonBase* Button, int32 ButtonIndex);

	UFUNCTION()
	void HandleCloseClicked();

	UFUNCTION()
	void HandleBackdropClicked();

	TSubclassOf<UUserWidget> ResolveElementClass(EWidgetType Type, const UClass* Expected) const;

	UPROPERTY()
	TObjectPtr<UCommonButtonGroupBase> TabGroup;

	UPROPERTY()
	FProbabilityInfoSpec CurrentSpec;

	int32 SelectedTab = 0;
	bool bSuppressTabEvent = false;

	mutable TWeakObjectPtr<UMaterialInstanceDynamic> CachedShellMaterial;
	mutable FVector2D CachedShellSize = FVector2D::ZeroVector;
};
