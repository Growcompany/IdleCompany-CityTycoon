// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Data/AuthRules.h"

/**
 * Firebase 인증 토큰 저장소 (설계 §3.5).
 * - Android: 앱 내부 저장소 SharedPreferences(MODE_PRIVATE, CGR_UPL.xml 의 Java 를 JNI 로) ― 한 키에 레코드 전체를 commit 1회로 쓴다
 * - 그 밖(Windows·에디터·iOS): `Saved/Auth/AuthToken.json` ― 임시 파일에 쓴 뒤 이름을 바꾼다
 * 세이브 슬롯에는 넣지 않는다(클라우드 백업·캡처 시드·자동화 복원으로 토큰이 퍼진다). 로그에는 토큰을 남기지 않는다.
 */
class COMPANYGROWTHRENEWAL_API FAuthTokenStore
{
public:
	/** 레코드를 읽는다. 없음·깨짐은 빈 레코드 + true(없음으로 취급), 저장소 자체를 못 읽으면 false */
	static bool Load(FAuthTokenRecord& OutRecord);
	/** 레코드 전체를 한 번의 쓰기로 바꾼다 */
	static bool Save(const FAuthTokenRecord& Record);
	/** 레코드를 지운다 */
	static bool Clear();

	/** 로그 계약의 where 값(`prefs` | `file`) */
	static const TCHAR* WhereName();

	// ===== 파일 구현 (Windows·에디터·iOS · 자동화) =====

	/** `<ProjectSavedDir>/Auth/AuthToken.json` ― -SavedDirSuffix 를 쓰는 PIE·캡처는 폴더가 갈린다 */
	static FString DefaultFilePath();
	static bool LoadFromFile(const FString& Path, FAuthTokenRecord& OutRecord);
	static bool SaveToFile(const FString& Path, const FAuthTokenRecord& Record);
	static bool RemoveFile(const FString& Path);

	// ===== 직렬화 (대칭) =====

	static FString Serialize(const FAuthTokenRecord& Record);
	/** 깨진 JSON 은 false. 빠진 필드는 기본값 */
	static bool Deserialize(const FString& Json, FAuthTokenRecord& OutRecord);

	/** 로그·치트용 요약 ― 토큰·uid 는 넣지 않는다(있음/없음만) */
	static FString DescribeForLog(const FAuthTokenRecord& Record);
};
