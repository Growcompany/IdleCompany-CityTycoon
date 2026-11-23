// Fill out your copyright notice in the Description page of Project Settings.

#include "UI/Panel/SettingsPanelWidget.h"

#include "Components/Button.h"
#include "Components/Border.h"
#include "Components/EditableTextBox.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Components/WidgetSwitcher.h"
#include "CommonAnimatedSwitcher.h"
#include "CommonTextBlock.h"
#include "Groups/CommonButtonGroupBase.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/ConfigCacheIni.h"
#include "Materials/MaterialInstanceDynamic.h"

#include "Data/CloudEconomyData.h"
#include "Data/GameAudioSettings.h"
#include "Enum/NotificationType.h"
#include "Manager/CloudSaveSubsystem.h"
#include "Manager/FirebaseAuthSubsystem.h"
#include "Manager/SaveLoadManager.h"
#include "Manager/SettingsManagerSubsystem.h"
#include "Manager/SoundManagerSubsystem.h"
#include "Manager/TableManagerSubsystem.h"
#include "Manager/UIManagerSubsystem.h"
#include "Player/MainMapPlayerController.h"
#include "UI/Panel/AccountNoticeModalWidget.h"
#include "UI/Panel/CouponRedeemPanelWidget.h"
#include "UI/Element/Buttons/ButtonWidget.h"
#include "UI/Element/Buttons/CloseButtonWidget.h"
#include "UI/Element/Buttons/IconWithButtonWidget.h"
#include "UI/Element/Common/ModalFrameWidget.h"
#include "UI/Element/Settings/SettingSegmentRowWidget.h"
#include "UI/Element/Settings/SettingSliderRowWidget.h"
#include "UI/Element/Settings/SettingToggleRowWidget.h"

void USettingsPanelWidget::NativeConstruct()
{
	Super::NativeConstruct();
	if (ModalFrame)
	{
		ModalFrame->SetTitle(FText::FromString(TEXT("설정")));
	}

	if (BackgroundBtn)
	{
		BackgroundBtn->OnClicked.AddDynamic(this, &USettingsPanelWidget::OnBackgroundClicked);
	}
	if (UCloseButtonWidget* PanelCloseButton = ModalFrame ? ModalFrame->GetCloseButton() : nullptr)
	{
		PanelCloseButton->OnCloseClicked.AddDynamic(this, &USettingsPanelWidget::OnCloseClicked);
	}

	InitTabs();

	// 사운드 행 → 매니저 배선 (부품은 매니저를 모르므로 여기서 카테고리를 캡처)
	if (MasterRow)
	{
		MasterRow->OnValueChangedDelegate.AddUObject(this, &USettingsPanelWidget::HandleVolumeRowChanged, ESoundCategory::Master);
		MasterRow->OnMuteToggledDelegate.AddUObject(this, &USettingsPanelWidget::HandleMuteRowToggled, ESoundCategory::Master);
		MasterRow->OnSliderReleased.AddUObject(this, &USettingsPanelWidget::HandleSliderReleased);
	}
	if (MusicRow)
	{
		MusicRow->OnValueChangedDelegate.AddUObject(this, &USettingsPanelWidget::HandleVolumeRowChanged, ESoundCategory::Music);
		MusicRow->OnMuteToggledDelegate.AddUObject(this, &USettingsPanelWidget::HandleMuteRowToggled, ESoundCategory::Music);
		MusicRow->OnSliderReleased.AddUObject(this, &USettingsPanelWidget::HandleSliderReleased);
	}
	if (SFXRow)
	{
		SFXRow->OnValueChangedDelegate.AddUObject(this, &USettingsPanelWidget::HandleVolumeRowChanged, ESoundCategory::SFX);
		SFXRow->OnMuteToggledDelegate.AddUObject(this, &USettingsPanelWidget::HandleMuteRowToggled, ESoundCategory::SFX);
		SFXRow->OnSliderReleased.AddUObject(this, &USettingsPanelWidget::HandleSliderReleased);
	}
	if (UIRow)
	{
		UIRow->OnValueChangedDelegate.AddUObject(this, &USettingsPanelWidget::HandleVolumeRowChanged, ESoundCategory::UI);
		UIRow->OnMuteToggledDelegate.AddUObject(this, &USettingsPanelWidget::HandleMuteRowToggled, ESoundCategory::UI);
		UIRow->OnSliderReleased.AddUObject(this, &USettingsPanelWidget::HandleSliderReleased);
	}

	// 그래픽 행 → 매니저 배선 (AddLambda는 RemoveAll(this)로 안 지워져 AddUObject 사용)
	if (QualityRow) QualityRow->OnSegmentChanged.AddUObject(this, &USettingsPanelWidget::HandleQualityChanged);
	if (FpsRow) FpsRow->OnSegmentChanged.AddUObject(this, &USettingsPanelWidget::HandleFpsChanged);
	if (ReduceMotionRow) ReduceMotionRow->OnToggleChanged.AddUObject(this, &USettingsPanelWidget::HandleReduceMotionToggled);
	if (HandOpenBoxRow) HandOpenBoxRow->OnToggleChanged.AddUObject(this, &USettingsPanelWidget::HandleHandOpenBoxToggled);

	// 계정 버튼 (CommonButtonBase 계열 = 네이티브 OnClicked())
	if (NickChangeBtn) NickChangeBtn->OnClicked().AddUObject(this, &USettingsPanelWidget::HandleNickChangeClicked);
	if (GoogleLinkBtn) GoogleLinkBtn->OnClicked().AddUObject(this, &USettingsPanelWidget::HandleGoogleLinkClicked);
	if (CloudBackupBtn) CloudBackupBtn->OnClicked().AddUObject(this, &USettingsPanelWidget::HandleBackupClicked);
	if (ResetBtn) ResetBtn->OnClicked().AddUObject(this, &USettingsPanelWidget::HandleResetClicked);
	if (CouponBtn) CouponBtn->OnClicked().AddUObject(this, &USettingsPanelWidget::HandleCouponClicked);
	if (AccountDeleteBtn) AccountDeleteBtn->OnClicked().AddUObject(this, &USettingsPanelWidget::HandleAccountDeleteClicked);
	if (NickInput)
	{
		NickInput->OnTextChanged.AddDynamic(this, &USettingsPanelWidget::HandleNickTextChanged);
		NickInput->OnTextCommitted.AddDynamic(this, &USettingsPanelWidget::HandleNickTextCommitted);
	}
	// 평상시 잉크는 WBP 저작값 ― 경고 잉크에서 돌아올 때 쓴다
	if (!bAccountInksCached)
	{
		if (NickHintText) NickHintInk = NickHintText->GetColorAndOpacity();
		if (CloudBackupStatusText) BackupStatusInk = CloudBackupStatusText->GetColorAndOpacity();
		bAccountInksCached = true;
	}

	// 버전 표시 (DefaultGame.ini ProjectVersion)
	if (VersionText)
	{
		FString Version;
		GConfig->GetString(TEXT("/Script/EngineSettings.GeneralProjectSettings"), TEXT("ProjectVersion"), Version, GGameIni);
		VersionText->SetText(FText::FromString(FString::Printf(TEXT("버전 %s"), *Version)));
	}
}

