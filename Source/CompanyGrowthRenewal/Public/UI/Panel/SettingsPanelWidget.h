// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "UI/AnimatedActivatableWidget.h"
#include "UI/AccountUIRules.h"
#include "Enum/SoundCategory.h"
#include "SettingsPanelWidget.generated.h"

class UAccountNoticeModalWidget;
class UButton;
class UBorder;
class UButtonWidget;
class UCloseButtonWidget;
class UCloudSaveSubsystem;
class UCommonButtonGroupBase;
class UCommonButtonBase;
class UCouponRedeemPanelWidget;
class UEditableTextBox;
class UIconWithButtonWidget;
class UImage;
class UModalFrameWidget;
class USettingSegmentRowWidget;
class USettingSliderRowWidget;
class USettingToggleRowWidget;
class UTextBlock;
class UWidget;
class UWidgetSwitcher;

/**
 * 설정창 — 사운드/그래픽/계정 3탭 중앙 모달 (좌측 세로 탭 레일).
 * 값 변경은 즉시 적용, 디스크 저장은 닫힐 때 dirty 기준 1회.
 * 계정 탭 = 계정 칩 · 닉네임(서버와 같은 사전 검사) · Google 연결/전환 · 클라우드 백업 · 쿠폰 · 데이터 초기화 · 계정 삭제(2단 확인).
 * 계정 탭의 문구·표시 여부는 FAccountUIRules 가 정하고 이 창은 옮기기만 한다.
 * SOT: docs/05_UI/mockups/settings_redesign/CODEX_HANDOFF.md · specs/2026-11-09-firebase-backend-migration-phase3-design.md §3.4·§4·§6·§7
 */
UCLASS()
class COMPANYGROWTHRENEWAL_API USettingsPanelWidget : public UAnimatedActivatableWidget
{
	GENERATED_BODY()

public:
	/** 시험·캡처 전용 ― 매니저 대신 계정 탭 상태를 넣는다(탭을 먼저 고른 뒤 부를 것: 탭 전환이 실제 상태로 다시 그린다) */
	void ApplyAccountTabStateForTest(const FAccountTabState& State);
	void SelectTabForTest(int32 TabIndex);

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeOnActivated() override;
	virtual void NativeOnDeactivated() override;

	// ===== 공통 크롬 =====
	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	UButton* BackgroundBtn;

	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	UModalFrameWidget* ModalFrame;

	UPROPERTY(meta = (BindWidget))
	UTextBlock* VersionText;

	// ===== 탭 레일 =====
	UPROPERTY(meta = (BindWidget))
	UIconWithButtonWidget* SoundTab;

	UPROPERTY(meta = (BindWidget))
	UIconWithButtonWidget* GraphicsTab;

	UPROPERTY(meta = (BindWidget))
	UIconWithButtonWidget* AccountTab;

	// 레일 탭 글자색 — 선택 면은 공용 PanelRail 스타일(왼쪽 하늘빛이 본문으로 사라지는 면)이 그리고, 글자색은 패널이 칠한다.
	// 버튼의 TextColor 가 스타일 글자색을 덮어서 탭이 바뀔 때마다 싣는다(본사 운영 창 레일과 같은 값)
	UPROPERTY(EditDefaultsOnly, Category = "Settings|Rail")
	FLinearColor RailInkSelected = FLinearColor(FColor(0xDC, 0xEB, 0xFA));

	UPROPERTY(EditDefaultsOnly, Category = "Settings|Rail")
	FLinearColor RailInkNormal = FLinearColor(FColor(0x8C, 0x97, 0xAA));

	UPROPERTY(meta = (BindWidget))
	UWidgetSwitcher* ContentSwitcher;

	// ===== 사운드 탭 (ESoundCategory 1:1) =====
	UPROPERTY(meta = (BindWidget))
	USettingSliderRowWidget* MasterRow;

	UPROPERTY(meta = (BindWidget))
	USettingSliderRowWidget* MusicRow;

	UPROPERTY(meta = (BindWidget))
	USettingSliderRowWidget* SFXRow;

	UPROPERTY(meta = (BindWidget))
	USettingSliderRowWidget* UIRow;

