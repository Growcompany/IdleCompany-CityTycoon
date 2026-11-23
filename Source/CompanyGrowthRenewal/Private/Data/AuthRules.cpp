// Fill out your copyright notice in the Description page of Project Settings.

#include "Data/AuthRules.h"

#include "Dom/JsonObject.h"
#include "Misc/Base64.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	// 유니티 빌드에서 같은 묶음의 다른 파일과 부딪히지 않게 파일 고유 이름을 쓴다
	int64 AuthRulesReadInt(const FJsonObject& Object, const TCHAR* Field, int64 Fallback)
	{
		double Number = 0.0;
		if (Object.TryGetNumberField(Field, Number))
		{
			return static_cast<int64>(Number);
		}
		FString Text;
		if (Object.TryGetStringField(Field, Text) && !Text.IsEmpty() && Text.IsNumeric())
		{
			return FCString::Atoi64(*Text);
		}
		return Fallback;
	}

	FString AuthRulesReadString(const FJsonObject& Object, const TCHAR* Field)
	{
		FString Value;
		Object.TryGetStringField(Field, Value);
		return Value;
	}

	bool AuthRulesReadBool(const FJsonObject& Object, const TCHAR* Field)
	{
		bool bValue = false;
		return Object.TryGetBoolField(Field, bValue) && bValue;
	}

	bool AuthRulesStartsWithCode(const FString& Message, const TCHAR* Code)
	{
		return Message.StartsWith(Code, ESearchCase::CaseSensitive);
	}

	// 서버 ALLOWED_NAME_RE `^[가-힣A-Za-z0-9 _-]+$` 의 한 글자(UTF-16 코드 단위 ― 서로게이트는 통과하지 못한다)
	bool AuthRulesIsAllowedNameChar(TCHAR Ch)
	{
		return (Ch >= 0xAC00 && Ch <= 0xD7A3)
			|| (Ch >= TEXT('A') && Ch <= TEXT('Z'))
			|| (Ch >= TEXT('a') && Ch <= TEXT('z'))
			|| (Ch >= TEXT('0') && Ch <= TEXT('9'))
			|| Ch == TEXT(' ') || Ch == TEXT('_') || Ch == TEXT('-');
	}

	bool AuthRulesIsAsciiLower(TCHAR Ch)
	{
		return Ch >= TEXT('a') && Ch <= TEXT('z');
	}
}

// ===== FAuthSwitchFlow =====

void FAuthSwitchFlow::Offer(bool bInFromGoogle)
{
	Phase = EAuthSwitchPhase::AwaitingConfirm;
	bFromGoogle = bInFromGoogle;
	bSamePidRestore = false;
}

bool FAuthSwitchFlow::BeginRestore()
{
	if (Phase != EAuthSwitchPhase::Idle)
	{
		return false;
	}
	// 계정이 그대로라 ②·③ 이 없다 ― 저장소 쓰기(전환 기록)가 끝난 ④ 이후와 같다
	Phase = EAuthSwitchPhase::Committed;
	bFromGoogle = true;
	bSamePidRestore = true;
	return true;
}

bool FAuthSwitchFlow::Confirm()
{
	if (Phase != EAuthSwitchPhase::AwaitingConfirm)
	{
		return false;
	}
	Phase = EAuthSwitchPhase::Frozen;
	return true;
}

bool FAuthSwitchFlow::OnSignedIn(bool bOk, bool bAdminClaim)
{
	if (Phase != EAuthSwitchPhase::Frozen)
	{
		return false;
	}
	if (!bOk || bAdminClaim)
	{
		Reset();
		return false;
	}
	Phase = EAuthSwitchPhase::SignedIn;
	return true;
}

bool FAuthSwitchFlow::OnSession(bool bOk)
{
	if (Phase != EAuthSwitchPhase::SignedIn)
	{
		return false;
	}
	if (!bOk)
	{
		Reset();
		return false;
	}
	Phase = EAuthSwitchPhase::Committed;
	return true;
}

