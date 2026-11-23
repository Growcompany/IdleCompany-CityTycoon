// Fill out your copyright notice in the Description page of Project Settings.

#include "UI/AccountUIRules.h"

#include "Global/GlobalUtilFunctions.h"

namespace AccountUIRulesText
{
	static FAccountChipView MakeChip(const FText& Label, EAccountChipTone Tone)
	{
		FAccountChipView View;
		View.Label = Label;
		View.Tone = Tone;
		return View;
	}

	static FAccountFact MakeFact(const FText& Label, const FText& Value)
	{
		FAccountFact Fact;
		Fact.Label = Label;
		Fact.Value = Value;
		return Fact;
	}

	static FText DefaultNicknameHint()
	{
		return NSLOCTEXT("AccountUI", "NickHintRule", "3~20자 · 한글·영문·숫자·공백·_·-");
	}
}

// ===== 프로필 카드 =====

FAccountChipView FAccountUIRules::ResolveChip(EAuthConnectionState State, EAuthAccountKind Kind)
{
	using namespace AccountUIRulesText;
	switch (State)
	{
	case EAuthConnectionState::Ready:
		return Kind == EAuthAccountKind::Google
			? MakeChip(NSLOCTEXT("AccountUI", "ChipGoogle", "Google"), EAccountChipTone::Google)
			: MakeChip(NSLOCTEXT("AccountUI", "ChipGuest", "게스트"), EAccountChipTone::Guest);
	case EAuthConnectionState::Connecting:
		return MakeChip(NSLOCTEXT("AccountUI", "ChipConnecting", "연결 중"), EAccountChipTone::Busy);
	case EAuthConnectionState::Retrying:
		return MakeChip(NSLOCTEXT("AccountUI", "ChipRetrying", "다시 연결 중"), EAccountChipTone::Warning);
	case EAuthConnectionState::GuestUnavailable:
		return MakeChip(NSLOCTEXT("AccountUI", "ChipGuestUnavailable", "연결 불가"), EAccountChipTone::Warning);
	case EAuthConnectionState::GoogleRelogin:
		return MakeChip(NSLOCTEXT("AccountUI", "ChipRelogin", "다시 로그인 필요"), EAccountChipTone::Warning);
	case EAuthConnectionState::Banned:
		return MakeChip(NSLOCTEXT("AccountUI", "ChipBanned", "이용 제한"), EAccountChipTone::Danger);
	case EAuthConnectionState::RestartPending:
		return MakeChip(NSLOCTEXT("AccountUI", "ChipRestart", "다시 시작 필요"), EAccountChipTone::Warning);
	case EAuthConnectionState::Local:
	default:
		return MakeChip(NSLOCTEXT("AccountUI", "ChipOffline", "오프라인"), EAccountChipTone::Neutral);
	}
}

FText FAccountUIRules::ResolveProfileName(EAuthConnectionState State, const FString& DisplayName)
{
	if (State == EAuthConnectionState::Local || DisplayName.IsEmpty())
	{
		return NSLOCTEXT("AccountUI", "NameNotSignedIn", "접속하지 않음");
	}
	return FText::FromString(DisplayName);
}

FText FAccountUIRules::ResolveProfileNote(EAuthConnectionState State, EAuthAccountKind Kind)
{
	switch (State)
	{
	case EAuthConnectionState::Ready:
		if (Kind == EAuthAccountKind::Google)
		{
			return NSLOCTEXT("AccountUI", "NoteGoogle", "Google 계정에 연결되어 있습니다");
		}
		return Kind == EAuthAccountKind::Guest
			? NSLOCTEXT("AccountUI", "NoteGuest", "게스트로 플레이하고 있습니다")
			: NSLOCTEXT("AccountUI", "NoteReady", "서버에 연결되어 있습니다");
	case EAuthConnectionState::Connecting:
		return NSLOCTEXT("AccountUI", "NoteConnecting", "서버에 연결하고 있습니다");
	case EAuthConnectionState::Retrying:
		return NSLOCTEXT("AccountUI", "NoteRetrying", "서버에 연결하지 못했습니다. 잠시 후 다시 시도합니다");
	case EAuthConnectionState::GuestUnavailable:
		return NSLOCTEXT("AccountUI", "NoteGuestUnavailable", "지금은 새 계정을 만들 수 없습니다");
	case EAuthConnectionState::GoogleRelogin:
		return NSLOCTEXT("AccountUI", "NoteRelogin", "Google 로그인이 만료되었습니다. 다시 로그인해 주세요");
	case EAuthConnectionState::Banned:
		return NSLOCTEXT("AccountUI", "NoteBanned", "이용이 제한된 계정입니다");
	case EAuthConnectionState::RestartPending:
		return NSLOCTEXT("AccountUI", "NoteRestart", "게임을 다시 시작해야 합니다");
	case EAuthConnectionState::Local:
	default:
		return NSLOCTEXT("AccountUI", "NoteLocal", "서버에 연결하면 닉네임을 바꿀 수 있습니다");
	}
}

