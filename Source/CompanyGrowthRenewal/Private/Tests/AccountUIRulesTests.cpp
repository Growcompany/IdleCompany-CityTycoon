#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"

#include "UI/AccountUIRules.h"

// 익명 ns 금지 ― 유니티 TU 병합 시 재정의 충돌
namespace AccountUIRulesTest
{
	// 2026-11-18 14:05:00 UTC
	static constexpr int64 Now = 1795010700;
	static const FTimespan Kst = FTimespan::FromHours(9);

	static FAccountTabState Ready(EAuthAccountKind Kind, bool bGoogleSupported = true)
	{
		FAccountTabState State;
		State.Connection = EAuthConnectionState::Ready;
		State.Kind = Kind;
		State.DisplayName = TEXT("Player_123456");
		State.bGoogleSupported = bGoogleSupported;
		State.bCanDeleteAccount = true;
		State.NowUnix = Now;
		State.UtcOffset = Kst;
		return State;
	}

	static FAuthNoticeView Notice(EAuthNoticeKind Kind, EAuthNoticeButtons Buttons)
	{
		FAuthNoticeView View;
		View.Id = 7;
		View.Kind = Kind;
		View.Buttons = Buttons;
		View.Title = FText::FromString(TEXT("제목"));
		View.Body = FText::FromString(TEXT("본문"));
		return View;
	}

	static FCloudBackupMeta Meta()
	{
		FCloudBackupMeta Out;
		Out.bExists = true;
		Out.Generation = 4;
		Out.HqLevel = 12;
		Out.MarketCapStr = TEXT("123456789");
		Out.SavedAtUnix = Now - 3600;
		Out.UploadedAtUnix = Now - 3500;
		return Out;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAccountUIChipTest, "CGR.AccountUI.Rules.Chip",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FAccountUIChipTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("ready guest"), FAccountUIRules::ResolveChip(EAuthConnectionState::Ready, EAuthAccountKind::Guest).Label.ToString(), FString(TEXT("게스트")));
	TestEqual(TEXT("ready google"), FAccountUIRules::ResolveChip(EAuthConnectionState::Ready, EAuthAccountKind::Google).Label.ToString(), FString(TEXT("Google")));
	TestTrue(TEXT("guest and google tones differ"),
		FAccountUIRules::ResolveChip(EAuthConnectionState::Ready, EAuthAccountKind::Guest).Tone
		!= FAccountUIRules::ResolveChip(EAuthConnectionState::Ready, EAuthAccountKind::Google).Tone);
	TestEqual(TEXT("local"), FAccountUIRules::ResolveChip(EAuthConnectionState::Local, EAuthAccountKind::None).Label.ToString(), FString(TEXT("오프라인")));
	TestEqual(TEXT("relogin"), FAccountUIRules::ResolveChip(EAuthConnectionState::GoogleRelogin, EAuthAccountKind::Google).Label.ToString(), FString(TEXT("다시 로그인 필요")));
	TestEqual(TEXT("banned tone"), FAccountUIRules::ResolveChip(EAuthConnectionState::Banned, EAuthAccountKind::Guest).Tone, EAccountChipTone::Danger);