void USettingsPanelWidget::NativeDestruct()
{
	if (BackgroundBtn) BackgroundBtn->OnClicked.RemoveDynamic(this, &USettingsPanelWidget::OnBackgroundClicked);
	if (UCloseButtonWidget* PanelCloseButton = ModalFrame ? ModalFrame->GetCloseButton() : nullptr)
	{
		PanelCloseButton->OnCloseClicked.RemoveDynamic(this, &USettingsPanelWidget::OnCloseClicked);
	}
	if (TabGroup)
	{
		TabGroup->OnSelectedButtonBaseChanged.RemoveAll(this);
		// 선택 필수인 채로 비우면 엔진이 남은 탭을 재선택한다(클릭음 또는 ensure)
		TabGroup->SetSelectionRequired(false);
		// 재구성 때 새 그룹이 같은 탭을 받으므로 옛 그룹의 탭 바인딩을 끊는다
		TabGroup->RemoveAll();
		TabGroup = nullptr;
	}

	if (MasterRow) { MasterRow->OnValueChangedDelegate.RemoveAll(this); MasterRow->OnMuteToggledDelegate.RemoveAll(this); MasterRow->OnSliderReleased.RemoveAll(this); }
	if (MusicRow) { MusicRow->OnValueChangedDelegate.RemoveAll(this); MusicRow->OnMuteToggledDelegate.RemoveAll(this); MusicRow->OnSliderReleased.RemoveAll(this); }
	if (SFXRow) { SFXRow->OnValueChangedDelegate.RemoveAll(this); SFXRow->OnMuteToggledDelegate.RemoveAll(this); SFXRow->OnSliderReleased.RemoveAll(this); }
	if (UIRow) { UIRow->OnValueChangedDelegate.RemoveAll(this); UIRow->OnMuteToggledDelegate.RemoveAll(this); UIRow->OnSliderReleased.RemoveAll(this); }
	if (QualityRow) QualityRow->OnSegmentChanged.RemoveAll(this);
	if (FpsRow) FpsRow->OnSegmentChanged.RemoveAll(this);
	if (ReduceMotionRow) ReduceMotionRow->OnToggleChanged.RemoveAll(this);
	if (HandOpenBoxRow) HandOpenBoxRow->OnToggleChanged.RemoveAll(this);

	if (NickChangeBtn) NickChangeBtn->OnClicked().RemoveAll(this);
	if (GoogleLinkBtn) GoogleLinkBtn->OnClicked().RemoveAll(this);
	if (CloudBackupBtn) CloudBackupBtn->OnClicked().RemoveAll(this);
	if (ResetBtn) ResetBtn->OnClicked().RemoveAll(this);
	if (CouponBtn) CouponBtn->OnClicked().RemoveAll(this);
	if (AccountDeleteBtn) AccountDeleteBtn->OnClicked().RemoveAll(this);
	if (NickInput)
	{
		NickInput->OnTextChanged.RemoveDynamic(this, &USettingsPanelWidget::HandleNickTextChanged);
		NickInput->OnTextCommitted.RemoveDynamic(this, &USettingsPanelWidget::HandleNickTextCommitted);
	}

	Super::NativeDestruct();
}

