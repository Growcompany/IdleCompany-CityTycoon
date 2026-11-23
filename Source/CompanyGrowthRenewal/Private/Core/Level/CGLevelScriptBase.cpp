// Fill out your copyright notice in the Description page of Project Settings.


#include "Core/Level/CGLevelScriptBase.h"

ACGLevelScriptBase::ACGLevelScriptBase()
{
}

void ACGLevelScriptBase::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
}

void ACGLevelScriptBase::BeginPlay()
{
	// 엔진 BeginPlay 를 거쳐야 액터가 HasBegunPlay 상태가 되고 레벨 블루프린트의 Event BeginPlay 가 라우팅된다
	Super::BeginPlay();
}

void ACGLevelScriptBase::BeginDestroy()
{
	Super::BeginDestroy();


}

void ACGLevelScriptBase::Destroyed()
{
	Super::Destroyed();
}