	// 모든 상태가 서로 다른 글자를 가진다 ― 색이 같아도 글자로 구분된다
	const EAuthConnectionState States[] = { EAuthConnectionState::Local, EAuthConnectionState::Connecting, EAuthConnectionState::Retrying,
		EAuthConnectionState::GuestUnavailable, EAuthConnectionState::GoogleRelogin, EAuthConnectionState::Banned, EAuthConnectionState::RestartPending };
	TSet<FString> Labels;
	for (const EAuthConnectionState State : States)
	{
		const FString Label = FAccountUIRules::ResolveChip(State, EAuthAccountKind::Guest).Label.ToString();
		TestFalse(*FString::Printf(TEXT("state %d has a label"), static_cast<int32>(State)), Label.IsEmpty());
		Labels.Add(Label);
		TestFalse(*FString::Printf(TEXT("state %d has a note"), static_cast<int32>(State)),
			FAccountUIRules::ResolveProfileNote(State, EAuthAccountKind::Guest).IsEmpty());
	}
	TestEqual(TEXT("non-ready labels are distinct"), Labels.Num(), static_cast<int32>(UE_ARRAY_COUNT(States)));
	TestEqual(TEXT("profile name ready"), FAccountUIRules::ResolveProfileName(EAuthConnectionState::Ready, TEXT("홍길동")).ToString(), FString(TEXT("홍길동")));
	TestEqual(TEXT("profile name local"), FAccountUIRules::ResolveProfileName(EAuthConnectionState::Local, TEXT("홍길동")).ToString(), FString(TEXT("접속하지 않음")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAccountUINicknameInputTest, "CGR.AccountUI.Rules.NicknameInput",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FAccountUINicknameInputTest::RunTest(const FString& Parameters)
{
	const FString Current = TEXT("Player_123456");
	FNicknameInputView View = FAccountUIRules::ResolveNicknameInput(TEXT(""), Current, true, false);
	TestEqual(TEXT("empty count"), View.Count.ToString(), FString(TEXT("0/20")));
	TestFalse(TEXT("empty cannot submit"), View.bCanSubmit);
	TestFalse(TEXT("empty is not an error"), View.bHintIsError);

	View = FAccountUIRules::ResolveNicknameInput(TEXT("가나"), Current, true, false);
	TestFalse(TEXT("too short is still typing (no red)"), View.bHintIsError);
	TestFalse(TEXT("too short cannot submit"), View.bCanSubmit);
	TestEqual(TEXT("two codepoints"), View.Count.ToString(), FString(TEXT("2/20")));

	View = FAccountUIRules::ResolveNicknameInput(TEXT("  회사 키우기  "), Current, true, false);
	TestTrue(TEXT("valid name can submit"), View.bCanSubmit);
	TestEqual(TEXT("count uses normalized name"), View.Count.ToString(), FString(TEXT("6/20")));

	View = FAccountUIRules::ResolveNicknameInput(Current, Current, true, false);
	TestFalse(TEXT("same name cannot submit"), View.bCanSubmit);
	TestEqual(TEXT("same name hint"), View.Hint.ToString(), FString(TEXT("지금 쓰는 닉네임입니다")));

	View = FAccountUIRules::ResolveNicknameInput(TEXT("가나다라마바사아자차카타파하가나다라마바사"), Current, true, false);
	TestTrue(TEXT("too long is an error"), View.bHintIsError);
	TestEqual(TEXT("too long reason"), View.Hint.ToString(), FAuthRules::DisplayNameRejectText(EDisplayNameReject::Length).ToString());

	View = FAccountUIRules::ResolveNicknameInput(TEXT("abc!"), Current, true, false);
	TestTrue(TEXT("bad chars is an error"), View.bHintIsError);
	TestEqual(TEXT("bad chars reason"), View.Hint.ToString(), FAuthRules::DisplayNameRejectText(EDisplayNameReject::Chars).ToString());

	View = FAccountUIRules::ResolveNicknameInput(TEXT("운영자 킴"), Current, true, false);
	TestEqual(TEXT("reserved reason"), View.Hint.ToString(), FAuthRules::DisplayNameRejectText(EDisplayNameReject::Reserved).ToString());
	TestFalse(TEXT("reserved cannot submit"), View.bCanSubmit);

	View = FAccountUIRules::ResolveNicknameInput(TEXT("회사키우기"), Current, false, false);
	TestFalse(TEXT("locked input"), View.bEditable);
	TestFalse(TEXT("locked cannot submit"), View.bCanSubmit);

	View = FAccountUIRules::ResolveNicknameInput(TEXT("회사키우기"), Current, true, true);
	TestFalse(TEXT("in flight locks input"), View.bEditable);
	TestFalse(TEXT("in flight cannot submit"), View.bCanSubmit);

	FAccountTabState State = AccountUIRulesTest::Ready(EAuthAccountKind::Guest);
	TestTrue(TEXT("ready can edit"), FAccountUIRules::CanEditNickname(State));
	State.bAccountBusy = true;
	TestFalse(TEXT("switching cannot edit"), FAccountUIRules::CanEditNickname(State));
	State = AccountUIRulesTest::Ready(EAuthAccountKind::Guest);
	State.Connection = EAuthConnectionState::Retrying;
	TestFalse(TEXT("retrying cannot edit"), FAccountUIRules::CanEditNickname(State));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAccountUIGoogleRowTest, "CGR.AccountUI.Rules.GoogleRow",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FAccountUIGoogleRowTest::RunTest(const FString& Parameters)
{
	using namespace AccountUIRulesTest;
	TestEqual(TEXT("unsupported platform hides"), FAccountUIRules::ResolveGoogleRow(Ready(EAuthAccountKind::Guest, false)).Mode, EGoogleRowMode::Hidden);

	FGoogleRowView View = FAccountUIRules::ResolveGoogleRow(Ready(EAuthAccountKind::Guest));
	TestEqual(TEXT("guest links"), View.Mode, EGoogleRowMode::Link);
	TestEqual(TEXT("guest title"), View.Title.ToString(), FString(TEXT("Google 계정 연결 / 불러오기")));
	TestTrue(TEXT("guest enabled"), View.bEnabled);

	View = FAccountUIRules::ResolveGoogleRow(Ready(EAuthAccountKind::Google));
	TestEqual(TEXT("google switches"), View.Mode, EGoogleRowMode::Switch);
	TestEqual(TEXT("google title"), View.Title.ToString(), FString(TEXT("다른 Google 계정으로 전환")));

	FAccountTabState State = Ready(EAuthAccountKind::Google);
	State.Connection = EAuthConnectionState::GoogleRelogin;
	View = FAccountUIRules::ResolveGoogleRow(State);
	TestEqual(TEXT("relogin while not ready"), View.Mode, EGoogleRowMode::Relogin);
	TestEqual(TEXT("relogin title"), View.Title.ToString(), FString(TEXT("Google 다시 로그인")));

	State = Ready(EAuthAccountKind::Guest);
	State.Connection = EAuthConnectionState::Banned;
	State.bBanned = true;
	TestEqual(TEXT("banned guest can switch away"), FAccountUIRules::ResolveGoogleRow(State).Mode, EGoogleRowMode::Switch);

	State = Ready(EAuthAccountKind::Guest);
	State.Connection = EAuthConnectionState::Connecting;
	TestEqual(TEXT("connecting hides"), FAccountUIRules::ResolveGoogleRow(State).Mode, EGoogleRowMode::Hidden);

	State = Ready(EAuthAccountKind::Guest);
	State.bAccountBusy = true;
	TestFalse(TEXT("busy disables"), FAccountUIRules::ResolveGoogleRow(State).bEnabled);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAccountUIBackupRowTest, "CGR.AccountUI.Rules.BackupRow",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FAccountUIBackupRowTest::RunTest(const FString& Parameters)
{
	using namespace AccountUIRulesTest;
	FAccountTabState State = Ready(EAuthAccountKind::Guest);
	State.Backup.State = ECloudBackupState::UpToDate;
	TestFalse(TEXT("guest never shows backup"), FAccountUIRules::ResolveBackupRow(State).bVisible);

	State = Ready(EAuthAccountKind::Google);
	State.Backup.State = ECloudBackupState::NotEligible;
	TestFalse(TEXT("not eligible hides"), FAccountUIRules::ResolveBackupRow(State).bVisible);

	State.Backup.State = ECloudBackupState::UpToDate;
	State.Backup.Remote = Meta();
	FBackupRowView View = FAccountUIRules::ResolveBackupRow(State);
	TestTrue(TEXT("up to date visible"), View.bVisible);
	// 올린 시각(13:06:40 UTC = 22:06 KST, 같은 날)을 파일 시각보다 먼저 쓴다
	TestEqual(TEXT("up to date with time"), View.Status.ToString(), FString(TEXT("백업됨 · 오늘 22:06")));
	TestEqual(TEXT("up to date offers upload"), View.Action, EBackupRowAction::UploadNow);
	TestTrue(TEXT("upload enabled"), View.bActionEnabled);
	TestFalse(TEXT("up to date not alert"), View.bAlert);

	State.Backup.State = ECloudBackupState::Uploading;
	View = FAccountUIRules::ResolveBackupRow(State);
	TestFalse(TEXT("uploading disables the button"), View.bActionEnabled);

	State.Backup.State = ECloudBackupState::Pending;
	State.Backup.LastErrorCode = TEXT("UNAVAILABLE");
	TestEqual(TEXT("pending after failure"), FAccountUIRules::ResolveBackupRow(State).Status.ToString(), FString(TEXT("백업하지 못해 다시 시도합니다")));

	State.Backup.State = ECloudBackupState::Conflict;
	View = FAccountUIRules::ResolveBackupRow(State);
	TestTrue(TEXT("conflict alert"), View.bAlert);
	TestEqual(TEXT("conflict asks to choose"), View.Action, EBackupRowAction::ReviewConflict);

	State.Backup.State = ECloudBackupState::Blocked;
	View = FAccountUIRules::ResolveBackupRow(State);
	TestTrue(TEXT("blocked alert"), View.bAlert);
	TestEqual(TEXT("blocked has no action"), View.Action, EBackupRowAction::None);

	State.Backup.State = ECloudBackupState::Checking;
	TestEqual(TEXT("checking has no action"), FAccountUIRules::ResolveBackupRow(State).Action, EBackupRowAction::None);

	TestTrue(TEXT("delete shown when online"), FAccountUIRules::ShowsAccountDelete(Ready(EAuthAccountKind::Guest)));
	FAccountTabState Local;
	TestFalse(TEXT("delete hidden in local mode"), FAccountUIRules::ShowsAccountDelete(Local));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAccountUIClockTextTest, "CGR.AccountUI.Rules.ClockText",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FAccountUIClockTextTest::RunTest(const FString& Parameters)
{
	using namespace AccountUIRulesTest;
	TestTrue(TEXT("zero is empty"), FAccountUIRules::FormatClockTime(0, Now, Kst).IsEmpty());
	TestEqual(TEXT("today"), FAccountUIRules::FormatClockTime(Now, Now, Kst).ToString(), FString(TEXT("오늘 23:05")));
	TestEqual(TEXT("yesterday"), FAccountUIRules::FormatClockTime(Now - 86400, Now, Kst).ToString(), FString(TEXT("어제 23:05")));
	TestEqual(TEXT("same year"), FAccountUIRules::FormatClockTime(Now - 10 * 86400, Now, Kst).ToString(), FString(TEXT("11월 8일 23:05")));
	TestEqual(TEXT("other year (no digit grouping)"), FAccountUIRules::FormatClockTime(Now - 400 * 86400, Now, Kst).ToString(), FString(TEXT("2025년 10월 14일")));
	// 같은 순간이라도 시간대가 날짜를 가른다 ― 11-17 23:05 UTC 는 KST 로 11-18 08:05(오늘), UTC 로는 어제
	TestEqual(TEXT("offset applies to both moments (KST)"), FAccountUIRules::FormatClockTime(Now - 15 * 3600, Now, Kst).ToString(), FString(TEXT("오늘 08:05")));
	TestEqual(TEXT("offset applies to both moments (UTC)"), FAccountUIRules::FormatClockTime(Now - 15 * 3600, Now, FTimespan::Zero()).ToString(), FString(TEXT("어제 23:05")));

	const TArray<FAccountFact> Facts = FAccountUIRules::DescribeBackupMeta(Meta(), Now, Kst);
	if (TestEqual(TEXT("three facts"), Facts.Num(), 3))
	{
		TestEqual(TEXT("hq"), Facts[0].Value.ToString(), FString(TEXT("Lv.12")));
		TestTrue(TEXT("market cap in Korean units"), Facts[1].Value.ToString().Contains(TEXT("억")));
		TestEqual(TEXT("saved"), Facts[2].Value.ToString(), FString(TEXT("오늘 22:05")));
	}
	FCloudBackupMeta Sparse;
	Sparse.bExists = true;
	Sparse.MarketCapStr = TEXT("not-a-number");
	TestEqual(TEXT("unknown values are dropped"), FAccountUIRules::DescribeBackupMeta(Sparse, Now, Kst).Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAccountUINoticeContentTest, "CGR.AccountUI.Rules.NoticeContent",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FAccountUINoticeContentTest::RunTest(const FString& Parameters)
{
	using namespace AccountUIRulesTest;

	FAccountModalContent Content = FAccountUIRules::BuildNoticeContent(Notice(EAuthNoticeKind::TokenLostNewGuest, EAuthNoticeButtons::Ok), Now, Kst);
	TestTrue(TEXT("ok shows confirm"), Content.bShowConfirm);
	TestFalse(TEXT("ok has no second button"), Content.bShowCancel || Content.bShowChoice);
	TestEqual(TEXT("ok default label"), Content.ConfirmLabel.ToString(), FString(TEXT("확인")));
	TestEqual(TEXT("keeps auth body"), Content.Body.ToString(), FString(TEXT("본문")));

	for (const EAuthNoticeKind Kind : { EAuthNoticeKind::SwitchProgress, EAuthNoticeKind::AccountDeletionProgress })
	{
		Content = FAccountUIRules::BuildNoticeContent(Notice(Kind, EAuthNoticeButtons::None), Now, Kst);
		TestTrue(TEXT("progress shows throbber"), Content.bShowProgress);
		TestFalse(TEXT("progress has no buttons"), Content.bShowConfirm || Content.bShowCancel || Content.bShowChoice);
	}

	FAuthNoticeView Switch = Notice(EAuthNoticeKind::SwitchConfirm, EAuthNoticeButtons::ConfirmCancel);
	Switch.ConfirmLabel = FText::FromString(TEXT("불러오기"));
	Switch.CancelLabel = FText::FromString(TEXT("취소"));
	Content = FAccountUIRules::BuildNoticeContent(Switch, Now, Kst);
	TestTrue(TEXT("switch cancel is a dismiss (back presses it)"), Content.bShowCancel && !Content.bShowChoice);
	TestTrue(TEXT("guest progress lost is danger"), Content.bDangerConfirm);
	TestEqual(TEXT("switch confirm label"), Content.ConfirmLabel.ToString(), FString(TEXT("불러오기")));
	Switch.SwitchWarning = EAuthSwitchWarning::GoogleProgressKept;
	TestFalse(TEXT("backed up switch is not danger"), FAccountUIRules::BuildNoticeContent(Switch, Now, Kst).bDangerConfirm);
	Switch.SwitchWarning = EAuthSwitchWarning::GoogleNotBackedUp;
	TestTrue(TEXT("unbacked google switch is danger"), FAccountUIRules::BuildNoticeContent(Switch, Now, Kst).bDangerConfirm);

	FAuthNoticeView Conflict = Notice(EAuthNoticeKind::CloudConflict, EAuthNoticeButtons::ConfirmCancel);
	Conflict.CancelLabel = FText::FromString(TEXT("이 기기 진행 유지"));
	Conflict.bHasBackupMeta = true;
	Conflict.BackupMeta = Meta();
	Content = FAccountUIRules::BuildNoticeContent(Conflict, Now, Kst);
	TestTrue(TEXT("keep-local is a decision, not a dismiss"), Content.bShowChoice && !Content.bShowCancel);
	TestEqual(TEXT("choice label"), Content.SecondLabel.ToString(), FString(TEXT("이 기기 진행 유지")));
	TestEqual(TEXT("conflict summary rows"), Content.Facts.Num(), 3);
	TestEqual(TEXT("conflict summary title"), Content.SummaryTitle.ToString(), FString(TEXT("클라우드 진행")));
	TestFalse(TEXT("conflict body drops the level sentence"), Content.Body.ToString().Contains(TEXT("레벨")));

	FAuthNoticeView Restart = Notice(EAuthNoticeKind::Restart, EAuthNoticeButtons::Ok);
	Restart.ConfirmLabel = FText::FromString(TEXT("다시 시작"));
	Restart.RestartReason = EAuthRestartReason::SwitchStaged;
	Restart.bHasBackupMeta = true;
	Restart.BackupMeta = Meta();
	Content = FAccountUIRules::BuildNoticeContent(Restart, Now, Kst);
	TestTrue(TEXT("restart has one button"), Content.bShowConfirm && !Content.bShowCancel && !Content.bShowChoice);
	TestEqual(TEXT("restart label"), Content.ConfirmLabel.ToString(), FString(TEXT("다시 시작")));
	TestEqual(TEXT("restart summary title"), Content.SummaryTitle.ToString(), FString(TEXT("불러올 진행")));
	Restart.bHasBackupMeta = false;
	TestTrue(TEXT("restart without meta has no summary"), FAccountUIRules::BuildNoticeContent(Restart, Now, Kst).Facts.IsEmpty());

	FAuthNoticeView Failed = Notice(EAuthNoticeKind::GoogleLinkFailed, EAuthNoticeButtons::Ok);
	Failed.Code = TEXT("INVALID_IDP_RESPONSE");
	TestEqual(TEXT("failure footnote"), FAccountUIRules::BuildNoticeContent(Failed, Now, Kst).Footnote.ToString(), FString(TEXT("오류 코드 INVALID_IDP_RESPONSE")));
	Failed.Code.Reset();
	TestTrue(TEXT("no code no footnote"), FAccountUIRules::BuildNoticeContent(Failed, Now, Kst).Footnote.IsEmpty());

	FAuthNoticeView Relogin = Notice(EAuthNoticeKind::GoogleRelogin, EAuthNoticeButtons::ConfirmCancel);
	Content = FAccountUIRules::BuildNoticeContent(Relogin, Now, Kst);
	TestTrue(TEXT("relogin later is a dismiss"), Content.bShowCancel);
	TestEqual(TEXT("empty cancel label falls back"), Content.SecondLabel.ToString(), FString(TEXT("취소")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAccountUIDeletionConfirmTest, "CGR.AccountUI.Rules.DeletionConfirm",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FAccountUIDeletionConfirmTest::RunTest(const FString& Parameters)
{
	const FAccountModalContent Step1 = FAccountUIRules::BuildDeletionConfirm(1);
	TestTrue(TEXT("step1 warns irreversible"), Step1.Body.ToString().Contains(TEXT("되돌릴 수 없습니다")));
	TestFalse(TEXT("step1 is not the destructive button"), Step1.bDangerConfirm);
	TestTrue(TEXT("step1 cancel is a dismiss"), Step1.bShowCancel && !Step1.bShowChoice);
	TestTrue(TEXT("step1 has no list"), Step1.Facts.IsEmpty());

	const FAccountModalContent Step2 = FAccountUIRules::BuildDeletionConfirm(2);
	TestTrue(TEXT("step2 is destructive"), Step2.bDangerConfirm);
	TestEqual(TEXT("step2 lists five groups"), Step2.Facts.Num(), 5);
	TestEqual(TEXT("step2 confirm"), Step2.ConfirmLabel.ToString(), FString(TEXT("삭제")));
	// 설계 §7 목록 ― 서버 지갑·인벤토리·출석·랭킹·도시·클라우드 백업·표시 이름·채팅, 기기 세이브가 빠짐없이 보인다
	FString All;
	for (const FAccountFact& Fact : Step2.Facts)
	{
		All += Fact.Label.ToString() + TEXT(" ") + Fact.Value.ToString() + TEXT(" ");
	}
	for (const TCHAR* Word : { TEXT("다이아"), TEXT("인벤토리"), TEXT("출석"), TEXT("랭킹"), TEXT("도시"), TEXT("클라우드 백업"), TEXT("닉네임"), TEXT("채팅"), TEXT("이 기기") })
	{
		TestTrue(*FString::Printf(TEXT("step2 mentions %s"), Word), All.Contains(Word));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAccountUILinkToastTest, "CGR.AccountUI.Rules.LinkToastAndBanner",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FAccountUILinkToastTest::RunTest(const FString& Parameters)
{
	bool bError = true;
	TestEqual(TEXT("linked"), FAccountUIRules::GoogleLinkToast(EGoogleLinkOutcome::Linked, bError).ToString(), FString(TEXT("Google 계정에 연결했습니다")));
	TestFalse(TEXT("linked is success"), bError);
	TestFalse(TEXT("relogged toast"), FAccountUIRules::GoogleLinkToast(EGoogleLinkOutcome::Relogged, bError).IsEmpty());
	TestFalse(TEXT("no credential toast"), FAccountUIRules::GoogleLinkToast(EGoogleLinkOutcome::NoCredential, bError).IsEmpty());
	TestTrue(TEXT("no credential is error"), bError);
	TestFalse(TEXT("unsupported toast"), FAccountUIRules::GoogleLinkToast(EGoogleLinkOutcome::Unsupported, bError).IsEmpty());
	for (const EGoogleLinkOutcome Silent : { EGoogleLinkOutcome::Cancelled, EGoogleLinkOutcome::NeedsSwitchConfirm, EGoogleLinkOutcome::Busy, EGoogleLinkOutcome::Failed })
	{
		TestTrue(*FString::Printf(TEXT("%s is silent"), LexToString(Silent)), FAccountUIRules::GoogleLinkToast(Silent, bError).IsEmpty());
	}

	TestTrue(TEXT("banner shows"), FAccountUIRules::ShouldShowLinkBanner(true, false, true));
	TestFalse(TEXT("banner dismissed this run"), FAccountUIRules::ShouldShowLinkBanner(true, true, true));
	TestFalse(TEXT("banner waits for the tutorial"), FAccountUIRules::ShouldShowLinkBanner(true, false, false));
	TestFalse(TEXT("banner not offered"), FAccountUIRules::ShouldShowLinkBanner(false, false, true));
	return true;
}

#endif
