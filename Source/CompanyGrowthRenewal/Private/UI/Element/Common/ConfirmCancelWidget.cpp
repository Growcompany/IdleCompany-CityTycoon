// Fill out your copyright notice in the Description page of Project Settings.


#include "UI/Element/Common/ConfirmCancelWidget.h"
#include "UI/Element/Buttons/ButtonWidget.h"
#include "UI/Element/Common/IconBrushUtils.h"
#include "CommonTextBlock.h"
#include "UI/Element/Common/PanelHeaderWidget.h"
#include "Components/Image.h"
#include "Engine/Texture2D.h"

UConfirmCancelWidget::UConfirmCancelWidget()
{
    AppearPopTargetName = TEXT("SizeBox_128");
    AppearPopStyle = EAppearPopStyle::Compact;
}

void UConfirmCancelWidget::SynchronizeProperties()
{
    Super::SynchronizeProperties();
    if (PanelHeader)
    {
        // 비어 있으면 건드리지 않는다 — 무조건 덮으면 중첩 UIE_PanelHeader 인스턴스에서 저작한
        // 테마·패턴·사이드 그라데이션이 지워져 팝업 헤더가 기본 모습으로 돌아간다.
        if (!ThemeKey.IsNone() || !HeaderPatternKey.IsNone() || !SideGradientKey.IsNone())
        {
            PanelHeader->SetAppearance(ThemeKey, HeaderPatternKey, SideGradientKey);
        }
        // 이 대화상자에는 닫기 버튼을 두지 않는다(정책이라 항상 적용).
        PanelHeader->SetCloseButtonVisible(false);
    }
}

void UConfirmCancelWidget::NativePreConstruct()
{
    Super::NativePreConstruct();

    // 런타임에 이미 받은 제목·아이콘·버튼 라벨은 재구성(뷰포트 추가, 풀 재사용) 때 저작 기본값으로 되돌리지 않는다.
    // 디자이너 프리뷰는 항상 저작 기본값을 보여준다.
    const bool bApplyDefaults = IsDesignTime();
    if (bApplyDefaults || !bHasRuntimeTitle)
    {
        ApplyTitle(DefaultTitle);
    }
    if (bApplyDefaults || !bHasRuntimeTitleIcon)
    {
        ApplyTitleIcon(EConfirmDialogIcon::None);
    }

    // 버튼 스타일은 항상 저작값, 텍스트는 런타임에 받은 값이 없을 때만 기본값
    if (ConfirmButton)
    {
        if (bApplyDefaults || !bHasRuntimeConfirmText)
        {
            ConfirmButton->SetButtonText(DefaultConfirmText);
        }
        if (ConfirmButtonStyle)
        {
            ConfirmButton->SetStyle(ConfirmButtonStyle);
        }
    }
    if (CancelButton)
    {
        if (bApplyDefaults || !bHasRuntimeCancelText)
        {
            CancelButton->SetButtonText(DefaultCancelText);
        }
        if (CancelButtonStyle)
        {
            CancelButton->SetStyle(CancelButtonStyle);
        }
    }
}

void UConfirmCancelWidget::NativeConstruct()
{
    // 다른 화면의 프레임으로 내장됐을 때는 소유 화면의 연출을 따른다.
    if (GetTypedOuter<UUserWidget>())
    {
        bInstantAppear = true;
    }
    Super::NativeConstruct();

    // 프롬프트 스택 풀 재사용 시 NativeConstruct 재진입 — 클릭 핸들러 누적 가드 (누적되면 1클릭에 OnConfirm N회 발화)
    if (ConfirmButton)
    {
        ConfirmButton->OnClicked().RemoveAll(this);
        ConfirmButton->OnClicked().AddUObject(this, &UConfirmCancelWidget::OnConfirmButtonClicked);
    }

    if (CancelButton)
    {
        CancelButton->OnClicked().RemoveAll(this);
        CancelButton->OnClicked().AddUObject(this, &UConfirmCancelWidget::OnCancelButtonClicked);
    }
}

void UConfirmCancelWidget::SetMessage(const FText& Message)
{
    if (MessageText)
    {
        MessageText->SetText(Message);
    }
}

void UConfirmCancelWidget::SetTitle(const FText& Title)
{
    bHasRuntimeTitle = true;
    ApplyTitle(Title);
}

void UConfirmCancelWidget::ApplyTitle(const FText& Title)
{
    if (PanelHeader)
    {
        PanelHeader->SetTitle(Title);
    }
    if (TitleText)
    {
        TitleText->SetText(Title);
    }
    // PanelHeader 로 이행 중이라 둘 다 Optional 이지만, 하나는 반드시 있어야 한다 —
    // 둘 다 미배선인 WBP 는 컴파일 에러 없이 통과하고 제목 없는 확인 모달이 열린다.
    if (!PanelHeader && !TitleText && !Title.IsEmpty())
    {
        UE_LOG(LogTemp, Warning, TEXT("[ConfirmCancel] %s 에 PanelHeader/TitleText 가 둘 다 없어 제목 '%s' 이 표시되지 않는다"),
            *GetClass()->GetName(), *Title.ToString());
    }
}

