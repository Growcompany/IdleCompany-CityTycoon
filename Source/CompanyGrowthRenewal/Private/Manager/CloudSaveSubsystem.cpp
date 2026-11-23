// Fill out your copyright notice in the Description page of Project Settings.

#include "Manager/CloudSaveSubsystem.h"

#include "Enum/ResourceType.h"
#include "Global/CGDevSettings.h"
#include "Manager/CloudEconomySubsystem.h"
#include "Manager/FirebaseAuthSubsystem.h"
#include "Manager/GameClockSubsystem.h"
#include "Manager/ResourceItemManager.h"
#include "Manager/SaveLoadManager.h"
#include "Utils/CGTimerUtils.h"
#include "Utils/CloudHttp.h"

#include "Dom/JsonObject.h"
#include "Engine/GameInstance.h"
#include "Misc/CoreDelegates.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "TimerManager.h"

namespace
{
	const TCHAR* const CloudSaveLogTag = TEXT("CloudSave");
	// 세이브 본문(최대 수백 KB)을 오가는 요청 ― 기본 15초로는 느린 회선에서 잘린다
	constexpr float CloudSaveBodyTimeoutSeconds = 60.0f;

	// 익명 네임스페이스라도 유니티 빌드에서 같은 blob 에 묶이면 전역처럼 충돌한다 - 파일별 고유 이름을 쓴다
	FString SerializeCloudSaveJson(const TSharedRef<FJsonObject>& JsonObject)
	{
		FString Serialized;
		const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Serialized);
		FJsonSerializer::Serialize(JsonObject, Writer);
		return Serialized;
	}

	// 사용자·시스템이 직접 부른 업로드만 건너뜀을 크게 남긴다 ― 주기 검사는 1분마다라 Verbose
	bool CloudSaveIsExplicitReason(const FString& Reason)
	{
		return Reason != TEXT("interval");
	}
}

const TCHAR* LexToString(ECloudBackupState State)
{
	switch (State)
	{
	case ECloudBackupState::NotEligible: return TEXT("not-eligible");
	case ECloudBackupState::Checking:    return TEXT("checking");
	case ECloudBackupState::UpToDate:    return TEXT("up-to-date");
	case ECloudBackupState::Pending:     return TEXT("pending");
	case ECloudBackupState::Uploading:   return TEXT("uploading");
	case ECloudBackupState::Conflict:    return TEXT("conflict");
	default:                             return TEXT("blocked");
	}
}

// ============================================================================
// 수명
// ============================================================================

void UCloudSaveSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Collection.InitializeDependency<UFirebaseAuthSubsystem>();
	Collection.InitializeDependency<USaveLoadManager>();

	UGameInstance* GI = GetGameInstance();
	if (UFirebaseAuthSubsystem* Auth = GI->GetSubsystem<UFirebaseAuthSubsystem>())
	{
		Auth->OnAuthReady.AddUObject(this, &UCloudSaveSubsystem::HandleAuthReady);
		Auth->OnGoogleLinked.AddUObject(this, &UCloudSaveSubsystem::HandleGoogleLinked);
	}
	if (USaveLoadManager* SaveMgr = GI->GetSubsystem<USaveLoadManager>())
	{
		SaveMgr->OnSaveCommittedToDisk.AddUObject(this, &UCloudSaveSubsystem::HandleSaveCommitted);
	}
	// 백그라운드 진입 때는 보내지 않는다(Android 가 요청을 끊는다) ― 복귀하면 다음 검사가 이어 간다
	EnterBackgroundHandle = FCoreDelegates::ApplicationWillEnterBackgroundDelegate.AddUObject(this, &UCloudSaveSubsystem::HandleEnterBackground);
	EnterForegroundHandle = FCoreDelegates::ApplicationHasEnteredForegroundDelegate.AddUObject(this, &UCloudSaveSubsystem::HandleEnterForeground);

	GI->GetTimerManager().SetTimer(PolicyTimerHandle, this, &UCloudSaveSubsystem::HandlePolicyTimer,
		FCloudSaveRules::PolicyCheckSeconds, /*bLoop=*/true);
}

void UCloudSaveSubsystem::Deinitialize()
{
	FCoreDelegates::ApplicationWillEnterBackgroundDelegate.Remove(EnterBackgroundHandle);
	FCoreDelegates::ApplicationHasEnteredForegroundDelegate.Remove(EnterForegroundHandle);
	EnterBackgroundHandle.Reset();
	EnterForegroundHandle.Reset();

	if (UGameInstance* GI = GetGameInstance())
	{
		if (FTimerManager* Timers = CGTimer::GetLive(GI))
		{
			Timers->ClearTimer(PolicyTimerHandle);
		}
		if (UFirebaseAuthSubsystem* Auth = GI->GetSubsystem<UFirebaseAuthSubsystem>())
		{
			Auth->OnAuthReady.RemoveAll(this);
			Auth->OnGoogleLinked.RemoveAll(this);
		}
		if (USaveLoadManager* SaveMgr = GI->GetSubsystem<USaveLoadManager>())
		{
			SaveMgr->OnSaveCommittedToDisk.RemoveAll(this);
		}
	}
	Super::Deinitialize();
}

