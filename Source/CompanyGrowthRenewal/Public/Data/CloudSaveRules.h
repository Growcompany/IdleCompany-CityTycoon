// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Data/AuthRules.h"

class FJsonObject;

/** `GET /save/backup[?meta=1]` 의 result · `VERSION_CONFLICT` 봉투의 state (설계 §6.2) */
struct COMPANYGROWTHRENEWAL_API FCloudBackupMeta
{
	bool bExists = false;
	int64 Generation = 0;
	/** 올린 기기의 세이브 파일 시각(unix초) */
	int64 SavedAtUnix = 0;
	/** 서버가 받은 시각(unix초, 없으면 0) */
	int64 UploadedAtUnix = 0;
	int64 RawBytes = 0;
	int32 HqLevel = 0;
	FString MarketCapStr;
};

/** 업로드 바디로 바꾼 세이브 파일 (zlib → base64, 원본 SHA-1) */
struct COMPANYGROWTHRENEWAL_API FCloudSaveEncoded
{
	FString DataBase64;
	FString Sha1Hex;
	int64 RawBytes = 0;
};

/** 부팅·충돌 때 서버 메타와 이 기기 세이브를 맞춰 본 결과 (설계 §6.3 · J26) */
enum class ECloudMetaVerdict : uint8
{
	/** 서버 세대 == 이 세이브가 이어받은 세대 */
	InSync,
	/** 서버가 한 세대 앞이고 그 백업이 이 기기가 올린 파일이다(응답을 잃었거나 세대를 디스크에 싣기 전에 끝났다) ― 세대만 따라간다 */
	AdoptOwnUpload,
	/** 서버에 백업이 없는데 이 세이브는 세대를 이어받았다(백업 삭제·다른 pid 의 계보) ― 0 부터 다시 */
	RemoteMissing,
	/** 다른 기기·옛 세이브와 갈렸다 ― 사용자가 고를 때까지 올리지 않는다 */
	Conflict,
};

/** 업로드를 지금 보낼 수 없는 이유 (설계 §6.3 자격 · §6.4 ① 정지) */
enum class ECloudUploadBlock : uint8
{
	None,
	/** 게스트(백업이 쓰일 곳이 없다, J15) · 로컬 개발 모드 */
	NotGoogle,
	/** 인증 준비 전·토큰 없음(전환·삭제·다시 시작 대기 중 포함) */
	NotSignedIn,
	/** 세이브 동결·귀속 보류·슬롯 읽기 차단·저장 억제 */
	SaveFrozen,
	/** 앱이 백그라운드다(Android 가 요청을 끊는다) */
	Background,
	/** 이 계정의 클라우드 메타를 아직 확인하지 않았다 */
	MetaPending,
	/** 서버와 갈렸다 ― 사용자 결정 대기 */
	Conflict,
	/** 이 실행에서는 더 올리지 않는다 */
	Blocked,
	/** 이미 올리는 중 */
	InFlight,
	/** 실패 뒤 다시 시도할 시각 전 */
	Backoff,
};

struct COMPANYGROWTHRENEWAL_API FCloudUploadGateInputs
{
	EAuthAccountKind Kind = EAuthAccountKind::None;
	bool bSignedIn = false;
	bool bSaveFrozen = false;
	bool bInBackground = false;
	bool bMetaChecked = false;
	bool bConflict = false;
	bool bBlocked = false;
	bool bInFlight = false;
	int64 NowUnix = 0;
	int64 RetryAfterUnix = 0;
};

/** 업로드 실패에 할 일 */
enum class ECloudUploadFailure : uint8
{
	/** 일시 장애(전송 실패·5xx·429·점검) ― 물러났다가 다시 */
	Transient,
	/** 401 ― 인증 매니저에 알리고 복구되면 1회 다시 */
	AuthRetry,
	/** 409 VERSION_CONFLICT ― state 의 메타로 판정 */
	VersionConflict,
	/** 409 ACCOUNT_NOT_LINKED ― 서버는 이 계정을 게스트로 본다. 다음 인증 준비까지 멈춘다 */
	NotLinked,
	/** 400·403·413 ― 이 실행에서는 더 보내지 않는다(빌드 게이트·차단·요청 형식) */
	Blocked,
};