void UConfirmCancelWidget::SetTitleIconType(EConfirmDialogIcon Type)
{
    bHasRuntimeTitleIcon = true;
    ApplyTitleIcon(Type);
}

void UConfirmCancelWidget::ApplyTitleIcon(EConfirmDialogIcon Type)
{
    if (!TitleIcon && !PanelHeader)
    {
        return;
    }

    const TCHAR* IconPath = nullptr;
    switch (Type)
    {
    case EConfirmDialogIcon::Warning:
        IconPath = TEXT("/Game/CompanyGrowth/UI/Textures/UIIcon/Confirm/T_UIIcon_Confirm_Warning.T_UIIcon_Confirm_Warning");
        break;
    case EConfirmDialogIcon::Delete:
        IconPath = TEXT("/Game/CompanyGrowth/UI/Textures/UIIcon/Confirm/T_UIIcon_Confirm_Delete.T_UIIcon_Confirm_Delete");
        break;
    case EConfirmDialogIcon::Info:
        IconPath = TEXT("/Game/CompanyGrowth/UI/Textures/UIIcon/Notify/T_UIIcon_Notify_Info.T_UIIcon_Notify_Info");
        break;
    case EConfirmDialogIcon::None:
    default:
        break;
    }

    UTexture2D* IconTexture = IconPath ? TSoftObjectPtr<UTexture2D>(FSoftObjectPath(IconPath)).LoadSynchronous() : nullptr;
    if (PanelHeader)
    {
        PanelHeader->SetHeaderIcon(IconTexture);
    }
    if (!TitleIcon) { return; }
    if (!IconTexture)
    {
        TitleIcon->SetVisibility(ESlateVisibility::Collapsed);
        return;
    }

    // ImageSize/TintColor 는 WBP 저작값 ― ResourceObject 만 갈아끼운다
    CGIconBrush::ApplyResource(TitleIcon, IconTexture);
    TitleIcon->SetVisibility(ESlateVisibility::HitTestInvisible);
}

void UConfirmCancelWidget::RestoreDefaultTexts()
{
    // 저작 기본값으로 돌아가므로 이후 재구성도 기본값을 다시 입혀도 된다
    bHasRuntimeTitle = false;
    bHasRuntimeTitleIcon = false;
    bHasRuntimeConfirmText = false;
    bHasRuntimeCancelText = false;
    ApplyTitleIcon(EConfirmDialogIcon::None);
    ApplyTitle(DefaultTitle);
    if (ConfirmButton)
    {
        ConfirmButton->SetButtonText(DefaultConfirmText);
        // 소비자가 진행 중 중복 입력을 막으려고 내려둔 Enabled 가 되돌려지지 않으면
        // 다음 모달이 확인 버튼이 죽은 채로 열린다(리빌 중 back/ESC 로 닫은 경우).
        ConfirmButton->SetIsEnabled(true);
    }
    if (CancelButton)
    {
        CancelButton->SetButtonText(DefaultCancelText);
        CancelButton->SetIsEnabled(true);
    }
    SetIsEnabled(true);
}

void UConfirmCancelWidget::SetConfirmOnly(bool bConfirmOnly)
{
    if (CancelButton)
    {
        CancelButton->SetVisibility(bConfirmOnly ? ESlateVisibility::Collapsed : ESlateVisibility::Visible);
    }
}

void UConfirmCancelWidget::SetCancelOnly(bool bCancelOnly)
{
    if (ConfirmButton)
    {
        ConfirmButton->SetVisibility(bCancelOnly ? ESlateVisibility::Collapsed : ESlateVisibility::Visible);
    }
}

void UConfirmCancelWidget::SetConfirmButtonText(const FText& Text)
{
    bHasRuntimeConfirmText = true;
    if (ConfirmButton)
    {
        ConfirmButton->SetButtonText(Text);
    }
}

void UConfirmCancelWidget::SetCancelButtonText(const FText& Text)
{
    bHasRuntimeCancelText = true;
    if (CancelButton)
    {
        CancelButton->SetButtonText(Text);
    }
}

void UConfirmCancelWidget::HideMessageText()
{
    if (MessageText)
    {
        MessageText->SetVisibility(ESlateVisibility::Collapsed);
    }
}

UWidget* UConfirmCancelWidget::GetConfirmButtonWidget() const
{
    return ConfirmButton;
}

UWidget* UConfirmCancelWidget::GetCancelButtonWidget() const
{
    return CancelButton;
}

void UConfirmCancelWidget::OnConfirmButtonClicked()
{
    // 닫기 먼저 → 액션 나중. 반대 순서면 콜백이 새 프롬프트를 푸시할 때 스택이 이 위젯을 이미 비활성화해
    // DeactivateWidget 이 무효 → 스택에 잔류 → 위 모달이 닫히는 순간 되살아남 (2026-07-08 운영종료 중복 모달).
    if (bAutoRemove)
    {
        // PushPromptClass 로 올라간 CommonUI 활성화 스택에서 pop. RemoveFromParent 는 스택이 추적 못 해 안 닫힘.
        DeactivateWidget();
    }
    OnConfirm.Broadcast();
}

void UConfirmCancelWidget::OnCancelButtonClicked()
{
    if (bAutoRemove)
    {
        DeactivateWidget();
    }
    OnCancel.Broadcast();
}