// ============================================================================
// 상태
// ============================================================================

bool UCloudSaveSubsystem::IsLocalOnly() const
{
	return UCGDevSettings::IsOfflineMode();
}

int64 UCloudSaveSubsystem::NowUnix() const
{
	const UGameClockSubsystem* Clock = GetGameInstance()->GetSubsystem<UGameClockSubsystem>();
	if (Clock && Clock->IsServerTimeValid())
	{
		return Clock->GetServerNowUnix();
	}
	return FDateTime::UtcNow().ToUnixTimestamp();
}

void UCloudSaveSubsystem::SetState(ECloudBackupState NewState)
{
	const int64 PreviousGeneration = Status.LocalGeneration;
	if (USaveLoadManager* SaveMgr = GetGameInstance()->GetSubsystem<USaveLoadManager>())
	{
		Status.LocalGeneration = SaveMgr->GetCloudBaseGeneration();
	}
	// 1분 검사가 같은 상태를 매번 다시 방송하지 않게 ― 상태·세대가 바뀔 때만 알린다
	if (Status.State == NewState && Status.LocalGeneration == PreviousGeneration)
	{
		return;
	}
	if (Status.State != NewState)
	{
		UE_LOG(LogTemp, Log, TEXT("[CloudSave] state=%s"), LexToString(NewState));
	}
	Status.State = NewState;
	OnBackupStatusChanged.Broadcast();
}

void UCloudSaveSubsystem::RefreshIdleState()
{
	if (Status.State == ECloudBackupState::Conflict)
	{
		return;
	}
	if (bBlocked)
	{
		SetState(ECloudBackupState::Blocked);
		return;
	}
	const UFirebaseAuthSubsystem* Auth = GetGameInstance()->GetSubsystem<UFirebaseAuthSubsystem>();
	if (IsLocalOnly() || !Auth || Auth->GetAccountKind() != EAuthAccountKind::Google)
	{
		SetState(ECloudBackupState::NotEligible);
		return;
	}
	if (!bMetaChecked)
	{
		SetState(ECloudBackupState::Checking);
		return;
	}
	if (bUploadInFlight)
	{
		SetState(ECloudBackupState::Uploading);
		return;
	}
	const bool bDirty = CommitSerial != UploadedCommitSerial;
	SetState(bDirty || Status.bForceNext ? ECloudBackupState::Pending : ECloudBackupState::UpToDate);
}

bool UCloudSaveSubsystem::HasUsableBackup() const
{
	return bMetaChecked && !bBlocked && Status.Remote.bExists && Status.State != ECloudBackupState::Conflict;
}

void UCloudSaveSubsystem::ResetForAccount(const FString& Pid)
{
	if (MetaCheckedPid.Equals(Pid, ESearchCase::CaseSensitive))
	{
		return;
	}
	MetaCheckedPid.Reset();
	bMetaChecked = false;
	bBlocked = false;
	bConflictRetryUsed = false;
	UploadReasonAfterMeta.Reset();
	LastUploadedUnix = 0;
	LastSentSavedAtUnix = 0;
	FailureCount = 0;
	RetryAfterUnix = 0;
	UploadedCommitSerial = CommitSerial;
	Status = FCloudBackupStatus();
}

FString UCloudSaveSubsystem::DescribeStatusForDebug() const
{
	return FString::Printf(
		TEXT("state=%s gen=%lld remote=%s(%lld) lastUpload=%lld dirty=%d force=%d blocked=%d failures=%d retryAfter=%lld bg=%d error=%s"),
		LexToString(Status.State), Status.LocalGeneration,
		Status.bRemoteKnown ? (Status.Remote.bExists ? TEXT("exists") : TEXT("none")) : TEXT("unknown"), Status.Remote.Generation,
		LastUploadedUnix, CommitSerial != UploadedCommitSerial ? 1 : 0, Status.bForceNext ? 1 : 0, bBlocked ? 1 : 0,
		FailureCount, RetryAfterUnix, bInBackground ? 1 : 0,
		Status.LastErrorCode.IsEmpty() ? TEXT("-") : *Status.LastErrorCode);
}

// ============================================================================
// 계기
// ============================================================================

void UCloudSaveSubsystem::HandleAuthReady(bool bReady)
{
	const UFirebaseAuthSubsystem* Auth = GetGameInstance()->GetSubsystem<UFirebaseAuthSubsystem>();
	if (!bReady || !Auth || IsLocalOnly())
	{
		RefreshIdleState();
		return;
	}
	if (Auth->GetAccountKind() != EAuthAccountKind::Google)
	{
		RefreshIdleState();
		return;
	}
	ResetForAccount(Auth->GetPid());
	// 세션 직후 메타 1회(설계 §6.3) ― 인증 준비는 50분 선갱신마다 다시 오므로 계정당 한 번만
	if (!bMetaChecked)
	{
		CheckRemoteMeta(FString());
		return;
	}
	RefreshIdleState();
}