void FAuthSwitchFlow::Finish()
{
	if (Phase == EAuthSwitchPhase::Committed)
	{
		Phase = EAuthSwitchPhase::Finished;
	}
}

void FAuthSwitchFlow::Reset()
{
	Phase = EAuthSwitchPhase::Idle;
	bFromGoogle = false;
	bSamePidRestore = false;
}

bool FAuthSwitchFlow::SuppressesOutbound() const
{
	return Phase == EAuthSwitchPhase::Frozen || Phase == EAuthSwitchPhase::SignedIn
		|| Phase == EAuthSwitchPhase::Committed || Phase == EAuthSwitchPhase::Finished;
}

// ===== 이름 변환 =====

EAuthAccountKind FAuthRules::AccountKindFromProvider(const FString& Provider)
{
	if (Provider == ProviderGoogle())
	{
		return EAuthAccountKind::Google;
	}
	if (Provider == ProviderAnonymous())
	{
		return EAuthAccountKind::Guest;
	}
	return EAuthAccountKind::None;
}

const TCHAR* FAuthRules::LexAccountKind(EAuthAccountKind Kind)
{
	switch (Kind)
	{
	case EAuthAccountKind::Guest:  return ProviderAnonymous();
	case EAuthAccountKind::Google: return ProviderGoogle();
	default:                       return TEXT("none");
	}
}

const TCHAR* FAuthRules::LexRefreshFailure(EAuthRefreshFailure Failure)
{
	switch (Failure)
	{
	case EAuthRefreshFailure::TokenInvalid:
	case EAuthRefreshFailure::UserNotFound:
	case EAuthRefreshFailure::UserDisabled:
		return TEXT("definitive");
	default:
		return TEXT("transient");
	}
}

const TCHAR* FAuthRules::LexSwitchStage(EAuthSwitchStage Stage)
{
	switch (Stage)
	{
	case EAuthSwitchStage::Downloading: return TEXT("downloading");
	case EAuthSwitchStage::Staged:      return TEXT("staged");
	case EAuthSwitchStage::Fresh:       return TEXT("fresh");
	default:                            return TEXT("");
	}
}

EAuthSwitchStage FAuthRules::SwitchStageFromString(const FString& Value)
{
	if (Value == TEXT("downloading")) return EAuthSwitchStage::Downloading;
	if (Value == TEXT("staged"))      return EAuthSwitchStage::Staged;
	if (Value == TEXT("fresh"))       return EAuthSwitchStage::Fresh;
	return EAuthSwitchStage::None;
}

const TCHAR* FAuthRules::LexGuestOrigin(EAuthGuestOrigin Origin)
{
	switch (Origin)
	{
	case EAuthGuestOrigin::Rebind: return TEXT("rebind");
	case EAuthGuestOrigin::Fresh:  return TEXT("fresh");
	default:                       return TEXT("");
	}
}

EAuthGuestOrigin FAuthRules::GuestOriginFromString(const FString& Value)
{
	if (Value == TEXT("rebind")) return EAuthGuestOrigin::Rebind;
	if (Value == TEXT("fresh"))  return EAuthGuestOrigin::Fresh;
	return EAuthGuestOrigin::None;
}

FString FAuthRules::ErrorCodeOf(const FString& ErrorMessage)
{
	int32 End = 0;
	while (End < ErrorMessage.Len())
	{
		const TCHAR Ch = ErrorMessage[End];
		if (!((Ch >= TEXT('A') && Ch <= TEXT('Z')) || (Ch >= TEXT('0') && Ch <= TEXT('9')) || Ch == TEXT('_')))
		{
			break;
		}
		++End;
	}
	return ErrorMessage.Left(End);
}

// ===== 응답 파싱 =====

