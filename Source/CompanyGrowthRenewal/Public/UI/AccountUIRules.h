// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Data/AuthRules.h"
#include "Data/CloudSaveRules.h"
#include "Manager/CloudSaveSubsystem.h"
#include "Manager/FirebaseAuthSubsystem.h"
#include "UI/Element/Common/ConfirmCancelWidget.h"

/** 계정 칩·상태 점의 색 단계 ― 뜻은 칩 글자가 말하고 색은 보조다(색만으로 상태를 전하지 않는다) */
enum class EAccountChipTone : uint8
{
	Neutral,
	Busy,
	Guest,
	Google,
	Warning,
	Danger,
};

struct COMPANYGROWTHRENEWAL_API FAccountChipView
{
	FText Label;
	EAccountChipTone Tone = EAccountChipTone::Neutral;
};

/** 설정 「계정」 탭 한 장의 입력 ― 위젯은 매니저에서 모아 넣고, 시험·캡처는 직접 만들어 넣는다 */
struct COMPANYGROWTHRENEWAL_API FAccountTabState
{
	EAuthConnectionState Connection = EAuthConnectionState::Local;
	EAuthAccountKind Kind = EAuthAccountKind::None;
	FString DisplayName;
	bool bGoogleSupported = false;
	bool bBanned = false;
	/** 계정 전환·삭제가 진행 중이다 ― 계정을 바꾸는 행동을 모두 막는다 */
	bool bAccountBusy = false;
	bool bCanDeleteAccount = false;
	FCloudBackupStatus Backup;
	int64 NowUnix = 0;
	/** 기기 시간대 ― 백업 시각 표기 */
	FTimespan UtcOffset;
};

struct COMPANYGROWTHRENEWAL_API FNicknameInputView
{
	bool bEditable = false;
	bool bCanSubmit = false;
	FText Hint;
	bool bHintIsError = false;
	/** 「7/20」 */
	FText Count;
};

enum class EGoogleRowMode : uint8
{
	Hidden,
	/** 게스트 → 연결(이미 다른 플레이어면 전환 확인) */
	Link,
	/** Google 계정·차단 계정 → 다른 계정으로 전환 */
	Switch,
	/** 로그인이 만료된 Google 계정 → 같은 계정으로 다시 로그인 */
	Relogin,
};

struct COMPANYGROWTHRENEWAL_API FGoogleRowView
{
	EGoogleRowMode Mode = EGoogleRowMode::Hidden;
	FText Title;
	FText Caption;
	FText Action;
	bool bEnabled = false;
};

enum class EBackupRowAction : uint8
{
	None,
	UploadNow,
	ReviewConflict,
};

struct COMPANYGROWTHRENEWAL_API FBackupRowView
{
	bool bVisible = false;
	FText Status;
	/** 사용자 결정·조치가 필요한 상태(충돌·막힘) ― 잉크만 바꾸고 문구가 뜻을 말한다 */
	bool bAlert = false;
	EBackupRowAction Action = EBackupRowAction::None;
	FText ActionLabel;
	bool bActionEnabled = false;
};

/** 계정 안내 창의 요약 표 한 줄 */
struct COMPANYGROWTHRENEWAL_API FAccountFact
{
	FText Label;
	FText Value;
};

/**
 * 계정 안내 창 한 장 ― 인증 안내(FAuthNoticeView)와 설정의 계정 삭제 확인이 같은 모양을 쓴다.
 * 두 번째 버튼은 둘 중 하나다: 닫기형(CancelButton ― 뒤로가기가 누른다) / 결정형(ChoiceButton ― 뒤로가기가 누르지 않는다).
 */
struct COMPANYGROWTHRENEWAL_API FAccountModalContent
{
	FText Title;
	FText Body;
	EConfirmDialogIcon Icon = EConfirmDialogIcon::None;
	bool bShowConfirm = true;
	bool bShowCancel = false;
	bool bShowChoice = false;
	bool bDangerConfirm = false;
	bool bShowProgress = false;
	/** 비어 있으면 창의 기본 라벨 */
	FText ConfirmLabel;
	FText SecondLabel;
	FText SummaryTitle;
	TArray<FAccountFact> Facts;
	/** 오류 코드처럼 문의 때만 필요한 한 줄 */
	FText Footnote;
};