void UCloudSaveSubsystem::HandleGoogleLinked()
{
	const UFirebaseAuthSubsystem* Auth = GetGameInstance()->GetSubsystem<UFirebaseAuthSubsystem>();
	if (!Auth || IsLocalOnly())
	{
		return;
	}
	// 진짜 연결 직후 1회(설계 §6.3 ①) ― 메타를 먼저 본다(이 계정 계보가 아닌 세대를 이어받은 세이브면 0 부터)
	ResetForAccount(Auth->GetPid());
	CheckRemoteMeta(TEXT("link"));
}

void UCloudSaveSubsystem::HandleSaveCommitted()
{
	++CommitSerial;
	if (Status.State == ECloudBackupState::UpToDate)
	{
		RefreshIdleState();
	}
}

void UCloudSaveSubsystem::HandleEnterBackground()
{
	bInBackground = true;
}

void UCloudSaveSubsystem::HandleEnterForeground()
{
	bInBackground = false;
}

void UCloudSaveSubsystem::HandlePolicyTimer()
{
	if (IsLocalOnly())
	{
		return;
	}
	const UFirebaseAuthSubsystem* Auth = GetGameInstance()->GetSubsystem<UFirebaseAuthSubsystem>();
	if (!Auth || Auth->GetAccountKind() != EAuthAccountKind::Google || !Auth->IsAuthReady())
	{
		RefreshIdleState();
		return;
	}
	if (!bMetaChecked)
	{
		// 메타 확인이 실패했다 ― 물러난 시각이 지나면 다시
		if (!bMetaInFlight && !bInBackground && NowUnix() >= RetryAfterUnix)
		{
			CheckRemoteMeta(FString());
		}
		return;
	}
	const bool bDirty = CommitSerial != UploadedCommitSerial;
	if (Status.bForceNext)
	{
		StartUpload(TEXT("keep"));
		return;
	}
	if (FCloudSaveRules::IsIntervalUploadDue(bDirty, NowUnix(), LastUploadedUnix))
	{
		StartUpload(TEXT("interval"));
		return;
	}
	RefreshIdleState();
}

// ============================================================================
// 메타 · 충돌 (설계 §6.3 · J26)
// ============================================================================

void UCloudSaveSubsystem::CheckRemoteMeta(const FString& UploadReason)
{
	if (!UploadReason.IsEmpty())
	{
		UploadReasonAfterMeta = UploadReason;
	}
	if (bMetaInFlight || IsLocalOnly())
	{
		return;
	}
	UFirebaseAuthSubsystem* Auth = GetGameInstance()->GetSubsystem<UFirebaseAuthSubsystem>();
	if (!Auth || Auth->GetIdToken().IsEmpty() || Auth->GetAccountKind() != EAuthAccountKind::Google)
	{
		return;
	}

	bMetaInFlight = true;
	SetState(ECloudBackupState::Checking);

	FCloudRequest Request;
	Request.Verb = TEXT("GET");
	Request.Path = TEXT("/save/backup?meta=1");
	Request.IdToken = Auth->GetIdToken();
	Request.Tag = CloudSaveLogTag;
	Request.Action = TEXT("meta");

	const FString RequestPid = Auth->GetPid();
	TWeakObjectPtr<UCloudSaveSubsystem> WeakSelf(this);
	FCloudHttp::Send(Request, [WeakSelf, RequestPid](const FCloudResponse& Response)
	{
		UCloudSaveSubsystem* Self = WeakSelf.Get();
		if (!Self)
		{
			return;
		}
		Self->bMetaInFlight = false;
		UFirebaseAuthSubsystem* ResponseAuth = Self->GetGameInstance()->GetSubsystem<UFirebaseAuthSubsystem>();
		// 응답 사이에 계정이 바뀌었으면(전환) 그 결과는 이 계정 것이 아니다
		if (!ResponseAuth || !ResponseAuth->GetPid().Equals(RequestPid, ESearchCase::CaseSensitive))
		{
			return;
		}

		if (Response.HttpStatus == 401)
		{
			UE_LOG(LogTemp, Warning, TEXT("[CloudSave] meta fail code=%s http=401 ― 인증 복구 뒤 다시"), *Response.Code);
			ResponseAuth->NotifyAuthRejected(Response.Code, [WeakSelf](bool bRecovered)
			{
				if (UCloudSaveSubsystem* Retry = WeakSelf.Get(); Retry && bRecovered)
				{
					Retry->CheckRemoteMeta(FString());
				}
			});
			return;
		}

		FCloudBackupMeta Remote;
		if (!Response.bOk || !Response.Result.IsValid() || !FCloudSaveRules::ParseMeta(*Response.Result, Remote))
		{
			++Self->FailureCount;
			Self->RetryAfterUnix = Self->NowUnix() + FCloudSaveRules::RetryDelaySeconds(Self->FailureCount);
			Self->Status.LastErrorCode = Response.Code.IsEmpty() ? FString::Printf(TEXT("HTTP_%d"), Response.HttpStatus) : Response.Code;
			UE_LOG(LogTemp, Warning, TEXT("[CloudSave] meta fail code=%s http=%d ― %lld초 뒤 다시 확인(그때까지 올리지 않는다)"),
				*Self->Status.LastErrorCode, Response.HttpStatus, Self->RetryAfterUnix - Self->NowUnix());
			Self->RefreshIdleState();
			return;
		}
		ResponseAuth->NotifyAuthAccepted();
		Self->FailureCount = 0;
		Self->RetryAfterUnix = 0;
		Self->Status.LastErrorCode.Reset();
		Self->MetaCheckedPid = RequestPid;
		Self->ApplyRemoteMeta(Remote);
	});
}