// ===== 닉네임 =====

bool FAccountUIRules::CanEditNickname(const FAccountTabState& State)
{
	return State.Connection == EAuthConnectionState::Ready && !State.bAccountBusy;
}

FNicknameInputView FAccountUIRules::ResolveNicknameInput(const FString& Raw, const FString& CurrentName, bool bEditable, bool bRequestInFlight)
{
	FNicknameInputView View;
	FString Normalized;
	const EDisplayNameReject Reject = FAuthRules::PrecheckDisplayName(Raw, Normalized);
	const int32 Count = FAuthRules::CountCodepoints(Normalized);
	View.Count = FText::Format(NSLOCTEXT("AccountUI", "NickCount", "{0}/{1}"),
		FText::AsNumber(Count), FText::AsNumber(FAuthRules::DisplayNameMaxCodepoints));
	View.bEditable = bEditable && !bRequestInFlight;

	if (!bEditable)
	{
		View.Hint = NSLOCTEXT("AccountUI", "NickHintLocked", "지금은 바꿀 수 없습니다");
		return View;
	}
	if (bRequestInFlight)
	{
		View.Hint = NSLOCTEXT("AccountUI", "NickHintBusy", "닉네임을 바꾸고 있습니다");
		return View;
	}
	// 짧은 것은 아직 입력하는 중이다 ― 규칙만 보여 주고 빨간 경고는 넘쳤을 때·쓸 수 없는 글자일 때만
	if (Reject == EDisplayNameReject::Length && Count < FAuthRules::DisplayNameMinCodepoints)
	{
		View.Hint = AccountUIRulesText::DefaultNicknameHint();
		return View;
	}
	if (Reject != EDisplayNameReject::None)
	{
		View.Hint = FAuthRules::DisplayNameRejectText(Reject);
		View.bHintIsError = true;
		return View;
	}
	if (Normalized == CurrentName)
	{
		View.Hint = NSLOCTEXT("AccountUI", "NickHintUnchanged", "지금 쓰는 닉네임입니다");
		return View;
	}
	View.Hint = AccountUIRulesText::DefaultNicknameHint();
	View.bCanSubmit = true;
	return View;
}

// ===== Google · 클라우드 백업 · 계정 삭제 =====