bool FAuthRules::ParseSignUpResponse(const FJsonObject& Root, FAuthTokenGrant& OutGrant)
{
	OutGrant = FAuthTokenGrant();
	OutGrant.IdToken = AuthRulesReadString(Root, TEXT("idToken"));
	OutGrant.RefreshToken = AuthRulesReadString(Root, TEXT("refreshToken"));
	OutGrant.Uid = AuthRulesReadString(Root, TEXT("localId"));
	OutGrant.ExpiresInSeconds = AuthRulesReadInt(Root, TEXT("expiresIn"), 3600);
	// refreshToken 이 없으면 이 계정을 다시 열 수단이 없다 ― 받은 것으로 치지 않는다
	return !OutGrant.IdToken.IsEmpty() && !OutGrant.RefreshToken.IsEmpty() && !OutGrant.Uid.IsEmpty();
}

bool FAuthRules::ParseRefreshResponse(const FJsonObject& Root, FAuthTokenGrant& OutGrant)
{
	OutGrant = FAuthTokenGrant();
	OutGrant.IdToken = AuthRulesReadString(Root, TEXT("id_token"));
	OutGrant.RefreshToken = AuthRulesReadString(Root, TEXT("refresh_token"));
	OutGrant.Uid = AuthRulesReadString(Root, TEXT("user_id"));
	OutGrant.ExpiresInSeconds = AuthRulesReadInt(Root, TEXT("expires_in"), 3600);
	return !OutGrant.IdToken.IsEmpty();
}

bool FAuthRules::IsLinkConflictCode(const FString& Code)
{
	return Code == TEXT("FEDERATED_USER_ID_ALREADY_LINKED");
}

FAuthIdpResult FAuthRules::ParseSignInWithIdpResponse(int32 HttpStatus, const FJsonObject* Root, const FString& ErrorMessage)
{
	FAuthIdpResult Result;
	if (HttpStatus >= 200 && HttpStatus < 300 && Root)
	{
		// returnIdpCredential=true 면 연결 충돌이 200 + errorMessage 로 온다 ― 성공으로 읽지 않는다
		const FString InlineError = AuthRulesReadString(*Root, TEXT("errorMessage"));
		if (!InlineError.IsEmpty())
		{
			Result.ErrorCode = ErrorCodeOf(InlineError);
			Result.Outcome = IsLinkConflictCode(Result.ErrorCode) ? EAuthIdpOutcome::AlreadyLinked : EAuthIdpOutcome::Failed;
			return Result;
		}
		Result.Grant.IdToken = AuthRulesReadString(*Root, TEXT("idToken"));
		Result.Grant.RefreshToken = AuthRulesReadString(*Root, TEXT("refreshToken"));
		Result.Grant.Uid = AuthRulesReadString(*Root, TEXT("localId"));
		Result.Grant.ExpiresInSeconds = AuthRulesReadInt(*Root, TEXT("expiresIn"), 3600);
		Result.bIsNewUser = AuthRulesReadBool(*Root, TEXT("isNewUser"));
		if (Result.Grant.IdToken.IsEmpty() || Result.Grant.RefreshToken.IsEmpty() || Result.Grant.Uid.IsEmpty())
		{
			Result.ErrorCode = TEXT("MISSING_TOKEN");
			Result.Outcome = EAuthIdpOutcome::Failed;
			return Result;
		}
		Result.Outcome = EAuthIdpOutcome::Signed;
		return Result;
	}

	Result.ErrorCode = ErrorCodeOf(ErrorMessage);
	if (Result.ErrorCode.IsEmpty())
	{
		Result.ErrorCode = FString::Printf(TEXT("HTTP_%d"), HttpStatus);
	}
	Result.Outcome = IsLinkConflictCode(Result.ErrorCode) ? EAuthIdpOutcome::AlreadyLinked : EAuthIdpOutcome::Failed;
	return Result;
}