void UCloudSaveSubsystem::ApplyRemoteMeta(const FCloudBackupMeta& Remote)
{
	USaveLoadManager* SaveMgr = GetGameInstance()->GetSubsystem<USaveLoadManager>();
	if (!SaveMgr)
	{
		return;
	}
	const int64 LocalGeneration = SaveMgr->GetCloudBaseGeneration();
	const int64 LocalSavedAt = SaveMgr->GetCommittedSlotSavedAtUnix();
	const ECloudMetaVerdict Verdict = FCloudSaveRules::ResolveRemoteMeta(LocalGeneration, Remote, LocalSavedAt, LastSentSavedAtUnix);
	UE_LOG(LogTemp, Log, TEXT("[CloudSave] meta ok verdict=%s local=%lld remote=%lld exists=%d"),
		FCloudSaveRules::LexMetaVerdict(Verdict), LocalGeneration, Remote.Generation, Remote.bExists ? 1 : 0);

	bMetaChecked = true;
	Status.bRemoteKnown = true;
	Status.Remote = Remote;

	switch (Verdict)
	{
	case ECloudMetaVerdict::AdoptOwnUpload:
		UE_LOG(LogTemp, Log, TEXT("[CloudSave] 서버 백업은 이 기기가 올린 것이다 ― 세대만 %lld 로 따라간다"), Remote.Generation);
		SaveMgr->SetCloudBaseGeneration(Remote.Generation);
		break;
	case ECloudMetaVerdict::RemoteMissing:
		UE_LOG(LogTemp, Warning, TEXT("[CloudSave] 서버 백업이 없는데 세이브가 세대 %lld 를 이어받았다 ― 0 부터 다시 잇는다"), LocalGeneration);
		SaveMgr->SetCloudBaseGeneration(0);
		break;
	case ECloudMetaVerdict::Conflict:
		UploadReasonAfterMeta.Reset();
		EnterConflict(Remote);
		return;
	default:
		break;
	}

	LastUploadedUnix = Remote.bExists ? Remote.UploadedAtUnix : 0;
	// 지난 실행이 올리기 전에 끝났으면 디스크 세이브가 서버 백업보다 새것이다 ― 다음 주기에 올린다
	if (LocalSavedAt > 0 && (!Remote.bExists || Remote.SavedAtUnix != LocalSavedAt))
	{
		++CommitSerial;
	}

	const FString Reason = MoveTemp(UploadReasonAfterMeta);
	UploadReasonAfterMeta.Reset();
	if (!Reason.IsEmpty())
	{
		StartUpload(Reason);
		return;
	}
	RefreshIdleState();
}

void UCloudSaveSubsystem::EnterConflict(const FCloudBackupMeta& Remote)
{
	Status.bRemoteKnown = true;
	Status.Remote = Remote;
	Status.bForceNext = false;
	UE_LOG(LogTemp, Warning, TEXT("[CloudSave] conflict local=%lld remote=%lld savedAt=%lld ― 다른 진행이 클라우드에 있다. 결정 전까지 올리지 않는다"),
		Status.LocalGeneration, Remote.Generation, Remote.SavedAtUnix);
	SetState(ECloudBackupState::Conflict);
	if (UFirebaseAuthSubsystem* Auth = GetGameInstance()->GetSubsystem<UFirebaseAuthSubsystem>())
	{
		Auth->PresentCloudConflictNotice(Remote);
	}
}