FGoogleRowView FAccountUIRules::ResolveGoogleRow(const FAccountTabState& State)
{
	FGoogleRowView View;
	const bool bRelogin = State.Connection == EAuthConnectionState::GoogleRelogin;
	if (!State.bGoogleSupported || !(State.Connection == EAuthConnectionState::Ready || State.bBanned || bRelogin))
	{
		return View;
	}
	View.bEnabled = !State.bAccountBusy;
	if (bRelogin)
	{
		View.Mode = EGoogleRowMode::Relogin;
		View.Title = NSLOCTEXT("AccountUI", "GoogleReloginTitle", "Google 다시 로그인");
		View.Caption = NSLOCTEXT("AccountUI", "GoogleReloginCaption", "로그인이 만료되어 백업이 멈췄습니다");
		View.Action = NSLOCTEXT("AccountUI", "GoogleReloginAction", "로그인");
	}
	else if (State.bBanned || State.Kind == EAuthAccountKind::Google)
	{
		View.Mode = EGoogleRowMode::Switch;
		View.Title = NSLOCTEXT("AccountUI", "GoogleSwitchTitle", "다른 Google 계정으로 전환");
		View.Caption = State.bBanned
			? NSLOCTEXT("AccountUI", "GoogleSwitchCaptionBanned", "다른 Google 계정으로 바꾸면 계속할 수 있습니다")
			: NSLOCTEXT("AccountUI", "GoogleSwitchCaption", "고른 계정의 진행을 불러옵니다");
		View.Action = NSLOCTEXT("AccountUI", "GoogleSwitchAction", "전환");
	}
	else
	{
		View.Mode = EGoogleRowMode::Link;
		View.Title = NSLOCTEXT("AccountUI", "GoogleLinkTitle", "Google 계정 연결 / 불러오기");
		View.Caption = NSLOCTEXT("AccountUI", "GoogleLinkCaption", "연결하면 진행이 Google 계정에 백업됩니다");
		View.Action = NSLOCTEXT("AccountUI", "GoogleLinkAction", "연결");
	}
	return View;
}

FBackupRowView FAccountUIRules::ResolveBackupRow(const FAccountTabState& State)
{
	FBackupRowView View;
	if (State.Kind != EAuthAccountKind::Google || State.Backup.State == ECloudBackupState::NotEligible)
	{
		return View;
	}
	View.bVisible = true;
	const FText UploadNow = NSLOCTEXT("AccountUI", "BackupUploadNow", "지금 백업");
	switch (State.Backup.State)
	{
	case ECloudBackupState::Checking:
		View.Status = NSLOCTEXT("AccountUI", "BackupChecking", "백업 상태를 확인하고 있습니다");
		break;
	case ECloudBackupState::UpToDate:
	{
		const FCloudBackupMeta& Remote = State.Backup.Remote;
		const FText When = FormatClockTime(Remote.UploadedAtUnix > 0 ? Remote.UploadedAtUnix : Remote.SavedAtUnix,
			State.NowUnix, State.UtcOffset);
		View.Status = When.IsEmpty()
			? NSLOCTEXT("AccountUI", "BackupUpToDate", "백업됨")
			: FText::Format(NSLOCTEXT("AccountUI", "BackupUpToDateAt", "백업됨 · {0}"), When);
		View.Action = EBackupRowAction::UploadNow;
		View.ActionLabel = UploadNow;
		View.bActionEnabled = !State.bAccountBusy;
		break;
	}
	case ECloudBackupState::Pending:
		View.Status = State.Backup.LastErrorCode.IsEmpty()
			? NSLOCTEXT("AccountUI", "BackupPending", "새 진행을 곧 백업합니다")
			: NSLOCTEXT("AccountUI", "BackupRetrying", "백업하지 못해 다시 시도합니다");
		View.Action = EBackupRowAction::UploadNow;
		View.ActionLabel = UploadNow;
		View.bActionEnabled = !State.bAccountBusy;
		break;
	case ECloudBackupState::Uploading:
		View.Status = NSLOCTEXT("AccountUI", "BackupUploading", "백업하고 있습니다");
		View.Action = EBackupRowAction::UploadNow;
		View.ActionLabel = UploadNow;
		break;
	case ECloudBackupState::Conflict:
		View.Status = NSLOCTEXT("AccountUI", "BackupConflict", "다른 기기의 진행이 있어 백업을 멈췄습니다");
		View.bAlert = true;
		View.Action = EBackupRowAction::ReviewConflict;
		View.ActionLabel = NSLOCTEXT("AccountUI", "BackupReview", "선택하기");
		View.bActionEnabled = !State.bAccountBusy;
		break;
	case ECloudBackupState::Blocked:
	default:
		View.Status = NSLOCTEXT("AccountUI", "BackupBlocked", "이 기기에서는 백업할 수 없습니다");
		View.bAlert = true;
		break;
	}
	return View;
}

bool FAccountUIRules::ShowsAccountDelete(const FAccountTabState& State)
{
	return State.Connection != EAuthConnectionState::Local;
}