bool FAuthRules::IsValidPid(const FString& Pid)
{
	if (Pid.IsEmpty() || Pid.Len() > 128)
	{
		return false;
	}
	for (const TCHAR Ch : Pid)
	{
		if (!FChar::IsAlnum(Ch) || Ch > 127)
		{
			return false;
		}
	}
	return true;
}

bool FAuthRules::ParseSessionResponse(const FJsonObject& Root, FAuthSessionInfo& OutInfo)
{
	OutInfo = FAuthSessionInfo();
	OutInfo.Pid = AuthRulesReadString(Root, TEXT("pid"));
	// displayName 은 null 일 수 있다 ― 실패로 보지 않는다
	OutInfo.DisplayName = AuthRulesReadString(Root, TEXT("displayName"));
	OutInfo.Provider = AuthRulesReadString(Root, TEXT("provider"));
	OutInfo.bIsNew = AuthRulesReadBool(Root, TEXT("isNew"));
	OutInfo.bClaimsUpdated = AuthRulesReadBool(Root, TEXT("claimsUpdated"));
	return IsValidPid(OutInfo.Pid);
}

// ===== 실패 분류 =====

EAuthRefreshFailure FAuthRules::ClassifyRefreshFailure(int32 HttpStatus, const FString& ErrorMessage)
{
	// 확정은 400 + 아래 코드뿐이다. 그 밖(전송 실패·401·403·404·408·429·5xx·모르는 400)은 전부 일시 ―
	// 오판 한 번이 게스트 계정의 영구 소실이라 모르는 것은 재시도 쪽으로 보낸다
	if (HttpStatus != 400)
	{
		return EAuthRefreshFailure::Transient;
	}
	if (AuthRulesStartsWithCode(ErrorMessage, TEXT("TOKEN_EXPIRED")) || AuthRulesStartsWithCode(ErrorMessage, TEXT("INVALID_REFRESH_TOKEN")))
	{
		return EAuthRefreshFailure::TokenInvalid;
	}
	if (AuthRulesStartsWithCode(ErrorMessage, TEXT("USER_NOT_FOUND")))
	{
		return EAuthRefreshFailure::UserNotFound;
	}
	if (AuthRulesStartsWithCode(ErrorMessage, TEXT("USER_DISABLED")))
	{
		return EAuthRefreshFailure::UserDisabled;
	}
	return EAuthRefreshFailure::Transient;
}

EAuthRecoveryAction FAuthRules::RecoveryFor(EAuthRefreshFailure Failure, EAuthAccountKind Kind, bool bDeletionPending)
{
	// 삭제를 요청한 계정의 토큰이 확정적으로 죽었다 ― 응답을 놓쳤을 뿐 삭제는 끝났다. 진행을 새 계정으로 옮기지도, Google 재로그인을 묻지도 않는다
	if (bDeletionPending && (Failure == EAuthRefreshFailure::TokenInvalid || Failure == EAuthRefreshFailure::UserNotFound))
	{
		return EAuthRecoveryAction::FinishDeletion;
	}
	switch (Failure)
	{
	case EAuthRefreshFailure::TokenInvalid:
		return Kind == EAuthAccountKind::Google ? EAuthRecoveryAction::GoogleRelogin : EAuthRecoveryAction::NewGuestRebind;
	case EAuthRefreshFailure::UserNotFound:
		// Google 로 다시 로그인해도 새 uid 가 생길 뿐이다 ― 종류와 무관하게 새 게임
		return EAuthRecoveryAction::NewGuestFresh;
	case EAuthRefreshFailure::UserDisabled:
		return EAuthRecoveryAction::Lock;
	default:
		return EAuthRecoveryAction::Retry;
	}
}

EAuthSignUpFailure FAuthRules::ClassifySignUpFailure(int32 HttpStatus, const FString& ErrorMessage)
{
	// 익명 제공자가 꺼진 프로젝트는 몇 번을 다시 보내도 같은 거절이다 ― 상태 코드와 무관하게 메시지 코드로 가른다
	if (AuthRulesStartsWithCode(ErrorMessage, TEXT("ADMIN_ONLY_OPERATION"))
		|| AuthRulesStartsWithCode(ErrorMessage, TEXT("OPERATION_NOT_ALLOWED")))
	{
		return EAuthSignUpFailure::ProviderDisabled;
	}
	return EAuthSignUpFailure::Transient;
}