void UCloudSaveSubsystem::ResolveConflict(bool bLoadRemote)
{
	if (Status.State != ECloudBackupState::Conflict)
	{
		return;
	}
	if (bLoadRemote)
	{
		UFirebaseAuthSubsystem* Auth = GetGameInstance()->GetSubsystem<UFirebaseAuthSubsystem>();
		if (!Auth || !Auth->BeginCloudRestore())
		{
			UE_LOG(LogTemp, Warning, TEXT("[CloudSave] 불러오기를 시작하지 못했다 ― 충돌 상태 그대로"));
		}
		return;
	}
	// 이 기기 진행 유지 ― 다음 업로드가 세대를 무시하고 덮는다. 사용자가 고른 것이므로 기다리지 않고 바로 보낸다
	UE_LOG(LogTemp, Warning, TEXT("[CloudSave] 이 기기 진행을 유지한다 ― 클라우드 세대 %lld 를 덮어쓴다(force)"), Status.Remote.Generation);
	Status.bForceNext = true;
	bConflictRetryUsed = false;
	FailureCount = 0;
	RetryAfterUnix = 0;
	SetState(ECloudBackupState::Pending);
	StartUpload(TEXT("keep"));
}

void UCloudSaveSubsystem::ReofferConflict()
{
	if (Status.State != ECloudBackupState::Conflict)
	{
		return;
	}
	if (UFirebaseAuthSubsystem* Auth = GetGameInstance()->GetSubsystem<UFirebaseAuthSubsystem>())
	{
		Auth->PresentCloudConflictNotice(Status.Remote);
	}
}

// ============================================================================
// 업로드 (설계 §6.2 · §6.3)
// ============================================================================

ECloudUploadBlock UCloudSaveSubsystem::EvaluateGate() const
{
	const UGameInstance* GI = GetGameInstance();
	const UFirebaseAuthSubsystem* Auth = GI ? GI->GetSubsystem<UFirebaseAuthSubsystem>() : nullptr;
	const USaveLoadManager* SaveMgr = GI ? GI->GetSubsystem<USaveLoadManager>() : nullptr;

	FCloudUploadGateInputs In;
	In.Kind = (IsLocalOnly() || !Auth) ? EAuthAccountKind::None : Auth->GetAccountKind();
	In.bSignedIn = Auth && Auth->IsAuthReady() && !Auth->GetIdToken().IsEmpty() && !Auth->GetPid().IsEmpty();
	In.bSaveFrozen = !SaveMgr || SaveMgr->IsCloudBackupBlocked();
	In.bInBackground = bInBackground;
	In.bMetaChecked = bMetaChecked && Auth && MetaCheckedPid.Equals(Auth->GetPid(), ESearchCase::CaseSensitive);
	In.bConflict = Status.State == ECloudBackupState::Conflict;
	In.bBlocked = bBlocked;
	In.bInFlight = bUploadInFlight || bMetaInFlight;
	In.NowUnix = NowUnix();
	In.RetryAfterUnix = RetryAfterUnix;
	return FCloudSaveRules::EvaluateUploadGate(In);
}

bool UCloudSaveSubsystem::RequestUploadNow(const TCHAR* Reason)
{
	const FString ReasonText = Reason ? FString(Reason) : FString(TEXT("now"));
	if (!bMetaChecked)
	{
		CheckRemoteMeta(ReasonText);
		return false;
	}
	// 사용자 계기는 물러남을 기다리지 않는다(서버 쓰로틀이 60초 안 재요청을 거른다)
	RetryAfterUnix = 0;
	return StartUpload(ReasonText);
}

