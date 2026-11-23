// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "UI/AnimatedActivatableWidget.h"
#include "ConfirmCancelWidget.generated.h"

class UCommonTextBlock;
class UButtonWidget;
class UNamedSlot;
class UCommonButtonStyle;
class UImage;
class UTexture2D;
class UPanelHeaderWidget;

DECLARE_MULTICAST_DELEGATE(FOnConfirmDelegate);
DECLARE_MULTICAST_DELEGATE(FOnCancelDelegate);

// 텍스처는 C++ 가 주입한다 ― WBP 에 텍스처 하드참조를 만들지 않기 위해
UENUM(BlueprintType)
enum class EConfirmDialogIcon : uint8
{
    None,
    Warning,
    Delete,
    Info
};

/**
 * 확인/취소 대화상자 위젯
 * - 공통 프레임(배경, 제목, 버튼)을 제공하고 ContentSlot으로 내용 교체 가능
 * - 단독 사용: MessageText에 텍스트 표시 (기존 호환)
 * - 컴포넌트 사용: ContentSlot에 커스텀 UI 삽입 (LaunchConfirm, ProjectReport 등)
 */
UCLASS()
class COMPANYGROWTHRENEWAL_API UConfirmCancelWidget : public UAnimatedActivatableWidget
{
	GENERATED_BODY()

public:
    UConfirmCancelWidget();
    virtual void SynchronizeProperties() override;

    FOnConfirmDelegate OnConfirm;
    FOnCancelDelegate OnCancel;

    // 메시지 텍스트 설정 (단독 사용 시 MessageText가 있을 때만 동작)
    UFUNCTION(BlueprintCallable, Category = "Dialog")
    void SetMessage(const FText& Message);

    // 제목 텍스트 설정
    UFUNCTION(BlueprintCallable, Category = "Dialog")
    void SetTitle(const FText& Title);

    // 제목 옆 아이콘 종류 설정 (None 이면 접힘)
    UFUNCTION(BlueprintCallable, Category = "Dialog")
    void SetTitleIconType(EConfirmDialogIcon Type);

    /**
     * 제목/버튼 라벨을 WBP Default* 값으로 되돌린다.
     * Default* 는 런타임에 받은 값이 없을 때만 NativePreConstruct 에서 적용되므로,
     * 상황별로 라벨을 갈아끼운 소비자는 다음 오픈에 그 라벨이 그대로 남는다. 재사용 진입점에서 이걸 먼저 호출할 것.
     */
    UFUNCTION(BlueprintCallable, Category = "Dialog")
    void RestoreDefaultTexts();

    // 확인만 있는 모드 설정 (Alert 모드)
    UFUNCTION(BlueprintCallable, Category = "Dialog")
    void SetConfirmOnly(bool bConfirmOnly);

    // 취소(닫기)만 있는 모드 설정 (ConfirmButton 숨김)
    UFUNCTION(BlueprintCallable, Category = "Dialog")
    void SetCancelOnly(bool bCancelOnly);

    // 확인 버튼 텍스트 설정
    UFUNCTION(BlueprintCallable, Category = "Dialog")
    void SetConfirmButtonText(const FText& Text);

    // 취소 버튼 텍스트 설정
    UFUNCTION(BlueprintCallable, Category = "Dialog")
    void SetCancelButtonText(const FText& Text);

    // MessageText 숨기기 (ContentSlot에 커스텀 UI를 넣을 때 호출)
    UFUNCTION(BlueprintCallable, Category = "Dialog")
    void HideMessageText();

    // M10 LaunchConfirm [출시] 확인 버튼 — 미션 가이드 하이라이트 타겟
    UWidget* GetConfirmButtonWidget() const;

    // 리빌 등 진행 중 중복 입력 차단용 — Confirm 과 대칭으로 취소도 잠글 수 있어야 함
    UWidget* GetCancelButtonWidget() const;

    // 에디터에서 설정 가능한 기본 제목 (NativePreConstruct에서 적용)
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialog")
    FText DefaultTitle = NSLOCTEXT("ConfirmCancel", "DefaultTitle", "제목");

    // 에디터에서 설정 가능한 확인 버튼 텍스트
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialog")
    FText DefaultConfirmText = NSLOCTEXT("ConfirmCancel", "Confirm", "확인");

    // 에디터에서 설정 가능한 취소 버튼 텍스트
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialog")
    FText DefaultCancelText = NSLOCTEXT("ConfirmCancel", "Cancel", "취소");

    // 컴포넌트로 사용 시 false로 설정하면 버튼 클릭 시 자동 RemoveFromParent 안 함
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialog")
    bool bAutoRemove = true;

    // 확인 버튼 CommonStyle 오버라이드 (설정 시 기본 스타일 대체)
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialog|Style")
    TSubclassOf<UCommonButtonStyle> ConfirmButtonStyle;

    // 취소 버튼 CommonStyle 오버라이드 (설정 시 기본 스타일 대체)
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialog|Style")
    TSubclassOf<UCommonButtonStyle> CancelButtonStyle;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dialog|Appearance")
    FName ThemeKey;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dialog|Appearance")
    FName HeaderPatternKey;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dialog|Appearance")
    FName SideGradientKey;

protected:
    virtual void NativePreConstruct() override;
    virtual void NativeConstruct() override;

    UPROPERTY(meta = (BindWidgetOptional))
    UCommonTextBlock* TitleText;

    UPROPERTY(meta = (BindWidgetOptional))
    UPanelHeaderWidget* PanelHeader;

    // 아이콘 자리가 없는 WBP 도 그대로 살아야 하므로 Optional
    UPROPERTY(meta = (BindWidgetOptional))
    UImage* TitleIcon;

    // 단독 사용 시 텍스트 표시 (ContentSlot 안에 배치하면 단독/컴포넌트 둘 다 지원)
    UPROPERTY(meta = (BindWidgetOptional))
    UCommonTextBlock* MessageText;

    // 커스텀 콘텐츠 삽입용 슬롯 (WBP에서 NamedSlot 위젯으로 배치)
    UPROPERTY(meta = (BindWidgetOptional))
    UNamedSlot* ContentSlot;

    UPROPERTY(meta = (BindWidget))
    UButtonWidget* ConfirmButton;

    UPROPERTY(meta = (BindWidget))
    UButtonWidget* CancelButton;

    UFUNCTION()
    void OnConfirmButtonClicked();

    UFUNCTION()
    void OnCancelButtonClicked();

private:
    // 런타임 값 기록 없이 제목/아이콘을 화면에 입힌다(PreConstruct 기본값 적용·RestoreDefaultTexts 용)
    void ApplyTitle(const FText& Title);
    void ApplyTitleIcon(EConfirmDialogIcon Type);

    // 런타임에 제목·아이콘·버튼 라벨을 받았는가 — 재구성 PreConstruct 가 저작 기본값으로 덮지 않게 한다
    bool bHasRuntimeTitle = false;
    bool bHasRuntimeTitleIcon = false;
    bool bHasRuntimeConfirmText = false;
    bool bHasRuntimeCancelText = false;
};