// ===== 토큰 클레임 =====

bool FAuthRules::TokenMayCarryAdminClaim(const FString& IdToken)
{
	TArray<FString> Parts;
	IdToken.ParseIntoArray(Parts, TEXT("."), /*bCullEmpty=*/false);
	if (Parts.Num() != 3)
	{
		return true;
	}

	TArray<uint8> PayloadBytes;
	if (!FBase64::Decode(Parts[1], PayloadBytes, EBase64Mode::UrlSafe) || PayloadBytes.Num() == 0)
	{
		return true;
	}

	const FUTF8ToTCHAR PayloadText(reinterpret_cast<const ANSICHAR*>(PayloadBytes.GetData()), PayloadBytes.Num());
	const FString PayloadJson(PayloadText.Length(), PayloadText.Get());

	TSharedPtr<FJsonObject> Payload;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(PayloadJson);
	if (!FJsonSerializer::Deserialize(Reader, Payload) || !Payload.IsValid())
	{
		return true;
	}

	bool bAdmin = false;
	if (Payload->TryGetBoolField(TEXT("admin"), bAdmin))
	{
		return bAdmin;
	}
	// 불리언이 아닌 admin 필드도 위험 신호로 본다
	return Payload->HasField(TEXT("admin"));
}

// ===== 세이브 귀속 =====

ESaveOwnerFirstLoad FAuthRules::ResolveFirstLoad(bool bSwitchDownloading, const FString& OwnerPid, const FString& LastPid)
{
	if (bSwitchDownloading)
	{
		return ESaveOwnerFirstLoad::SkipRead;
	}
	if (OwnerPid.IsEmpty())
	{
		return ESaveOwnerFirstLoad::ReadUnmarked;
	}
	if (OwnerPid.Equals(LastPid, ESearchCase::CaseSensitive))
	{
		return ESaveOwnerFirstLoad::ReadOwned;
	}
	return ESaveOwnerFirstLoad::ReadAndHold;
}

ESaveOwnerAtSession FAuthRules::ResolveAtSession(const FString& OwnerPid, const FString& SessionPid, EAuthGuestOrigin Origin, bool bDeletionPending)
{
	if (OwnerPid.IsEmpty())
	{
		return ESaveOwnerAtSession::Bind;
	}
	if (OwnerPid.Equals(SessionPid, ESearchCase::CaseSensitive))
	{
		return ESaveOwnerAtSession::Keep;
	}
	// 토큰을 잃어 새로 만든 게스트는 같은 사람이다 ― 진행을 사고로 지우지 않는다. 삭제한 계정의 진행은 옮기지 않는다
	if (Origin == EAuthGuestOrigin::Rebind && !bDeletionPending)
	{
		return ESaveOwnerAtSession::Rebind;
	}
	return ESaveOwnerAtSession::Reset;
}

// ===== 전환 기록 =====

EAuthSwitchBootAction FAuthRules::ResolveSwitchAtBoot(const FAuthSwitchRecord& Switch, const FString& LastPid,
	bool bRestoreFileExists, bool bSlotExists, const FString& SlotOwnerPid)
{
	if (!Switch.IsActive())
	{
		return EAuthSwitchBootAction::None;
	}
	if (!Switch.ToPid.Equals(LastPid, ESearchCase::CaseSensitive))
	{
		return EAuthSwitchBootAction::Discard;
	}
	switch (Switch.Stage)
	{
	case EAuthSwitchStage::Downloading:
		return EAuthSwitchBootAction::ResumeDownload;
	case EAuthSwitchStage::Staged:
		return bRestoreFileExists ? EAuthSwitchBootAction::ApplyStaged : EAuthSwitchBootAction::AlreadyApplied;
	case EAuthSwitchStage::Fresh:
		return bSlotExists && SlotOwnerPid.Equals(Switch.ToPid, ESearchCase::CaseSensitive)
			? EAuthSwitchBootAction::AlreadyApplied : EAuthSwitchBootAction::ApplyFresh;
	default:
		return EAuthSwitchBootAction::None;
	}
}