bool UCloudSaveSubsystem::StartUpload(const FString& Reason)
{
	const ECloudUploadBlock Block = EvaluateGate();
	if (Block != ECloudUploadBlock::None)
	{
		if (CloudSaveIsExplicitReason(Reason))
		{
			UE_LOG(LogTemp, Log, TEXT("[CloudSave] upload skip reason=%s block=%s"), *Reason, FCloudSaveRules::LexUploadBlock(Block));
		}
		else
		{
			UE_LOG(LogTemp, Verbose, TEXT("[CloudSave] upload skip reason=%s block=%s"), *Reason, FCloudSaveRules::LexUploadBlock(Block));
		}
		RefreshIdleState();
		return false;
	}

	UGameInstance* GI = GetGameInstance();
	UFirebaseAuthSubsystem* Auth = GI->GetSubsystem<UFirebaseAuthSubsystem>();
	USaveLoadManager* SaveMgr = GI->GetSubsystem<USaveLoadManager>();
	TArray<uint8> SlotBytes;
	int64 SavedAtUnix = 0;
	if (!SaveMgr->ReadCommittedSlot(SlotBytes, SavedAtUnix))
	{
		UE_LOG(LogTemp, Log, TEXT("[CloudSave] upload skip reason=%s block=no-slot ― 아직 디스크에 커밋된 세이브가 없다"), *Reason);
		RefreshIdleState();
		return false;
	}

	FCloudSaveEncoded Encoded;
	FString EncodeError;
	if (!FCloudSaveRules::EncodeUpload(SlotBytes, Encoded, EncodeError))
	{
		// 압축이 안 되는 최악의 세이브만 넘는다(설계 §6.2 크기 근거) ― 그때는 Cloud Storage 로 옮길 때다
		UE_LOG(LogTemp, Error, TEXT("[CloudSave] upload fail reason=%s code=SAVE_TOO_LARGE bytes=%d ― %s. 이 실행에서는 더 올리지 않는다"),
			*Reason, SlotBytes.Num(), *EncodeError);
		bBlocked = true;
		Status.LastErrorCode = TEXT("SAVE_TOO_LARGE");
		SetState(ECloudBackupState::Blocked);
		return false;
	}

	const int64 BaseGeneration = SaveMgr->GetCloudBaseGeneration();
	const int32 HqLevel = FMath::Max(0, SaveMgr->GetHQLevel());
	int64 MarketCap = 0;
	if (const UResourceItemManager* ResourceMgr = GI->GetSubsystem<UResourceItemManager>())
	{
		MarketCap = FMath::Max<int64>(0, ResourceMgr->GetResourceAmount(EResourceType::MarketCap));
	}

	const TSharedRef<FJsonObject> Summary = MakeShared<FJsonObject>();
	Summary->SetNumberField(TEXT("hqLevel"), HqLevel);
	Summary->SetStringField(TEXT("marketCapStr"), FString::Printf(TEXT("%lld"), MarketCap));
	const TSharedRef<FJsonObject> JsonBody = MakeShared<FJsonObject>();
	JsonBody->SetStringField(TEXT("data"), Encoded.DataBase64);
	JsonBody->SetStringField(TEXT("sha1"), Encoded.Sha1Hex);
	JsonBody->SetNumberField(TEXT("rawBytes"), static_cast<double>(Encoded.RawBytes));
	JsonBody->SetNumberField(TEXT("savedAtUnix"), static_cast<double>(FMath::Max<int64>(0, SavedAtUnix)));
	JsonBody->SetNumberField(TEXT("baseGeneration"), static_cast<double>(BaseGeneration));
	if (Status.bForceNext)
	{
		JsonBody->SetBoolField(TEXT("force"), true);
	}
	JsonBody->SetObjectField(TEXT("summary"), Summary);

	FCloudRequest Request;
	Request.Verb = TEXT("PUT");
	Request.Path = TEXT("/save/backup");
	Request.Body = SerializeCloudSaveJson(JsonBody);
	Request.IdToken = Auth->GetIdToken();
	Request.Tag = CloudSaveLogTag;
	Request.Action = TEXT("upload");
	Request.TimeoutSeconds = CloudSaveBodyTimeoutSeconds;

	FCloudBackupMeta Sent;
	Sent.bExists = true;
	Sent.SavedAtUnix = SavedAtUnix;
	Sent.RawBytes = Encoded.RawBytes;
	Sent.HqLevel = HqLevel;
	Sent.MarketCapStr = FString::Printf(TEXT("%lld"), MarketCap);
	Sent.Generation = BaseGeneration;

	bUploadInFlight = true;
	LastSentSavedAtUnix = SavedAtUnix;
	const int32 SentCommitSerial = CommitSerial;
	SetState(ECloudBackupState::Uploading);
	UE_LOG(LogTemp, Log, TEXT("[CloudSave] upload send reason=%s bytes=%lld base=%lld force=%d"),
		*Reason, Encoded.RawBytes, BaseGeneration, Status.bForceNext ? 1 : 0);

	TWeakObjectPtr<UCloudSaveSubsystem> WeakSelf(this);
	FCloudHttp::Send(Request, [WeakSelf, Reason, Sent, SentCommitSerial](const FCloudResponse& Response)
	{
		if (UCloudSaveSubsystem* Self = WeakSelf.Get())
		{
			Self->HandleUploadResponse(Response, Reason, Sent, SentCommitSerial);
		}
	});
	return true;
}

void UCloudSaveSubsystem::HandleUploadResponse(const FCloudResponse& Response, const FString& Reason, const FCloudBackupMeta& Sent, int32 SentCommitSerial)
{
	bUploadInFlight = false;
	UFirebaseAuthSubsystem* Auth = GetGameInstance()->GetSubsystem<UFirebaseAuthSubsystem>();
	bool bAccepted = false;
	int64 Generation = 0;
	if (!Response.bOk || !Response.Result.IsValid() || !FCloudSaveRules::ParseUploadResult(*Response.Result, bAccepted, Generation))
	{
		HandleUploadFailure(Response, Reason);
		return;
	}

	if (Auth)
	{
		Auth->NotifyAuthAccepted();
	}
	FailureCount = 0;
	Status.LastErrorCode.Reset();
	bConflictRetryUsed = false;

	if (!bAccepted)
	{
		// 서버 쓰로틀(60초 안 재요청) ― 쓰지 않았다. 세대는 그대로이니 물러났다가 다시
		RetryAfterUnix = NowUnix() + FCloudSaveRules::ServerThrottleSeconds;
		UE_LOG(LogTemp, Log, TEXT("[CloudSave] upload ok reason=%s bytes=%lld accepted=0 generation=%lld"), *Reason, Sent.RawBytes, Generation);
		RefreshIdleState();
		return;
	}

	RetryAfterUnix = 0;
	Status.bForceNext = false;
	UploadedCommitSerial = SentCommitSerial;
	LastUploadedUnix = Response.ServerTime > 0 ? Response.ServerTime : NowUnix();
	if (USaveLoadManager* SaveMgr = GetGameInstance()->GetSubsystem<USaveLoadManager>())
	{
		SaveMgr->SetCloudBaseGeneration(Generation);
	}
	Status.bRemoteKnown = true;
	Status.Remote = Sent;
	Status.Remote.Generation = Generation;
	Status.Remote.UploadedAtUnix = LastUploadedUnix;
	UE_LOG(LogTemp, Log, TEXT("[CloudSave] upload ok reason=%s bytes=%lld accepted=1 generation=%lld"), *Reason, Sent.RawBytes, Generation);
	RefreshIdleState();
}