// ===== 시각 · 백업 요약 =====

FText FAccountUIRules::FormatClockTime(int64 Unix, int64 NowUnix, const FTimespan& UtcOffset)
{
	if (Unix <= 0)
	{
		return FText::GetEmpty();
	}
	const FDateTime Local = FDateTime::FromUnixTimestamp(Unix) + UtcOffset;
	const FDateTime LocalNow = FDateTime::FromUnixTimestamp(NowUnix > 0 ? NowUnix : Unix) + UtcOffset;
	const FText Clock = FText::FromString(FString::Printf(TEXT("%02d:%02d"), Local.GetHour(), Local.GetMinute()));
	const FDateTime Day = Local.GetDate();
	const FDateTime Today = LocalNow.GetDate();
	if (Day == Today)
	{
		return FText::Format(NSLOCTEXT("AccountUI", "ClockToday", "오늘 {0}"), Clock);
	}
	if (Day == Today - FTimespan::FromDays(1))
	{
		return FText::Format(NSLOCTEXT("AccountUI", "ClockYesterday", "어제 {0}"), Clock);
	}
	if (Local.GetYear() == LocalNow.GetYear())
	{
		return FText::Format(NSLOCTEXT("AccountUI", "ClockThisYear", "{0}월 {1}일 {2}"),
			FText::AsNumber(Local.GetMonth()), FText::AsNumber(Local.GetDay()), Clock);
	}
	// 연도는 자릿수 구분 기호(2,025)가 붙지 않게 숫자 문자열로 넣는다
	return FText::Format(NSLOCTEXT("AccountUI", "ClockOtherYear", "{0}년 {1}월 {2}일"),
		FText::FromString(FString::FromInt(Local.GetYear())), FText::AsNumber(Local.GetMonth()), FText::AsNumber(Local.GetDay()));
}

TArray<FAccountFact> FAccountUIRules::DescribeBackupMeta(const FCloudBackupMeta& Meta, int64 NowUnix, const FTimespan& UtcOffset)
{
	using namespace AccountUIRulesText;
	TArray<FAccountFact> Facts;
	if (Meta.HqLevel > 0)
	{
		Facts.Add(MakeFact(NSLOCTEXT("AccountUI", "FactHqLevel", "본사 레벨"),
			FText::Format(NSLOCTEXT("AccountUI", "FactHqLevelValue", "Lv.{0}"), FText::AsNumber(Meta.HqLevel))));
	}
	if (Meta.MarketCapStr.IsNumeric())
	{
		const int64 MarketCap = FCString::Atoi64(*Meta.MarketCapStr);
		if (MarketCap > 0)
		{
			Facts.Add(MakeFact(NSLOCTEXT("AccountUI", "FactMarketCap", "시가총액"),
				UGlobalUtilFunctions::AbbreviateNumber(MarketCap, ENumberAbbrevStyle::KoreanUnit)));
		}
	}
	const FText SavedAt = FormatClockTime(Meta.SavedAtUnix, NowUnix, UtcOffset);
	if (!SavedAt.IsEmpty())
	{
		Facts.Add(MakeFact(NSLOCTEXT("AccountUI", "FactSavedAt", "마지막 저장"), SavedAt));
	}
	return Facts;
}

FTimespan FAccountUIRules::LocalUtcOffset()
{
	const FTimespan Raw = FDateTime::Now() - FDateTime::UtcNow();
	return FTimespan::FromMinutes(FMath::RoundToDouble(Raw.GetTotalMinutes()));
}

// ===== 안내 창 =====