FAuthTokenRecord FAuthRules::BuildSwitchCommit(const FAuthTokenRecord& Current, const FAuthTokenGrant& Grant,
	const FAuthSessionInfo& Session, const FString& FromPid)
{
	FAuthTokenRecord Next = Current;
	Next.RefreshToken = Grant.RefreshToken;
	Next.Uid = Grant.Uid;
	Next.LastPid = Session.Pid;
	Next.Provider = Session.Provider;
	Next.Switch.FromPid = FromPid;
	Next.Switch.ToPid = Session.Pid;
	Next.Switch.Stage = EAuthSwitchStage::Downloading;
	Next.Switch.Generation = 0;
	Next.GuestOrigin = EAuthGuestOrigin::None;
	Next.bDeletionPending = false;
	return Next;
}

FAuthTokenRecord FAuthRules::BuildRestoreCommit(const FAuthTokenRecord& Current, const FString& Pid)
{
	FAuthTokenRecord Next = Current;
	Next.Switch.FromPid = Pid;
	Next.Switch.ToPid = Pid;
	Next.Switch.Stage = EAuthSwitchStage::Downloading;
	Next.Switch.Generation = 0;
	return Next;
}

bool FAuthRules::IsDeletionIncompleteAtSession(bool bDeletionPending, EAuthGuestOrigin Origin, const FString& LastPid, const FString& SessionPid)
{
	// 새 게스트(삭제 뒤 새 계정)가 아니고 같은 pid 로 세션이 열렸다 ― 서버는 삭제 표식이 있으면 세션을 403 으로 막으므로 삭제가 시작되지도 않았다
	return bDeletionPending && Origin == EAuthGuestOrigin::None
		&& !LastPid.IsEmpty() && LastPid.Equals(SessionPid, ESearchCase::CaseSensitive);
}

// ===== 표시 이름 =====

FString FAuthRules::NormalizeDisplayName(const FString& Raw)
{
	FString Stripped;
	Stripped.Reserve(Raw.Len());
	for (const TCHAR Ch : Raw)
	{
		if (Ch <= 0x1F || Ch == 0x7F)
		{
			continue;
		}
		Stripped.AppendChar(Ch);
	}

	int32 Start = 0;
	int32 End = Stripped.Len();
	while (Start < End && Stripped[Start] == TEXT(' '))
	{
		++Start;
	}
	while (End > Start && Stripped[End - 1] == TEXT(' '))
	{
		--End;
	}

	FString Normalized;
	Normalized.Reserve(End - Start);
	bool bPreviousSpace = false;
	for (int32 Index = Start; Index < End; ++Index)
	{
		const TCHAR Ch = Stripped[Index];
		const bool bSpace = Ch == TEXT(' ');
		if (bSpace && bPreviousSpace)
		{
			continue;
		}
		bPreviousSpace = bSpace;
		Normalized.AppendChar(Ch);
	}
	return Normalized;
}

int32 FAuthRules::CountCodepoints(const FString& Text)
{
	int32 Count = 0;
	for (int32 Index = 0; Index < Text.Len(); ++Index)
	{
		const uint32 Unit = static_cast<uint32>(Text[Index]);
		if (Unit >= 0xD800 && Unit <= 0xDBFF && Index + 1 < Text.Len())
		{
			const uint32 Next = static_cast<uint32>(Text[Index + 1]);
			if (Next >= 0xDC00 && Next <= 0xDFFF)
			{
				++Index;
			}
		}
		++Count;
	}
	return Count;
}