void UCloudSaveSubsystem::HandleUploadFailure(const FCloudResponse& Response, const FString& Reason)
{
	const FString Code = Response.Code.IsEmpty() ? FString::Printf(TEXT("HTTP_%d"), Response.HttpStatus) : Response.Code;
	Status.LastErrorCode = Code;
	UE_LOG(LogTemp, Warning, TEXT("[CloudSave] upload fail reason=%s code=%s http=%d"), *Reason, *Code, Response.HttpStatus);

	UGameInstance* GI = GetGameInstance();
	UFirebaseAuthSubsystem* Auth = GI->GetSubsystem<UFirebaseAuthSubsystem>();
	switch (FCloudSaveRules::ClassifyUploadFailure(Response.HttpStatus, Response.Code))
	{
	case ECloudUploadFailure::AuthRetry:
	{
		TWeakObjectPtr<UCloudSaveSubsystem> WeakSelf(this);
		const bool bScheduled = Auth && Auth->NotifyAuthRejected(Response.Code, [WeakSelf, Reason](bool bRecovered)
		{
			if (UCloudSaveSubsystem* Retry = WeakSelf.Get(); Retry && bRecovered)
			{
				Retry->StartUpload(Reason);
			}
		});
		if (!bScheduled)
		{
			++FailureCount;
			RetryAfterUnix = NowUnix() + FCloudSaveRules::RetryDelaySeconds(FailureCount);
		}
		RefreshIdleState();
		return;
	}

	case ECloudUploadFailure::VersionConflict:
	{
		FCloudBackupMeta Remote;
		if (!Response.State.IsValid() || !FCloudSaveRules::ParseMeta(*Response.State, Remote))
		{
			UE_LOG(LogTemp, Error, TEXT("[CloudSave] VERSION_CONFLICT 봉투에 메타가 없다 ― 충돌로 멈추고 사용자에게 묻는다"));
			Remote.bExists = true;
			EnterConflict(Remote);
			return;
		}
		USaveLoadManager* SaveMgr = GI->GetSubsystem<USaveLoadManager>();
		const int64 LocalGeneration = SaveMgr ? SaveMgr->GetCloudBaseGeneration() : 0;
		const int64 LocalSavedAt = SaveMgr ? SaveMgr->GetCommittedSlotSavedAtUnix() : 0;
		const ECloudMetaVerdict Verdict = FCloudSaveRules::ResolveRemoteMeta(LocalGeneration, Remote, LocalSavedAt, LastSentSavedAtUnix);
		if (Verdict == ECloudMetaVerdict::Conflict || bConflictRetryUsed || !SaveMgr)
		{
			EnterConflict(Remote);
			return;
		}
		// 응답을 잃은 이 기기 업로드·서버 백업 삭제 ― 세대만 맞추고 한 번 더 보낸다
		bConflictRetryUsed = true;
		UE_LOG(LogTemp, Log, TEXT("[CloudSave] 세대 충돌을 %s 로 풀었다 ― 한 번 더 보낸다"), FCloudSaveRules::LexMetaVerdict(Verdict));
		SaveMgr->SetCloudBaseGeneration(Verdict == ECloudMetaVerdict::RemoteMissing ? 0 : Remote.Generation);
		Status.bRemoteKnown = true;
		Status.Remote = Remote;
		StartUpload(Reason);
		return;
	}

	case ECloudUploadFailure::NotLinked:
		// 서버는 이 계정을 게스트로 본다 ― 연결 세션이 반영된 뒤(다음 인증 준비)에 메타부터 다시
		UE_LOG(LogTemp, Warning, TEXT("[CloudSave] 서버가 이 계정을 Google 연결 계정으로 보지 않는다 ― 다음 로그인 때 다시 확인"));
		bMetaChecked = false;
		MetaCheckedPid.Reset();
		SetState(ECloudBackupState::NotEligible);
		return;

	case ECloudUploadFailure::Blocked:
		UE_LOG(LogTemp, Error, TEXT("[CloudSave] upload fail code=%s http=%d ― 같은 요청은 다시 보내도 같다. 이 실행에서는 더 올리지 않는다"),
			*Code, Response.HttpStatus);
		bBlocked = true;
		if (Response.HttpStatus == 403)
		{
			if (UCloudEconomySubsystem* WriteGate = GI->GetSubsystem<UCloudEconomySubsystem>())
			{
				WriteGate->NotifyPermanentWriteRejection(Response.HttpStatus, FName(*Response.Code), TEXT("save.backup"));
			}
		}
		SetState(ECloudBackupState::Blocked);
		return;

	default:
		++FailureCount;
		RetryAfterUnix = NowUnix() + FCloudSaveRules::RetryDelaySeconds(FailureCount);
		RefreshIdleState();
		return;
	}
}