FAccountModalContent FAccountUIRules::BuildNoticeContent(const FAuthNoticeView& View, int64 NowUnix, const FTimespan& UtcOffset)
{
	FAccountModalContent Content;
	Content.Title = View.Title;
	Content.Body = View.Body;

	switch (View.Kind)
	{
	case EAuthNoticeKind::SwitchConfirm:
	case EAuthNoticeKind::CloudConflict:
	case EAuthNoticeKind::SwitchFailed:
	case EAuthNoticeKind::GoogleLinkFailed:
	case EAuthNoticeKind::TokenLostNewGuest:
	case EAuthNoticeKind::AccountGoneNewGuest:
	case EAuthNoticeKind::GuestProviderDisabled:
		Content.Icon = EConfirmDialogIcon::Warning;
		break;
	case EAuthNoticeKind::AccountDeletionProgress:
	case EAuthNoticeKind::AccountDeletionFailed:
	case EAuthNoticeKind::AccountDeletionIncomplete:
		Content.Icon = EConfirmDialogIcon::Delete;
		break;
	default:
		Content.Icon = EConfirmDialogIcon::Info;
		break;
	}

	switch (View.Buttons)
	{
	case EAuthNoticeButtons::None:
		Content.bShowConfirm = false;
		Content.bShowProgress = true;
		break;
	case EAuthNoticeButtons::ConfirmCancel:
		Content.ConfirmLabel = View.ConfirmLabel;
		Content.SecondLabel = View.CancelLabel.IsEmpty() ? NSLOCTEXT("AccountUI", "ButtonCancel", "취소") : View.CancelLabel;
		// 「이 기기 진행 유지」는 닫기가 아니라 클라우드 백업을 덮는 결정이다 ― 뒤로가기가 대신 고르지 않게 결정형 버튼에 둔다
		if (View.Kind == EAuthNoticeKind::CloudConflict)
		{
			Content.bShowChoice = true;
		}
		else
		{
			Content.bShowCancel = true;
		}
		break;
	case EAuthNoticeButtons::Ok:
	default:
		Content.ConfirmLabel = View.ConfirmLabel;
		break;
	}
	if (Content.ConfirmLabel.IsEmpty() && Content.bShowConfirm)
	{
		Content.ConfirmLabel = NSLOCTEXT("AccountUI", "ButtonOk", "확인");
	}

	// 지금 진행이 사라지는 전환만 붉은 확인 ― 백업이 남는 전환(GoogleProgressKept)은 되돌릴 수 있다
	Content.bDangerConfirm = View.Kind == EAuthNoticeKind::SwitchConfirm && View.SwitchWarning != EAuthSwitchWarning::GoogleProgressKept;

	const bool bSummaryKind = View.Kind == EAuthNoticeKind::CloudConflict || View.Kind == EAuthNoticeKind::Restart;
	if (bSummaryKind && View.bHasBackupMeta && View.BackupMeta.bExists)
	{
		Content.Facts = DescribeBackupMeta(View.BackupMeta, NowUnix, UtcOffset);
	}
	if (!Content.Facts.IsEmpty())
	{
		// 요약 표가 본사 레벨을 이미 보여 주므로 본문에서는 그 문장을 뺀다
		if (View.Kind == EAuthNoticeKind::CloudConflict)
		{
			Content.SummaryTitle = NSLOCTEXT("AccountUI", "SummaryCloud", "클라우드 진행");
			Content.Body = NSLOCTEXT("AccountUI", "CloudConflictBody",
				"다른 기기에 더 최근 진행이 있습니다. 불러올까요?\n불러오면 이 기기의 지금 진행은 사라집니다.");
		}
		else
		{
			Content.SummaryTitle = NSLOCTEXT("AccountUI", "SummaryIncoming", "불러올 진행");
			if (View.RestartReason == EAuthRestartReason::SwitchStaged)
			{
				Content.Body = NSLOCTEXT("AccountUI", "RestartSwitchStagedBody", "계정을 바꿨습니다. 게임을 다시 시작합니다.");
			}
			else if (View.RestartReason == EAuthRestartReason::CloudRestoreStaged)
			{
				Content.Body = NSLOCTEXT("AccountUI", "RestartRestoreStagedBody", "클라우드에 저장된 진행을 받았습니다.\n게임을 다시 시작합니다.");
			}
		}
	}

	const bool bFailureKind = View.Kind == EAuthNoticeKind::GoogleLinkFailed || View.Kind == EAuthNoticeKind::SwitchFailed
		|| View.Kind == EAuthNoticeKind::AccountDeletionFailed;
	if (bFailureKind && !View.Code.IsEmpty())
	{
		Content.Footnote = FText::Format(NSLOCTEXT("AccountUI", "ErrorCode", "오류 코드 {0}"), FText::FromString(View.Code));
	}
	return Content;
}