	// ===== 그래픽 탭 =====
	UPROPERTY(meta = (BindWidget))
	USettingSegmentRowWidget* QualityRow;

	UPROPERTY(meta = (BindWidget))
	USettingSegmentRowWidget* FpsRow;

	UPROPERTY(meta = (BindWidget))
	USettingToggleRowWidget* ReduceMotionRow;

	UPROPERTY(meta = (BindWidget))
	USettingToggleRowWidget* HandOpenBoxRow;

	// ===== 계정 탭 =====
	UPROPERTY(meta = (BindWidget))
	UTextBlock* StatusChipText;

	UPROPERTY(meta = (BindWidget))
	UTextBlock* NickNameText;

	UPROPERTY(meta = (BindWidgetOptional))
	UTextBlock* AccountNoteText;

	UPROPERTY(meta = (BindWidgetOptional))
	UImage* StatusDot;

	UPROPERTY(meta = (BindWidget))
	UEditableTextBox* NickInput;

	UPROPERTY(meta = (BindWidget))
	UButtonWidget* NickChangeBtn;

	// 입력칸 아래 한 줄 ― 규칙·사유(빨간 잉크는 보조, 문구가 뜻을 말한다)와 글자 수
	UPROPERTY(meta = (BindWidgetOptional))
	UTextBlock* NickHintText;

	UPROPERTY(meta = (BindWidgetOptional))
	UTextBlock* NickCountText;

	// Google 행 컨테이너 (Border 등 아무 위젯) ― Android Google 로그인이 될 때만 보인다
	UPROPERTY(meta = (BindWidget))
	UWidget* GoogleLinkRow;

	UPROPERTY(meta = (BindWidgetOptional))
	UTextBlock* GoogleLinkTitleText;

	UPROPERTY(meta = (BindWidgetOptional))
	UTextBlock* GoogleLinkCaptionText;

	UPROPERTY(meta = (BindWidget))
	UButtonWidget* GoogleLinkBtn;

	// 클라우드 백업 행 ― Google 계정일 때만
	UPROPERTY(meta = (BindWidgetOptional))
	UWidget* CloudBackupRow;

	UPROPERTY(meta = (BindWidgetOptional))
	UTextBlock* CloudBackupStatusText;

	UPROPERTY(meta = (BindWidgetOptional))
	UButtonWidget* CloudBackupBtn;

	// 계정 관리 카드 ― 행 수가 바뀌면 SDF 판의 모서리·테 비율을 카드 높이로 다시 넣는다
	UPROPERTY(meta = (BindWidgetOptional))
	UBorder* AccountManageCard;

	UPROPERTY(meta = (BindWidget))
	UButtonWidget* ResetBtn;

	// 탭 맨 아래 「계정 삭제」 카드
	UPROPERTY(meta = (BindWidgetOptional))
	UWidget* AccountDeleteCard;

	UPROPERTY(meta = (BindWidgetOptional))
	UButtonWidget* AccountDeleteBtn;

	// 계정 탭 「쿠폰 입력」 행 — 설정창 위에 쿠폰 입력 창을 올린다
	UPROPERTY(meta = (BindWidget))
	UButtonWidget* CouponBtn;

	// 계정 칩 상태 점 ― 뜻은 칩 글자가 말하고 색은 보조다
	UPROPERTY(EditDefaultsOnly, Category = "Settings|Account")
	FLinearColor ChipToneNeutral = FLinearColor(FColor(0x7D, 0x87, 0x97));

	UPROPERTY(EditDefaultsOnly, Category = "Settings|Account")
	FLinearColor ChipToneBusy = FLinearColor(FColor(0xC9, 0xD1, 0xDD));

	UPROPERTY(EditDefaultsOnly, Category = "Settings|Account")
	FLinearColor ChipToneGuest = FLinearColor(FColor(0x4A, 0x9B, 0xE8));

	UPROPERTY(EditDefaultsOnly, Category = "Settings|Account")
	FLinearColor ChipToneGoogle = FLinearColor(FColor(0x5B, 0xC9, 0x7A));

	UPROPERTY(EditDefaultsOnly, Category = "Settings|Account")
	FLinearColor ChipToneWarning = FLinearColor(FColor(0xF2, 0xC9, 0x4C));