/**
 * 계정 UI 표시 규칙 (Firebase 3단계 3-F, 자동화 `CGR.AccountUI.Rules.*` · 저작 `CGR.AccountUI.Assets` · 렌더 `CGR.AccountUI.Render`).
 * 상태 → 문구·버튼·표시 여부만 정한다. 매니저를 부르지 않는다 ― 위젯은 결과를 화면에 옮기기만 한다.
 */
struct COMPANYGROWTHRENEWAL_API FAccountUIRules
{
	// ===== 프로필 카드 =====

	static FAccountChipView ResolveChip(EAuthConnectionState State, EAuthAccountKind Kind);
	static FText ResolveProfileName(EAuthConnectionState State, const FString& DisplayName);
	static FText ResolveProfileNote(EAuthConnectionState State, EAuthAccountKind Kind);

	// ===== 닉네임 (설계 §4.1 ― 사전 검사는 FAuthRules 가 서버와 같은 규칙으로 한다) =====

	static bool CanEditNickname(const FAccountTabState& State);
	/** Raw = 입력칸 글자, CurrentName = 지금 이름. 요청이 나가 있는 동안은 입력·제출을 막는다 */
	static FNicknameInputView ResolveNicknameInput(const FString& Raw, const FString& CurrentName, bool bEditable, bool bRequestInFlight);

	// ===== Google · 클라우드 백업 · 계정 삭제 =====

	/** 보임 = Google 로그인 지원 && (준비 || 차단 || 다시 로그인 대기). 모드는 LinkOrSwitchGoogle 의 분기와 같은 순서로 고른다 */
	static FGoogleRowView ResolveGoogleRow(const FAccountTabState& State);
	/** Google 계정이고 백업 대상일 때만 보인다(게스트 안내는 Google 행이 한다) */
	static FBackupRowView ResolveBackupRow(const FAccountTabState& State);
	/** 서버를 쓰지 않는 로컬 모드에는 지울 계정이 없다 */
	static bool ShowsAccountDelete(const FAccountTabState& State);

	// ===== 시각 · 백업 요약 =====

	/** 「오늘 14:05」 · 「어제 09:30」 · 「11월 18일 14:05」 · 「2025년 3월 2일」. Unix <= 0 이면 빈 문구 */
	static FText FormatClockTime(int64 Unix, int64 NowUnix, const FTimespan& UtcOffset);
	/** 본사 레벨 · 시가총액 · 마지막 저장 ― 모르는 값의 줄은 뺀다 */
	static TArray<FAccountFact> DescribeBackupMeta(const FCloudBackupMeta& Meta, int64 NowUnix, const FTimespan& UtcOffset);
	/** 기기 시간대(분 단위로 반올림) */
	static FTimespan LocalUtcOffset();

	// ===== 안내 창 =====

	static FAccountModalContent BuildNoticeContent(const FAuthNoticeView& View, int64 NowUnix, const FTimespan& UtcOffset);
	/** 계정 삭제 2단 확인 ― 1 = 되돌릴 수 없음, 2 = 삭제되는 것 목록(확인 = 실제 요청) */
	static FAccountModalContent BuildDeletionConfirm(int32 Step);

	// ===== 토스트 · 배너 =====

	/** 「Google 계정 연결」 한 번의 결과 안내. 빈 문구 = 안내하지 않는다(취소·진행 중·전환 확인 창이 대신함 등) */
	static FText GoogleLinkToast(EGoogleLinkOutcome Outcome, bool& bOutIsError);
	static bool ShouldShowLinkBanner(bool bAuthOffers, bool bDismissedThisRun, bool bTutorialCompleted);
};