/** 같은 계정 복원·계정 전환 ⑤ 의 백업 받기 결과 */
enum class ECloudRestoreFetch : uint8
{
	/** 이 계정에는 백업이 없다 ― 새 게임 */
	NoBackup,
	/** `<슬롯>_restore` 에 받아 두었다 */
	Staged,
	/** 받은 바이트가 깨졌다 ― 다시 받아도 같다. 백업은 서버에 두고 새 게임 */
	DecodeFailed,
	/** 네트워크·서버·디스크 쓰기 실패 ― 물러났다가 다시 */
	Retry,
};

/**
 * 클라우드 세이브 순수 규칙 (설계 §6.2·§6.3, 자동화 `CGR.CloudSave.*`).
 * 보내는 바이트 = 커밋된 슬롯 파일 그대로. 압축 = `FCompression` NAME_Zlib(서버 zlib.inflateSync), 해시 = FSHA1(서버 crypto sha1).
 */
struct COMPANYGROWTHRENEWAL_API FCloudSaveRules
{
	/** 연결 직후가 아니면 이 간격으로만 올린다(그 사이 커밋이 있을 때) ― 재설치 복구는 최대 이만큼 전 진행이다 */
	static constexpr int64 UploadIntervalSeconds = 600;
	/** 업로드 자격·주기를 다시 보는 간격(로컬 판단만, 요청 없음) */
	static constexpr float PolicyCheckSeconds = 60.0f;
	/** 서버 쓰로틀(60초 안 재요청 = accepted:false)과 같다 */
	static constexpr int64 ServerThrottleSeconds = 60;
	/** 서버 `data` 상한(base64 문자 수) ― 넘으면 올리지 않는다 */
	static constexpr int64 MaxDataChars = 900000;
	/** 서버 해제 상한과 같다 */
	static constexpr int64 MaxRawBytes = 4194304;

	static const TCHAR* LexMetaVerdict(ECloudMetaVerdict Verdict);
	static const TCHAR* LexUploadBlock(ECloudUploadBlock Block);

	// ===== 코덱 =====

	/** 세이브 파일 바이트 → 업로드 바디 값. 비었거나 상한을 넘으면 false */
	static bool EncodeUpload(const TArray<uint8>& RawBytes, FCloudSaveEncoded& OutEncoded, FString& OutError);
	/** base64(zlib(세이브 바이트)) → 세이브 바이트. 크기·SHA-1 이 맞지 않으면 false(바이트를 내지 않는다) */
	static bool DecodeBackupData(const FString& DataBase64, const FString& Sha1Hex, int64 RawBytes,
		TArray<uint8>& OutBytes, FString& OutError);

	// ===== 응답 =====

	/** 메타(result 또는 충돌 state). exists 가 없으면 실패 */
	static bool ParseMeta(const FJsonObject& Object, FCloudBackupMeta& OutMeta);
	/** `PUT /save/backup` result `{ accepted, generation }` */
	static bool ParseUploadResult(const FJsonObject& Result, bool& bOutAccepted, int64& OutGeneration);
	static ECloudUploadFailure ClassifyUploadFailure(int32 HttpStatus, const FString& Code);

	// ===== 정책 =====

	/** 지금 올릴 수 없는 이유(없으면 None). 순서 = 계정 → 인증 → 세이브 → 앱 상태 → 메타 → 충돌·막힘 → 중복·물러남 */
	static ECloudUploadBlock EvaluateUploadGate(const FCloudUploadGateInputs& In);
	/** 주기 업로드: 그 사이 커밋이 있고 마지막 업로드(서버에 올라간 시각)에서 간격이 지났다. 한 번도 올라간 적 없으면 첫 커밋에서 */
	static bool IsIntervalUploadDue(bool bCommittedSinceUpload, int64 NowUnix, int64 LastUploadedUnix);
	/** 실패 뒤 다음 시도까지(초) ― 60 → 120 → 300 → 600 상한 */
	static int64 RetryDelaySeconds(int32 FailureCount);

	/**
	 * 서버 메타 ↔ 이 기기 세이브. OwnSavedAtUnix* = 이 기기가 올렸을 수 있는 파일의 시각(슬롯 파일 시각 · 이 실행에서 마지막으로 보낸 시각, 없으면 0).
	 * 서버가 정확히 한 세대 앞이고 그 백업 시각이 그중 하나와 같으면 이 기기 업로드로 본다.
	 */
	static ECloudMetaVerdict ResolveRemoteMeta(int64 LocalGeneration, const FCloudBackupMeta& Remote,
		int64 OwnSavedAtUnixA, int64 OwnSavedAtUnixB);
};
