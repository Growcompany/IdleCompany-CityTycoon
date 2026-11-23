// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Data/CloudSaveRules.h"
#include "CloudSaveSubsystem.generated.h"

struct FCloudResponse;

/** 클라우드 백업 상태 ― 설정 탭 「클라우드 백업」 줄의 입력 */
enum class ECloudBackupState : uint8
{
	/** 게스트·로컬 개발 모드·격리 캡처·로그인 전 ― 백업하지 않는다 */
	NotEligible,
	/** 이 계정의 클라우드 메타를 확인하는 중(확인 전에는 올리지 않는다) */
	Checking,
	/** 마지막 업로드 이후 새로 저장된 진행이 없다 */
	UpToDate,
	/** 새로 저장된 진행이 있어 다음 주기에 올린다(실패 뒤 다시 기다리는 중 포함) */
	Pending,
	Uploading,
	/** 클라우드에 이 기기와 다른 진행이 있다 ― 사용자 결정 전까지 올리지 않는다 */
	Conflict,
	/** 이 실행에서는 더 올리지 않는다(빌드 게이트·차단·삭제 중·세이브 과대·요청 형식) */
	Blocked,
};

COMPANYGROWTHRENEWAL_API const TCHAR* LexToString(ECloudBackupState State);

struct COMPANYGROWTHRENEWAL_API FCloudBackupStatus
{
	ECloudBackupState State = ECloudBackupState::NotEligible;
	/** 서버 백업 메타를 이 실행에서 확인했다 */
	bool bRemoteKnown = false;
	/** 확인한(또는 이 기기가 마지막으로 올린) 서버 백업 */
	FCloudBackupMeta Remote;
	/** 이 기기 세이브가 이어받은 세대 */
	int64 LocalGeneration = 0;
	/** 다음 업로드가 세대 충돌을 무시하고 덮어쓴다(「이 기기 진행 유지」를 골랐다) */
	bool bForceNext = false;
	/** 막힘·마지막 실패의 서버 코드(없으면 빈 문자열) */
	FString LastErrorCode;
};

/**
 * 클라우드 세이브 매니저 (설계 2026-11-09 3단계 §6.2·§6.3, Q2).
 * - Google 연결 계정만: 연결 직후 1회 · 디스크 커밋 뒤 마지막 업로드에서 10분이 지났으면 1회. 백그라운드·전환 정지 중에는 보내지 않는다
 * - 보내는 바이트 = 커밋된 슬롯 파일 그대로(zlib → base64, SHA-1). 세대(baseGeneration)를 이어 받아 다른 기기·옛 세이브가 최신 백업을 조용히 덮지 못한다
 * - 세션 직후 메타 1회 ― 서버가 다른 세대면 업로드를 멈추고 「불러오기 / 이 기기 진행 유지」를 묻는다(인증 매니저의 안내 창)
 * - 백업 받기·해독·복원 슬롯 기록은 인증 매니저의 전환 절차(⑤)가 이것을 부른다
 */