bool FAuthRules::ContainsReservedDisplayName(const FString& Normalized)
{
	// 허용 문자만 남은 이름에서 서버의 NFKC·소문자 접기 = ASCII 소문자화다(한글 완성형은 NFKC 에서 그대로)
	FString Folded = Normalized;
	for (int32 Index = 0; Index < Folded.Len(); ++Index)
	{
		const TCHAR Ch = Folded[Index];
		if (Ch >= TEXT('A') && Ch <= TEXT('Z'))
		{
			Folded[Index] = static_cast<TCHAR>(Ch - TEXT('A') + TEXT('a'));
		}
	}

	static const TCHAR* const AsciiParts[] = { TEXT("gm"), TEXT("admin"), TEXT("system") };
	for (const TCHAR* Part : AsciiParts)
	{
		const int32 PartLen = FCString::Strlen(Part);
		int32 From = 0;
		while (From <= Folded.Len() - PartLen)
		{
			const int32 At = Folded.Find(Part, ESearchCase::CaseSensitive, ESearchDir::FromStart, From);
			if (At == INDEX_NONE)
			{
				break;
			}
			const bool bLeftBoundary = At == 0 || !AuthRulesIsAsciiLower(Folded[At - 1]);
			const int32 After = At + PartLen;
			const bool bRightBoundary = After >= Folded.Len() || !AuthRulesIsAsciiLower(Folded[After]);
			if (bLeftBoundary && bRightBoundary)
			{
				return true;
			}
			From = At + 1;
		}
	}

	const FString Basis = Folded.Replace(TEXT(" "), TEXT(""));
	static const TCHAR* const HangulParts[] = { TEXT("운영자"), TEXT("관리자"), TEXT("운영팀"), TEXT("시스템") };
	for (const TCHAR* Part : HangulParts)
	{
		if (Basis.Contains(Part, ESearchCase::CaseSensitive))
		{
			return true;
		}
	}
	return false;
}

EDisplayNameReject FAuthRules::PrecheckDisplayName(const FString& Raw, FString& OutNormalized)
{
	OutNormalized = NormalizeDisplayName(Raw);
	const int32 Length = CountCodepoints(OutNormalized);
	if (Length < DisplayNameMinCodepoints || Length > DisplayNameMaxCodepoints)
	{
		return EDisplayNameReject::Length;
	}
	for (const TCHAR Ch : OutNormalized)
	{
		if (!AuthRulesIsAllowedNameChar(Ch))
		{
			return EDisplayNameReject::Chars;
		}
	}
	if (ContainsReservedDisplayName(OutNormalized))
	{
		return EDisplayNameReject::Reserved;
	}
	return EDisplayNameReject::None;
}

EDisplayNameReject FAuthRules::DisplayNameRejectFromReason(const FString& Reason)
{
	if (Reason == TEXT("length"))   return EDisplayNameReject::Length;
	if (Reason == TEXT("chars"))    return EDisplayNameReject::Chars;
	if (Reason == TEXT("reserved")) return EDisplayNameReject::Reserved;
	return EDisplayNameReject::None;
}

const TCHAR* FAuthRules::LexDisplayNameReject(EDisplayNameReject Reject)
{
	switch (Reject)
	{
	case EDisplayNameReject::Length:   return TEXT("length");
	case EDisplayNameReject::Chars:    return TEXT("chars");
	case EDisplayNameReject::Reserved: return TEXT("reserved");
	default:                           return TEXT("");
	}
}

FText FAuthRules::DisplayNameRejectText(EDisplayNameReject Reject)
{
	switch (Reject)
	{
	case EDisplayNameReject::Length:
		return NSLOCTEXT("Profile", "NameRejectLength", "닉네임은 3~20자로 정해 주세요.");
	case EDisplayNameReject::Chars:
		return NSLOCTEXT("Profile", "NameRejectChars", "닉네임에는 한글·영문·숫자·공백·_·- 만 쓸 수 있습니다.");
	case EDisplayNameReject::Reserved:
		return NSLOCTEXT("Profile", "NameRejectReserved", "운영자로 오해될 수 있는 단어는 닉네임에 쓸 수 없습니다.");
	default:
		return FText::GetEmpty();
	}
}