FAccountModalContent FAccountUIRules::BuildDeletionConfirm(int32 Step)
{
	using namespace AccountUIRulesText;
	FAccountModalContent Content;
	Content.Title = NSLOCTEXT("AccountUI", "DeleteTitle", "계정 삭제");
	Content.Icon = EConfirmDialogIcon::Delete;
	Content.bShowCancel = true;
	Content.SecondLabel = NSLOCTEXT("AccountUI", "ButtonCancel", "취소");
	if (Step <= 1)
	{
		Content.Body = NSLOCTEXT("AccountUI", "DeleteStep1Body", "계정을 삭제하면 되돌릴 수 없습니다.\n계속할까요?");
		Content.ConfirmLabel = NSLOCTEXT("AccountUI", "DeleteStep1Confirm", "계속");
		return Content;
	}
	Content.Body = NSLOCTEXT("AccountUI", "DeleteStep2Body", "아래 정보가 모두 삭제되고 게임이 종료됩니다.");
	Content.ConfirmLabel = NSLOCTEXT("AccountUI", "DeleteStep2Confirm", "삭제");
	Content.bDangerConfirm = true;
	Content.SummaryTitle = NSLOCTEXT("AccountUI", "DeleteSummaryTitle", "삭제되는 정보");
	Content.Facts.Add(MakeFact(NSLOCTEXT("AccountUI", "DeleteFactServer", "서버"),
		NSLOCTEXT("AccountUI", "DeleteFactServerValue", "다이아 · 인벤토리 · 출석 기록")));
	Content.Facts.Add(MakeFact(NSLOCTEXT("AccountUI", "DeleteFactRanking", "랭킹 · 도시"),
		NSLOCTEXT("AccountUI", "DeleteFactRankingValue", "랭킹 기록 · 도시 정보")));
	Content.Facts.Add(MakeFact(NSLOCTEXT("AccountUI", "DeleteFactCloud", "클라우드"),
		NSLOCTEXT("AccountUI", "DeleteFactCloudValue", "클라우드 백업")));
	Content.Facts.Add(MakeFact(NSLOCTEXT("AccountUI", "DeleteFactProfile", "프로필"),
		NSLOCTEXT("AccountUI", "DeleteFactProfileValue", "닉네임 · 채팅 기록")));
	Content.Facts.Add(MakeFact(NSLOCTEXT("AccountUI", "DeleteFactDevice", "이 기기"),
		NSLOCTEXT("AccountUI", "DeleteFactDeviceValue", "저장된 진행")));
	return Content;
}

// ===== 토스트 · 배너 =====

FText FAccountUIRules::GoogleLinkToast(EGoogleLinkOutcome Outcome, bool& bOutIsError)
{
	bOutIsError = false;
	switch (Outcome)
	{
	case EGoogleLinkOutcome::Linked:
		return NSLOCTEXT("AccountUI", "ToastLinked", "Google 계정에 연결했습니다");
	case EGoogleLinkOutcome::Relogged:
		return NSLOCTEXT("AccountUI", "ToastRelogged", "Google 계정에 다시 로그인했습니다");
	case EGoogleLinkOutcome::NoCredential:
		bOutIsError = true;
		return NSLOCTEXT("AccountUI", "ToastNoCredential", "기기에 로그인된 Google 계정이 없습니다");
	case EGoogleLinkOutcome::Unsupported:
		bOutIsError = true;
		return NSLOCTEXT("AccountUI", "ToastUnsupported", "이 기기에서는 Google 계정을 쓸 수 없습니다");
	default:
		// 취소·전환 확인·진행 중·실패는 안내하지 않는다(실패와 전환은 인증 매니저의 안내 창이 맡는다)
		return FText::GetEmpty();
	}
}

bool FAccountUIRules::ShouldShowLinkBanner(bool bAuthOffers, bool bDismissedThisRun, bool bTutorialCompleted)
{
	return bAuthOffers && !bDismissedThisRun && bTutorialCompleted;
}