UCLASS()
class COMPANYGROWTHRENEWAL_API UCloudSaveSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	DECLARE_MULTICAST_DELEGATE(FOnCloudBackupStatusChanged);
	FOnCloudBackupStatusChanged OnBackupStatusChanged;

	using FOnRestoreFetched = TFunction<void(ECloudRestoreFetch /*Outcome*/, const FCloudBackupMeta& /*Meta*/)>;

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	const FCloudBackupStatus& GetBackupStatus() const { return Status; }

	/** 클라우드에 이 계정 진행의 백업이 있고 충돌·막힘이 아니다 ― 전환 경고 문구(설계 §3.4 「현재 진행은 이 Google 계정에 남아 있습니다」)의 근거 */
	bool HasUsableBackup() const;

	/** 지금 올린다(자격·물러남 검사는 그대로, 커밋이 없어도 올린다). 반환 = 요청을 보냈다 */
	bool RequestUploadNow(const TCHAR* Reason);

	/** 충돌 창의 결정. true = 클라우드 진행 불러오기(같은 계정 복원 → 다시 시작), false = 이 기기 진행 유지(바로 force 업로드) */
	void ResolveConflict(bool bLoadRemote);

	/** 충돌 상태에서 안내 창을 다시 띄운다(설정 탭 「클라우드 백업」 줄) */
	void ReofferConflict();

	/**
	 * 같은 계정 복원·계정 전환 ⑤ ― 메타 → 본문 → 해독 → `<슬롯>_restore`. 인증 매니저 전용.
	 * 전환 중에는 다른 매니저용 토큰(GetIdToken)이 비므로 인증 매니저가 토큰을 직접 넘긴다. 결과는 정확히 1회.
	 */
	void FetchBackupForRestore(const FString& InIdToken, FOnRestoreFetched OnDone);

	FString DescribeStatusForDebug() const;

private:
	void HandleAuthReady(bool bReady);
	void HandleGoogleLinked();
	void HandleSaveCommitted();
	void HandleEnterBackground();
	void HandleEnterForeground();
	void HandlePolicyTimer();

	/** 이 계정의 서버 메타를 확인한다. UploadReason 이 있으면 확인이 끝난 뒤 바로 올린다(연결 직후·지금 올리기) */
	void CheckRemoteMeta(const FString& UploadReason);
	void ApplyRemoteMeta(const FCloudBackupMeta& Remote);
	void EnterConflict(const FCloudBackupMeta& Remote);
	/** 계정이 바뀌었으면(pid) 계정별 상태를 처음으로 */
	void ResetForAccount(const FString& Pid);

	ECloudUploadBlock EvaluateGate() const;
	bool StartUpload(const FString& Reason);
	void HandleUploadResponse(const FCloudResponse& Response, const FString& Reason, const FCloudBackupMeta& Sent, int32 SentCommitSerial);
	void HandleUploadFailure(const FCloudResponse& Response, const FString& Reason);

	void FetchBackupBody(const FString& InIdToken, int64 MetaGeneration, FOnRestoreFetched OnDone);

	void SetState(ECloudBackupState NewState);
	void RefreshIdleState();
	int64 NowUnix() const;
	bool IsLocalOnly() const;

	FCloudBackupStatus Status;

	// 메타를 확인한 pid ― 같은 계정이면 실행당 1회
	FString MetaCheckedPid;
	bool bMetaChecked = false;
	bool bMetaInFlight = false;
	// 메타 확인이 끝나면 바로 올릴 이유(연결 직후·지금 올리기). 비어 있으면 올리지 않는다
	FString UploadReasonAfterMeta;
	// 세대 충돌을 「이 기기 업로드」·「서버 백업 없음」으로 풀고 바로 다시 보내는 것은 한 번만 ― 그 뒤 충돌은 사용자에게 묻는다
	bool bConflictRetryUsed = false;

	bool bUploadInFlight = false;
	bool bInBackground = false;
	bool bBlocked = false;

	// 디스크 커밋 일련번호 ― 업로드가 보낸 뒤 들어온 커밋은 다음 주기에 다시 올린다
	int32 CommitSerial = 0;
	int32 UploadedCommitSerial = 0;

	// 서버에 마지막으로 올라간 시각(서버 시계 기준, 메타 uploadedAt 또는 업로드 응답 serverTime)
	int64 LastUploadedUnix = 0;
	// 이 실행에서 마지막으로 보낸 파일 시각 ― 응답을 잃은 업로드가 충돌로 돌아오면 이 기기 것으로 알아본다
	int64 LastSentSavedAtUnix = 0;

	int32 FailureCount = 0;
	int64 RetryAfterUnix = 0;

	FTimerHandle PolicyTimerHandle;
	FDelegateHandle EnterBackgroundHandle;
	FDelegateHandle EnterForegroundHandle;
};