void USettingsPanelWidget::NativeOnActivated()
{
	Super::NativeOnActivated();
	// 열려 있는 동안 계정·백업 상태가 바뀌면(연결·전환·백업 완료) 계정 탭을 다시 그린다
	if (UFirebaseAuthSubsystem* AuthMgr = GetAuthMgr())
	{
		AuthMgr->OnAuthReady.AddUObject(this, &USettingsPanelWidget::HandleAuthReady);
		AuthMgr->OnProfileChanged.AddUObject(this, &USettingsPanelWidget::HandleAccountChanged);
		AuthMgr->OnAccountStateChanged.AddUObject(this, &USettingsPanelWidget::HandleAccountChanged);
	}
	if (UCloudSaveSubsystem* CloudSave = GetCloudSaveMgr())
	{
		CloudSave->OnBackupStatusChanged.AddUObject(this, &USettingsPanelWidget::HandleAccountChanged);
	}
	bRefreshing = true;
	RefreshSoundTab();
	RefreshGraphicsTab();
	RefreshAccountTab();
	bRefreshing = false;
}

void USettingsPanelWidget::NativeOnDeactivated()
{
	// 변경분 디스크 저장은 닫힐 때 1회 (드래그마다 쓰기 금지)
	if (bAudioDirty)
	{
		if (USoundManagerSubsystem* SoundMgr = GetSoundMgr()) SoundMgr->SaveAudioSettings();
		bAudioDirty = false;
	}
	if (bSettingsDirty)
	{
		if (USettingsManagerSubsystem* SettingsMgr = GetSettingsMgr()) SettingsMgr->SaveSettings();
		bSettingsDirty = false;
	}

	CloseCouponPopup();
	CloseAccountDeleteConfirm();
	if (UFirebaseAuthSubsystem* AuthMgr = GetAuthMgr())
	{
		AuthMgr->OnAuthReady.RemoveAll(this);
		AuthMgr->OnProfileChanged.RemoveAll(this);
		AuthMgr->OnAccountStateChanged.RemoveAll(this);
	}
	if (UCloudSaveSubsystem* CloudSave = GetCloudSaveMgr())
	{
		CloudSave->OnBackupStatusChanged.RemoveAll(this);
	}

	AMainMapPlayerController* PC = Cast<AMainMapPlayerController>(GetWorld()->GetFirstPlayerController());
	if (PC && PC->GetCurrentInputMode() == EInputMode::UI)
	{
		PC->GoToNormalMode();
	}

	Super::NativeOnDeactivated();
}

void USettingsPanelWidget::InitTabs()
{
	TabGroup = NewObject<UCommonButtonGroupBase>(this);
	TabGroup->SetSelectionRequired(true);

	UIconWithButtonWidget* Tabs[3] = { SoundTab, GraphicsTab, AccountTab };
	for (UIconWithButtonWidget* Tab : Tabs)
	{
		if (Tab)
		{
			TabGroup->AddWidget(Tab);
			Tab->SetIsSelectable(true);
		}
	}
	TabGroup->OnSelectedButtonBaseChanged.AddDynamic(this, &USettingsPanelWidget::HandleTabChanged);
	TabGroup->SelectButtonAtIndex(0);
	ApplyRailInks(0);
	if (ContentSwitcher)
	{
		ContentSwitcher->SetActiveWidgetIndex(0);
	}
}

void USettingsPanelWidget::ApplyRailInks(int32 SelectedIndex)
{
	UIconWithButtonWidget* Tabs[3] = { SoundTab, GraphicsTab, AccountTab };
	for (int32 Index = 0; Index < 3; ++Index)
	{
		if (Tabs[Index]) Tabs[Index]->SetTextColor(FSlateColor(Index == SelectedIndex ? RailInkSelected : RailInkNormal));
	}
}

void USettingsPanelWidget::HandleTabChanged(UCommonButtonBase* SelectedButton, int32 ButtonIndex)
{
	ApplyRailInks(ButtonIndex);
	if (ContentSwitcher)
	{
		ContentSwitcher->SetActiveWidgetIndex(ButtonIndex);
	}
	if (ButtonIndex == 2)
	{
		RefreshAccountTab();
	}
}

void USettingsPanelWidget::RefreshSoundTab()
{
	USoundManagerSubsystem* SoundMgr = GetSoundMgr();
	if (!SoundMgr)
	{
		return;
	}
	const FGameAudioSettings Audio = SoundMgr->GetAudioSettings();
	if (MasterRow) MasterRow->ConfigureSlider(FText::FromString(TEXT("전체")), Audio.MasterVolume, Audio.bMuted);
	if (MusicRow)  MusicRow->ConfigureSlider(FText::FromString(TEXT("배경음악")), Audio.MusicVolume, Audio.bMusicMuted);
	if (SFXRow)    SFXRow->ConfigureSlider(FText::FromString(TEXT("효과음")), Audio.SFXVolume, Audio.bSFXMuted);
	if (UIRow)     UIRow->ConfigureSlider(FText::FromString(TEXT("버튼 소리")), Audio.UIVolume, Audio.bUIMuted);
	ApplyMasterDim();
}

void USettingsPanelWidget::HandleVolumeRowChanged(float NewValue01, ESoundCategory Category)
{
	if (bRefreshing)
	{
		return;
	}
	if (USoundManagerSubsystem* SoundMgr = GetSoundMgr())
	{
		if (Category == ESoundCategory::Master)
		{
			SoundMgr->SetMasterVolume(NewValue01);
		}
		else
		{
			SoundMgr->SetCategoryVolume(Category, NewValue01);
		}
		bAudioDirty = true;
	}
}

void USettingsPanelWidget::HandleMuteRowToggled(bool bNewMuted, ESoundCategory Category)
{
	if (bRefreshing)
	{
		return;
	}
	if (USoundManagerSubsystem* SoundMgr = GetSoundMgr())
	{
		if (Category == ESoundCategory::Master)
		{
			SoundMgr->SetMuted(bNewMuted);
			ApplyMasterDim();
		}
		else
		{
			SoundMgr->SetCategoryMuted(Category, bNewMuted);
		}
		bAudioDirty = true;
	}
}