	UPROPERTY(EditDefaultsOnly, Category = "Settings|Account")
	FLinearColor ChipToneDanger = FLinearColor(FColor(0xF0, 0x8A, 0x7C));

	// 닉네임 사유·백업 경고 잉크(다크 카드 위). 평상시 잉크는 WBP 저작값을 쓴다
	UPROPERTY(EditDefaultsOnly, Category = "Settings|Account")
	FLinearColor AccountErrorInk = FLinearColor(FColor(0xF0, 0x8A, 0x7C));

	UPROPERTY(EditDefaultsOnly, Category = "Settings|Account")
	FLinearColor AccountAlertInk = FLinearColor(FColor(0xF2, 0xC9, 0x4C));

private:
	// 탭
	void InitTabs();
	void ApplyRailInks(int32 SelectedIndex);
	UFUNCTION()
	void HandleTabChanged(UCommonButtonBase* SelectedButton, int32 ButtonIndex);

	// 사운드
	void RefreshSoundTab();
	void HandleVolumeRowChanged(float NewValue01, ESoundCategory Category);
	void HandleMuteRowToggled(bool bNewMuted, ESoundCategory Category);
	void HandleSliderReleased();
	void ApplyMasterDim();

	// 그래픽
	void RefreshGraphicsTab();
	void HandleQualityChanged(int32 Index);
	void HandleFpsChanged(int32 Index);
	void HandleReduceMotionToggled(bool bOn);
	void HandleHandOpenBoxToggled(bool bOn);

	// 계정
	void RefreshAccountTab();
	FAccountTabState GatherAccountTabState() const;
	void ApplyAccountTabState(const FAccountTabState& State);
	void RefreshNicknameHint();
	void InjectManageCardHeight();
	FLinearColor ToneColor(EAccountChipTone Tone) const;
	void HandleAuthReady(bool bReady);
	void HandleAccountChanged();
	UFUNCTION()
	void HandleNickTextChanged(const FText& Text);
	UFUNCTION()
	void HandleNickTextCommitted(const FText& Text, ETextCommit::Type CommitMethod);
	void HandleNickChangeClicked();
	void HandleGoogleLinkClicked();
	void HandleBackupClicked();
	void HandleResetClicked();
	void HandleResetConfirmed();
	void HandleQuitConfirmed();
	void HandleCouponClicked();
	void CloseCouponPopup();
	void HandleAccountDeleteClicked();
	void ShowAccountDeleteStep(int32 Step);
	void ConfirmAccountDeletion();
	void CloseAccountDeleteConfirm();

	void ClosePanel();
	UFUNCTION()
	void OnBackgroundClicked();
	UFUNCTION()
	void OnCloseClicked();

	class USoundManagerSubsystem* GetSoundMgr() const;
	class USettingsManagerSubsystem* GetSettingsMgr() const;
	class UFirebaseAuthSubsystem* GetAuthMgr() const;
	UCloudSaveSubsystem* GetCloudSaveMgr() const;
	class UUIManagerSubsystem* GetUIMgr() const;

	UPROPERTY()
	UCommonButtonGroupBase* TabGroup = nullptr;

	// 스택 밖 오버레이라 설정창이 닫힐 때 함께 거둔다
	TWeakObjectPtr<UCouponRedeemPanelWidget> CouponPopup;
	TWeakObjectPtr<UAccountNoticeModalWidget> AccountDeleteModal;

	// 계정 탭에 마지막으로 그린 상태 ― 입력칸 사전 검사·버튼 처리기가 다시 읽는다
	FAccountTabState AccountState;
	// 입력칸에 마지막으로 넣은 이름 ― 사용자가 고치는 중인 글자는 상태 갱신이 덮지 않는다
	FString LastAppliedNickname;
	bool bNickRequestInFlight = false;
	bool bGoogleRequestInFlight = false;

	bool bAccountInksCached = false;
	FSlateColor NickHintInk;
	FSlateColor BackupStatusInk;

	bool bAudioDirty = false;
	bool bSettingsDirty = false;
	// Configure 중 델리게이트 역류 방지
	bool bRefreshing = false;
};