// ===== 계정 삭제 =====

EAccountDeleteOutcome FAuthRules::ClassifyAccountDeleteResponse(int32 HttpStatus, bool bOk, const FString& Code)
{
	if (bOk && HttpStatus >= 200 && HttpStatus < 300)
	{
		return EAccountDeleteOutcome::Deleted;
	}
	// 확인 문자열·형식(400), 빌드 게이트·이 계정의 주인이 아님(403) ― 서버는 아무것도 지우지 않았다
	if (HttpStatus == 400 || HttpStatus == 403)
	{
		return EAccountDeleteOutcome::Rejected;
	}
	// 그 밖(전송 실패·401·408·429·5xx·점검 503)은 서버가 어디까지 지웠는지 모른다 ― 삭제 표식을 남긴다
	return EAccountDeleteOutcome::Retryable;
}

const TCHAR* FAuthRules::LexAccountDeleteOutcome(EAccountDeleteOutcome Outcome)
{
	switch (Outcome)
	{
	case EAccountDeleteOutcome::Deleted:  return TEXT("deleted");
	case EAccountDeleteOutcome::Rejected: return TEXT("rejected");
	default:                              return TEXT("retryable");
	}
}

// ===== 화면 판단 =====

EAuthSwitchWarning FAuthRules::SwitchWarningFor(bool bFromGoogle, bool bCloudBackupUsable)
{
	if (!bFromGoogle)
	{
		return EAuthSwitchWarning::GuestProgressLost;
	}
	return bCloudBackupUsable ? EAuthSwitchWarning::GoogleProgressKept : EAuthSwitchWarning::GoogleNotBackedUp;
}

bool FAuthRules::ShouldOfferLinkBanner(EAuthAccountKind Kind, bool bGoogleSupported, int64 GuestSinceUnix, int64 NowUnix)
{
	if (Kind != EAuthAccountKind::Guest || !bGoogleSupported || GuestSinceUnix <= 0)
	{
		return false;
	}
	const int64 Age = NowUnix - GuestSinceUnix;
	return Age >= 0 && Age < LinkBannerWindowSeconds;
}

EAuthConnectionState FAuthRules::ResolveConnectionState(const FAuthConnectionInputs& In)
{
	if (In.bLocal)                  return EAuthConnectionState::Local;
	if (In.bHalted)                 return EAuthConnectionState::RestartPending;
	if (In.bBanned)                 return EAuthConnectionState::Banned;
	if (In.bAwaitingGoogleRelogin)  return EAuthConnectionState::GoogleRelogin;
	if (In.bGuestProviderDisabled)  return EAuthConnectionState::GuestUnavailable;
	if (In.bReady)                  return EAuthConnectionState::Ready;
	if (In.bFailureLocked)          return EAuthConnectionState::Retrying;
	return EAuthConnectionState::Connecting;
}

const TCHAR* FAuthRules::LexConnectionState(EAuthConnectionState State)
{
	switch (State)
	{
	case EAuthConnectionState::Local:            return TEXT("local");
	case EAuthConnectionState::Connecting:       return TEXT("connecting");
	case EAuthConnectionState::Ready:            return TEXT("ready");
	case EAuthConnectionState::Retrying:         return TEXT("retrying");
	case EAuthConnectionState::GuestUnavailable: return TEXT("guest-unavailable");
	case EAuthConnectionState::GoogleRelogin:    return TEXT("google-relogin");
	case EAuthConnectionState::Banned:           return TEXT("banned");
	default:                                     return TEXT("restart-pending");
	}
}