void USettingsPanelWidget::HandleSliderReleased()
{
	// 효과음 볼륨을 조절하면서 바로 들어보는 체감 피드백
	if (USoundManagerSubsystem* SoundMgr = GetSoundMgr())
	{
		SoundMgr->PlayUISound(FGameplayTag::RequestGameplayTag(FName(TEXT("UI.Sound.Button.Click")), false));
	}
}

void USettingsPanelWidget::ApplyMasterDim()
{
	USoundManagerSubsystem* SoundMgr = GetSoundMgr();
	const bool bAllMuted = SoundMgr && SoundMgr->GetAudioSettings().bMuted;
	const float DimAlpha = bAllMuted ? 0.45f : 1.0f;
	if (MusicRow) MusicRow->SetRenderOpacity(DimAlpha);
	if (SFXRow) SFXRow->SetRenderOpacity(DimAlpha);
	if (UIRow) UIRow->SetRenderOpacity(DimAlpha);
}

void USettingsPanelWidget::RefreshGraphicsTab()
{
	USettingsManagerSubsystem* SettingsMgr = GetSettingsMgr();
	if (!SettingsMgr)
	{
		return;
	}

	if (QualityRow)
	{
		QualityRow->ConfigureSegments(FText::FromString(TEXT("그래픽 품질")), FText::FromString(TEXT("품질을 낮추면 배터리 사용량이 줄어듭니다")),
			{ FText::FromString(TEXT("낮음")), FText::FromString(TEXT("중간")), FText::FromString(TEXT("높음")) },
			static_cast<int32>(SettingsMgr->GetQualityPreset()));
	}
	if (FpsRow)
	{
		const TArray<int32> Rates = SettingsMgr->GetSupportedFrameRates();
		TArray<FText> RateLabels;
		for (const int32 Rate : Rates)
		{
			RateLabels.Add(FText::AsNumber(Rate));
		}
		FpsRow->ConfigureSegments(FText::FromString(TEXT("최대 FPS")),
			FText::FromString(Rates.Contains(120) ? TEXT("120 FPS는 고주사율 기기에서만 적용됩니다") : TEXT("낮추면 배터리 사용량이 줄어듭니다")),
			RateLabels, Rates.IndexOfByKey(SettingsMgr->GetEffectiveFrameRate()));
	}
	if (ReduceMotionRow)
	{
		ReduceMotionRow->ConfigureToggle(FText::FromString(TEXT("연출 줄이기")), FText::FromString(TEXT("화면 흔들림과 움직임 연출을 줄입니다")),
			SettingsMgr->IsReduceMotionEnabled());
	}
	if (HandOpenBoxRow)
	{
		HandOpenBoxRow->ConfigureToggle(FText::FromString(TEXT("상자 직접 열기")),
			FText::FromString(TEXT("테이프를 따라 그어 상자를 엽니다")), SettingsMgr->IsHandOpenBox());
	}
}

void USettingsPanelWidget::HandleQualityChanged(int32 Index)
{
	if (bRefreshing)
	{
		return;
	}
	if (USettingsManagerSubsystem* Mgr = GetSettingsMgr())
	{
		Mgr->SetQualityPreset(static_cast<EGraphicsQualityPreset>(Index));
		bSettingsDirty = true;
	}
}

void USettingsPanelWidget::HandleFpsChanged(int32 Index)
{
	if (bRefreshing)
	{
		return;
	}
	if (USettingsManagerSubsystem* Mgr = GetSettingsMgr())
	{
		const TArray<int32> Rates = Mgr->GetSupportedFrameRates();
		if (Rates.IsValidIndex(Index))
		{
			Mgr->SetFrameRateLimit(Rates[Index]);
			bSettingsDirty = true;
		}
	}
}

void USettingsPanelWidget::HandleReduceMotionToggled(bool bOn)
{
	if (bRefreshing)
	{
		return;
	}
	if (USettingsManagerSubsystem* Mgr = GetSettingsMgr())
	{
		Mgr->SetReduceMotion(bOn);
		bSettingsDirty = true;
	}
}

void USettingsPanelWidget::HandleHandOpenBoxToggled(bool bOn)
{
	if (bRefreshing)
	{
		return;
	}
	if (USettingsManagerSubsystem* SettingsMgr = GetSettingsMgr())
	{
		SettingsMgr->SetHandOpenBox(bOn);
		bSettingsDirty = true;
	}
}

void USettingsPanelWidget::RefreshAccountTab()
{
	ApplyAccountTabState(GatherAccountTabState());
}

FAccountTabState USettingsPanelWidget::GatherAccountTabState() const
{
	FAccountTabState State;
	State.NowUnix = FDateTime::UtcNow().ToUnixTimestamp();
	State.UtcOffset = FAccountUIRules::LocalUtcOffset();
	if (const UFirebaseAuthSubsystem* AuthMgr = GetAuthMgr())
	{
		State.Connection = AuthMgr->GetConnectionState();
		// 계정 종류는 세션 응답의 provider(서버 저장값)를 따른다
		State.Kind = AuthMgr->GetAccountKind();
		State.DisplayName = AuthMgr->GetDisplayName();
		State.bGoogleSupported = AuthMgr->IsGoogleSignInSupported();
		State.bBanned = AuthMgr->IsAccountBanned();
		State.bAccountBusy = AuthMgr->IsSwitchInProgress() || AuthMgr->IsAccountDeletionInProgress();
		State.bCanDeleteAccount = AuthMgr->CanRequestAccountDeletion();
	}
	if (const UCloudSaveSubsystem* CloudSave = GetCloudSaveMgr())
	{
		State.Backup = CloudSave->GetBackupStatus();
	}
	return State;
}