// ============================================================================
// 백업 받기 (같은 계정 복원 · 전환 ⑤)
// ============================================================================

void UCloudSaveSubsystem::FetchBackupForRestore(const FString& InIdToken, FOnRestoreFetched OnDone)
{
	FCloudRequest Request;
	Request.Verb = TEXT("GET");
	Request.Path = TEXT("/save/backup?meta=1");
	Request.IdToken = InIdToken;
	Request.Tag = CloudSaveLogTag;
	Request.Action = TEXT("meta");

	TWeakObjectPtr<UCloudSaveSubsystem> WeakSelf(this);
	FCloudHttp::Send(Request, [WeakSelf, InIdToken, OnDone = MoveTemp(OnDone)](const FCloudResponse& Response)
	{
		UCloudSaveSubsystem* Self = WeakSelf.Get();
		if (!Self || !OnDone)
		{
			return;
		}
		FCloudBackupMeta Meta;
		if (!Response.bOk || !Response.Result.IsValid() || !FCloudSaveRules::ParseMeta(*Response.Result, Meta))
		{
			UE_LOG(LogTemp, Warning, TEXT("[CloudSave] restore meta fail code=%s http=%d"), *Response.Code, Response.HttpStatus);
			OnDone(ECloudRestoreFetch::Retry, Meta);
			return;
		}
		if (!Meta.bExists)
		{
			OnDone(ECloudRestoreFetch::NoBackup, Meta);
			return;
		}
		Self->FetchBackupBody(InIdToken, Meta.Generation, OnDone);
	});
}

void UCloudSaveSubsystem::FetchBackupBody(const FString& InIdToken, int64 MetaGeneration, FOnRestoreFetched OnDone)
{
	FCloudRequest Request;
	Request.Verb = TEXT("GET");
	Request.Path = TEXT("/save/backup");
	Request.IdToken = InIdToken;
	Request.Tag = CloudSaveLogTag;
	Request.Action = TEXT("download");
	Request.TimeoutSeconds = CloudSaveBodyTimeoutSeconds;

	TWeakObjectPtr<UCloudSaveSubsystem> WeakSelf(this);
	FCloudHttp::Send(Request, [WeakSelf, MetaGeneration, OnDone = MoveTemp(OnDone)](const FCloudResponse& Response)
	{
		UCloudSaveSubsystem* Self = WeakSelf.Get();
		if (!Self || !OnDone)
		{
			return;
		}
		FCloudBackupMeta Body;
		if (!Response.bOk || !Response.Result.IsValid() || !FCloudSaveRules::ParseMeta(*Response.Result, Body) || !Body.bExists)
		{
			UE_LOG(LogTemp, Warning, TEXT("[CloudSave] restore download fail code=%s http=%d"), *Response.Code, Response.HttpStatus);
			OnDone(ECloudRestoreFetch::Retry, Body);
			return;
		}
		// 메타와 본문 사이에 다른 기기가 올렸으면 본문이 더 새것이다 ― 본문의 세대를 쓴다
		if (Body.Generation != MetaGeneration)
		{
			UE_LOG(LogTemp, Log, TEXT("[CloudSave] 백업 세대가 그사이 바뀌었다 meta=%lld body=%lld ― 받은 본문 기준"), MetaGeneration, Body.Generation);
		}
		FString Data;
		FString Sha1;
		Response.Result->TryGetStringField(TEXT("data"), Data);
		Response.Result->TryGetStringField(TEXT("sha1"), Sha1);
		TArray<uint8> SaveBytes;
		FString DecodeError;
		if (!FCloudSaveRules::DecodeBackupData(Data, Sha1, Body.RawBytes, SaveBytes, DecodeError))
		{
			// 같은 바이트를 다시 받아도 같은 결과다 ― 백업은 서버에 남겨 둔다
			UE_LOG(LogTemp, Error, TEXT("[CloudSave] restore download fail code=DECODE ― %s"), *DecodeError);
			OnDone(ECloudRestoreFetch::DecodeFailed, Body);
			return;
		}
		USaveLoadManager* SaveMgr = Self->GetGameInstance()->GetSubsystem<USaveLoadManager>();
		if (!SaveMgr || !SaveMgr->StageRestoreBytes(SaveBytes))
		{
			OnDone(ECloudRestoreFetch::Retry, Body);
			return;
		}
		OnDone(ECloudRestoreFetch::Staged, Body);
	});
}