void USettingsPanelWidget::ApplyAccountTabState(const FAccountTabState& State)
{
	AccountState = State;

	const FAccountChipView Chip = FAccountUIRules::ResolveChip(State.Connection, State.Kind);
	if (StatusChipText)
	{
		StatusChipText->SetText(Chip.Label);
	}
	if (StatusDot)
	{
		StatusDot->SetColorAndOpacity(ToneColor(Chip.Tone));
	}
	if (NickNameText)
	{
		NickNameText->SetText(FAccountUIRules::ResolveProfileName(State.Connection, State.DisplayName));
	}
	if (AccountNoteText)
	{
		AccountNoteText->SetText(FAccountUIRules::ResolveProfileNote(State.Connection, State.Kind));
	}

	// 사용자가 고치는 중인 글자(포커스 중이거나 마지막으로 넣은 이름과 다름)는 덮지 않는다
	if (NickInput)
	{
		const FString Wanted = State.Connection == EAuthConnectionState::Ready ? State.DisplayName : FString();
		const FString Typed = NickInput->GetText().ToString();
		const bool bUntouched = Typed.IsEmpty() || Typed == LastAppliedNickname;
		if (bUntouched && !NickInput->HasKeyboardFocus() && Typed != Wanted)
		{
			LastAppliedNickname = Wanted;
			NickInput->SetText(FText::FromString(Wanted));
		}
		else if (bUntouched)
		{
			LastAppliedNickname = Wanted;
		}
	}
	RefreshNicknameHint();

	const FGoogleRowView Google = FAccountUIRules::ResolveGoogleRow(State);
	if (GoogleLinkRow)
	{
		// 차단된 계정도 보인다 ― 다른 계정으로 전환하는 것이 차단 잠금을 푸는 유일한 길이다
		GoogleLinkRow->SetVisibility(Google.Mode == EGoogleRowMode::Hidden ? ESlateVisibility::Collapsed : ESlateVisibility::SelfHitTestInvisible);
	}
	if (GoogleLinkTitleText)
	{
		GoogleLinkTitleText->SetText(Google.Title);
	}
	if (GoogleLinkCaptionText)
	{
		GoogleLinkCaptionText->SetText(Google.Caption);
	}
	if (GoogleLinkBtn)
	{
		GoogleLinkBtn->SetButtonText(Google.Action);
		GoogleLinkBtn->SetIsEnabled(Google.bEnabled && !bGoogleRequestInFlight);
	}

	const FBackupRowView Backup = FAccountUIRules::ResolveBackupRow(State);
	if (CloudBackupRow)
	{
		CloudBackupRow->SetVisibility(Backup.bVisible ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	}
	if (CloudBackupStatusText)
	{
		CloudBackupStatusText->SetText(Backup.Status);
		CloudBackupStatusText->SetColorAndOpacity(Backup.bAlert ? FSlateColor(AccountAlertInk) : BackupStatusInk);
	}
	if (CloudBackupBtn)
	{
		CloudBackupBtn->SetVisibility(Backup.Action == EBackupRowAction::None ? ESlateVisibility::Collapsed : ESlateVisibility::Visible);
		CloudBackupBtn->SetButtonText(Backup.ActionLabel);
		CloudBackupBtn->SetIsEnabled(Backup.bActionEnabled);
	}

	if (AccountDeleteCard)
	{
		AccountDeleteCard->SetVisibility(FAccountUIRules::ShowsAccountDelete(State) ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	}
	if (AccountDeleteBtn)
	{
		AccountDeleteBtn->SetIsEnabled(State.bCanDeleteAccount && !AccountDeleteModal.IsValid());
	}

	InjectManageCardHeight();
}

void USettingsPanelWidget::RefreshNicknameHint()
{
	if (!NickInput)
	{
		return;
	}
	const FNicknameInputView View = FAccountUIRules::ResolveNicknameInput(NickInput->GetText().ToString(), AccountState.DisplayName,
		FAccountUIRules::CanEditNickname(AccountState), bNickRequestInFlight);
	NickInput->SetIsEnabled(View.bEditable);
	if (NickChangeBtn)
	{
		NickChangeBtn->SetIsEnabled(View.bCanSubmit);
	}
	if (NickHintText)
	{
		NickHintText->SetText(View.Hint);
		NickHintText->SetColorAndOpacity(View.bHintIsError ? FSlateColor(AccountErrorInk) : NickHintInk);
	}
	if (NickCountText)
	{
		NickCountText->SetText(View.Count);
	}
}

void USettingsPanelWidget::InjectManageCardHeight()
{
	UMaterialInstanceDynamic* CardMaterial = AccountManageCard ? AccountManageCard->GetDynamicMaterial() : nullptr;
	if (!CardMaterial)
	{
		return;
	}
	// 행 높이가 서로 달라(닉네임 행은 안내 한 줄만큼 높다) 보이는 행 수가 아니라 실제 카드 높이로 비율을 낸다
	AccountManageCard->ForceLayoutPrepass();
	const float CardHeight = AccountManageCard->GetDesiredSize().Y;
	if (CardHeight < 1.f)
	{
		// 아직 한 번도 그려지지 않았다 ― 탭 전환·상태 갱신이 다시 넣는다
		return;
	}
	CardMaterial->SetScalarParameterValue(TEXT("CornerRadius"), 56.0f / CardHeight);
	CardMaterial->SetScalarParameterValue(TEXT("OuterThickness"), 8.0f / CardHeight);
	CardMaterial->SetScalarParameterValue(TEXT("LipHeight"), 10.0f / CardHeight);
	CardMaterial->SetScalarParameterValue(TEXT("BandHeightFrac"), 6.0f / CardHeight);
}

FLinearColor USettingsPanelWidget::ToneColor(EAccountChipTone Tone) const
{
	switch (Tone)
	{
	case EAccountChipTone::Busy:    return ChipToneBusy;
	case EAccountChipTone::Guest:   return ChipToneGuest;
	case EAccountChipTone::Google:  return ChipToneGoogle;
	case EAccountChipTone::Warning: return ChipToneWarning;
	case EAccountChipTone::Danger:  return ChipToneDanger;
	case EAccountChipTone::Neutral:
	default:                        return ChipToneNeutral;
	}
}

void USettingsPanelWidget::HandleAuthReady(bool bReady)
{
	RefreshAccountTab();
}

void USettingsPanelWidget::HandleAccountChanged()
{
	RefreshAccountTab();
}

void USettingsPanelWidget::HandleNickTextChanged(const FText& Text)
{
	RefreshNicknameHint();
}

void USettingsPanelWidget::HandleNickTextCommitted(const FText& Text, ETextCommit::Type CommitMethod)
{
	if (CommitMethod == ETextCommit::OnEnter)
	{
		HandleNickChangeClicked();
	}
}

void USettingsPanelWidget::HandleNickChangeClicked()
{
	UFirebaseAuthSubsystem* AuthMgr = GetAuthMgr();
	if (!AuthMgr || !NickInput || bNickRequestInFlight)
	{
		return;
	}
	// 규칙(길이·문자·예약어)은 인증 매니저도 서버와 같은 규칙으로 다시 본다 ― 여기서는 보낼 수 있는 상태인지만 본다
	const FString NewName = NickInput->GetText().ToString();
	const FNicknameInputView View = FAccountUIRules::ResolveNicknameInput(NewName, AccountState.DisplayName,
		FAccountUIRules::CanEditNickname(AccountState), false);
	if (!View.bCanSubmit)
	{
		return;
	}
	bNickRequestInFlight = true;
	RefreshNicknameHint();
	TWeakObjectPtr<USettingsPanelWidget> WeakThis(this);
	AuthMgr->RequestDisplayNameChange(NewName, [WeakThis](const FDisplayNameChangeResult& Result)
	{
		USettingsPanelWidget* Panel = WeakThis.Get();
		if (!Panel)
		{
			return;
		}
		Panel->bNickRequestInFlight = false;
		if (UUIManagerSubsystem* ResultUIMgr = Panel->GetUIMgr())
		{
			if (Result.bOk && !Result.bUnchanged)
			{
				ResultUIMgr->ShowNotification(NSLOCTEXT("AccountUI", "ToastNickChanged", "닉네임을 변경했습니다"), 3.0f, ENotificationType::Success);
			}
			else if (!Result.bOk && Result.Reject != EDisplayNameReject::None)
			{
				ResultUIMgr->ShowNotification(FAuthRules::DisplayNameRejectText(Result.Reject), 3.0f, ENotificationType::Failed);
			}
			else if (!Result.bOk)
			{
				// NAME_TAKEN 등 서버 코드 문구는 DT_CloudErrorText 가 정한다
				ResultUIMgr->NotifyCloudOpFailureWithText(Result.Code.IsEmpty() ? CloudErr::Internal : FName(*Result.Code), FText::GetEmpty());
			}
		}
		if (Result.bOk && Panel->NickInput)
		{
			// 서버가 정리한 이름(앞뒤 공백·연속 공백)으로 입력칸을 맞춘다
			const FString Applied = Result.AppliedName.IsEmpty() ? Panel->NickInput->GetText().ToString() : Result.AppliedName;
			Panel->LastAppliedNickname = Applied;
			Panel->NickInput->SetText(FText::FromString(Applied));
		}
		Panel->RefreshAccountTab();
	});
}

void USettingsPanelWidget::HandleGoogleLinkClicked()
{
	// 연결/불러오기·전환·다시 로그인은 인증 매니저가 진행한다 ― 전환 확인·다시 시작 창도 그쪽이 띄운다
	UFirebaseAuthSubsystem* AuthMgr = GetAuthMgr();
	if (!AuthMgr || bGoogleRequestInFlight)
	{
		return;
	}
	bGoogleRequestInFlight = true;
	if (GoogleLinkBtn) GoogleLinkBtn->SetIsEnabled(false);
	TWeakObjectPtr<USettingsPanelWidget> WeakThis(this);
	AuthMgr->LinkOrSwitchGoogle([WeakThis](EGoogleLinkOutcome Outcome)
	{
		USettingsPanelWidget* Panel = WeakThis.Get();
		if (!Panel)
		{
			return;
		}
		Panel->bGoogleRequestInFlight = false;
		bool bError = false;
		const FText Toast = FAccountUIRules::GoogleLinkToast(Outcome, bError);
		if (UUIManagerSubsystem* ResultUIMgr = Panel->GetUIMgr(); ResultUIMgr && !Toast.IsEmpty())
		{
			ResultUIMgr->ShowNotification(Toast, 3.0f, bError ? ENotificationType::Failed : ENotificationType::Success);
		}
		Panel->RefreshAccountTab();
	});
}

void USettingsPanelWidget::HandleBackupClicked()
{
	UCloudSaveSubsystem* CloudSave = GetCloudSaveMgr();
	if (!CloudSave)
	{
		return;
	}
	const FBackupRowView View = FAccountUIRules::ResolveBackupRow(AccountState);
	if (View.Action == EBackupRowAction::ReviewConflict)
	{
		// 「불러오기 / 이 기기 진행 유지」 창은 인증 매니저가 계정 안내 창으로 다시 띄운다
		CloudSave->ReofferConflict();
	}
	else if (View.Action == EBackupRowAction::UploadNow && !CloudSave->RequestUploadNow(TEXT("now")))
	{
		if (UUIManagerSubsystem* UIMgr = GetUIMgr())
		{
			UIMgr->ShowNotification(NSLOCTEXT("AccountUI", "ToastBackupUnavailable", "지금은 백업할 수 없습니다"), 3.0f, ENotificationType::Warning);
		}
	}
	RefreshAccountTab();
}

void USettingsPanelWidget::HandleResetClicked()
{
	if (UUIManagerSubsystem* UIMgr = GetUIMgr())
	{
		UIMgr->ShowConfirmDialog(FText::FromString(TEXT("데이터 초기화")),
			FText::FromString(TEXT("모든 진행 상황이 삭제되며 되돌릴 수 없습니다. 초기화할까요?")),
			FSimpleDelegate::CreateUObject(this, &USettingsPanelWidget::HandleResetConfirmed),
			FSimpleDelegate(), EConfirmDialogIcon::Warning);
	}
}

void USettingsPanelWidget::HandleResetConfirmed()
{
	// 순서 중요: 저장 억제 → 삭제 → 종료 안내. 억제 없이는 캐시 재저장이 슬롯을 부활시킴.
	if (USaveLoadManager* SaveMgr = GetGameInstance()->GetSubsystem<USaveLoadManager>())
	{
		SaveMgr->SuppressSaving();
		SaveMgr->WipeAllSaveData();
	}

	if (UUIManagerSubsystem* UIMgr = GetUIMgr())
	{
		UIMgr->ShowAlertDialog(FText::FromString(TEXT("초기화 완료")),
			FText::FromString(TEXT("게임을 종료합니다. 다시 실행하면 처음부터 시작됩니다")),
			FSimpleDelegate::CreateUObject(this, &USettingsPanelWidget::HandleQuitConfirmed), EConfirmDialogIcon::Info);
	}
	else
	{
		HandleQuitConfirmed();
	}
}

void USettingsPanelWidget::HandleQuitConfirmed()
{
	UKismetSystemLibrary::QuitGame(this, GetOwningPlayer(), EQuitPreference::Quit, false);
}

void USettingsPanelWidget::HandleCouponClicked()
{
	if (const UCouponRedeemPanelWidget* Existing = CouponPopup.Get(); Existing && Existing->IsInViewport())
	{
		return;
	}
	UTableManagerSubsystem* TableMgr = GetGameInstance()->GetSubsystem<UTableManagerSubsystem>();
	const TSubclassOf<UUserWidget> PopupClass = TableMgr ? TableMgr->GetWidgetClass(EWidgetType::CouponRedeemPanel) : nullptr;
	if (!PopupClass || !PopupClass->IsChildOf(UCouponRedeemPanelWidget::StaticClass()))
	{
		UE_LOG(LogTemp, Warning, TEXT("[Settings] CouponRedeemPanel 위젯 클래스 없음 — DT_WidgetClass 확인"));
		return;
	}
	// 설정창을 프롬프트 스택에 남겨 둔 채 그 위에 띄운다 ― 같은 스택에 넣으면 설정창이 화면에서 빠진다
	UCouponRedeemPanelWidget* Popup = CreateWidget<UCouponRedeemPanelWidget>(GetOwningPlayer(), PopupClass);
	if (!Popup)
	{
		return;
	}
	Popup->AddToViewport(UCouponRedeemPanelWidget::ViewportZOrder);
	Popup->PlayOverlayAppear();
	CouponPopup = Popup;
}

void USettingsPanelWidget::CloseCouponPopup()
{
	if (UCouponRedeemPanelWidget* Popup = CouponPopup.Get())
	{
		Popup->ClosePanel();
	}
	CouponPopup.Reset();
}

void USettingsPanelWidget::HandleAccountDeleteClicked()
{
	if (const UAccountNoticeModalWidget* Existing = AccountDeleteModal.Get(); Existing && Existing->IsInViewport())
	{
		return;
	}
	const UFirebaseAuthSubsystem* AuthMgr = GetAuthMgr();
	if (!AuthMgr || !AuthMgr->CanRequestAccountDeletion())
	{
		RefreshAccountTab();
		return;
	}
	UTableManagerSubsystem* TableMgr = GetGameInstance()->GetSubsystem<UTableManagerSubsystem>();
	const TSubclassOf<UUserWidget> ModalClass = TableMgr ? TableMgr->GetWidgetClass(EWidgetType::AccountNoticeModal) : nullptr;
	if (!ModalClass || !ModalClass->IsChildOf(UAccountNoticeModalWidget::StaticClass()))
	{
		UE_LOG(LogTemp, Warning, TEXT("[Settings] AccountNoticeModal 위젯 클래스 없음 — DT_WidgetClass 확인"));
		return;
	}
	// 쿠폰 입력 창과 같은 방식 ― 설정창을 프롬프트 스택에 남겨 둔 채 그 위에 띄운다
	UAccountNoticeModalWidget* Modal = CreateWidget<UAccountNoticeModalWidget>(GetOwningPlayer(), ModalClass);
	if (!Modal)
	{
		return;
	}
	Modal->AddToViewport(UAccountNoticeModalWidget::LocalZOrder);
	AccountDeleteModal = Modal;
	ShowAccountDeleteStep(1);
	RefreshAccountTab();
}

void USettingsPanelWidget::ShowAccountDeleteStep(int32 Step)
{
	UAccountNoticeModalWidget* Modal = AccountDeleteModal.Get();
	if (!Modal)
	{
		return;
	}
	TWeakObjectPtr<USettingsPanelWidget> WeakThis(this);
	Modal->ShowContent(FAccountUIRules::BuildDeletionConfirm(Step),
		[WeakThis, Step]()
		{
			if (USettingsPanelWidget* Panel = WeakThis.Get())
			{
				if (Step <= 1)
				{
					Panel->ShowAccountDeleteStep(2);
				}
				else
				{
					Panel->ConfirmAccountDeletion();
				}
			}
		},
		[WeakThis]()
		{
			if (USettingsPanelWidget* Panel = WeakThis.Get())
			{
				Panel->CloseAccountDeleteConfirm();
				Panel->RefreshAccountTab();
			}
		});
}

void USettingsPanelWidget::ConfirmAccountDeletion()
{
	CloseAccountDeleteConfirm();
	UFirebaseAuthSubsystem* AuthMgr = GetAuthMgr();
	if (!AuthMgr || !AuthMgr->CanRequestAccountDeletion())
	{
		if (UUIManagerSubsystem* UIMgr = GetUIMgr())
		{
			UIMgr->ShowNotification(NSLOCTEXT("AccountUI", "ToastDeleteUnavailable", "지금은 계정을 삭제할 수 없습니다"), 3.0f, ENotificationType::Failed);
		}
		RefreshAccountTab();
		return;
	}
	// 진행·실패·다시 시작 안내는 인증 매니저가 계정 안내 창으로 띄운다 ― 여기서는 탭만 다시 그린다
	TWeakObjectPtr<USettingsPanelWidget> WeakThis(this);
	AuthMgr->RequestAccountDeletion([WeakThis](EAccountDeleteOutcome Outcome, const FString& Code)
	{
		if (USettingsPanelWidget* Panel = WeakThis.Get())
		{
			Panel->RefreshAccountTab();
		}
	});
	RefreshAccountTab();
}

void USettingsPanelWidget::CloseAccountDeleteConfirm()
{
	if (UAccountNoticeModalWidget* Modal = AccountDeleteModal.Get())
	{
		Modal->ClosePanel();
	}
	AccountDeleteModal.Reset();
}

void USettingsPanelWidget::ApplyAccountTabStateForTest(const FAccountTabState& State)
{
	ApplyAccountTabState(State);
}

void USettingsPanelWidget::SelectTabForTest(int32 TabIndex)
{
	// 내용 전환(CommonAnimatedSwitcher)은 앱 시계로 도는 곡선이라, 한 호출 안에서 그리는 캡처 하네스에서는 끝나지 않는다 ―
	// 레일 선택만 바뀌고 내용은 이전 탭에 머문다. 시험 경로에서는 즉시 바꾼다(실제 탭 터치는 그대로 애니를 쓴다)
	if (UCommonAnimatedSwitcher* AnimatedSwitcher = Cast<UCommonAnimatedSwitcher>(ContentSwitcher))
	{
		AnimatedSwitcher->SetDisableTransitionAnimation(true);
	}
	if (TabGroup)
	{
		TabGroup->SelectButtonAtIndex(TabIndex, /*bAllowSound*/ false);
	}
	ApplyRailInks(TabIndex);
	if (ContentSwitcher)
	{
		ContentSwitcher->SetActiveWidgetIndex(TabIndex);
	}
}

void USettingsPanelWidget::ClosePanel()
{
	CloseWithAnimation();
}

void USettingsPanelWidget::OnBackgroundClicked()
{
	ClosePanel();
}

void USettingsPanelWidget::OnCloseClicked()
{
	ClosePanel();
}

USoundManagerSubsystem* USettingsPanelWidget::GetSoundMgr() const
{
	return GetGameInstance()->GetSubsystem<USoundManagerSubsystem>();
}

USettingsManagerSubsystem* USettingsPanelWidget::GetSettingsMgr() const
{
	return GetGameInstance()->GetSubsystem<USettingsManagerSubsystem>();
}

UCloudSaveSubsystem* USettingsPanelWidget::GetCloudSaveMgr() const
{
	return GetGameInstance()->GetSubsystem<UCloudSaveSubsystem>();
}

UFirebaseAuthSubsystem* USettingsPanelWidget::GetAuthMgr() const
{
	return GetGameInstance()->GetSubsystem<UFirebaseAuthSubsystem>();
}

UUIManagerSubsystem* USettingsPanelWidget::GetUIMgr() const
{
	return GetGameInstance()->GetSubsystem<UUIManagerSubsystem>();
}
